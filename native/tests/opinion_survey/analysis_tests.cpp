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
}

DI_TEST_MAIN()
