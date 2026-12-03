#pragma once
// src/persona-engine/llm/claude-cli.ts — `claude -p --output-format json` を引数配列で起動する LLMClient。
// プロンプトは標準入力で渡す。期限の既定は 120 秒 (claude -p は 1 回 8〜11 秒)。API キーは持たない。
#include <cstddef>
#include <memory>
#include <optional>
#include <vector>
#include <string>

#include "persona_engine/llm/client.hpp"

namespace di::persona_engine {

struct ClaudeCliClientOptions {
    std::optional<std::string> cliPath;        // 既定 "claude" (PATH から探す)
    std::optional<std::string> defaultModel;
    std::optional<long long> defaultTimeoutMs; // 既定 120000
    std::optional<std::string> gitBashPath;    // Windows 用
    /** claude -p の標準出力の上限 (既定 kClaudeCliMaxOutputBytes)。超えたら子を止めて失敗にする。 */
    std::optional<std::size_t> maxOutputBytes;
    /**
     * 隔離して起動するか (既定は set_claude_cli_isolation_defaults の値)。隔離すると、Ars の外の空フォルダを cwd にし、
     * ツール・MCP・スラッシュコマンド・動的な system 節・user / project 設定を読まない。CLAUDE.md・フック・ツール定義が
     * 毎回の前置きに乗らず (実測 約 5.1 万 → 2.8 千トークン)、前置きが毎回同じになってキャッシュが当たる。
     */
    std::optional<bool> isolate;
    /** 隔離時の cwd (既定は set_claude_cli_isolation_defaults の値)。 */
    std::optional<std::string> isolatedHome;
};

/** 隔離の既定 (main が設定から一度だけ決める)。home が空なら default_claude_cli_home()。 */
void set_claude_cli_isolation_defaults(bool isolate, std::string home);
/** 隔離時の既定の cwd: %LOCALAPPDATA%/Discutere/llm-home (無ければ一時フォルダの下)。 */
std::string default_claude_cli_home();

/** claude -p の標準出力 (JSON) の上限の既定: 16 MiB (lib/one_shot の既定と同じ)。 */
inline constexpr std::size_t kClaudeCliMaxOutputBytes = 16u << 20;

class ClaudeParentSessions;

class ClaudeCliClient : public LLMClient {
public:
    explicit ClaudeCliClient(ClaudeCliClientOptions options = {});
    /**
     * args.sharedContext があり隔離起動なら、共有文脈を読ませた親セッションから枝分かれして残りだけ送る (キャッシュに当たる)。
     * 親が作れない・枝分かれに失敗したら、今までどおり全文を 1 回で送る (期限切れは送り直さない)。
     */
    LLMResult invoke(const LLMInvokeArgs& args) override;

private:
    struct RunOutcome {
        LLMResult result;
        std::optional<std::string> sessionId;
        bool timedOut = false;
    };
    /** claude を 1 回起動する (記録・費用の報告もここ)。log_prompt は記録に残す論理上の全文。 */
    RunOutcome run_once(const std::vector<std::string>& cli_args, const std::string& stdin_data, const std::string& log_prompt,
                        const std::optional<std::string>& model, long long timeout_ms, bool isolated, const std::string& home, bool prompt_cache = true);

    std::shared_ptr<ClaudeParentSessions> parents_;
    std::string cli_path_;
    long long default_timeout_ms_;
    std::optional<std::string> git_bash_path_;
    std::optional<std::string> default_model_;
    std::size_t max_output_bytes_;
    std::optional<bool> isolate_;
    std::optional<std::string> isolated_home_;
};

/** claude -p --output-format json の stdout を読む (純関数)。 */
LLMResult parse_claude_cli_result(const std::string& raw, std::size_t max_bytes = kClaudeCliMaxOutputBytes);

/**
 * exit != 0 のときの error 文 (dialectic v2 P11)。stderr の先頭 200 字を使い、stderr が空なら stdout の先頭 200 字を
 * 「stdout: 」付きで載せる (原因が残らない失敗を減らす)。どちらも空なら「出力なし」と書く。
 */
std::string claude_cli_exit_error(int exit_code, const std::string& err, const std::string& out);
/** system があれば "[system]\n...\n\n[user]\n..." にする。 */
std::string compose_prompt(const std::optional<std::string>& system, const std::string& user);
/** 起動する引数 (claude 以降)。テスト用に公開。 */
std::vector<std::string> claude_cli_args(const std::optional<std::string>& model, bool conversation_only, bool isolated = false);
/** 親セッションから枝分かれする引数 (base の後ろに --resume <id> --fork-session --no-session-persistence)。 */
std::vector<std::string> claude_fork_args(std::vector<std::string> base, const std::string& parent_session_id);
/** 親セッションに送る本文 (共有文脈 + 「了解」とだけ返させる締め)。 */
std::string claude_parent_prompt(const std::optional<std::string>& system, const std::string& shared_context);
/** claude -p の結果 JSON から session_id を読む (無ければ nullopt)。 */
std::optional<std::string> parse_claude_cli_session_id(const std::string& raw, std::size_t max_bytes = kClaudeCliMaxOutputBytes);

} // namespace di::persona_engine
