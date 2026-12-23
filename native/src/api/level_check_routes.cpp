#include "api/level_check_routes.hpp"

#include <map>
#include <string>

#include "api/web_page.hpp"
#include "base/log.hpp"
#include "level_check/request.hpp"

namespace di::api {

namespace {

struct Failure {
    int status;
    const char* message;
};

/** 診断の失敗を HTTP の応答にする。LLM のエラー内容は出さない。 */
http::Response failure_response(const std::string& code) {
    static const std::map<std::string, Failure> failures{
        {"invalid_input", {400, "入力の型・長さ・ID・単位・確率を確認してください。"}},
        {"llm_unavailable", {503, "LLM が設定されていないか、診断が混み合っています。"}},
        {"llm_timeout", {504, "診断が時間内に終わりませんでした。"}},
        {"invalid_response", {502, "LLM の結果か根拠の参照が正しくありませんでした。"}},
        {"result_too_large", {502, "診断結果が大きすぎて返せませんでした。"}},
    };
    const auto it = failures.find(code);
    const Failure f = it == failures.end() ? Failure{502, "LLM の診断に失敗しました。"} : it->second;
    return http::Response::json(Json{{"ok", false}, {"code", code}, {"error", f.message}}, f.status);
}

} // namespace

http::Router level_check_routes(level_check::LevelCheckDependencies deps, std::optional<std::chrono::milliseconds> timeout) {
    http::Router router;
    router.get("/level-check", [](http::Request&) { return http::Response::html(std::string(web_page("level_check/page.html"))); });
    router.post(
        "/api/level-check",
        [deps = std::move(deps), timeout](http::Request& req) {
            const auto body = req.json(JsonLimits{kLevelCheckMaxBody, 20'000, 64});
            if (!body) return failure_response("invalid_input");
            try {
                const auto request = level_check::validate_level_check_request(*body);
                if (!deps.llm) return failure_response("llm_unavailable");
                const auto result = level_check::check_level_consistency(request, deps, timeout);
                return http::Response::json(Json{{"ok", true}, {"result", level_check::to_json(result)}});
            } catch (const level_check::LevelCheckError& e) {
                return failure_response(e.code());
            } catch (const std::exception&) {
                log::warn("[level-check] 診断が失敗");
                return failure_response("llm_failed");
            }
        },
        http::RouteOptions{kLevelCheckMaxBody});
    return router;
}

} // namespace di::api
