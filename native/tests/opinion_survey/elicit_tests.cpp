// LLM に聞く段: 形の検査・聞き直し・割れ方の見積もり・人格の写し。
#include <atomic>
#include <algorithm>
#include <cmath>
#include <set>

#include "check.hpp"
#include "base/env.hpp"
#include "base/fsutil.hpp"
#include "infra/http_server.hpp"
#include "opinion_survey/elicit.hpp"
#include "opinion_survey/fake_llm.hpp"
#include "opinion_survey/personas.hpp"
#include "opinion_survey/plan_json.hpp"
#include "opinion_survey/runner.hpp"
#include "opinion_survey/sampling.hpp"
#include "opinion_survey/support.hpp"

using namespace di;
using namespace di::test::survey;

namespace {

std::string repo_root() { return env::get("DI_REPO_ROOT").value_or(".."); }

Plan complete_plan(FakeLlm& llm) {
    Elicitor elicitor(llm, std::nullopt);
    return elicitor.fill_rules(elicitor.design({"天井を下げるか", "", "", {}, {}}, known_concerns()));
}

SurveyResult analyzed(FakeLlm& llm) {
    SurveyInput in;
    in.plan = complete_plan(llm);
    in.options = quick();
    return analyze_survey(in);
}

} // namespace

TEST_CASE("design and rules become a usable plan") {
    FakeLlm llm;
    const auto plan = complete_plan(llm);
    CHECK_EQ(llm.stages.size(), 2u);
    CHECK_EQ(plan.topic, std::string("天井を下げるか"));
    CHECK(plan_problem(plan).empty());
    CHECK_EQ(plan.rules[1][0].basis, std::string("learned"));  // LLM は「実プレイの根拠」を名乗れない
    CHECK_EQ(plan.policies[1].sideEffects[0].segmentId, std::string(""));
    CHECK_EQ(plan.axes[0].stakes.size(), 2u);
    CHECK_EQ(json_stringify(to_json(plan_from_json(to_json(plan)))), json_stringify(to_json(plan)));
}

TEST_CASE("a broken reply is asked again once with the reason, then given up") {
    FakeLlm llm;
    int n = 0;
    llm.override_["design"] = [&](const std::string& prompt) {
        if (n++ == 0) return std::string("ごめんなさい");
        CHECK(str::contains(prompt, "前の応答は使えなかった"));
        return json_stringify(design_json());
    };
    CHECK(!complete_plan(llm).axes.empty());
    llm.override_["design"] = [](const std::string&) { return std::string("{\"axes\":[]}"); };
    llm.stages.clear();
    CHECK_THROWS(complete_plan(llm));
    CHECK_EQ(llm.stages.size(), 2u);
}

TEST_CASE("the design prompt lists the concerns, and one nobody has is asked again") {
    FakeLlm llm;
    int n = 0;
    llm.override_["design"] = [&](const std::string& prompt) {
        for (const auto& c : known_concerns()) CHECK(str::contains(prompt, "- " + c.id + ": " + c.label + " (" + c.meaning + ")"));
        auto design = design_json();
        if (n++ == 0) design["axes"][1]["stakes"][0]["concern"] = "deadline";
        else CHECK(str::contains(prompt, "一覧に無い関心があります: deadline"));
        return json_stringify(design);
    };
    CHECK_EQ(complete_plan(llm).axes[1].stakes[0].concern, std::string("continuity"));
    CHECK_EQ(n, 2);
}

TEST_CASE("a policy without a side effect is refused") {
    FakeLlm llm;
    llm.override_["design"] = [](const std::string&) {
        auto json = design_json();
        json["policies"][0]["sideEffects"] = Json::array();
        return json_stringify(json);
    };
    CHECK_THROWS(complete_plan(llm));
}

TEST_CASE("plan parsing refuses missing, out of range and unknown values") {
    const auto broken = [](const std::function<void(Json&)>& edit) {
        auto json = design_json();
        json["rules"] = rules_json()["rules"];
        edit(json);
        CHECK_THROWS(plan_from_json(json));
    };
    broken([](Json& j) { j["axes"][0]["statusQuo"] = 3; });
    broken([](Json& j) { j["axes"][0]["statusQuo"] = "0"; });
    broken([](Json& j) { j["axes"][0]["id"] = "深さ"; });
    broken([](Json& j) { j["policies"][0]["levels"].erase("carry"); });
    broken([](Json& j) { j["segments"][0]["profile"].erase("social"); });
    broken([](Json& j) { j["rules"].erase(0); });
    broken([](Json& j) { j["rules"][0]["axis"] = "nothing"; });
    CHECK_THROWS(plan_from_json(Json::array()));
}

