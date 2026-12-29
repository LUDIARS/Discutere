// 入口から報告まで: 案 → 直し → 分析 → 行列と報告。失敗と中断が見えること。
#include <future>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>

#include "check.hpp"
#include "opinion_survey/calibration.hpp"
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

/** 「施策どうしの違い」「施策への賛否」「出そうな反応」に % も pt も無く、型の名前がどこにも無いか。 */
bool no_computed_level(const std::string& report, const Json& result) {
    const auto from = report.find("## 施策どうしの違い"), to = report.find("## 集団比");
    if (from == std::string::npos || to == std::string::npos) return false;
    const auto part = report.substr(from, to - from);
    for (const auto& p : result["policies"])
        if (str::contains(part, p["patternLabel"].get<std::string>())) return false;
    return !str::contains(part, "%") && !str::contains(part, "pt") && !str::contains(report, "強い反対") &&
           !str::contains(report, "今のままで満足");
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
    // モデルを指定していなければ、そう書く。行動の層は既定で切ってあり、ズレの欄も節も出さない。
    CHECK_EQ(result["llm"]["model"].get<std::string>(), std::string(""));
    CHECK(!result["model"]["behavioralModel"].get<bool>());
    CHECK(result["model"]["symmetricSideEffects"].get<bool>());
    CHECK(!result["policies"][0].contains("behavioralGap"));
    CHECK(!result["policies"][0].contains("biasBreakdown"));
    CHECK_EQ(app.llm->stages.size(), 7u);  // 設計・経験則・印 2・割れ方・文章・反応
    CHECK_EQ(app.llm->stages.back(), std::string("reactions"));  // 反応は最後に聞く

    const auto csv = app.call("GET", "/api/survey/" + id + "/matrix");
    CHECK_EQ(csv.status, 200);
    CHECK_EQ(std::ranges::count(csv.body, '\n'), 1 + 400 * (3 + 6));
    CHECK_EQ(app.call("GET", "/api/survey/" + id + "/matrix").body, csv.body);
    const auto report = app.call("GET", "/api/survey/" + id + "/report");
    CHECK(str::contains(report.body, "天井を半分にする"));
    CHECK(str::contains(report.body, "実在の遊び手ではない"));
    CHECK(!str::contains(report.body, "## 行動の層によるズレ"));
    CHECK(str::contains(report.body, "見積もりと文章のモデルは指定していない"));
    CHECK(str::contains(report.body, "使う人は少なめに出ているおそれ"));
    CHECK(!str::contains(report.body, "86 件のうち 55 件"));
    CHECK(!str::contains(report.body, "axis:depth"));
    CHECK(!str::contains(report.body, "person:goal"));
    CHECK(!str::contains(report.body, "単一の意見分布"));
    CHECK(!str::contains(report.body, "照合はまだしていない"));

    // 賛否は直接の答えの向きと幅だけ。計算の賛成率と型は出さない。
    CHECK_EQ(result["direct"]["policies"].size(), 3u);
    CHECK_EQ(result["direct"]["policies"][0]["lean"].get<std::string>(), std::string("support"));
    CHECK(str::contains(report.body, "| 天井を半分にする | 賛成寄り | はっきりしない〜賛成寄り |"));
    CHECK(str::contains(report.body, "| 引き継ぎを足す | 賛成寄り | 反対寄り〜賛成寄り (逆もありうる) |"));
    CHECK(str::contains(report.body, "先に引いた人の投資が目減りする"));
    CHECK(no_computed_level(report.body, result));
    const auto call_of = [&](const std::string& stage) {
        return app.llm->calls[static_cast<std::size_t>(std::ranges::find(app.llm->stages, stage) - app.llm->stages.begin())];
    };
    CHECK(str::contains(call_of("writing").prompt, "天井を半分にする: 向き (LLM の見積もり) = 賛成寄り"));  // 文章づくりにも直接の答えが渡る
    CHECK(str::contains(call_of("writing").prompt, "使う人は少なめに出ているおそれがある"));

    // 出そうな反応: 割合は結果に残すが、報告には言葉だけ。照合用の感想は手本にも渡さない。
    const auto& reactions = result["reactions"]["policies"];
    CHECK_EQ(reactions.size(), 3u);
    CHECK_EQ(reactions[0]["id"].get<std::string>(), std::string("shallow"));
    CHECK_EQ(reactions[0]["lean"].get<std::string>(), std::string("unclear"));
    CHECK_EQ(reactions[0]["loudLean"].get<std::string>(), std::string("support"));
    CHECK(!reactions[0]["conflictsWithDirect"].get<bool>());
    CHECK(reactions[1]["conflictsWithDirect"].get<bool>());  // 直接は賛成寄り、反応を数えると反対寄り
    CHECK(str::contains(report.body, "## 出そうな反応 (LLM が自由に書いたもの)"));
    CHECK(str::contains(report.body, "| へえ、そうなんだ | たまに遊ぶ人 | 告知を流し読み | どちらでもない | 多い | 自分からは言わない | 今までどおり | 読んでいない |"));
    CHECK(str::contains(report.body, "人数で見た向きは「はっきりしない」、自分から言う人だけで見ると「賛成寄り」、全部読んだ人だけで見ると「賛成寄り」。"
                                    "自分からは言わない人は半数以上。中身を読んでいない人は半数以上。"));
    CHECK(str::contains(report.body, "反対と言いながら使う人がいる。賛成と言うが使わない人がいる。"));
    CHECK_EQ(FakeLlm::count(report.body, "向きが逆"), 1u);

    // 全員が全部読むわけではないとしたときの試算。本番の数字は変えず、差として別の節に出す。
    const auto& limited = result["limitedView"];
    CHECK_EQ(limited["policies"].size(), 3u);
    CHECK(std::abs(limited["shares"]["none"].get<double>() - 0.30) < 0.08);
    CHECK(std::abs(limited["shares"]["full"].get<double>() - 0.25) < 0.08);
    CHECK(limited["answersChanged"].get<double>() > 0.05);
    for (const auto& p : limited["policies"]) {
        CHECK(p["netChange"]["lo"].get<double>() <= p["netChange"]["mid"].get<double>());
        CHECK(p["netChange"]["mid"].get<double>() <= p["netChange"]["hi"].get<double>());
        CHECK(p["focus"]["share"].get<double>() > 0);
    }
    CHECK(str::contains(report.body, "## 全員が全部読むわけではないとしたら (試算)"));
    // 借りた値は、出どころと「この調査の遊び手とは照合していない」ことを一緒に出す。
    CHECK_EQ(json_number(limited["assumed"], "capacityMin"), 3.0);
    CHECK_EQ(json_number(limited["assumed"], "capacityMax"), 5.0);
    CHECK_EQ(json_number(limited["assumed"], "mostReaders"), 0.41);
    CHECK(str::contains(report.body, "頭に置ける 3〜5 点まで"));
    CHECK(str::contains(report.body, "Cowan 2001"));
    CHECK(str::contains(report.body, "Sundar ら 2025"));
    CHECK(str::contains(report.body, "この調査の遊び手と照合していない"));
    CHECK(report.body.find("## 全員が全部読むわけではないとしたら") > report.body.find("## この結果を決めているもの"));
    const auto samples = call_of("reactions").prompt;
    CHECK(str::contains(samples, "# 実際の感想"));
    for (const auto& voice : many_voices())
        if (is_holdout_voice(voice.get<std::string>())) CHECK(!str::contains(samples, "- " + voice.get<std::string>() + "\n"));
    CHECK_EQ(result["policies"][0]["sideEffects"].size(), 1u);

    // 並びは計算の 賛成 - 反対 の高い順で、1 ポイントに丸めて同じなら同順位。
    const auto net = [](const Json& p) { return std::round((p["support"]["mid"].get<double>() - p["against"]["mid"].get<double>()) * 100); };
    int ranks = 0;
    for (const auto& p : result["policies"]) {
        ranks += p["rank"].get<int>() + p["rankTo"].get<int>();
        for (const auto& q : result["policies"]) {
            if (net(p) > net(q)) CHECK(p["rankTo"].get<int>() < q["rank"].get<int>());
            if (net(p) == net(q)) CHECK_EQ(p["rank"].get<int>(), q["rank"].get<int>());
        }
    }
    CHECK_EQ(ranks, 12);  // 1〜3 位。同順位でも合計は同じ

    // 層の列が入れ替わっていないこと。順位の範囲の書き方。
    Json sided = result;
    sided["policies"][0]["rank"] = 2;
    sided["policies"][0]["rankTo"] = 3;
    const auto layer = [](const char* label, double mid, bool clear) {
        return Json{{"id", label}, {"label", label}, {"value", {{"mid", mid}, {"lo", mid}, {"hi", mid}}}, {"clear", clear}};
    };
    sided["policies"][0]["leanBySegment"] = Json::array({layer("上の層", 0.3, true), layer("下の層", -0.3, true), layer("迷う層", 0.3, false)});
    CHECK(str::contains(survey_report("t", sided), "| 天井を半分にする | 2〜3 位 | 上の層 | 下の層 | 先に引いた人の投資が目減りする |"));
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
    app.llm->override_["split"] = [](const std::string&) { return std::string(); };
    const auto id = app.create({{"topic", "a"}, {"autoRun", true}});
    const auto result = app.get(id)["result"];
    CHECK(result["policies"].size() == 3);
    CHECK(result.contains("direct") && result["direct"].is_null());
    CHECK_EQ(result["notes"].size(), 2u);
    CHECK(str::contains(result["notes"][0].get<std::string>(), "賛否の向きは出せていません"));
    const auto report = app.call("GET", "/api/survey/" + id + "/report").body;
    CHECK(str::contains(report, "賛否の向きは出せていない"));
    CHECK(!str::contains(report, "より前のもの"));
    CHECK(!str::contains(report, "「施策への賛否」と順番が"));
    CHECK(no_computed_level(report, result));
}

