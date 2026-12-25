// 正解を決めた合成の母集団で、分析が正解の向き・賛否・キャズムを返すか。無いものを有ると言わないか。
#include <algorithm>
#include <cmath>
#include <functional>

#include "check.hpp"
#include "opinion_survey/sampling.hpp"
#include "opinion_survey/support.hpp"

using namespace di::test::survey;

namespace {

SurveyResult analyze(const Plan& plan, std::uint64_t seed = 7, const std::function<void(SurveyInput&)>& tweak = {}) {
    SurveyInput in;
    in.plan = plan;
    in.options = quick(seed);
    if (tweak) tweak(in);
    return analyze_survey(in);
}

} // namespace

TEST_CASE("known directions come back with the right sign and strength") {
    const auto r = analyze(known_plan({{1.2, -1.2, 0.0}, {1.0, -1.0, 0.0}}));
    CHECK(r.directions[0].verdict == Verdict::strong);
    CHECK(r.directions[0].effect.lo > 0);
    CHECK(r.directions[1].verdict == Verdict::strong);
    CHECK(r.directions[1].effect.hi < 0);
    CHECK(r.policies[0].support.mid > r.policies[0].against.mid);
    CHECK(r.policies[1].against.mid > r.policies[1].support.mid);
    CHECK(r.policies[0].bestShare > 0.95);
}

TEST_CASE("axes nobody cares about are not reported as a direction") {
    int claimed = 0;
    for (std::uint64_t seed = 1; seed <= 10; ++seed) {
        const auto r = analyze(known_plan({{0, 0, 0}, {0, 0, 0}}), seed);
        for (const auto& d : r.directions) claimed += d.verdict != Verdict::undecided ? 1 : 0;
    }
    CHECK(claimed <= 3);  // 30 件中 1 割まで
}

TEST_CASE("opposite segments are reported as split, not averaged away") {
    const auto r = analyze(known_plan({{1.8, 0.0}, {-1.8, 0.0}}));
    CHECK(r.policies[0].pattern == SupportPattern::polarized);
    CHECK(r.directions[0].verdict == Verdict::split);
    CHECK(r.directions[0].bySegment[0].lo > 0.05);
    CHECK(r.directions[0].bySegment[1].hi < -0.05);
    CHECK(r.directions[1].verdict != Verdict::split);
    CHECK(r.policies[0].netBySegment[0].lo > 0);
    CHECK(r.policies[0].netBySegment[1].hi < 0);
}

TEST_CASE("who leans which way survives when everything is pushed toward against") {
    auto plan = known_plan({{0.9, 0.0}, {-0.9, 0.0}});
    const auto plain = analyze(plan);
    plan.policies[0].sideEffects = {{"全員が失うもの", "", 0.4}};
    const auto sunk = analyze(plan);
    CHECK(sunk.policies[0].support.mid - sunk.policies[0].against.mid < plain.policies[0].support.mid - plain.policies[0].against.mid - 0.15);
    for (const auto* r : {&plain, &sunk}) {
        const auto& p = r->policies[0];
        CHECK(p.leanBySegment[0].lo > 0 && clear_side(p.leanBySegment[0], p.segmentLeanShare[0]));
        CHECK(p.leanBySegment[1].hi < 0 && clear_side(p.leanBySegment[1], p.segmentLeanShare[1]));
    }
}

TEST_CASE("a chasm appears only when the majority waits for others") {
    auto plan = known_plan({{0.9, 0.0}, {0.25, 0.0}});
    plan.segments[0].share = 0.12;
    plan.segments[0].profile = flat_profile(0.9, -0.8, -0.5);
    plan.segments[1].share = 0.88;
    plan.segments[1].profile = flat_profile(-0.7, 0.9, 0.0);
    const auto waiting = analyze(plan, 7, [](SurveyInput& in) {
        in.options.model.hurdle = 0.75;
        in.options.model.traitNoise = 0.15;
        in.options.model.responseNoise = 0.25;
        in.options.model.social = 1.4;
        in.options.perturbation = 0.1;
    });
    CHECK_EQ(waiting.policies[0].chasm, std::string("yes"));
    CHECK(waiting.policies[0].diffusion.tipping.has_value());

    // 同じ好みでも、周りを気にしない母集団なら途切れは出ない。
    const auto independent = analyze(plan, 7, [](SurveyInput& in) {
        in.options.model.hurdle = 0.75;
        in.options.model.traitNoise = 0.15;
        in.options.model.responseNoise = 0.25;
        in.options.model.social = 0;
        in.options.perturbation = 0.1;
    });
    CHECK_EQ(independent.policies[0].chasm, std::string("no"));
}

TEST_CASE("a widely liked change spreads without a chasm and not in textbook proportions") {
    const auto r = analyze(known_plan({{1.8, 0.0}, {1.6, 0.0}}));
    CHECK_EQ(r.policies[0].chasm, std::string("no"));
    CHECK(r.policies[0].diffusion.shape == DiffusionShape::smooth);
    CHECK(r.policies[0].diffusion.textbookGap && *r.policies[0].diffusion.textbookGap > 0.3);
}

TEST_CASE("a guessed table with the wrong sign is held back by real voices") {
    const auto wrong = [](SurveyInput& in) { in.holdout = voices(0, -0.9, -0.2, 40); };
    const auto r = analyze(known_plan({{1.0, 0.0}, {1.0, 0.0}}), 7, wrong);
    CHECK(r.directions[0].check.status == RealityStatus::mismatch);
    CHECK(r.directions[0].verdict == Verdict::contradicted);
    CHECK(r.directions[1].check.status == RealityStatus::unchecked);
}

TEST_CASE("many material voices move the guessed table toward what people said") {
    auto plan = known_plan({{0.6, 0.0}, {0.2, 0.0}});
    const auto before = plan.rules;
    const auto few = blend_material(plan, voices(0, -0.8, 0, 2));
    const auto many = blend_material(plan, voices(0, -0.8, 0, 200));
    CHECK(few.rules[0][0].pull > 0);
    CHECK(many.rules[0][0].pull < -1);
    CHECK(std::abs((many.rules[0][0].pull - many.rules[1][0].pull) - (before[0][0].pull - before[1][0].pull)) < 1e-9);
    CHECK_EQ(many.rules[0][1].pull, before[0][1].pull);
}