TEST_CASE("voices are tagged in batches and every voice needs one tag") {
    FakeLlm llm;
    const auto plan = complete_plan(llm);
    llm.stages.clear();
    Elicitor elicitor(llm, std::nullopt);
    std::vector<std::string> texts;
    for (int i = 0; i < 41; ++i) texts.push_back("感想" + std::to_string(i));
    const auto tags = elicitor.tag_voices(plan, texts);
    CHECK_EQ(llm.stages.size(), 2u);
    CHECK_EQ(tags.size(), 41u);
    CHECK_EQ(tags.back().voiceIndex, 40u);
    llm.override_["tags"] = [](const std::string&) { return std::string("{\"tags\":[{\"n\":1,\"axis\":null,\"pull\":0,\"mood\":0}]}"); };
    CHECK_THROWS(elicitor.tag_voices(plan, {"a", "b"}));
}

TEST_CASE("the call limit stops a runaway survey") {
    FakeLlm llm;
    const auto plan = complete_plan(llm);
    Elicitor elicitor(llm, std::nullopt, 2);
    CHECK_THROWS(elicitor.tag_voices(plan, std::vector<std::string>(200, "x")));
}

TEST_CASE("the split is asked for the group, matched by id and read as a lean") {
    FakeLlm llm;
    const auto result = analyzed(llm);
    Elicitor elicitor(llm, std::nullopt);
    const auto asked_at = llm.calls.size();
    const auto direct = elicitor.ask_split({"使わない議題", "ゲームA", "天井は 90 回", {}, {}}, result);
    CHECK_EQ(elicitor.stats().calls, 1);
    CHECK_EQ(direct.policies.size(), 3u);
    CHECK(std::abs(direct.policies[0].net() - 0.60) < 1e-9);  // 応答の順番ではなく id で合わせる
    CHECK(std::abs(direct.policies[2].net() + 0.10) < 1e-9);
    CHECK(direct.policies[0].range.lean == Lean::support && !direct.policies[0].range.oppositePossible);
    CHECK(direct.policies[1].range.lean == Lean::support && direct.policies[1].range.oppositePossible);
    CHECK(direct.policies[2].range.lean == Lean::unclear);
    // 計算の並びも直接と同じなら 1、逆なら -1。
    const auto agreement = [&](std::vector<double> support) {
        auto r = result;
        for (std::size_t p = 0; p < support.size(); ++p) { r.policies[p].support.mid = support[p]; r.policies[p].against.mid = 0; }
        return Elicitor(llm, std::nullopt).ask_split({}, r).rankCorrelation;
    };
    CHECK(*agreement({0.3, 0.2, 0.1}) > 0.999);
    CHECK(*agreement({0.1, 0.2, 0.3}) < -0.999);

    const auto& call = llm.calls[asked_at];
    for (const char* wanted : {"天井を下げるか", "天井は 90 回", "ゲームA の遊び手全体", "- shallow: 天井を浅くする"}) CHECK(str::contains(call.prompt, wanted));
    // 副作用と計算の結果は見せない。割合を 0 に寄せる指示も渡さない。
    for (const char* hidden : {"先に引いた人の投資が目減りする", "裏で失うもの", "全体に逆風"}) CHECK(!str::contains(call.prompt, hidden));
    CHECK(call.system && !str::contains(*call.system, "0 に近づけ"));
    CHECK(call.privatePrompt);

    CHECK(*spearman({1, 2, 3}, {10, 20, 30}) > 0.999);
    CHECK(*spearman({1, 2, 3}, {3, 2, 1}) < -0.999);
    CHECK(!spearman({1, 1, 1}, {1, 2, 3}));
}

TEST_CASE("policies tied in the split are not given an order by rounding") {
    FakeLlm llm;
    const auto result = analyzed(llm);
    // どれも net +20。割って足し引きすると 0.2 の前後に端数が割れる。
    llm.override_["split"] = [](const std::string&) {
        return std::string(R"({"splits":[{"id":"shallow","shares":[0,10,60,0,30]},{"id":"carryover","shares":[0,0,80,0,20]},{"id":"deeper","shares":[0,10,60,10,20]}]})");
    };
    const auto direct = Elicitor(llm, std::nullopt).ask_split({}, result);
    for (const auto& p : direct.policies) CHECK(p.range.lean == Lean::support);
    CHECK(!direct.rankCorrelation);
}

