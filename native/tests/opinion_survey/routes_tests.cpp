// 入口から報告まで: 案 → 直し → 分析 → 行列と報告。失敗と中断が見えること。
#include <future>
#include <algorithm>
#include <atomic>
#include <chrono>

#include "check.hpp"
#include "opinion_survey/fake_llm.hpp"
#include "opinion_survey/plan_json.hpp"
#include "opinion_survey/routes.hpp"
#include "opinion_survey/store.hpp"
#include "opinion_survey/support.hpp"
#include "w4q_support.hpp"

using namespace di;
using namespace di::test::survey;
using namespace std::chrono_literals;

namespace {

struct App {
    w4q::Env env;
    std::shared_ptr<FakeLlm> llm = std::make_shared<FakeLlm>();
    http::Router router = survey_routes();
    App() {
        SurveyDeps deps;
        deps.llm = llm;
        deps.options = quick();
        deps.loadConcerns = known_concerns;
        set_survey_deps(std::move(deps));
    }
    ~App() { set_survey_deps({}); }
    http::Response call(const std::string& method, const std::string& path, const std::optional<Json>& body = std::nullopt) {
        auto req = w4q::make_request(method, path, {{"content-type", "application/json"}}, "127.0.0.1", body ? json_stringify(*body) : "");
        return router.handle(req);
    }
    Json json(const http::Response& r) { return parse_json_or_throw(r.body, {8u << 20, 400'000, 32}); }
    std::string create(Json body) {
        const auto r = call("POST", "/api/survey", body);
        CHECK_EQ(r.status, 202);
        CHECK(wait_surveys_idle_for_test(60s));
        return json(r)["id"].get<std::string>();
    }
    Json get(const std::string& id) { return json(call("GET", "/api/survey/" + id)); }
};

Json many_voices() {
    Json out = Json::array();
    for (int i = 0; i < 60; ++i) out.push_back("天井が深すぎる。感想" + std::to_string(i));
    return out;
}

} // namespace

TEST_CASE("plan, edit, analyze, export") {
    App app;
    const auto id = app.create({{"topic", "天井を下げるか"}, {"voices", many_voices()}});
    auto state = app.get(id);
    CHECK_EQ(state["status"].get<std::string>(), std::string("planned"));
    CHECK_EQ(state["respondentAxes"].size(), 6u);

    auto plan = state["plan"];
    plan["policies"][0]["label"] = "天井を半分にする";
    CHECK_EQ(app.call("POST", "/api/survey/" + id + "/run", Json{{"plan", plan}}).status, 202);
    CHECK(wait_surveys_idle_for_test(60s));
    state = app.get(id);
    CHECK_EQ(state["status"].get<std::string>(), std::string("done"));
    const auto& result = state["result"];
    CHECK_EQ(result["policies"][0]["label"].get<std::string>(), std::string("天井を半分にする"));
    CHECK_EQ(result["materialVoices"].get<int>() + result["holdoutVoices"].get<int>(), 60);
    CHECK_EQ(result["directions"][0]["check"]["status"].get<std::string>(), std::string("match"));
    CHECK_EQ(result["writing"]["proposals"].size(), 1u);
    CHECK_EQ(app.llm->stages.size(), 7u);  // 設計・経験則・印 2・直接回答 2・文章

    const auto csv = app.call("GET", "/api/survey/" + id + "/matrix");
    CHECK_EQ(csv.status, 200);
    CHECK_EQ(std::ranges::count(csv.body, '\n'), 1 + 400 * (3 + 6));
    CHECK_EQ(app.call("GET", "/api/survey/" + id + "/matrix").body, csv.body);
    const auto report = app.call("GET", "/api/survey/" + id + "/report");
    CHECK(str::contains(report.body, "天井を半分にする"));
    CHECK(str::contains(report.body, "実在の遊び手ではない"));
    CHECK(!str::contains(report.body, "axis:depth"));
    CHECK(!str::contains(report.body, "person:goal"));
    CHECK(!str::contains(report.body, "単一の意見分布"));
    CHECK(!str::contains(report.body, "照合はまだしていない"));
    CHECK(!str::contains(json_stringify(result), "天井が深すぎる"));  // 感想の本文は結果に出ない

    // 安定度キーが無い旧 JSON でも余分な「やり直しで派閥あり」句を出さないこと、不安定な派閥は「不安定」と明示すること。
    Json legacy = result;
    legacy["multidim"].erase("factionSplitShare");
    legacy["multidim"].erase("clusterKShare");
    CHECK(!str::contains(survey_report("t", legacy), "やり直しで派閥あり"));

    Json unstable = result;
    unstable["multidim"]["factionSplitShare"] = 0.45;
    unstable["multidim"]["clusterKShare"] = 0.05;
    unstable["multidim"]["clusters"] = Json::array({{{"id", 0}, {"share", 0.5}, {"count", 200}, {"dominantSegmentLabel", "A"}},
                                                    {{"id", 1}, {"share", 0.5}, {"count", 200}, {"dominantSegmentLabel", "B"}}});
    CHECK(str::contains(survey_report("t", unstable), "不安定"));
}

TEST_CASE("without real voices the report says it is unchecked") {
    App app;
    const auto id = app.create({{"topic", "a"}, {"autoRun", true}});
    const auto state = app.get(id);
    CHECK_EQ(state["status"].get<std::string>(), std::string("done"));
    CHECK_EQ(state["result"]["directions"][0]["check"]["status"].get<std::string>(), std::string("unchecked"));
    CHECK(str::contains(app.call("GET", "/api/survey/" + id + "/report").body, "照合はまだしていない"));
}

TEST_CASE("a plan with changed axes asks for the rules again") {
    App app;
    const auto id = app.create({{"topic", "a"}});
    auto plan = app.get(id)["plan"];
    plan.erase("rules");
    app.llm->stages.clear();
    CHECK_EQ(app.call("POST", "/api/survey/" + id + "/run", Json{{"plan", plan}}).status, 202);
    CHECK(wait_surveys_idle_for_test(60s));
    CHECK_EQ(app.llm->stages.front(), std::string("rules"));
    CHECK_EQ(app.get(id)["status"].get<std::string>(), std::string("done"));
}

TEST_CASE("analysis survives when only the text stage fails") {
    App app;
    app.llm->override_["writing"] = [](const std::string&) { return std::string(); };
    app.llm->override_["answers"] = [](const std::string&) { return std::string(); };
    const auto id = app.create({{"topic", "a"}, {"autoRun", true}});
    const auto result = app.get(id)["result"];
    CHECK(result["policies"].size() == 3);
    CHECK(result["crossCheck"].is_null());
    CHECK_EQ(result["notes"].size(), 2u);
}

TEST_CASE("a rerun reads as running from the moment it is accepted") {
    App app;
    const auto id = app.create({{"topic", "a"}, {"autoRun", true}});
    CHECK_EQ(app.get(id)["status"].get<std::string>(), std::string("done"));
    std::promise<void> release;
    auto gate = release.get_future().share();
    app.llm->override_["answers"] = [gate](const std::string&) { gate.wait(); return std::string(); };
    CHECK_EQ(app.call("POST", "/api/survey/" + id + "/run", Json::object()).status, 202);
    CHECK_EQ(app.get(id)["status"].get<std::string>(), std::string("running"));
    CHECK_EQ(app.call("DELETE", "/api/survey/" + id).status, 409);
    release.set_value();
    CHECK(wait_surveys_idle_for_test(60s));
    CHECK_EQ(app.get(id)["status"].get<std::string>(), std::string("done"));
}

TEST_CASE("failures, interruption and bad input are visible") {
    App app;
    app.llm->override_["design"] = [](const std::string&) { return std::string(); };
    const auto id = app.create({{"topic", "a"}});
    const auto state = app.get(id);
    CHECK_EQ(state["status"].get<std::string>(), std::string("failed"));
    CHECK(str::contains(state["error"].get<std::string>(), "落ちている"));
    CHECK_EQ(app.call("POST", "/api/survey/" + id + "/run", Json::object()).status, 409);
    CHECK_EQ(app.call("GET", "/api/survey/" + id + "/matrix").status, 409);

    SurveyRow row;
    row.id = "left-behind";
    row.topic = "再起動前の調査";
    row.status = "running";
    row.request = {{"topic", row.topic}};
    insert_survey(row);
    CHECK_EQ(app.get("left-behind")["status"].get<std::string>(), std::string("interrupted"));
    CHECK_EQ(app.json(app.call("GET", "/api/survey"))["surveys"].size(), 2u);

    CHECK_EQ(app.call("POST", "/api/survey", Json{{"topic", " "}}).status, 400);
    CHECK_EQ(app.call("GET", "/api/survey/none").status, 404);
    CHECK_EQ(app.call("DELETE", "/api/survey/left-behind").status, 200);
    CHECK_EQ(app.call("GET", "/api/survey/left-behind").status, 404);
    CHECK_EQ(app.router.max_body_for("POST", "/api/survey"), kSurveyMaxBody);
    CHECK_EQ(app.call("GET", "/survey").status, 200);
}

TEST_CASE("an edited plan that does not add up is refused before it runs") {
    App app;
    const auto id = app.create({{"topic", "a"}});
    auto plan = app.get(id)["plan"];
    plan["segments"][0]["share"] = 9;
    CHECK_EQ(app.call("POST", "/api/survey/" + id + "/run", Json{{"plan", plan}}).status, 400);
    CHECK_EQ(app.get(id)["status"].get<std::string>(), std::string("planned"));
}

DI_TEST_MAIN()