TEST_CASE("removing the guessed table shows how much it decides") {
    const auto r = analyze(known_plan({{1.2, 0.0}, {1.2, 0.0}}));
    const auto rules = std::ranges::find(r.ablations, "rules", &Ablation::id);
    CHECK(rules != r.ablations.end());
    CHECK(rules->netChange[0] < -0.3);
    CHECK(std::abs(rules->effectChange[1]) < 0.08);
}

TEST_CASE("moving many axes at once does not push everyone to the extremes") {
    const auto extreme = [](std::size_t axes) {
        auto plan = known_plan({std::vector<double>(axes, 0.0), std::vector<double>(axes, 0.0)});
        for (auto& row : plan.rules)
            for (auto& cell : row) cell.spread = 1.0;
        plan.policies[0].levels.assign(axes, 1.0);
        double count = 0;
        const auto panel = run_survey(plan, {}, {}, 2000, 2, 5);
        for (const auto& r : panel) count += r.answers[0].likert == 1 || r.answers[0].likert == 5 ? 1 : 0;
        return count / static_cast<double>(panel.size());
    };
    CHECK(extreme(6) <= extreme(2) + 0.02);
    CHECK(extreme(6) < 0.3);
}

TEST_CASE("personas move people, not the average") {
    auto plan = known_plan({{0.0, 0.0}, {0.0, 0.0}});
    plan.axes[0].stakes = {{"novelty", 1.0}};
    const auto r = analyze(plan, 7, [](SurveyInput& in) {
        const std::vector<double> flat(RESPONDENT_AXES.size(), 0.0);
        in.personas = {{"a", "求める人", "bundled", "1", flat, {{"novelty", 1.0, 1.0}}}, {"b", "求めない人", "bundled", "1", flat, {{"novelty", 0.0, 0.0}}}};
        in.material = voices(1, 0.5, 0.2, 5);
    });
    const auto of = [&](const char* id) { return *std::ranges::find(r.ablations, id, &Ablation::id); };
    CHECK(std::abs(of("personas").netChange[0]) < 0.12);
    CHECK(of("personas").answersChanged > 0.1);
    // 全員が同じ感想を持つなら、抜いても答えはほとんど変わらない (引き直しの揺れなら 3 割以上変わる)。
    CHECK(of("impressions").answersChanged < 0.03);
}

TEST_CASE("an optional change spares those who would not use it, without inventing users") {
    auto plan = known_plan({{1.6, 0.0}, {-1.6, 0.0}});
    const auto forced = analyze(plan);
    plan.policies[0].optional = 1.0;
    const auto optional = analyze(plan);
    CHECK(optional.policies[0].against.mid < forced.policies[0].against.mid - 0.2);
    // 影響を受けない人は「どちらでもない」の周りに散るので、賛成も少しは増える。反対の減り方よりは小さい。
    CHECK(optional.policies[0].support.mid - forced.policies[0].support.mid <
          0.6 * (forced.policies[0].against.mid - optional.policies[0].against.mid));
    CHECK(std::abs(optional.policies[0].diffusion.groups[5] - forced.policies[0].diffusion.groups[5]) < 0.02);
    CHECK(forced.policies[0].pattern == SupportPattern::polarized);
    CHECK(optional.policies[0].pattern == SupportPattern::tailwind || optional.policies[0].pattern == SupportPattern::mild ||
          optional.policies[0].pattern == SupportPattern::costly);
}

TEST_CASE("the reason given always points the same way as the answer") {
    auto plan = known_plan({{0.8, 0.8, 0.8, 0.8}, {1.6, 1.6, 1.6, 1.6}});
    plan.policies[0].levels = {0.5, 0.5, 0.5, 0.5};
    plan.policies[0].sideEffects = {{"投資が無駄になる", "", 0.6}};
    const auto r = analyze(plan);
    for (const auto& policy : r.policies)
        for (const auto& reason : policy.reasons)
            if (reason.side > 0) CHECK(reason.kind == ReasonKind::axis);
    for (const auto& person : r.panel)
        for (const auto& answer : person.answers) {
            if (answer.likert >= 4) CHECK(answer.top.amount >= 0);
            if (answer.likert <= 2) CHECK(answer.top.amount <= 0);
        }
}

TEST_CASE("one unhappy voice does not make everyone unhappy") {
    const auto plan = known_plan({{0.0, 0.0}, {0.0, 0.0}});
    const auto with = [&](std::vector<ImpressionTag> tags) {
        double sum = 0;
        const auto panel = run_survey(plan, {{}, std::move(tags)}, {}, 2000, 2, 9);
        for (const auto& r : panel) sum += r.traits[EXPERIENCE_AXIS];
        return sum / static_cast<double>(panel.size());
    };
    CHECK(std::abs(with(voices(0, 0, -1, 1)) - with({})) < 0.1);
    CHECK(with(voices(0, 0, -1, 200)) < -0.7);
}

TEST_CASE("a segment too small to measure is not given a direction") {
    for (std::uint64_t seed = 1; seed <= 6; ++seed) {
        auto plan = known_plan({{0.0, 0.0, 0.0, 0.0}, {0.0, 0.0, 0.0, 0.0}});
        plan.segments[0].share = 0.99;
        plan.segments[1].share = 0.01;
        const auto r = analyze(plan, seed);
        for (const auto& d : r.directions) CHECK(!clear_side(d.bySegment[1], d.segmentSignShare[1]));
    }
}

TEST_CASE("an axis already at the wanted end asks for nothing more") {
    auto plan = known_plan({{1.4, 0.0}, {1.2, 0.0}});
    plan.axes[0].statusQuo = 1;
    CHECK(analyze(plan).directions[0].verdict == Verdict::kept);
    plan.axes[0].statusQuo = -1;
    CHECK(analyze(plan).directions[0].verdict == Verdict::strong);
}