TEST_CASE("a split without a game or status quo still says who is asked") {
    FakeLlm llm;
    auto result = analyzed(llm);
    result.blended.markets = {{"jp", "日本", 0.5, {}, {}}, {"na", "北米", 0.5, {}, {}}};
    Elicitor(llm, std::nullopt).ask_split({"", "", "", {}, {}}, result);
    CHECK(str::contains(llm.calls.back().prompt, "この議題に関わる遊び手全体 (日本、北米)"));
    CHECK(!str::contains(llm.calls.back().prompt, "# 今の状態"));
}

TEST_CASE("a split that does not add up is asked again once, then given up") {
    FakeLlm llm;
    const auto result = analyzed(llm);
    const auto refused = [&](const std::string& reason, const std::function<void(Json&)>& edit) {
        int n = 0;
        llm.override_["split"] = [&](const std::string& prompt) {
            auto json = split_json();
            if (n++ == 0) edit(json["splits"]);
            else CHECK(str::contains(prompt, reason));
            return json_stringify(json);
        };
        CHECK_EQ(Elicitor(llm, std::nullopt).ask_split({}, result).policies.size(), 3u);
        CHECK_EQ(n, 2);
        llm.override_["split"] = [&](const std::string&) {
            auto json = split_json();
            edit(json["splits"]);
            return json_stringify(json);
        };
        CHECK_THROWS(Elicitor(llm, std::nullopt).ask_split({}, result));
    };
    refused("答えの無い施策があります: deeper", [](Json& s) { s.erase(0); });
    refused("同じ施策の答えが 2 つあります: deeper", [](Json& s) { s.push_back(s[0]); });
    refused("知らない施策の答えがあります", [](Json& s) { s[0]["id"] = "other"; });
    refused("割合が 5 つありません", [](Json& s) { s[0]["shares"].erase(0); });
    refused("割合が 0 以上の数ではありません", [](Json& s) { s[0]["shares"] = {-10, 30, 30, 30, 20}; });
    refused("割合が 0 以上の数ではありません", [](Json& s) { s[0]["shares"][0] = "20"; });
    refused("割合の合計が 100 ではありません", [](Json& s) { s[0]["shares"] = {10, 20, 30, 20, 10}; });
}

TEST_CASE("the writing prompt carries leans instead of computed support, and keeps given sides") {
    FakeLlm llm;
    const auto result = analyzed(llm);
    Elicitor elicitor(llm, std::nullopt);
    auto sided = result;  // 層の寄り方を決めて、列が入れ替わっていないかを見る。
    sided.policies[0].leanBySegment = {{0.3, 0.2, 0.4}, {-0.3, -0.4, -0.2}};
    sided.policies[0].segmentLeanShare = {1.0, 1.0};
    const auto writing = elicitor.write(sided, elicitor.ask_split({}, sided));
    CHECK(!writing.opinions.empty());
    CHECK_EQ(writing.proposals.size(), 1u);
    for (const auto& o : writing.opinions) {
        const int likert = result.panel[static_cast<std::size_t>(o.respondent)].answers[o.policy].likert;
        CHECK(o.side > 0 ? likert >= 4 : likert <= 2);
    }
    const auto facts = [&] {
        const auto& prompt = llm.calls.back().prompt;
        return prompt.substr(0, prompt.find("# 意見を書く人"));
    };
    CHECK(str::contains(facts(), "天井を浅くする: 向き (LLM の見積もり) = 賛成寄り、幅 = はっきりしない〜賛成寄り"));
    CHECK(str::contains(facts(), "天井を深くする: 向き (LLM の見積もり) = はっきりしない"));
    CHECK(str::contains(facts(), "全体より賛成に寄る層 = たまに遊ぶ人、全体より反対に寄る層 = やり込む人"));
    CHECK(str::contains(llm.calls.back().prompt, "向きは集計ではなく LLM の見積もりとして書く"));
    for (const char* level : {"%", "強い反対", "全体に逆風", "全体に追い風", "賛成が多い層"}) CHECK(!str::contains(facts(), level));

    elicitor.write(result, std::nullopt);
    CHECK_EQ(FakeLlm::count(facts(), "= 出せていない"), 3u);
    CHECK(!str::contains(facts(), "幅 ="));
}

