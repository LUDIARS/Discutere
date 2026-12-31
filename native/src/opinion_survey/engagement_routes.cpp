#include "opinion_survey/engagement_routes.hpp"

#include <mutex>
#include <stdexcept>

#include "api/web_page.hpp"
#include "base/crypto.hpp"
#include "opinion_survey/job_board.hpp"
#include "opinion_survey/store.hpp"

namespace di::opinion_survey {
namespace {

constexpr auto kKind = SurveyKind::engagement;

struct State {
    std::mutex m;
    EngagementDeps deps;
    JobBoard jobs;
};
State& state() {
    static State s;
    return s;
}

http::Response fail(const std::string& message, int status) { return http::Response::json({{"ok", false}, {"error", message}}, status); }
std::string status_of(const std::string& id, const std::string& stored) { return state().jobs.status_of(id, stored); }

http::Response handle_create(http::Request& req) {
    const auto body = req.json({kEngagementMaxBody, 200, 6});
    if (!body) return fail("JSON を読めません", 400);
    SurveyRow row;
    try {
        row.request = normalize_engagement_request(*body);
    } catch (const std::exception& e) {
        return fail(e.what(), 400);
    }
    row.id = crypto::uuid_v4();
    row.topic = json_string(row.request, "topic");
    row.status = "running";
    insert_survey(row, kKind);
    EngagementDeps deps;
    {
        std::lock_guard lock(state().m);
        deps = state().deps;
    }
    if (!state().jobs.start(row.id, [id = row.id, deps = std::move(deps)] { run_engagement_job(id, deps); })) {
        delete_survey(row.id, kKind);
        return fail("サーバが混み合っています。しばらくしてから再度お試しください", 503);
    }
    return http::Response::json({{"ok", true}, {"id", row.id}}, 202);
}

http::Response handle_list(http::Request&) {
    Json items = Json::array();
    for (const auto& s : list_surveys(100, kKind))
        items.push_back({{"id", s.id}, {"topic", s.topic}, {"status", status_of(s.id, s.status)}, {"updatedAt", s.updatedAt}});
    return http::Response::json({{"ok", true}, {"engagements", items}});
}

http::Response handle_get(http::Request& req) {
    auto row = get_survey(req.param("id"), kKind);
    if (!row) return fail("評価が見つかりません", 404);
    // 読んだ直後に終わると、進行中の行と「もう進んでいない」が食い違って中断に見える。もう一度読めば終わった行になる。
    if (status_of(row->id, row->status) == "interrupted") row = get_survey(req.param("id"), kKind);
    if (!row) return fail("評価が見つかりません", 404);
    return http::Response::json({{"ok", true}, {"id", row->id}, {"topic", row->topic}, {"status", status_of(row->id, row->status)},
                                 {"error", row->error}, {"request", row->request}, {"result", row->result}});
}

http::Response handle_report(http::Request& req) {
    const auto row = get_survey(req.param("id"), kKind);
    if (!row) return fail("評価が見つかりません", 404);
    if (row->status != "done" || row->result.is_null()) return fail("評価がまだ終わっていません", 409);
    return http::Response::bytes(engagement_report(row->topic, row->result), "text/markdown; charset=UTF-8");
}

http::Response handle_delete(http::Request& req) {
    const auto id = req.param("id");
    const auto row = get_survey(id, kKind);
    if (!row) return fail("評価が見つかりません", 404);
    if (status_of(id, row->status) == "running") return fail("進行中の評価は消せません", 409);
    delete_survey(id, kKind);
    return http::Response::json({{"ok", true}});
}

} // namespace

void set_engagement_deps(EngagementDeps deps) {
    std::lock_guard lock(state().m);
    state().deps = std::move(deps);
}

bool wait_engagements_idle_for_test(std::chrono::milliseconds timeout) { return state().jobs.wait_idle(timeout); }

http::Router engagement_routes() {
    http::Router router;
    router.get("/engagement", [](http::Request&) { return http::Response::html(std::string(api::web_page("opinion_survey/engagement.html"))); });
    router.post("/api/engagement", handle_create, {kEngagementMaxBody});
    router.get("/api/engagement", handle_list);
    router.get("/api/engagement/:id", handle_get);
    router.get("/api/engagement/:id/report", handle_report);
    router.del("/api/engagement/:id", handle_delete);
    return router;
}

} // namespace di::opinion_survey