TEST_CASE("when every axis sits at an end the unwanted one is still told apart") {
    auto plan = known_plan({{1.2, -1.2, 0.0}, {1.2, -1.2, 0.0}});
    for (auto& axis : plan.axes) axis.statusQuo = -1;
    plan.policies.resize(1);
    plan.policies[0].levels = {1, -1, -1};
    const auto r = analyze(plan);
    CHECK(r.directions[0].effect.mid > 0.1);
    CHECK(r.directions[1].effect.mid < -0.1);
    // どの軸も片側にしか動けないので、変化への抵抗が軸の効果に少し混ざる (spec §5)。
    CHECK(std::abs(r.directions[2].effect.mid) < 0.09);
}

TEST_CASE("the shape shown never contradicts the chasm verdict") {
    for (std::uint64_t seed = 1; seed <= 12; ++seed) {
        SurveyRng rng(seed);
        auto plan = known_plan({{rng.uniform(-1, 1), rng.uniform(-1, 1)}, {rng.uniform(-1, 1), rng.uniform(-1, 1)}});
        for (auto& s : plan.segments) s.profile = flat_profile(rng.uniform(-1, 1), rng.uniform(-1, 1));
        for (const auto& p : analyze(plan, seed).policies)
            if (p.chasm == "no") CHECK(p.shape != DiffusionShape::chasm);
    }
}

TEST_CASE("the same seed gives the same answers and another seed does not") {
    const auto plan = known_plan({{0.8, -0.3}, {-0.2, 0.5}});
    const auto a = run_survey(plan, {}, {}, 50, 4, 42);
    const auto b = run_survey(plan, {}, {}, 50, 4, 42);
    const auto c = run_survey(plan, {}, {}, 50, 4, 43);
    bool same = true, other = true;
    for (std::size_t i = 0; i < a.size(); ++i) {
        same = same && a[i].preference == b[i].preference && a[i].answers[0].utility == b[i].answers[0].utility;
        other = other && a[i].answers[0].utility == c[i].answers[0].utility;
    }
    CHECK(same);
    CHECK(!other);
}

TEST_CASE("side effects reach only the segment they name") {
    auto plan = known_plan({{0.5, 0.0}, {0.5, 0.0}});
    plan.policies[0].sideEffects = {{"既存の投資が無駄になる", "s1", 1.8}};
    const auto r = analyze(plan);
    double hurt = 0, other = 0, n0 = 0, n1 = 0;
    for (const auto& person : r.panel) {
        if (person.segment == 1) { hurt += person.answers[0].likert <= 2 ? 1 : 0; ++n1; }
        else { other += person.answers[0].likert <= 2 ? 1 : 0; ++n0; }
    }
    CHECK(hurt / n1 > 0.8);
    CHECK(other / n0 < 0.4);
    CHECK(r.policies[0].strictNet <= r.policies[0].optimisticNet);
}

TEST_CASE("broken plans are refused") {
    auto plan = known_plan({{1, 0}, {0, 1}});
    CHECK(plan_problem(plan).empty());
    auto bad = plan;
    bad.rules.pop_back();
    CHECK(!plan_problem(bad).empty());
    bad = plan;
    bad.policies[0].levels[0] = std::nan("");
    CHECK(!plan_problem(bad).empty());
    bad = plan;
    bad.policies[0].sideEffects = {{"x", "nobody", 1}};
    CHECK(!plan_problem(bad).empty());
    bad = plan;
    for (auto& s : bad.segments) s.share = 0;
    CHECK(!plan_problem(bad).empty());
    CHECK_THROWS(run_survey(bad, {}, {}, 10, 2, 1));
    CHECK_THROWS(analyze(plan, 7, [](SurveyInput& in) { in.options.respondents = 1000000; }));
    CHECK_THROWS(analyze(plan, 7, [](SurveyInput& in) { in.material = voices(9, 1, 0, 1); }));

    bad = plan;
    bad.policies[0].sideEffects = {{"x", "", 0.5, "invalid_scope"}};
    CHECK(!plan_problem(bad).empty());

    bad = plan;
    for (int i = 0; i < MAX_MARKETS + 1; ++i) bad.markets.push_back({"m" + std::to_string(i), "M", 0.1, {}, {}});
    CHECK(!plan_problem(bad).empty());
}

TEST_CASE("goalEffect connects the goal axis to preferences and shows up in interactions") {
    auto plan = known_plan({{0.0, 0.0}, {0.0, 0.0}});
    plan.axes[0].goalEffect = 1.0;
    plan.segments[0].profile = {0, 0, 0, 0, 0.9, 0};   // 達成志向
    plan.segments[1].profile = {0, 0, 0, 0, -0.9, 0};  // 気楽さ志向
    const auto r = analyze(plan, 11);
    CHECK(r.directions[0].bySegment[0].mid > 0.05);
    CHECK(r.directions[0].bySegment[1].mid < -0.05);
    const auto it = std::ranges::find_if(r.multidim.interactions, [](const InteractionEntry& e) {
        return e.respondentAxisId == "goal" && e.policyAxisId == "x0";
    });
    CHECK(it != r.multidim.interactions.end());
    CHECK(it->effect > 0.15);
    CHECK(it->significant);
}

TEST_CASE("personal side effects are mitigated by optional while external ones persist") {
    auto plan = known_plan({{0.5, 0.0}, {0.5, 0.0}});
    plan.policies[0].optional = 1.0;
    plan.policies[0].sideEffects = {{"自己負担", "", 1.6, "personal"}};
    const auto personal = analyze(plan, 13);

    plan.policies[0].sideEffects = {{"全体の公平感が損なわれる", "", 1.6, "external"}};
    const auto external = analyze(plan, 13);

    CHECK(personal.policies[0].against.mid < external.policies[0].against.mid - 0.3);
    CHECK(personal.policies[0].support.mid > external.policies[0].support.mid + 0.15);
}