TEST_CASE("when the reactions cannot be written the rest still comes out, and the report says so") {
    App app;
    app.llm->override_["reactions"] = [](const std::string&) { return std::string("{\"reactions\":[]}"); };
    const auto id = app.create({{"topic", "a"}, {"autoRun", true}});
    const auto state = app.get(id);
    CHECK_EQ(state["status"].get<std::string>(), std::string("done"));
    const auto& result = state["result"];
    CHECK(result.contains("reactions") && result["reactions"].is_null());
    CHECK(!result["direct"].is_null());
    CHECK(!result["writing"]["proposals"].empty());
    CHECK_EQ(result["notes"].size(), 1u);
    CHECK(str::contains(result["notes"][0].get<std::string>(), "出そうな反応は書けていません"));
    CHECK_EQ(result["llm"]["calls"].get<int>(), 4);  // 割れ方・文章・反応 2 回 (1 回だけ聞き直す)
    const auto report = app.call("GET", "/api/survey/" + id + "/report").body;
    CHECK(!str::contains(report, "## 出そうな反応"));
    CHECK(str::contains(report, "出そうな反応は書けていません"));
}

TEST_CASE("a result saved before the direct estimate is still readable and asks for a rerun") {
    App app;
    const auto id = app.create({{"topic", "a"}, {"autoRun", true}});
    Json old = app.get(id)["result"];
    old.erase("direct");
    old.erase("reactions");
    old["crossCheck"] = {{"respondents", 12}, {"sameSide", 0.5}, {"rankCorrelation", 0.1}};
    for (auto& p : old["policies"])
        for (const char* key : {"leanBySegment", "sideEffects", "rank", "rankTo"}) p.erase(key);
    Json market{{"id", "jp"}, {"label", "日本"}, {"marketShare", 1.0}, {"respondents", 400}, {"policies", Json::array()}};
    market["policies"].push_back({{"id", "shallow"}, {"net", {{"mid", -0.4}, {"lo", -0.5}, {"hi", -0.3}}}});
    old["byMarket"] = Json::array({market});
    const auto report = survey_report("a", old);
    CHECK(str::contains(report, "向きの見積もりより前のもの"));
    CHECK(!str::contains(report, "出そうな反応"));
    CHECK(str::contains(report, "| やり直すと出る | やり直すと出る | やり直すと出る | やり直すと出る |"));
    CHECK(str::contains(report, "| 日本 | 100% | 400 | やり直すと出る |"));
    CHECK(!str::contains(report, "出せていない"));
    CHECK(!str::contains(report, "-40pt"));
    CHECK(no_computed_level(report, old));
}

