#include "persona_engine/llm/claude_cli.hpp"

#include <chrono>
#include <filesystem>

#include "base/env.hpp"
#include "base/fsutil.hpp"
#include "base/json.hpp"
#include "base/log.hpp"
#include "base/strings.hpp"
#include "base/time.hpp"
#include "lib/one_shot/one_shot.hpp"
#include "persona_engine/llm/claude_parent_sessions.hpp"
#include "persona_engine/llm/concordia_cost.hpp"
#include "persona_engine/llm/llm_vg.hpp"
#include "persona_engine/llm/model_spec.hpp"

namespace di::persona_engine {

namespace {
constexpr long long kDefaultTimeoutMs = 120'000;

struct IsolationDefaults {
    bool isolate = false;  // main が設定 (llm.claudeCliIsolate、既定 true) で上書きする。テストは隔離しない。
    std::string home;
};
IsolationDefaults& isolation_defaults() {
    static IsolationDefaults d;
    return d;
}
} // namespace

void set_claude_cli_isolation_defaults(bool isolate, std::string home) {
    isolation_defaults().isolate = isolate;
    isolation_defaults().home = std::move(home);
}

std::string default_claude_cli_home() {
    if (auto local = env::get_nonempty("LOCALAPPDATA")) return fs::join(fs::join(*local, "Discutere"), "llm-home");
    return fs::join(fs::join(std::filesystem::temp_directory_path().string(), "discutere"), "llm-home");
}

ClaudeCliClient::ClaudeCliClient(ClaudeCliClientOptions options)
    : cli_path_(options.cliPath.value_or("claude")),
      default_timeout_ms_(options.defaultTimeoutMs.value_or(kDefaultTimeoutMs)),
      git_bash_path_(std::move(options.gitBashPath)),
      default_model_(std::move(options.defaultModel)),
      max_output_bytes_(options.maxOutputBytes.value_or(kClaudeCliMaxOutputBytes)),
      isolate_(options.isolate),
      isolated_home_(std::move(options.isolatedHome)) {
    parents_ = std::make_shared<ClaudeParentSessions>();
}

std::string compose_prompt(const std::optional<std::string>& system, const std::string& user) {
    if (!system || system->empty()) return user;
    return "[system]\n" + *system + "\n\n[user]\n" + user;
}

std::vector<std::string> claude_cli_args(const std::optional<std::string>& model, bool conversation_only, bool isolated) {
    const ModelSpec spec = parse_model_spec(model);
    std::vector<std::string> args = {"-p", "--output-format", "json"};
    if (conversation_only) {
        args.insert(args.end(), {"--tools=", "--strict-mcp-config", "--disable-slash-commands", "--safe-mode"});
    } else if (isolated) {
        args.insert(args.end(), {"--tools=", "--strict-mcp-config", "--disable-slash-commands"});
    }
    // 隔離: 動的な system 節 (日時・git の状態など) を外して前置きを毎回同じにし、user / project の設定 (フック) を読まない。
    if (isolated) args.insert(args.end(), {"--exclude-dynamic-system-prompt-sections", "--setting-sources", "local"});
    if (!spec.model.empty()) args.insert(args.end(), {"--model", spec.model});
    if (spec.effort) args.insert(args.end(), {"--effort", *spec.effort});
    return args;
}

LLMResult parse_claude_cli_result(const std::string& raw, std::size_t max_bytes) {
    std::string error;
    JsonLimits limits;
    limits.max_bytes = max_bytes;
    auto parsed = parse_json(raw, limits, &error);
    if (!parsed) return LLMResult::failure("claude cli json parse failed: " + error + ": " + str::js_slice(raw, 0, 200));
    const Json* env = nullptr;
    if (parsed->is_array()) {
        for (const auto& e : *parsed) {
            if (e.is_object() && json_string(e, "type") == "result") {
                env = &e;
                break;
            }
        }
        if (!env && !parsed->empty()) env = &parsed->back();
    } else if (parsed->is_object()) {
        env = &*parsed;
    }
    if (!env || !env->is_object()) return LLMResult::failure("claude cli json: no result envelope");
    const auto subtype = json_opt_string(*env, "subtype");
    if (json_bool(*env, "is_error") || (subtype && !subtype->empty() && *subtype != "success")) {
        return LLMResult::failure("claude cli result error (" + subtype.value_or("unknown") +
                                  "): " + str::js_slice(json_string(*env, "result"), 0, 200));
    }
    const auto result = json_opt_string(*env, "result");
    const std::string text = result ? str::trim(*result) : std::string();
    if (text.empty()) return LLMResult::failure("claude cli json: empty result text");
    const Json& u = json_object(*env, "usage");
    TokenUsage usage;
    usage.input_tokens = json_opt_number(u, "input_tokens");
    usage.output_tokens = json_opt_number(u, "output_tokens");
    usage.cache_read_input_tokens = json_opt_number(u, "cache_read_input_tokens");
    usage.cache_creation_input_tokens = json_opt_number(u, "cache_creation_input_tokens");
    usage.cost_usd = json_opt_number(*env, "total_cost_usd");
    return LLMResult::success(text, usage);
}

std::vector<std::string> claude_fork_args(std::vector<std::string> base, const std::string& parent_session_id) {
    // 枝の会話は親に積み上げず、ディスクにも残さない (1 議論で 100 本を超える枝の記録を作らない)。
    base.insert(base.end(), {"--resume", parent_session_id, "--fork-session", "--no-session-persistence"});
    return base;
}

std::string claude_parent_prompt(const std::optional<std::string>& system, const std::string& shared_context) {
    return compose_prompt(system, shared_context + "\n---\nここまでが議論の前提です。このあと発言の依頼が来ます。今は「了解」とだけ返してください。");
}

std::optional<std::string> parse_claude_cli_session_id(const std::string& raw, std::size_t max_bytes) {
    JsonLimits limits;
    limits.max_bytes = max_bytes;
    auto parsed = parse_json(str::trim(raw), limits, nullptr);
    if (!parsed) return std::nullopt;
    const Json* env = nullptr;
    if (parsed->is_object()) {
        env = &*parsed;
    } else if (parsed->is_array()) {
        for (const auto& e : *parsed)
            if (e.is_object() && json_string(e, "type") == "result") env = &e;
    }
    if (!env) return std::nullopt;
    auto id = json_opt_string(*env, "session_id");
    if (!id || id->empty()) return std::nullopt;
    return id;
}

ClaudeCliClient::RunOutcome ClaudeCliClient::run_once(const std::vector<std::string>& cli_args, const std::string& stdin_data,
                                                      const std::string& log_prompt, const std::optional<std::string>& model,
                                                      long long timeout_ms, bool isolated, const std::string& home, bool prompt_cache) {
    auto env = env::snapshot();
    if (git_bash_path_) env["CLAUDE_CODE_GIT_BASH_PATH"] = *git_bash_path_;
#ifdef _WIN32
    if (env.find("CLAUDE_CODE_GIT_BASH_PATH") == env.end()) {
        for (const char* c : {"C:\\Program Files\\Git\\bin\\bash.exe", "C:\\Program Files (x86)\\Git\\bin\\bash.exe"}) {
            if (fs::is_file(c)) {
                env["CLAUDE_CODE_GIT_BASH_PATH"] = c;
                break;
            }
        }
    }
#endif
    // Lictor / Concordia 連携を持ち込まない。
    env.erase("CONCORDIA_HOOK");
    env.erase("LICTOR_PORT");
    if (!prompt_cache) env["DISABLE_PROMPT_CACHING"] = "1";

    const std::string command = cli_path_ + " " + str::join(cli_args, " ");
    const auto started = time::steady_ms();
    RunOutcome outcome;
    proc::Result run;
    try {
        lib::one_shot::RunOptions options;
        options.env = env;
        options.cwd = isolated ? home : env::cwd();
        options.stdin_data = stdin_data;
        options.timeout = std::chrono::milliseconds(timeout_ms);
        options.max_stdout = max_output_bytes_;
        run = lib::one_shot::run(cli_path_, cli_args, options);
    } catch (const std::exception& e) {
        report_concordia_cost_one_shot({"discutere", "claude", command, model, env::cwd(), log_prompt, "error", -1,
                                        time::steady_ms() - started, std::nullopt, std::nullopt, std::nullopt, std::nullopt,
                                        Json{{"error", e.what()}}});
        outcome.result = LLMResult::failure(std::string("claude cli spawn failed: ") + e.what());
        return outcome;
    }
    if (!run.started) {
        report_concordia_cost_one_shot({"discutere", "claude", command, model, env::cwd(), log_prompt, "error", -1,
                                        time::steady_ms() - started, std::nullopt, std::nullopt, std::nullopt, std::nullopt,
                                        Json{{"error", run.start_error}}});
        outcome.result = LLMResult::failure("claude cli spawn failed: " + run.start_error);
        return outcome;
    }
    if (run.timed_out) {
        report_concordia_cost_one_shot({"discutere", "claude", command, model, env::cwd(), log_prompt, "timeout", -1,
                                        time::steady_ms() - started, std::nullopt, std::nullopt, std::nullopt, std::nullopt,
                                        std::nullopt});
        outcome.result = LLMResult::failure("claude cli timeout (" + std::to_string(timeout_ms) + " ms)");
        outcome.timedOut = true;
        return outcome;
    }
    LLMResult result;
    if (run.output_exceeded) {
        result = LLMResult::failure("claude cli output too large");
    } else if (run.exit_code != 0) {
        result = LLMResult::failure(claude_cli_exit_error(run.exit_code, run.err, run.out));
    } else {
        const std::string raw = str::trim(run.out);
        result = raw.empty() ? LLMResult::failure("claude cli empty output") : parse_claude_cli_result(raw, max_output_bytes_);
        if (result.ok) outcome.sessionId = parse_claude_cli_session_id(raw, max_output_bytes_);
    }
    LlmLogArgs log_args;
    log_args.backend = "claude-cli";
    log_args.model = model.value_or("(default)");
    log_args.prompt = log_prompt;
    log_args.ok = result.ok;
    if (result.ok && result.usage) {
        log_args.input_tokens = result.usage->input_tokens;
        log_args.output_tokens = result.usage->output_tokens;
        log_args.cache_read_tokens = result.usage->cache_read_input_tokens;
        log_args.cache_creation_tokens = result.usage->cache_creation_input_tokens;
        log_args.cost_usd = result.usage->cost_usd;
    } else if (!result.ok) {
        log_args.error = result.error;
    }
    log_llm(log_args);
    ConcordiaCostOneShot cost{"discutere", "claude", command, model, env::cwd(), log_prompt, result.ok ? "ok" : "error",
                              run.exit_code, time::steady_ms() - started, std::nullopt, std::nullopt, std::nullopt,
                              std::nullopt, std::nullopt};
    if (result.ok && result.usage) {
        cost.input_tokens = result.usage->input_tokens;
        cost.output_tokens = result.usage->output_tokens;
        cost.total_tokens = result.usage->input_tokens.value_or(0) + result.usage->output_tokens.value_or(0);
        cost.cost_usd = result.usage->cost_usd;
        Json meta = Json::object();
        if (result.usage->cache_read_input_tokens) meta["cacheReadTokens"] = *result.usage->cache_read_input_tokens;
        if (result.usage->cache_creation_input_tokens) meta["cacheCreationTokens"] = *result.usage->cache_creation_input_tokens;
        cost.metadata = meta;
    } else if (!result.ok) {
        cost.metadata = Json{{"error", result.error}, {"stderr", str::js_slice(run.err, 0, 1000)}};
    }
    report_concordia_cost_one_shot(std::move(cost));
    outcome.result = std::move(result);
    return outcome;
}

LLMResult ClaudeCliClient::invoke(const LLMInvokeArgs& args) {
    const long long timeout_ms = args.timeoutMs.value_or(default_timeout_ms_);
    const std::optional<std::string> model = args.model ? args.model : default_model_;
    const std::string prompt = compose_prompt(args.system, args.prompt);
    if (model && !model->empty()) {
        if (auto err = validate_model_spec(parse_model_spec(model), ModelProvider::claude))
            return LLMResult::failure("claude cli: " + *err);
    }
    const bool isolated = isolate_.value_or(isolation_defaults().isolate);
    std::string home;
    if (isolated) {
        home = isolated_home_.value_or(isolation_defaults().home.empty() ? default_claude_cli_home() : isolation_defaults().home);
        fs::ensure_dir(home);
    }
    const auto cli_args = claude_cli_args(model, args.conversationOnly, isolated);

    // 共有文脈は隔離起動のときだけ親セッションに置く (隔離しないと CLAUDE.md などが前置きに乗り、親の意味が薄い)。
    const std::string& shared = args.sharedContext ? *args.sharedContext : std::string();
    if (isolated && !shared.empty() && shared.size() < args.prompt.size() && args.prompt.compare(0, shared.size(), shared) == 0) {
        const std::string key = claude_parent_key(model, args.system, shared, args.conversationOnly);
        auto parent = parents_->get_or_create(key, [&]() -> std::optional<std::string> {
            const std::string parent_prompt = claude_parent_prompt(args.system, shared);
            auto made = run_once(cli_args, parent_prompt, loggable_prompt(args, parent_prompt), model, timeout_ms, isolated, home);
            return made.result.ok ? made.sessionId : std::nullopt;
        });
        if (parent) {
            auto forked = run_once(claude_fork_args(cli_args, *parent), args.prompt.substr(shared.size()), loggable_prompt(args, prompt), model, timeout_ms,
                                   isolated, home);
            if (forked.result.ok || forked.timedOut) return forked.result;
            // 親の記録が消えた・枝分かれを受け付けないなど。親を忘れて全文で送り直す。
            log::warn("claude cli: 親セッションからの枝分かれに失敗、全文で送り直す: " + str::js_slice(forked.result.error, 0, 120));
            parents_->evict(key);
        }
    }
    return run_once(cli_args, prompt, loggable_prompt(args, prompt), model, timeout_ms, isolated, home, args.promptCache).result;
}

std::string claude_cli_exit_error(int exit_code, const std::string& err, const std::string& out) {
    const std::string head = "claude cli exit " + std::to_string(exit_code) + ": ";
    const std::string e = str::trim(err);
    if (!e.empty()) return head + str::js_slice(e, 0, 200);
    const std::string o = str::trim(out);
    if (!o.empty()) return head + "(stderr なし) stdout: " + str::js_slice(o, 0, 200);
    return head + "(stderr・stdout とも出力なし)";
}

} // namespace di::persona_engine