TEST_CASE("Histrio script and experience personas are composed across both axes") {
    auto plan = known_plan({{0.0, 0.0}, {0.0, 0.0}});
    plan.axes[0].stakes = {{"novelty", 1.0}};
    const std::vector<double> pos_shift{0.8, 0, 0, 0, 0, 0};
    const std::vector<double> neg_shift{-0.8, 0, 0, 0, 0, 0};
    const std::vector<double> flat(RESPONDENT_AXES.size(), 0.0);
    const std::vector<PersonaTrait> both{
        {"s_pos", "脚本+", "bundled", "1", pos_shift, {}},
        {"s_neg", "脚本-", "bundled", "1", neg_shift, {}},
        {"e_hi", "経験+", "bundled", "1", flat, {{"novelty", 1.0, 1.0}}},
        {"e_lo", "経験-", "bundled", "1", flat, {{"novelty", 0.0, 0.0}}},
    };
    const auto composed = run_survey(plan, {both, {}}, {}, 1000, 2, 17);
    const auto plain = run_survey(plan, {}, {}, 1000, 2, 17);
    const auto var_trait0 = [](const std::vector<Respondent>& p) {
        double s = 0, sq = 0;
        for (const auto& r : p) { s += r.traits[0]; sq += r.traits[0] * r.traits[0]; }
        const double m = s / static_cast<double>(p.size());
        return sq / static_cast<double>(p.size()) - m * m;
    };
    // 脚本シフトによる特性分散増と、経験関心による好み分化の両方が同時に効いている。
    CHECK(var_trait0(composed) > var_trait0(plain) + 0.05);
    double hi_pref = 0, lo_pref = 0, hi_n = 0, lo_n = 0;
    for (const auto& r : composed) {
        CHECK(r.scriptPersona.has_value());
        if (r.persona == 2) { hi_pref += r.preference[0]; ++hi_n; }
        if (r.persona == 3) { lo_pref += r.preference[0]; ++lo_n; }
    }
    CHECK(hi_n > 200 && lo_n > 200);
    CHECK(hi_pref / hi_n > lo_pref / lo_n + 0.4);
}

TEST_CASE("multi-market mode uses fixed per-market sizing and post-stratification weights") {
    auto plan = known_plan({{1.6, 0.0}, {-1.6, 0.0}});
    // JP (シェア 80%) は賛成派セグメント 0 が 9 割、NA (シェア 20%) は反対派セグメント 1 が 9 割。
    plan.markets = {
        {"jp", "日本", 0.8, {0.9, 0.1}, {}},
        {"na", "北米", 0.2, {0.1, 0.9}, {}},
    };
    SurveyInput in;
    in.plan = plan;
    in.options.seed = 21;
    in.options.replications = 20;  // 既定の単一市場人数 600/400 → 2 市場で 800/500 へ自動展開される
    const auto r = analyze_survey(in);

    CHECK_EQ(r.panel.size(), static_cast<std::size_t>(PER_MARKET_RESPONDENTS * 2));
    CHECK_EQ(r.byMarket.size(), 2u);
    CHECK_EQ(r.byMarket[0].respondents, PER_MARKET_RESPONDENTS);
    CHECK_EQ(r.byMarket[1].respondents, PER_MARKET_RESPONDENTS);
    CHECK(r.byMarket[0].policies[0].net.mid > 0.25);
    CHECK(r.byMarket[1].policies[0].net.mid < -0.25);
    CHECK(r.byMarket[1].policies[0].lean.hi < 0 && clear_side(r.byMarket[1].policies[0].lean, r.byMarket[1].policies[0].leanShare));
    // 均等抽出 (400 vs 400) でも市場シェア 80:20 の事後重みにより全体は賛成優勢になる。
    CHECK(r.policies[0].support.mid > r.policies[0].against.mid + 0.15);
}

TEST_CASE("multidim analysis discovers polarized clusters and explains variance with SVD") {
    const auto r = analyze(known_plan({{1.8, -1.2}, {-1.8, 1.2}}), 31);
    CHECK(r.multidim.pls.components >= 1);
    CHECK_EQ(r.multidim.pls.vip.size(), r.multidim.plsColumns.size());
    CHECK(r.multidim.clusters.size() >= 2u);
    CHECK(r.multidim.silhouette > 0.45);
    CHECK(r.multidim.factionSplitShare >= 0.7);
    CHECK(r.multidim.svdVariance[0] > 0.25);
    double share_sum = 0;
    for (const auto& c : r.multidim.clusters) share_sum += c.share;
    CHECK(std::abs(share_sum - 1.0) < 1e-6);
}

TEST_CASE("homogeneous population does not invent fake factions") {
    const auto same_dir = known_plan({{1.2, 0.0, 0.0, 0.0, 0.0}, {1.2, 0.0, 0.0, 0.0, 0.0}});
    const auto neutral = known_plan({{0.0, 0.0, 0.0, 0.0, 0.0}, {0.0, 0.0, 0.0, 0.0, 0.0}});
    int fake_same = 0, fake_neutral = 0;
    for (std::uint64_t seed = 1; seed <= 10; ++seed) {
        const auto p1 = run_survey(same_dir, {}, {}, SINGLE_MARKET_RESPONDENTS, 6, seed);
        if (analyze_multidim(same_dir, p1, seed).clusters.size() > 1u) ++fake_same;
        const auto p2 = run_survey(neutral, {}, {}, SINGLE_MARKET_RESPONDENTS, 6, 100 + seed);
        if (analyze_multidim(neutral, p2, 100 + seed).clusters.size() > 1u) ++fake_neutral;
    }
    CHECK_EQ(fake_same, 0);
    CHECK(fake_neutral <= 1);
}