TEST_CASE("bundled personas load without Histrio and only add differences between people") {
    const auto load = load_personas(integrations::HistrioClient(""), repo_root());
    CHECK_EQ(load.source, std::string("bundled"));
    CHECK_EQ(load.experienceSource, std::string("bundled"));
    CHECK_EQ(load.traits.size(), 60u);
    for (std::size_t axis = 0; axis < RESPONDENT_AXES.size(); ++axis) {
        double sum = 0, widest = 0;
        for (const auto& t : load.traits) {
            sum += t.shift[axis];
            widest = std::max(widest, std::abs(t.shift[axis]));
        }
        CHECK(std::abs(sum) < 0.05);
        if (axis <= 2) CHECK(widest > 0.1);
    }
    const auto lived = std::ranges::count_if(load.traits, [](const PersonaTrait& t) { return !t.concerns.empty(); });
    CHECK_EQ(lived, 48);

    // 指示文に載せる関心は、どの人格も持ち、どれも人によって強さが違う。
    CHECK(load.experienceVersion.starts_with("concerns-player-"));
    const auto concerns = load_concerns(repo_root());
    CHECK_EQ(concerns.size(), 13u);
    for (std::size_t c = 0; c < concerns.size(); ++c) {
        std::set<double> strengths;
        for (const auto& t : load.traits) {
            if (t.concerns.empty()) continue;
            CHECK_EQ(t.concerns.size(), concerns.size());
            CHECK_EQ(t.concerns[c].id, concerns[c].id);
            strengths.insert(t.concerns[c].seek + t.concerns[c].guard);
        }
        CHECK(strengths.size() >= 4);
    }
}

TEST_CASE("every respondent carries both a script and lived experiences") {
    FakeLlm llm;
    const auto plan = complete_plan(llm);
    const auto personas = load_personas(integrations::HistrioClient(""), repo_root()).traits;
    std::set<std::size_t> scripts, lives;
    for (const auto& r : run_survey(plan, {personas, {}}, {}, 2000, 2, 3)) {
        CHECK(r.scriptPersona.has_value());
        CHECK(personas[*r.scriptPersona].concerns.empty());
        CHECK(!personas[r.persona].concerns.empty());
        scripts.insert(*r.scriptPersona);
        lives.insert(r.persona);
    }
    CHECK_EQ(scripts.size(), 12u);
    CHECK_EQ(lives.size(), 48u);
}

TEST_CASE("a copy of maker personas is refused") {
    Json copy{{"standpoint", "player"}, {"concerns", {{{"id", "fairness"}, {"label", "公平"}, {"meaning", "説明"}}}}};
    CHECK_EQ(parse_concerns(copy).size(), 1u);
    copy["standpoint"] = "maker";
    CHECK_THROWS(parse_concerns(copy));
    copy.erase("standpoint");
    CHECK_THROWS(parse_concerns(copy));
}

TEST_CASE("a broken concern list is refused") {
    const Json good{{"id", "fairness"}, {"label", "公平"}, {"meaning", "説明"}};
    Json unexplained = good;
    unexplained.erase("meaning");
    for (const auto& concerns : {Json::array(), Json::array({good, good}), Json::array({unexplained})})
        CHECK_THROWS(parse_concerns({{"standpoint", "player"}, {"concerns", concerns}}));
}

