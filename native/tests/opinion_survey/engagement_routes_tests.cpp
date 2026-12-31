// 二段階の評価の入口から報告まで: 見せるものの分け方、書き抜きの検査、Histrio と写し、失敗と中断。
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <mutex>

#include "check.hpp"
#include "base/strings.hpp"
#include "infra/http_server.hpp"
#include "opinion_survey/engagement_routes.hpp"
#include "opinion_survey/engagement_runner.hpp"
#include "opinion_survey/store.hpp"
#include "persona_engine/llm/client.hpp"
#include "w4q_support.hpp"

using namespace di;
using namespace di::opinion_survey;
using namespace std::chrono_literals;

namespace {

std::string repo_root() { return env::get("DI_REPO_ROOT").value_or(".."); }

Json candidate_a() {
    return {{"label", "灯台の島"},
            {"visual", "明るい水色の海に、丸みのある建物が並ぶ小さな島。画面はすっきりしている。"},
            {"concept", "壊れた灯台を直しながら、島の人と暮らす。"},
            {"spec", "最初の 10 分で灯台の部品を 3 つ集める。\n毎朝、畑に水をやる。\n部品がそろうと灯台が 1 段ずつ直り、行ける場所が増える。\n課金した人だけが 3 段目から先を直せる。\n仲間の島へ船で遊びに行ける。"},
            {"specVersion", "v3"}};
}
Json candidate_b() {
    return {{"label", "黒い塔"},
            {"visual", "暗い石造りの塔と、赤く光る剣を持った騎士。画面には数字と計器が多い。"},
            {"concept", "死ぬたびに形が変わる塔を登る。"},
            {"spec", "戦闘は敵の動きを見て避ける。\n負けると塔の形が変わり、最初の階から始まる。\n負けても集めた石は残り、武器を 1 つ強くできる。\n階ごとに番人がいて、倒すと称号が付く。"}};
}

Json card_a() {
    return parse_json_or_throw(R"JSON({"observations":[
 {"text":"明るい海の島","source":"visual","inferred":false,"quote":"明るい水色の海に、丸みのある建物"},
 {"text":"島の人と暮らす","source":"concept","inferred":false,"quote":"直しながら、島の人と暮らす"},
 {"text":"のんびりしていそう","source":"visual","inferred":true,"quote":""}],
 "claims":[{"observation":1,"concern":"delight","effect":"helps","strength":0.7},{"observation":2,"concern":"people","effect":"helps","strength":0.6},
 {"observation":3,"concern":"autonomy","effect":"helps","strength":0.5}],
 "look":{"light":0.8,"form":0.6,"density":-0.7,"tone":-0.8},"novelty":-0.2})JSON");
}
Json card_b() {
    return parse_json_or_throw(R"JSON({"observations":[
 {"text":"暗い塔","source":"visual","inferred":false,"quote":"暗い石造りの塔と、赤く光る剣"},
 {"text":"形が変わる塔","source":"concept","inferred":false,"quote":"死ぬたびに形が変わる塔"}],
 "claims":[{"observation":2,"concern":"novelty","effect":"helps","strength":0.7},{"observation":2,"concern":"mastery","effect":"helps","strength":0.6},
 {"observation":1,"concern":"access","effect":"harms","strength":0.3}],
 "look":{"light":-0.9,"form":-0.4,"density":0.8,"tone":0.9},"novelty":0.4})JSON");
}
Json spec_a() {
    return parse_json_or_throw(R"JSON({"events":[
 {"phase":"core","title":"畑の水やり","quote":"毎朝、畑に水をやる。","repeats":true,"claims":[{"concern":"autonomy","effect":"harms","strength":0.5}]},
 {"phase":"onboarding","title":"部品集め","quote":"最初の 10 分で灯台の部品を 3 つ集める","repeats":false,"claims":[{"concern":"access","effect":"helps","strength":0.6}]},
 {"phase":"progress","title":"灯台が直る","quote":"灯台が 1 段ずつ直り、行ける場所が増える","repeats":false,"claims":[{"concern":"novelty","effect":"helps","strength":0.6}]},
 {"phase":"economy","title":"3 段目の課金","quote":"課金した人だけが 3 段目から先を直せる","repeats":false,"claims":[{"concern":"access","effect":"harms","strength":0.9,"severity":"exclusion"},{"concern":"fairness","effect":"harms","strength":0.8}]}]})JSON");
}
Json spec_b() {
    return parse_json_or_throw(R"JSON({"events":[
 {"phase":"core","title":"避ける戦闘","quote":"敵の動きを見て避ける","repeats":true,"claims":[{"concern":"mastery","effect":"helps","strength":0.8}]},
 {"phase":"failure","title":"負けてやり直し","quote":"最初の階から始まる","repeats":true,"claims":[{"concern":"speed","effect":"harms","strength":0.5},{"concern":"novelty","effect":"helps","strength":0.5}]},
 {"phase":"retry","title":"武器の強化","quote":"負けても集めた石は残り、武器を 1 つ強くできる","repeats":false,"claims":[{"concern":"continuity","effect":"helps","strength":0.7}]},
 {"phase":"reward","title":"番人の称号","quote":"倒すと称号が付く","repeats":false,"claims":[{"concern":"standing","effect":"helps","strength":0.6}]}]})JSON");
}