TEST_CASE("single-axis split is detected even with 5 axes, 5 segments, and 4 policies") {
    Plan plan;
    plan.topic = "5軸1軸割れテスト";
    for (int a = 0; a < 5; ++a)
        plan.axes.push_back({"x" + std::to_string(a), "軸" + std::to_string(a), "低", "高", 0.0, "", {}, 0.0});
    plan.policies = {
        {"p0", "案0", {1.0, 0.0, 0.0, 0.0, 0.0}, {}, 0.0, {}},
        {"p1", "案1", {-1.0, 0.0, 0.0, 0.0, 0.0}, {}, 0.0, {}},
        {"p2", "案2", {0.5, 0.5, 0.0, 0.0, 0.0}, {}, 0.0, {}},
        {"p3", "案3", {0.0, 0.0, 0.5, -0.5, 0.0}, {}, 0.0, {}},
    };
    // 5 層: 2 層が軸 0 = +1.4、3 層が軸 0 = -1.4、残り 4 軸は 0 (spread = 0.6)。
    for (int s = 0; s < 5; ++s) {
        plan.segments.push_back({"s" + std::to_string(s), "層" + std::to_string(s), 0.2, flat_profile()});
        std::vector<RuleCell> row(5, RuleCell{0.0, 0.6, "learned"});
        row[0].pull = s < 2 ? 1.4 : -1.4;
        plan.rules.push_back(std::move(row));
    }
    int detected = 0;
    for (std::uint64_t seed = 1; seed <= 10; ++seed) {
        const auto panel = run_survey(plan, {}, {}, SINGLE_MARKET_RESPONDENTS, 6, seed);
        const auto md = analyze_multidim(plan, panel, seed);
        if (md.clusters.size() == 2u) ++detected;
    }
    CHECK(detected >= 9);
}

TEST_CASE("three distinct factions are preserved across 4 and 8 axes without collapsing to 2") {
    const auto run_three_factions = [](int num_axes) {
        Plan plan;
        plan.topic = "3派閥テスト";
        for (int a = 0; a < num_axes; ++a)
            plan.axes.push_back({"x" + std::to_string(a), "軸" + std::to_string(a), "低", "高", 0.0, "", {}, 0.0});
        std::vector<double> l0(static_cast<std::size_t>(num_axes), 0.0), l1 = l0, l2 = l0;
        l0[0] = 1.0;
        l1[1] = 1.0;
        l2[0] = -1.0;
        l2[1] = -1.0;
        plan.policies = {{"p0", "案0", l0, {}, 0.0, {}}, {"p1", "案1", l1, {}, 0.0, {}}, {"p2", "案2", l2, {}, 0.0, {}}};
        const std::vector<std::pair<double, double>> centers{{1.8, 0.0}, {-0.9, 1.6}, {-0.9, -1.6}};
        for (int s = 0; s < 3; ++s) {
            plan.segments.push_back({"s" + std::to_string(s), "層" + std::to_string(s), 1.0 / 3.0, flat_profile()});
            std::vector<RuleCell> row(static_cast<std::size_t>(num_axes), RuleCell{0.0, 0.6, "learned"});
            row[0].pull = centers[static_cast<std::size_t>(s)].first;
            row[1].pull = centers[static_cast<std::size_t>(s)].second;
            plan.rules.push_back(std::move(row));
        }
        int exact_three = 0;
        for (std::uint64_t seed = 1; seed <= 10; ++seed) {
            const auto panel = run_survey(plan, {}, {}, SINGLE_MARKET_RESPONDENTS, 6, seed);
            const auto md = analyze_multidim(plan, panel, seed);
            if (md.clusters.size() == 3u) ++exact_three;
        }
        return exact_three;
    };
    CHECK(run_three_factions(4) >= 9);
    CHECK(run_three_factions(8) >= 9);
}

TEST_CASE("null interaction scenarios rarely report significant interactions") {
    const auto plan = known_plan({{0.0, 0.0}, {0.0, 0.0}});
    int false_positive_runs = 0;
    for (std::uint64_t seed = 1; seed <= 40; ++seed) {
        const auto panel = run_survey(plan, {}, {}, SINGLE_MARKET_RESPONDENTS, 6, seed);
        const auto inter = compute_interaction_matrix(plan, panel);
        const bool any_sig = std::ranges::any_of(inter, [](const InteractionEntry& e) { return e.significant; });
        if (any_sig) ++false_positive_runs;
    }
    CHECK(false_positive_runs <= 3);  // 40 通り中 5% 水準以内 (旧実装は 29/40 だった)
}

namespace {
/** 行動の層は既定で切ってある (実際の数字と照合していない実験用)。入れた計算はこの切り替えで作る。 */
void with_behavior(SurveyInput& in) { in.options.model.behavioralModel = true; }
} // namespace

TEST_CASE("the behavioral layer is off unless asked for, and then triggers on a policy change nothing") {
    auto plan = known_plan({{0.6, 0.0}, {0.6, 0.0}});
    const auto plain = analyze(plan, 100);
    plan.policies[0].behavioral = {"opt_out", 0.9, 0.9, 0.9, 0.0, -0.9};
    const auto triggered = analyze(plan, 100);
    CHECK(!plain.behavioralModel && plain.symmetricSideEffects);
    CHECK_EQ(triggered.policies[0].support.mid, plain.policies[0].support.mid);
    CHECK_EQ(triggered.policies[0].against.mid, plain.policies[0].against.mid);
    CHECK_EQ(triggered.policies[0].reach.mid, plain.policies[0].reach.mid);
    CHECK_EQ(triggered.policies[0].behavioralGap.mid, 0.0);
    CHECK_EQ(triggered.policies[0].biasBreakdown.total(), 0.0);
    CHECK(std::ranges::none_of(triggered.ablations, [](const Ablation& a) { return a.id == "behavioral_bias"; }));
    // 入れると動き、抜いたときの動きが「決めているもの」に出る。
    const auto on = analyze(plan, 100, with_behavior);
    CHECK(on.behavioralModel);
    CHECK(on.policies[0].behavioralGap.mid < -0.05);
    CHECK(std::ranges::any_of(on.ablations, [](const Ablation& a) { return a.id == "behavioral_bias"; }));
}

