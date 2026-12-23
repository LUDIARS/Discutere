#include "opinion_survey/routes.hpp"

#include <condition_variable>
#include <mutex>
#include <set>
#include <stdexcept>

#include "api/web_page.hpp"
#include "base/crypto.hpp"
#include "base/executor.hpp"
#include "base/log.hpp"
#include "opinion_survey/plan_json.hpp"
#include "opinion_survey/respondent_axes.hpp"
#include "opinion_survey/sampling.hpp"
#include "opinion_survey/store.hpp"

namespace di::opinion_survey {
namespace {

struct State {
    std::mutex m;
    SurveyDeps deps;
    /** このプロセスで進行中の調査。再起動で消えるので、DB の planning / running と食い違えば中断とわかる。 */
    std::set<std::string> active;
    std::condition_variable idle;
};
State& state() {
    static State s;
    return s;
}

http::Response fail(const std::string& message, int status) { return http::Response::json({{"ok", false}, {"error", message}}, status); }

/** 1 件を背景で進める。同じ調査が進行中か、混み合っていれば false。 */
bool start(const std::string& id, std::function<void(const SurveyDeps&)> work) {
    auto& s = state();
    SurveyDeps deps;
    {
        std::lock_guard lock(s.m);
        if (!s.active.insert(id).second) return false;
        deps = s.deps;
    }
    const auto finish = [id] {
        auto& st = state();
        std::lock_guard lock(st.m);
        st.active.erase(id);
        st.idle.notify_all();
    };
    const bool queued = background_executor().submit([work = std::move(work), deps = std::move(deps), finish] {
        try {
            work(deps);
        } catch (const std::exception& e) {
            log::warn("[opinion-survey] 背景の仕事が失敗: " + std::string(e.what()));
        }
        finish();
    });
    if (!queued) finish();
    return queued;
}

std::string status_of(const std::string& id, const std::string& stored) {
    auto& s = state();
    std::lock_guard lock(s.m);
    // 受け付けてから書き込みが追いつくまでの間も、進行中と答える (画面が前の結果を新しい結果と取り違えないように)。
    if (s.active.contains(id)) return stored == "planning" ? stored : "running";
    return stored == "planning" || stored == "running" ? "interrupted" : stored;
}

http::Response handle_create(http::Request& req) {
    const auto body = req.json({kSurveyMaxBody, 2'000, 8});
    if (!body) return fail("JSON を読めません", 400);
    Json request;
    try {
        request = normalize_request(*body);
    } catch (const std::exception& e) {
        return fail(e.what(), 400);
    }
    SurveyRow row;
    row.id = crypto::uuid_v4();
    row.topic = json_string(request, "topic");
    row.status = "planning";
    row.request = request;
    insert_survey(row);
    const bool auto_run = json_bool(request, "autoRun");
    if (!start(row.id, [id = row.id, auto_run](const SurveyDeps& deps) {
            plan_survey(id, deps);
            if (auto_run && update_survey(id, {.status = "running"}, {"planned"})) run_survey_job(id, deps);
        })) {
        delete_survey(row.id);
        return fail("サーバが混み合っています。しばらくしてから再度お試しください", 503);
    }
    return http::Response::json({{"ok", true}, {"id", row.id}}, 202);
}

http::Response handle_run(http::Request& req) {
    const auto id = req.param("id");
    const auto row = get_survey(id);
    if (!row) return fail("調査が見つかりません", 404);
    const auto status = status_of(id, row->status);
    if (status == "planning" || status == "running") return fail("まだ前の作業が進んでいます", 409);
    SurveyChange change{.status = "running", .error = ""};
    const auto body = req.json({kSurveyMaxBody, 20'000, 16}).value_or(Json::object());
    if (body.is_object() && body.contains("plan")) {
        try {
            auto plan = plan_from_json(body["plan"]);
            auto probe = plan;
            if (probe.rules.empty()) probe.rules.assign(plan.segments.size(), std::vector<RuleCell>(plan.axes.size()));
            if (auto problem = plan_problem(probe); !problem.empty()) return fail(problem, 400);
            change.plan = to_json(plan);
        } catch (const std::exception& e) {
            return fail(e.what(), 400);
        }
    } else if (row->plan.is_null()) {
        return fail("案がまだありません", 409);
    }
    if (!start(id, [id, change](const SurveyDeps& deps) {
            if (update_survey(id, change)) run_survey_job(id, deps);
        }))
        return fail("前の作業が進んでいるか、サーバが混み合っています", 503);
    return http::Response::json({{"ok", true}, {"id", id}}, 202);
}

http::Response handle_get(http::Request& req) {
    const auto row = get_survey(req.param("id"));
    if (!row) return fail("調査が見つかりません", 404);
    Json axes = Json::array();
    for (const auto& a : RESPONDENT_AXES)
        axes.push_back({{"id", a.id}, {"label", a.label}, {"low", a.low}, {"high", a.high}, {"why", a.why}});
    return http::Response::json({{"ok", true}, {"id", row->id}, {"topic", row->topic}, {"status", status_of(row->id, row->status)},
                                 {"error", row->error}, {"plan", row->plan}, {"result", row->result}, {"respondentAxes", axes}});
}

http::Response handle_list(http::Request&) {
    Json items = Json::array();
    for (const auto& s : list_surveys(100))
        items.push_back({{"id", s.id}, {"topic", s.topic}, {"status", status_of(s.id, s.status)}, {"updatedAt", s.updatedAt}});
    return http::Response::json({{"ok", true}, {"surveys", items}});
}

http::Response handle_matrix(http::Request& req) {
    const auto row = get_survey(req.param("id"));
    if (!row) return fail("調査が見つかりません", 404);
    if (row->status != "done" || row->input.is_null()) return fail("分析がまだ終わっていません", 409);
    try {
        auto response = http::Response::bytes(matrix_csv(replay_survey(row->input)), "text/csv; charset=UTF-8");
        response.headers.set("Content-Disposition", "attachment; filename=\"survey-matrix.csv\"");
        return response;
    } catch (const std::exception& e) {
        return fail(e.what(), 409);
    }
}

http::Response handle_report(http::Request& req) {
    const auto row = get_survey(req.param("id"));
    if (!row) return fail("調査が見つかりません", 404);
    if (row->status != "done" || row->result.is_null()) return fail("分析がまだ終わっていません", 409);
    return http::Response::bytes(survey_report(row->topic, row->result), "text/markdown; charset=UTF-8");
}

http::Response handle_delete(http::Request& req) {
    const auto id = req.param("id");
    const auto row = get_survey(id);
    if (!row) return fail("調査が見つかりません", 404);
    const auto status = status_of(id, row->status);
    if (status == "planning" || status == "running") return fail("進行中の調査は消せません", 409);
    delete_survey(id);
    return http::Response::json({{"ok", true}});
}

} // namespace

void set_survey_deps(SurveyDeps deps) {
    std::lock_guard lock(state().m);
    state().deps = std::move(deps);
}

bool wait_surveys_idle_for_test(std::chrono::milliseconds timeout) {
    auto& s = state();
    std::unique_lock lock(s.m);
    return s.idle.wait_for(lock, timeout, [&] { return s.active.empty(); });
}

http::Router survey_routes() {
    http::Router router;
    router.get("/survey", [](http::Request&) { return http::Response::html(std::string(api::web_page("opinion_survey/page.html"))); });
    router.post("/api/survey", handle_create, {kSurveyMaxBody});
    router.get("/api/survey", handle_list);
    router.get("/api/survey/:id", handle_get);
    router.post("/api/survey/:id/run", handle_run, {kSurveyMaxBody});
    router.get("/api/survey/:id/matrix", handle_matrix);
    router.get("/api/survey/:id/report", handle_report);
    router.del("/api/survey/:id", handle_delete);
    return router;
}

} // namespace di::opinion_survey
