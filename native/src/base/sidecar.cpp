#include "base/sidecar.hpp"

#include <map>
#include <utility>

#include "base/env.hpp"
#include "base/fsutil.hpp"
#include "base/process.hpp"
#include "base/strings.hpp"

namespace di::sidecar {

std::string repo_root() {
    if (auto r = env::get_nonempty("DISCUTERE_REPO_ROOT")) return fs::resolve(*r);
    return env::cwd();
}

namespace {

/** 部品に渡す環境変数。外から来たデータを読むプロセスに、サーバの秘密 (API キー等) を見せない。 */
std::map<std::string, std::string> minimal_environment() {
    std::map<std::string, std::string> out;
    for (const char* key : {"PATH", "SystemRoot", "TEMP", "TMP", "TMPDIR", "LANG", "LC_ALL"})
        if (auto value = env::get(key)) out.emplace(key, std::move(*value));
    return out;
}

} // namespace

Result run(std::string_view name, const std::vector<std::string>& args, std::string stdin_data, const Options& options) {
    Result out;
    const std::string dir = env::get_nonempty("DISCUTERE_SIDECAR_DIR").value_or(fs::dirname(env::executable_path()));
#ifdef _WIN32
    const std::string file = std::string(name) + ".exe";
#else
    const std::string file(name);
#endif
    if (name.empty() || name.find_first_of("/\\") != std::string_view::npos || !fs::is_file(fs::join(dir, file))) {
        out.error = "sidecar not found: " + std::string(name) + " (cmake --build でサーバと一緒に作られます)";
        return out;
    }
    proc::Options p;
    p.argv.push_back(fs::join(dir, file));
    p.argv.insert(p.argv.end(), args.begin(), args.end());
    p.env = minimal_environment();
    p.stdin_data = std::move(stdin_data);
    p.timeout = options.timeout;
    p.max_stdout = options.max_output;
    p.max_stderr = 256 * 1024;
    const auto r = proc::run(p);
    if (!r.started) {
        out.error = "sidecar start failed: " + r.start_error;
        return out;
    }
    if (r.timed_out) {
        out.error = "sidecar timeout";
        return out;
    }
    if (r.output_exceeded) {
        out.error = "sidecar output too large";
        return out;
    }
    std::string error;
    auto parsed = parse_json(str::trim(r.out), options.json_limits, &error);
    if (!parsed || !parsed->is_object()) {
        out.error = "sidecar returned invalid output (exit " + std::to_string(r.exit_code) + "): " + str::js_slice(r.err, 0, 300);
        return out;
    }
    if (!json_bool(*parsed, "ok")) {
        out.error = json_string(*parsed, "error", "sidecar failed");
        return out;
    }
    out.ok = true;
    out.result = (*parsed)["result"];
    return out;
}

} // namespace di::sidecar