TEST_CASE("v2.2 behavioral economics: loss aversion hurts losers without penalizing pure winners") {
    // 全員が望む純粋改善では非合理ズレが小さく、賛否が真っ二つに割れる案では損失回避により負方向へズレる。
    const auto pure_win = analyze(known_plan({{1.4, 0.0}, {1.4, 0.0}}), 101, with_behavior);
    const auto split_plan = analyze(known_plan({{1.4, 0.0}, {-1.4, 0.0}}), 101, with_behavior);
    CHECK(pure_win.policies[0].support.mid > pure_win.policies[0].against.mid + 0.35);
    CHECK(std::abs(pure_win.policies[0].behavioralGap.mid) < 0.12);
    CHECK(split_plan.policies[0].behavioralGap.mid < -0.05);
    CHECK(split_plan.policies[0].biasBreakdown.lossAversion < -0.05);
}

TEST_CASE("v2.2 behavioral economics: sunk cost, inequity, present bias, and opt-in vs opt-out defaults") {
    // 1. サンクコスト: 古参層 (attachment +0.8, involvement +0.8) が新規層 (-0.6, -0.6) より強く反発する。
    auto sunk_plan = known_plan({{0.4, 0.0}, {0.4, 0.0}});
    sunk_plan.segments[0].profile = {0.0, 0.0, 0.8, 0.8, 0.5, 0.0};
    sunk_plan.segments[1].profile = {0.2, 0.0, -0.6, -0.6, -0.3, 0.0};
    sunk_plan.policies[0].behavioral.sunkCostThreat = 0.9;
    const auto sunk_r = analyze(sunk_plan, 102, with_behavior);
    CHECK(sunk_r.policies[0].biasBreakdown.sunkCost < -0.15);
    CHECK(sunk_r.policies[0].netBySegment[0].mid < sunk_r.policies[0].netBySegment[1].mid - 0.15);

    // 2. Fehr-Schmidt 不公平回避: 新規だけが大きく得をして既存層は変化ゼロの施策で既存層が反発する。
    auto eq_plan = known_plan({{0.0, 0.0}, {1.8, 0.0}});
    eq_plan.segments[0].profile = {0.0, 0.7, 0.5, 0.6, 0.6, 0.0};
    eq_plan.policies[0].behavioral.inequityTrigger = 0.9;
    const auto eq_r = analyze(eq_plan, 103, with_behavior);
    CHECK(eq_r.policies[0].biasBreakdown.inequity < -0.10);
    CHECK(eq_r.policies[0].netBySegment[0].mid < -0.10);

    // 3. 現在バイアス: 便益が遅延する施策では長期定着 (longTermNet) > 短期表明 (net)。
    auto pb_plan = known_plan({{1.4, 0.0}, {1.4, 0.0}});
    pb_plan.policies[0].behavioral.delayedBenefit = 0.9;
    const auto pb_r = analyze(pb_plan, 104, with_behavior);
    CHECK(pb_r.policies[0].biasBreakdown.presentBias < -0.05);
    CHECK(pb_r.policies[0].longTermNet.mid > (pb_r.policies[0].support.mid - pb_r.policies[0].against.mid) + 0.05);

    // 4. デフォルト効果 (Johnson & Goldstein 2003): 同じ任意施策でも opt-out は opt-in より普及率が高く、高愛着層の反対も増える。
    auto def_plan = known_plan({{1.0, 0.0}, {-1.0, 0.0}});
    def_plan.segments[1].profile = {-0.2, 0.2, 0.8, 0.5, 0.4, 0.0};
    def_plan.policies[0].optional = 1.0;
    def_plan.policies[0].behavioral.defaultMode = "opt_in";
    const auto opt_in_r = analyze(def_plan, 105, with_behavior);
    def_plan.policies[0].behavioral.defaultMode = "opt_out";
    const auto opt_out_r = analyze(def_plan, 105, with_behavior);
    CHECK(opt_out_r.policies[0].reach.mid > opt_in_r.policies[0].reach.mid + 0.15);
    CHECK(opt_out_r.policies[0].against.mid > opt_in_r.policies[0].against.mid + 0.05);
}

TEST_CASE("a limited view gives each person only what they saw, with the same formula") {
    // 軸 0 は全員が望み、軸 1 は全員が嫌う。両方を動かす案は、全部読んだ人には差し引きゼロに近い。
    auto plan = known_plan({{1.4, -1.4}, {1.4, -1.4}});
    plan.policies[0].levels = {1.0, 1.0};
    ModelParams model;
    const auto everyone_reads = run_survey(plan, {}, model, 2000, 2, 11);
    model.view.enabled = true;
    model.view.stateFill = 0;
    const auto limited = run_survey(plan, {}, model, 2000, 2, 11);

    std::array<double, 3> count{}, neutral{};
    for (std::size_t i = 0; i < limited.size(); ++i) {
        const auto& r = limited[i];
        // 読む深さのほかは同じ人。仮の案への答え (方向の強さの材料) は変えない。
        CHECK(r.traits == everyone_reads[i].traits);
        CHECK(r.preference == everyone_reads[i].preference);
        CHECK_EQ(r.answers[2].likert, everyone_reads[i].answers[2].likert);
        CHECK(!r.answers[2].focus);
        const auto level = static_cast<std::size_t>(r.view);
        count[level] += 1;
        neutral[level] += r.answers[0].likert == 3 ? 1 : 0;
        if (r.view == ViewLevel::none) {
            CHECK_EQ(r.answers[0].likert, 3);  // 気分で埋めなければ、読んでいない人は「どちらでもない」
            CHECK(!r.answers[0].focus);
        } else if (r.view == ViewLevel::full) {
            CHECK_EQ(r.answers[0].likert, everyone_reads[i].answers[0].likert);
        } else {
            CHECK(r.answers[0].focus && r.answers[0].focus->kind == ReasonKind::axis);
            CHECK(r.answers[0].levels == plan.policies[0].levels);  // 行列には施策そのものを残す
        }
    }
    const double n = static_cast<double>(limited.size());
    CHECK(std::abs(count[0] / n - 0.30) < 0.05);
    CHECK(std::abs(count[2] / n - 0.25) < 0.05);
    // 1 点だけ読んだ人は、見た点によって賛成と反対に割れる。全部読んだ人より「どちらでもない」が少ない。
    CHECK(neutral[1] / count[1] < neutral[2] / count[2] - 0.15);

    // 読む人を多く置くと、少ない場合に読んでいた人は読んだまま (同じ人が同じ点を見る)。
    model.view.fullShare = 0.40;
    model.view.noneShare = 0.15;
    const auto more = run_survey(plan, {}, model, 2000, 2, 11);
    for (std::size_t i = 0; i < limited.size(); ++i) {
        CHECK(static_cast<int>(more[i].view) >= static_cast<int>(limited[i].view));
        if (more[i].view == ViewLevel::glance && limited[i].view == ViewLevel::glance)
            CHECK_EQ(more[i].answers[0].focus->index, limited[i].answers[0].focus->index);
    }
}