TEST_CASE("markets are shown against the whole, and a weak agreement is warned about") {
    App app;
    const auto id = app.create({{"topic", "a"}});
    auto plan = app.get(id)["plan"];
    plan["markets"] = {{{"id", "jp"}, {"label", "日本"}, {"marketShare", 0.5}, {"segmentShares", {{"light", 0.95}, {"core", 0.05}}}},
                       {{"id", "na"}, {"label", "北米"}, {"marketShare", 0.5}, {"segmentShares", {{"light", 0.05}, {"core", 0.95}}}}};
    CHECK_EQ(app.call("POST", "/api/survey/" + id + "/run", Json{{"plan", plan}}).status, 202);
    CHECK(wait_surveys_idle_for_test(60s));
    auto result = app.get(id)["result"];
    CHECK_EQ(result["byMarket"].size(), 2u);
    CHECK(result["byMarket"][0]["policies"][0]["lean"]["clear"].is_boolean());
    result["byMarket"][0]["policies"][0]["lean"] = {{"value", {{"mid", 0.2}, {"lo", 0.1}, {"hi", 0.3}}}, {"clear", true}};
    result["byMarket"][0]["policies"][1]["lean"] = {{"value", {{"mid", -0.2}, {"lo", -0.3}, {"hi", -0.1}}}, {"clear", true}};
    result["byMarket"][0]["policies"][2]["lean"] = {{"value", {{"mid", 0.2}, {"lo", -0.3}, {"hi", 0.3}}}, {"clear", false}};
    result["direct"]["rankCorrelation"] = 0.1;
    const auto report = survey_report("a", result);
    CHECK(str::contains(report, "| 全体より賛成に寄る | 全体より反対に寄る | 違いははっきりしない |"));
    CHECK(str::contains(report, "直接の答えと計算の並びが合わない"));
    result["direct"]["rankCorrelation"] = 0.5;
    CHECK(!str::contains(survey_report("a", result), "直接の答えと計算の並びが合わない"));
}

TEST_CASE("a rerun reads as running from the moment it is accepted") {
    App app;
    const auto id = app.create({{"topic", "a"}, {"autoRun", true}});
    CHECK_EQ(app.get(id)["status"].get<std::string>(), std::string("done"));
    std::promise<void> release;
    auto gate = release.get_future().share();
    app.llm->override_["split"] = [gate](const std::string&) { gate.wait(); return std::string(); };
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