class FakeReader : public persona_engine::LLMClient {
public:
    std::vector<persona_engine::LLMInvokeArgs> calls;
    /** 1 回目の仕様の読み取りに、資料に無い場面を混ぜる。 */
    bool inventOnce = false;
    bool inventAlways = false;

    persona_engine::LLMResult invoke(const persona_engine::LLMInvokeArgs& args) override {
        std::lock_guard lock(m_);
        calls.push_back(args);
        const bool first = str::contains(args.prompt, "\"observations\":");
        const bool island = str::contains(args.prompt, "灯台");
        Json reply = first ? (island ? card_a() : card_b()) : (island ? spec_a() : spec_b());
        if (!first && (inventAlways || inventOnce)) {
            inventOnce = false;
            reply["events"].push_back({{"phase", "revisit"}, {"title", "季節の祭り"}, {"quote", "季節ごとに祭りが開かれる"}, {"repeats", false},
                                       {"claims", Json::array({{{"concern", "delight"}, {"effect", "helps"}, {"strength", 0.9}}})}});
        }
        return persona_engine::LLMResult::success(json_stringify(reply));
    }

private:
    std::mutex m_;
};

struct App {
    w4q::Env env;
    std::shared_ptr<FakeReader> llm = std::make_shared<FakeReader>();
    http::Router router = engagement_routes();
    EngagementDeps deps;
    App() {
        deps.llm = llm;
        deps.loadPersonas = [] { return load_personas(integrations::HistrioClient(""), repo_root()); };
        deps.loadConcerns = [] { return load_concerns(repo_root()); };
        set_engagement_deps(deps);
    }
    ~App() { set_engagement_deps({}); }
    http::Response call(const std::string& method, const std::string& path, const std::optional<Json>& body = std::nullopt) {
        auto req = w4q::make_request(method, path, {{"content-type", "application/json"}}, "127.0.0.1", body ? json_stringify(*body) : "");
        return router.handle(req);
    }
    Json json(const http::Response& r) { return parse_json_or_throw(r.body, {8u << 20, 400'000, 32}); }
    std::string create(const Json& body) {
        const auto r = call("POST", "/api/engagement", body);
        CHECK_EQ(r.status, 202);
        CHECK(wait_engagements_idle_for_test(60s));
        return json(r)["id"].get<std::string>();
    }
    Json get(const std::string& id) { return json(call("GET", "/api/engagement/" + id)); }
};

Json both(bool compare = false) {
    return {{"topic", "次の企画"}, {"candidates", Json::array({candidate_a(), candidate_b()})}, {"compare", compare}};
}

/** 写しの式で答える、Histrio の POST /v1/evaluate の代わり。 */
struct HistrioStub {
    std::atomic<int> requests{0};
    std::atomic<int> failAfter{1000};
    std::string catalog;
    std::vector<PersonaTrait> personas;
    std::map<std::string, std::string> seeds = load_persona_seeds(repo_root());
    std::shared_ptr<http::Router> router = std::make_shared<http::Router>();
    http::Server server{http::ServerOptions{.port = 0}, router};

    HistrioStub() {
        for (auto& p : load_personas(integrations::HistrioClient(""), repo_root()).traits)
            if (!p.concerns.empty()) personas.push_back(std::move(p));
        catalog = personas.front().version;
        router->get("/v1/personas/:id/profile", [this](http::Request& request) {
            const auto it = std::ranges::find(personas, request.param("id"), &PersonaTrait::id);
            if (it == personas.end()) return http::Response::text("unknown", 404);
            Json concerns = Json::array();
            for (const auto& c : it->concerns) {
                Json item{{"id", c.id}, {"seek", c.seek}, {"guard", c.guard}};
                if (c.scar > 0) item["scar"] = c.scar;
                concerns.push_back(std::move(item));
            }
            return http::Response::json({{"id", it->id}, {"namespace", "di"}, {"script_pattern_id", "until"}, {"script_pattern_version", "v1"},
                                         {"opinion_engine", "experience"},
                                         {"constitution", {{"rigidity", it->rigidity}, {"catalog_version", catalog}, {"concerns", concerns}}}});
        });
        router->post("/v1/evaluate", [this](http::Request& request) {
            if (++requests > failAfter) return http::Response::text("down", 503);
            const auto body = parse_json(request.body, {1u << 20, 100'000, 12}).value();
            const auto &people = body["personas"], &items = body["items"];
            if (people.size() > 32 || items.size() > 32 || people.size() * items.size() > 512) return http::Response::text("too many", 400);
            Json rows = Json::array();
            for (const auto& person : people) {
                const auto it = std::ranges::find(personas, json_string(person, "key"), &PersonaTrait::id);
                if (it == personas.end() || seeds.at(it->id) != json_string(person, "seed") || json_string(person, "standpoint") != "player")
                    return http::Response::text("unknown persona", 400);
                Json row = Json::array();
                for (const auto& item : items) {
                    std::vector<Claim> claims;
                    for (const auto& c : item["claims"])
                        claims.push_back({json_string(c, "concern"), json_string(c, "direction") == "helps" ? 1 : -1, json_number(c, "strength"),
                                          severity_from(json_string(c, "severity", "ordinary")).value()});
                    const auto o = form_opinion(*it, claims);
                    Json reasons = Json::array();
                    for (const auto& r : o.reasons)
                        reasons.push_back({{"concern", r.concern}, {"effect", r.direction > 0 ? "helps" : "harms"}, {"pull", r.pull}, {"refused", r.refused}});
                    row.push_back({{"position", o.position}, {"lenient", o.position}, {"refusal", o.refusal}, {"conflict", o.conflict},
                                   {"stake", o.stake}, {"reasons", reasons}});
                }
                rows.push_back(std::move(row));
            }
            return http::Response::json({{"engine", "experience"}, {"catalogs", {{"player", catalog}}}, {"results", rows}});
        }, {1u << 20});
        server.start();
    }
    std::string url() const { return "http://127.0.0.1:" + std::to_string(server.bound_port()); }
};

void use_histrio(App& app, const std::string& url) {
    app.deps.remote = [url](const std::vector<PersonaTrait>& personas, const std::string& catalog, std::shared_ptr<EvaluateStats> stats) {
        return histrio_evaluator(integrations::HistrioClient(url), personas, load_persona_seeds(repo_root()), catalog, std::move(stats));
    };
    set_engagement_deps(app.deps);
}

} // namespace

TEST_CASE("from two candidates to a report, without showing the spec at first sight") {
    App app;
    const auto id = app.create(both(true));
    const auto state = app.get(id);
    CHECK_EQ(state["error"].get<std::string>(), std::string());
    CHECK_EQ(state["status"].get<std::string>(), std::string("done"));
    const auto& result = state["result"];
    CHECK_EQ(result["people"].get<int>(), 576);
    CHECK_EQ(result["mode"].get<std::string>(), std::string("all_deep"));  // 何も言わなければ全員を深く分析する。
    CHECK_EQ(result["cost"]["deepPeople"].get<int>(), 576);
    CHECK_EQ(result["llm"]["calls"].get<int>(), 4);  // 1 候補につき 2 回。人数では増えない。
    CHECK_EQ(result["evaluator"]["source"].get<std::string>(), std::string("bundled"));
    CHECK(!result["evaluator"]["note"].get<std::string>().empty());

    // 初見の問いには、仕様・値段・候補の名前・議題が入らない。
    for (const auto& call : app.llm->calls) {
        CHECK(call.privatePrompt && call.conversationOnly);
        if (!str::contains(call.prompt, "\"observations\":")) continue;
        for (const auto* hidden : {"課金した人", "部品", "番人", "灯台の島", "黒い塔", "次の企画", "v3"}) CHECK(!str::contains(call.prompt, hidden));
    }

    CHECK_EQ(result["firstPairs"].size(), 1u);
    CHECK_EQ(result["deepPairs"].size(), 1u);
    CHECK(result["deepPairs"][0]["wholePanel"].get<bool>());
    const auto& a = result["candidates"][0];
    CHECK_EQ(a["curve"].size(), 4u);
    CHECK_EQ(a["curve"][0]["phase"].get<std::string>(), std::string("onboarding"));  // 書いた順ではなく遊ぶ順
    CHECK_EQ(a["curve"][3]["quote"].get<std::string>(), std::string("課金した人だけが 3 段目から先を直せる"));
    CHECK(std::ranges::find(a["missing"], Json("失敗したとき")) != a["missing"].end());
    CHECK_EQ(result["conditions"].size(), 3u);
    CHECK_EQ(result["conditions"][1]["cost"]["deepPeople"].get<int>(), 576);

    const auto report = app.call("GET", "/api/engagement/" + id + "/report");
    CHECK_EQ(report.status, 200);
    for (const auto* text : {"実際の遊び手の答えではない", "引き算して「改善した」とは読まない", "仕様に書かれていなかった局面", "二段階にすると何を落とすか", "全員に両方を評価させ", "深く分析した人: 全員 (576 人)",
                             "畑の水やり (繰り返し)", "全員の熱中度として読まない", "灯台の島 (仕様の版: v3)", "Histrio の経験エンジンの写し", "強く好む人がいない"})
        CHECK(str::contains(report.body, text));
    CHECK(!str::contains(report.body, "- 選抜:") && !str::contains(report.body, "抜き取りからの推定"));
    CHECK(!str::contains(report.body, "nan") && !str::contains(report.body, "null"));

    // 取りこぼしが計画書の暫定の線 (10%) に収まったかを、報告が自分で言う。
    auto lost = result;
    lost["conditions"][2]["keen"] = 100;
    lost["conditions"][2]["missedKeen"] = 11;
    CHECK(str::contains(engagement_report("", lost), "二段階の取りこぼしは 11%。計画書の暫定の線 (10% 以下) に収まっていない"));
    lost["conditions"][2]["missedKeen"] = 10;
    CHECK(str::contains(engagement_report("", lost), "二段階の取りこぼしは 10%。計画書の暫定の線 (10% 以下) に収まっている"));
    CHECK_EQ(app.call("GET", "/engagement").status, 200);

    CHECK_EQ(app.json(app.call("GET", "/api/engagement"))["engagements"].size(), 1u);
    CHECK_EQ(app.call("DELETE", "/api/engagement/" + id).status, 200);
    CHECK_EQ(app.call("GET", "/api/engagement/" + id).status, 404);
}

TEST_CASE("the two-stage selection runs only when it is asked for") {
    App app;
    auto body = both();
    body["mode"] = "two_stage";
    const auto id = app.create(body);
    const auto result = app.get(id)["result"];
    CHECK_EQ(result["mode"].get<std::string>(), std::string("two_stage"));
    CHECK(result["cost"]["deepPeople"].get<int>() < 576);
    CHECK_EQ(result["llm"]["calls"].get<int>(), 4);  // 絞っても LLM の回数は減らない。
    const auto report = app.call("GET", "/api/engagement/" + id + "/report");
    for (const auto* text : {"- 選抜: 初見 70 点以上", "全員の推定", "抜き取りからの推定", "/ 576 人"}) CHECK(str::contains(report.body, text));
    for (const auto* mode : {"first_only", "everyone"}) {
        body["mode"] = mode;
        CHECK_EQ(app.call("POST", "/api/engagement", body).status, 400);
    }
}

TEST_CASE("the same first look is read once and shared") {
    App app;
    auto body = both();
    body["candidates"][1] = candidate_a();
    body["candidates"][1]["label"] = "灯台の島";  // 同じ名前なら、見分けが付くように候補の記号を足す。
    body["candidates"][1]["spec"] = "毎朝、畑に水をやる。最初の 10 分で灯台の部品を 3 つ集める。灯台が 1 段ずつ直り、行ける場所が増える。課金した人だけが 3 段目から先を直せる。";
    const auto result = app.get(app.create(body))["result"];
    CHECK_EQ(result["llm"]["calls"].get<int>(), 3);
    CHECK_EQ(json_stringify(result["candidates"][0]["first"]), json_stringify(result["candidates"][1]["first"]));
    CHECK_EQ(result["firstPairs"][0]["tie"].get<double>(), 1.0);
    CHECK_EQ(result["candidates"][1]["label"].get<std::string>(), std::string("灯台の島 (候補 B)"));

    // 仕様が同じなら、コンセプトが違っても読み取りは 1 回。
    body = both();
    body["candidates"][1]["spec"] = body["candidates"][0]["spec"];
    const auto same_spec = app.get(app.create(body))["result"];
    CHECK_EQ(same_spec["llm"]["calls"].get<int>(), 3);
}

TEST_CASE("a scene that is not in the spec is sent back, then refused") {
    App app;
    app.llm->inventOnce = true;
    auto result = app.get(app.create(both()))["result"];
    CHECK_EQ(result["llm"]["calls"].get<int>(), 5);
    CHECK(std::ranges::any_of(app.llm->calls, [](const auto& c) { return str::contains(c.prompt, "書き抜きが仕様にありません"); }));
    for (const auto& c : result["candidates"])
        for (const auto& e : c["curve"]) CHECK(e["title"].get<std::string>() != "季節の祭り");

    app.llm->inventAlways = true;
    const auto failed = app.get(app.create(both()));
    CHECK_EQ(failed["status"].get<std::string>(), std::string("failed"));
    CHECK(str::contains(failed["error"].get<std::string>(), "仕様の読み取りに失敗しました"));
    CHECK(quoted_from("行ける 場所が\n増える", "灯台が直り、行ける場所が増える。"));
    CHECK(!quoted_from("する", "ジャンプする。敵を避ける。"));  // 切れ端は、どんな場面にも付けられる。
    CHECK(quoted_from("敵を避ける", "ジャンプする。敵を避ける。"));    // 短くても 1 文まるごとならよい。
    CHECK(!quoted_from("空を飛んで敵を避ける", "ジャンプする。敵を避ける。"));
    auto twice = spec_a();
    twice["events"][1]["quote"] = twice["events"][0]["quote"];
    const auto a = engagement_candidates(normalize_engagement_request(both())).front();
    CHECK_THROWS(reading_from_json(twice, a, load_concerns(repo_root())));
    CHECK_EQ(reading_from_json(spec_a(), a, load_concerns(repo_root())).events.size(), 4u);
}

TEST_CASE("Histrio answers the whole run or none of it") {
    HistrioStub histrio;
    App app;
    use_histrio(app, histrio.url());
    const auto live = app.get(app.create(both()))["result"];
    CHECK_EQ(live["evaluator"]["source"].get<std::string>(), std::string("histrio"));
    CHECK_EQ(live["evaluator"]["requests"].get<int>(), histrio.requests.load());
    CHECK(histrio.requests.load() <= 8);

    // 途中で落ちたら、混ぜずに全部を写しで計算し直す。写しは同じ答えになる。
    histrio.requests = 0;
    histrio.failAfter = 3;
    const auto fallen = app.get(app.create(both()))["result"];
    CHECK_EQ(fallen["evaluator"]["source"].get<std::string>(), std::string("bundled"));
    CHECK(str::contains(fallen["evaluator"]["note"].get<std::string>(), "503"));
    CHECK(std::abs(live["deepPairs"][0]["net"]["mid"].get<double>() - fallen["deepPairs"][0]["net"]["mid"].get<double>()) < 1e-9);
    CHECK(std::abs(live["candidates"][0]["first"]["mean"].get<double>() - fallen["candidates"][0]["first"]["mean"].get<double>()) < 1e-6);

    // 人格を本物の Histrio から読んだあとに評価だけ落ちても、減らない不信 (scar) は残っている。
    const auto profiles = load_personas(integrations::HistrioClient(histrio.url()), repo_root());
    CHECK_EQ(profiles.experienceSource, std::string("histrio"));
    std::size_t scars = 0;
    for (const auto& p : histrio.personas) {
        const auto same = std::ranges::find(profiles.traits, p.id, &PersonaTrait::id);
        CHECK(same != profiles.traits.end() && same->rigidity == p.rigidity);
        for (std::size_t k = 0; k < p.concerns.size(); ++k) {
            CHECK_EQ(same->concerns[k].scar, p.concerns[k].scar);
            scars += p.concerns[k].scar > 0 ? 1 : 0;
        }
    }
    CHECK(scars > 0);

    histrio.failAfter = 1000;
    histrio.catalog = "concerns-player-other";
    const auto other = app.get(app.create(both()))["result"];
    CHECK_EQ(other["evaluator"]["source"].get<std::string>(), std::string("bundled"));
    CHECK(str::contains(other["evaluator"]["note"].get<std::string>(), "版"));
}

TEST_CASE("one candidate, bad input and an interrupted run") {
    App app;
    auto body = both(true);
    body["candidates"].erase(1);
    const auto one = app.get(app.create(body))["result"];
    CHECK(one["deepPairs"].empty() && one["firstPairs"].empty());
    CHECK(!one["candidates"][0]["deepOfAll"].is_null());

    for (const auto* key : {"visual", "concept", "spec"}) {
        auto broken = both();
        broken["candidates"][1][key] = " ";
        const auto r = app.call("POST", "/api/engagement", broken);
        CHECK_EQ(r.status, 400);  // 片方の候補だけ材料が少ない比べ方をさせない。
        CHECK(str::contains(r.body, "黒い塔"));
    }
    auto many = both();
    for (int i = 0; i < 2; ++i) many["candidates"].push_back(candidate_a());
    CHECK_EQ(app.call("POST", "/api/engagement", many).status, 400);
    auto longer = both();
    std::string spec;
    for (int i = 0; i < 4000; ++i) spec += "長い仕様の文。\n";
    longer["candidates"][0]["spec"] = spec;
    CHECK_EQ(app.call("POST", "/api/engagement", longer).status, 400);  // 黙って切らない。

    SurveyRow row;
    row.id = "stuck";
    row.topic = "止まった評価";
    row.status = "running";
    row.request = both();
    insert_survey(row, SurveyKind::engagement);
    CHECK_EQ(app.get("stuck")["status"].get<std::string>(), std::string("interrupted"));
    CHECK_EQ(app.call("GET", "/api/engagement/stuck/report").status, 409);
    CHECK(!get_survey("stuck").has_value());  // 意見調査の表には混ざらない。
}

DI_TEST_MAIN()