TEST_CASE("someone who reads it all still holds only a few points in mind") {
    // 6 つの軸を全部動かす施策。頭に置けるのは 3〜5 点 (作業記憶の容量) なので、全部読んだ人でも一部しか足し引きしない。
    auto plan = known_plan({{1.0, -0.8, 0.6, -0.4, 0.2, -0.1}, {0.5, 0.9, -0.7, 0.3, -0.2, 0.1}});
    plan.policies[0].levels = {1, 1, 1, 1, 1, 1};
    plan.policies[1].levels = {1, 1, 1, 0, 0, 0};  // 3 点なら、だれの頭にも収まる
    ModelParams model;
    const auto everyone_reads = run_survey(plan, {}, model, 2000, 2, 13);
    model.view.enabled = true;
    const auto limited = run_survey(plan, {}, model, 2000, 2, 13);

    std::array<int, 6> capacity{};
    int full = 0;
    for (std::size_t i = 0; i < limited.size(); ++i) {
        const auto& r = limited[i];
        CHECK(r.capacity >= 3 && r.capacity <= 5);
        if (r.capacity < 3 || r.capacity > 5) continue;
        capacity[static_cast<std::size_t>(r.capacity)] += 1;
        if (r.view != ViewLevel::full) continue;
        full += 1;
        CHECK(r.answers[0].held.has_value());
        CHECK_EQ(r.answers[0].held.value_or(0), static_cast<std::size_t>(r.capacity));
        CHECK(!r.answers[0].focus);
        CHECK(r.answers[0].levels == plan.policies[0].levels);
        // 収まる施策は、全員が読む計算と同じ答え。
        CHECK(!r.answers[1].held);
        CHECK_EQ(r.answers[1].likert, everyone_reads[i].answers[1].likert);
    }
    CHECK(full > 300);
    const double n = static_cast<double>(limited.size());
    CHECK(std::abs(capacity[3] / n - 0.25) < 0.04);
    CHECK(std::abs(capacity[4] / n - 0.50) < 0.04);
    CHECK(std::abs(capacity[5] / n - 0.25) < 0.04);

    // 容量を広げれば、全部読んだ人は全員が読む計算と同じ答えに戻る。
    model.view.capacityMin = model.view.capacityMax = 6;
    const auto roomy = run_survey(plan, {}, model, 2000, 2, 13);
    for (std::size_t i = 0; i < roomy.size(); ++i)
        if (roomy[i].view == ViewLevel::full) CHECK_EQ(roomy[i].answers[0].likert, everyone_reads[i].answers[0].likert);
}

TEST_CASE("what is not seen is filled in by the mood of the moment, and only for those who did not read it all") {
    const auto plan = known_plan({{0.0, 0.0}, {0.0, 0.0}});
    ModelParams model;
    model.view.enabled = true;
    model.view.stateFill = 1.0;
    const auto panel = run_survey(plan, {}, model, 2000, 0, 12);
    int leaning = 0;
    for (const auto& r : panel) {
        if (r.view != ViewLevel::none) continue;
        const int side = r.answers[0].likert >= 4 ? 1 : r.answers[0].likert <= 2 ? -1 : 0;
        if (side == 0) continue;
        ++leaning;
        // 中身を読んでいない人の賛否は、直近の体験の向きと同じ。理由も気分になる。
        CHECK(side * r.traits[EXPERIENCE_AXIS] > 0);
        CHECK(r.answers[0].top.kind == ReasonKind::mood);
    }
    CHECK(leaning > 20);
}

TEST_CASE("the cost of change counts only what was seen, once, and still grows with attachment") {
    // 個人差と揺れを消し、軸の好みを 0 にすると、効用は変化の手間だけになる。軸 2 本を両方 1 動かす施策。
    const auto person = [](double attachment, double none, double full) {
        auto plan = known_plan({{0.0, 0.0}, {0.0, 0.0}});
        plan.policies[0].levels = {1.0, 1.0};
        for (auto& segment : plan.segments) segment.profile = flat_profile(0, 0, attachment);
        for (auto& row : plan.rules)
            for (auto& cell : row) cell.spread = 0;
        ModelParams model;
        model.traitNoise = model.responseNoise = 0;
        model.view.enabled = none >= 0;
        if (model.view.enabled) {
            model.view.noneShare = none;
            model.view.fullShare = full;
        }
        return run_survey(plan, {}, model, 2, 0, 107)[0];
    };
    const auto near = [](double got, double want) { return std::abs(got - want) < 1e-9; };
    for (const double attachment : {-0.8, 0.8}) {
        const double cost = -0.35 * ModelParams{}.changeCost * (1.0 + attachment);
        CHECK(near(person(attachment, -1, 0).answers[0].utility, cost));  // 限られた見え方を切った計算
        const auto full = person(attachment, 0, 1), glance = person(attachment, 0, 0), none = person(attachment, 1, 0);
        CHECK(full.view == ViewLevel::full && glance.view == ViewLevel::glance && none.view == ViewLevel::none);
        CHECK(near(full.answers[0].utility, cost));            // 全部読んだ人は、切った計算と同じ
        CHECK(near(glance.answers[0].utility, cost * 0.5));    // 2 点のうち 1 点を見た人は、その 1 点分だけ
        CHECK(near(none.answers[0].utility, 0.0));             // 読んでいない人は、変わると知らないので手間も無い
    }
}