TEST_CASE("live personas come from Histrio, and one missing type falls back as a whole") {
    auto router = std::make_shared<http::Router>();
    std::atomic<bool> missing{false};
    enum class Concerns { Same, Makers, Renamed, Reordered };
    std::atomic<Concerns> served{Concerns::Same};
    router->get("/v1/script-patterns", [](http::Request&) {
        auto bundled = parse_json_or_throw(*fs::read_file(repo_root() + "/data/opinion-survey/histrio-patterns.json", 1u << 18));
        for (auto& p : bundled["patterns"]) {
            p["namespace"] = "shared";
            p["version"] = "live-1";
            p["healthy"] = "a";
            p["stress"] = "b";
        }
        return http::Response::json(bundled["patterns"]);
    });
    router->get("/v1/personas/:id/profile", [&](http::Request& req) {
        const auto id = req.param("id");
        if (missing && id == "tpl-survey-07") return http::Response::json({{"error", "none"}}, 404);
        Json concerns = Json::array();
        for (const auto& c : load_concerns(repo_root())) concerns.push_back({{"id", c.id}, {"seek", 0.5}, {"guard", 0.2}});
        if (served == Concerns::Makers) concerns.erase(concerns.begin() + 8, concerns.end());  // 遊び手の 5 つが無い、作り手の人格。
        if (served == Concerns::Renamed) concerns.back()["id"] = "renamed";
        if (served == Concerns::Reordered) std::swap(concerns.front(), concerns.back());
        return http::Response::json({{"id", id}, {"namespace", "di"}, {"script_pattern_id", "until"}, {"script_pattern_version", "live-1"},
                                     {"opinion_engine", "experience"},
                                     {"constitution", {{"catalog_version", "concerns-live"}, {"rigidity", 0.4},
                                                       {"concerns", concerns}}}});
    });
    http::Server server(http::ServerOptions{.port = 0}, router);
    server.start();
    const integrations::HistrioClient histrio("http://127.0.0.1:" + std::to_string(server.bound_port()));
    const auto live = load_personas(histrio, repo_root());
    CHECK_EQ(live.source, std::string("histrio"));
    CHECK_EQ(live.experienceSource, std::string("histrio"));
    CHECK_EQ(live.experienceVersion, std::string("concerns-live"));
    missing = true;
    const auto partial = load_personas(histrio, repo_root());
    CHECK_EQ(partial.source, std::string("histrio"));
    CHECK_EQ(partial.experienceSource, std::string("bundled"));
    CHECK(str::contains(partial.note, "tpl-survey-07"));
    missing = false;
    for (const auto other : {Concerns::Makers, Concerns::Renamed, Concerns::Reordered}) {
        served = other;
        const auto old = load_personas(histrio, repo_root());
        CHECK_EQ(old.experienceSource, std::string("bundled"));
        CHECK(str::contains(old.note, "遊び手の関心の一覧と合いません"));
    }
}

TEST_CASE("concerns turn into axis preferences only through the stakes of that axis") {
    FakeLlm llm;
    auto plan = complete_plan(llm);
    PersonaTrait spender{"a", "", "", "", flat_profile(), {{"cost", 0.0, 0.0}}}, saver{"b", "", "", "", flat_profile(), {{"cost", 1.0, 1.0}}};
    const auto mean = [&](std::size_t persona, std::size_t axis) {
        double sum = 0, n = 0;
        for (const auto& r : run_survey(plan, {{spender, saver}, {}}, {}, 4000, 2, 3))
            if (r.persona == persona) { sum += r.preference[axis]; ++n; }
        return sum / n;
    };
    CHECK(mean(1, 0) < mean(0, 0) - 0.5);  // 費用を気にする人格ほど、費用が増える「深い」側を嫌う
    CHECK(std::abs(mean(1, 1) - mean(0, 1)) < 0.15);
    // 人格は「誰がどちらへ寄るか」を決めるだけで、割れ方の大きさは経験則表のまま。
    const auto spread = [&](std::vector<PersonaTrait> personas) {
        double sum = 0, squares = 0, n = 0;
        for (const auto& r : run_survey(plan, {std::move(personas), {}}, {}, 6000, 2, 3)) {
            if (r.segment != 0) continue;
            sum += r.preference[0];
            squares += r.preference[0] * r.preference[0];
            ++n;
        }
        return std::sqrt(squares / n - sum / n * sum / n);
    };
    CHECK(std::abs(spread({spender, saver}) - spread({})) < 0.08);
}

TEST_CASE("requests are checked and synthetic or confidential voices stay out") {
    CHECK_THROWS(normalize_request(Json::object()));
    CHECK_THROWS(normalize_request({{"topic", "a"}, {"policies", Json::array({"1", "2", "3", "4", "5", "6"})}}));
    Json voices = Json::array();
    for (int i = 0; i < 201; ++i) voices.push_back("v" + std::to_string(i));
    CHECK_THROWS(normalize_request({{"topic", "a"}, {"voices", voices}}));

    SurveyDeps deps;
    int asked = 0;
    deps.listExternalVoices = [&](const std::vector<std::string>& terms, int) {
        ++asked;
        CHECK_EQ(terms.front(), std::string("ゲームA"));
        return std::vector<flow::ContextVoice>{{"[synthetic] (仮想ユーザ) 良い", "learning", std::nullopt}, {"本当の声", "steam", std::nullopt}};
    };
    auto open = normalize_request({{"topic", "a"}, {"gameTitle", "ゲームA"}, {"voices", Json::array({"貼った声", "貼った声"})}});
    CHECK_EQ(collect_voices(open, deps).size(), 2u);
    auto secret = normalize_request({{"topic", "a"}, {"gameTitle", "ゲームA"}, {"tags", Json::array({"機密"})}, {"voices", Json::array({"貼った声"})}});
    CHECK_EQ(collect_voices(secret, deps).size(), 1u);
    CHECK_EQ(asked, 1);
    deps.maxVoices = 0;  // 声の置き場を見ない設定でも、貼り付けた感想は使う。
    CHECK_EQ(collect_voices(open, deps).size(), 1u);
}

TEST_CASE("survey prompts are marked so that logs keep only their length") {
    FakeLlm llm;
    const auto plan = complete_plan(llm);
    CHECK(!llm.calls.empty());
    for (const auto& args : llm.calls) {
        CHECK(args.privatePrompt);
        CHECK(persona_engine::loggable_prompt(args, args.prompt).find("議題") == std::string::npos);
    }
    persona_engine::LLMInvokeArgs usual;
    CHECK_EQ(persona_engine::loggable_prompt(usual, "本文"), std::string("本文"));
}

TEST_CASE("reactions are written freely from the policy alone and summed by head count") {
    FakeLlm llm;
    const auto plan = complete_plan(llm);
    Elicitor elicitor(llm, std::string("test-model"));
    const auto asked_at = llm.calls.size();
    const auto reactions = elicitor.ask_reactions({"使わない議題", "ゲームA", "天井は 90 回", {}, {}}, plan, {"天井が遠すぎて引く気にならない"});
    CHECK_EQ(elicitor.stats().calls, 1);
    CHECK_EQ(elicitor.stats().requestedModel, std::string("test-model"));
    CHECK_EQ(reactions.size(), 3u);

    // 応答の順番ではなく id で合わせ、人数の多い順に並べる。
    const auto& shallow = reactions[0];
    CHECK_EQ(shallow.items.size(), 5u);
    CHECK_EQ(shallow.items[0].text, std::string("へえ、そうなんだ"));
    CHECK(std::abs(shallow.items[0].share - 0.45) < 1e-9);
    // 人数で見るとはっきりしない (+15) が、自分から言う人だけで見ると賛成寄り。
    CHECK(shallow.summary.lean == Lean::unclear);
    CHECK(shallow.summary.loudLean && *shallow.summary.loudLean == Lean::support);
    CHECK(std::abs(shallow.summary.silentShare - 0.60) < 1e-9);
    CHECK(std::abs(shallow.summary.againstButUse - 0.10) < 1e-9);
    CHECK(std::abs(shallow.summary.supportButIdle - 0.15) < 1e-9);
    CHECK(std::abs(shallow.summary.shares[2] - 0.45) < 1e-9);
    // 読んだ範囲: 読んでいない 55% / 1 点だけ 30% / 全部 15%。全部読んだ人だけで見ると賛成寄り。
    CHECK(std::abs(shallow.summary.readShares[0] - 0.55) < 1e-9);
    CHECK(std::abs(shallow.summary.readShares[1] - 0.30) < 1e-9);
    CHECK(shallow.summary.fullLean && *shallow.summary.fullLean == Lean::support);
    CHECK(shallow.items[0].read == ViewLevel::none);
    CHECK(reactions[1].summary.lean == Lean::against);
    CHECK(reactions[2].summary.lean == Lean::against);

    const auto& call = llm.calls[asked_at];
    for (const char* wanted : {"天井を下げるか", "天井は 90 回", "ゲームA の遊び手全体", "- shallow: 天井を浅くする", "変わるところ: 天井の深さを「浅い」寄りへ",
                               "選べるか: 全員の遊びが変わる", "天井が遠すぎて引く気にならない"})
        CHECK(str::contains(call.prompt, wanted));
    // 副作用・経験則・計算の結果・偏りの型は見せない。
    for (const char* hidden : {"先に引いた人の投資が目減りする", "負担が増える", "pull", "裏で失うもの", "全体に逆風", "損失回避", "サンクコスト"})
        CHECK(!str::contains(call.prompt, hidden));
    CHECK(call.system && !str::contains(*call.system, "0 に近づけ") && !str::contains(*call.system, "調査者"));
    CHECK(call.privatePrompt);
}