TEST_CASE("the what-if on reading depth leaves the main result alone and reports the difference") {
    // 全員が望む変更。読んでいない人が「どちらでもない」に回るので、賛成 - 反対 は下がる。
    const auto plan = known_plan({{1.4, 0.0}, {1.4, 0.0}});
    const auto r = analyze(plan, 110);
    CHECK(r.limitedView.has_value());
    const auto& view = *r.limitedView;
    CHECK(std::abs(view.noneShare + view.glanceShare + view.fullShare - 1.0) < 1e-9);
    CHECK(view.answersChanged > 0.1);
    CHECK(view.policies[0].netChange.mid < -0.10);
    CHECK(view.policies[0].neutralChange > 0.10);
    CHECK(view.policies[0].netChange.lo <= view.policies[0].netChange.mid && view.policies[0].netChange.mid <= view.policies[0].netChange.hi);
    CHECK(view.policies[0].netChange.hi < 0);  // 読む人を多く置いても、向きは同じ
    CHECK(view.policies[0].focus && view.policies[0].focus->kind == ReasonKind::axis && view.policies[0].focus->index == 0);
    CHECK_EQ(view.policies[0].rank, 1);
    CHECK(std::ranges::none_of(r.ablations, [](const Ablation& a) { return a.id == "limited_view"; }));

    // 本番を限られた見え方で計算したときは、試算の節を出さず、全員が読んだ場合との差を「決めているもの」に出す。
    const auto limited = analyze(plan, 110, [](SurveyInput& in) { in.options.model.view.enabled = true; });
    CHECK(!limited.limitedView);
    CHECK(std::ranges::any_of(limited.ablations, [](const Ablation& a) { return a.id == "limited_view"; }));
    CHECK(limited.policies[0].support.mid < r.policies[0].support.mid - 0.10);
}

// 作った案の中での性質。実際の投票・調査で反対寄りが消えたことは、ここでは確かめていない。
TEST_CASE("symmetric side effects no longer sink a widely wanted change under one mild concern") {
    auto plan = known_plan({{1.1, 0.9}, {0.9, 0.8}});
    plan.policies[0].levels = {1.0, 1.0};
    plan.policies[0].sideEffects = {{"軽微な懸念", "", 0.6, "external"}};
    const auto legacy = analyze(plan, 106, [](SurveyInput& in) {
        in.options.model.symmetricSideEffects = false;
        in.options.model.behavioralModel = false;
    });
    const auto v22 = analyze(plan, 106);
    const double legacy_net = legacy.policies[0].support.mid - legacy.policies[0].against.mid;
    const double v22_net = v22.policies[0].support.mid - v22.policies[0].against.mid;
    CHECK(v22_net > legacy_net + 0.20);
    CHECK(v22_net > 0.25);
}

TEST_CASE("attachment to how things are makes a change cost more, by exactly the documented amount") {
    // 個人差と揺れを消し、軸の好みを 0 にすると、効用は変化の手間だけになる (軸 2 本のうち 1 本を 1 動かす → 平均の変化量 0.5)。
    const auto utility = [](double attachment, bool symmetric, bool behavioral) {
        auto plan = known_plan({{0.0, 0.0}, {0.0, 0.0}});
        for (auto& segment : plan.segments) segment.profile = flat_profile(0, 0, attachment);
        for (auto& row : plan.rules)
            for (auto& cell : row) cell.spread = 0;
        ModelParams model;
        model.traitNoise = model.responseNoise = 0;
        model.symmetricSideEffects = symmetric;
        model.behavioralModel = behavioral;
        return run_survey(plan, {}, model, 2, 0, 107)[0].answers[0];
    };
    const double unit = ModelParams{}.changeCost * 0.5;
    const auto near = [](double got, double want) { return std::abs(got - want) < 1e-9; };
    // 既定の設定: 0.35 × (1 + 愛着)。
    CHECK(near(utility(0.8, true, false).utility, -0.35 * 1.8 * unit));
    CHECK(near(utility(-0.8, true, false).utility, -0.35 * 0.2 * unit));
    // v2.1 の計算: 1 + 愛着 をそのまま。
    CHECK(near(utility(0.8, false, false).utility, -1.8 * unit));
    // 行動の層: 変化を嫌う人の合計は 0.35 + 0.45 × 愛着。基準の側は、層を切った計算と同じ。
    CHECK(near(utility(0.8, true, true).utility, -(0.35 + 0.45 * 0.8) * unit));
    CHECK(near(utility(0.8, true, true).rationalUtility, utility(0.8, true, false).utility));
    CHECK(near(utility(-0.8, true, true).utility, utility(-0.8, true, false).utility));
}

TEST_CASE("the whole answer moves with attachment under the default settings") {
    const auto net_with = [](double attachment) {
        auto p = known_plan({{0.7, 0.0}, {0.7, 0.0}});
        for (auto& s : p.segments) s.profile = flat_profile(0, 0, attachment);
        const auto x = analyze(p, 107);
        CHECK(x.symmetricSideEffects && !x.behavioralModel);
        return x.policies[0].support.mid - x.policies[0].against.mid;
    };
    CHECK(net_with(0.8) < net_with(-0.8) - 0.04);
}

TEST_CASE("equally attached people get no inequity penalty from the cost of change alone") {
    // 不公平感の基準 (層の平均) と個人の効用が、同じ変化の手間を数えていること。
    // 層に差が無いので、愛着を変えても、不公平感の大きさは個人のばらつきの分から離れない。
    const auto inequity_with = [](double attachment) {
        auto p = known_plan({{0.7, 0.0}, {0.7, 0.0}});
        for (auto& s : p.segments) s.profile = flat_profile(0, 0, attachment);
        p.policies[0].behavioral.inequityTrigger = 0.9;
        return analyze(p, 108, with_behavior).policies[0].biasBreakdown.inequity;
    };
    CHECK(std::abs(inequity_with(0.8) - inequity_with(-0.8)) < 0.01);
}

DI_TEST_MAIN()