TEST_CASE("reactions that cannot be counted are asked again once, then given up") {
    FakeLlm llm;
    const auto plan = complete_plan(llm);
    const auto refused = [&](const std::string& reason, const std::function<void(Json&)>& edit) {
        int n = 0;
        llm.override_["reactions"] = [&](const std::string& prompt) {
            auto json = reactions_json();
            if (n++ == 0) edit(json["reactions"]);
            else CHECK(str::contains(prompt, reason));
            return json_stringify(json);
        };
        CHECK_EQ(Elicitor(llm, std::nullopt).ask_reactions({}, plan, {}).size(), 3u);
        CHECK_EQ(n, 2);
        llm.override_["reactions"] = [&](const std::string&) {
            auto json = reactions_json();
            edit(json["reactions"]);
            return json_stringify(json);
        };
        CHECK_THROWS(Elicitor(llm, std::nullopt).ask_reactions({}, plan, {}));
    };
    refused("反応の無い施策があります: carryover", [](Json& r) { r.erase(0); });
    refused("同じ施策の反応が 2 つあります: carryover", [](Json& r) { r.push_back(r[0]); });
    refused("知らない施策の反応があります", [](Json& r) { r[0]["id"] = "other"; });
    refused("share の合計が 100 ではありません", [](Json& r) { r[0]["items"][0]["share"] = 10; });
    refused("share が 0 以上の数ではありません", [](Json& r) { r[0]["items"][0]["share"] = -5; });
    refused("stance が -2..2 の整数ではありません", [](Json& r) { r[0]["items"][0]["stance"] = 0.5; });
    refused("stance が -2..2 の整数ではありません", [](Json& r) { r[0]["items"][0].erase("stance"); });
    refused("loud・act・read が決まった語ではありません", [](Json& r) { r[0]["items"][0]["loud"] = "noisy"; });
    refused("loud・act・read が決まった語ではありません", [](Json& r) { r[0]["items"][0].erase("read"); });
    refused("一言の無い反応があります", [](Json& r) { r[0]["items"][0]["text"] = " "; });
    refused("反応は施策ごとに 5〜8 件にしてください", [](Json& r) { r[0]["items"] = Json::array({r[0]["items"][0]}); });
}

TEST_CASE("the loud few are read apart from the head count, and left unread when nobody is loud") {
    // 人数では賛成寄りだが、自分から言うのは反対の人だけ。
    const auto mixed = summarize_reactions({{"a", "", "", 1, 70, Loudness::silent, ReactionAct::use, ViewLevel::none},
                                            {"b", "", "", -2, 20, Loudness::loud, ReactionAct::same, ViewLevel::full},
                                            {"c", "", "", 0, 10, Loudness::asked, ReactionAct::same, ViewLevel::glance}});
    CHECK(mixed.summary.lean == Lean::support);
    CHECK(mixed.summary.loudLean && *mixed.summary.loudLean == Lean::against);
    CHECK(mixed.summary.fullLean && *mixed.summary.fullLean == Lean::against);  // 全部読んだのは反対の人だけ
    CHECK_EQ(mixed.items[0].text, std::string("a"));
    CHECK(std::abs(mixed.items[0].share - 0.7) < 1e-9);
    CHECK_EQ(std::string(share_word(mixed.summary.silentShare)), std::string("半数以上"));
    CHECK_EQ(std::string(share_word(0.05)), std::string("少ない"));

    const auto quiet = summarize_reactions({{"a", "", "", 1, 50, Loudness::silent, ReactionAct::same, ViewLevel::none},
                                            {"b", "", "", -1, 50, Loudness::asked, ReactionAct::same, ViewLevel::glance}});
    CHECK(!quiet.summary.loudLean);
    CHECK(!quiet.summary.fullLean);
    CHECK(quiet.summary.lean == Lean::unclear);
    CHECK(std::abs(quiet.summary.supportButIdle - 0.5) < 1e-9);
    CHECK_THROWS(summarize_reactions({{"a", "", "", 1, 0, Loudness::silent, ReactionAct::same, ViewLevel::none}}));
}

DI_TEST_MAIN()
