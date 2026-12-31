// 二段階の評価を「全員 初見のみ」「全員 深く分析」と比べる (spec/feature/opinion-survey/TWO-STAGE.md §7)。
//   cmake --build build --target discutere-engagement-conditions && build/bin/discutere-engagement-conditions [組の数]
// 資料は seed から作る。基準も同じ計算の「全員 深く分析」なので、実際の遊び手に近いかは分からない。
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <optional>
#include <string>
#include <vector>

#include "base/env.hpp"
#include "opinion_survey/engagement.hpp"
#include "opinion_survey/personas.hpp"
#include "opinion_survey/rng.hpp"

using namespace di::opinion_survey;

namespace {

/** good が高いほど、良くなる論点が増える。 */
Claim random_claim(SurveyRng& rng, const std::vector<PersonaConcern>& concerns, double good, bool severe) {
    Claim claim;
    claim.concern = concerns[rng.index(concerns.size())].id;
    claim.direction = rng.unit() < 0.5 + 0.45 * good ? 1 : -1;
    claim.strength = rng.uniform(0.3, 0.9);
    if (severe && claim.direction < 0 && rng.unit() < 0.15)
        claim.severity = std::vector{Severity::exclusion, Severity::uncontrollable, Severity::betrayal}[rng.index(3)];
    return claim;
}

/** rho は、初見の良し悪しが中身の良し悪しをどれだけ映すか (0 = 無関係, 1 = そのまま)。 */
Candidate random_candidate(SurveyRng& rng, const std::vector<PersonaConcern>& concerns, const std::string& id, double rho) {
    const double inside = rng.uniform(-1, 1), other = rng.uniform(-1, 1);
    const double outside = rho * inside + (1 - rho) * other;
    Candidate out;
    out.id = out.label = id;
    out.card.observations = {{"", "visual", "", false}, {"", "visual", "", true}};
    const auto claims = 3 + rng.index(4);
    for (std::size_t i = 0; i < claims; ++i) out.card.claims.push_back({random_claim(rng, concerns, outside, false), rng.index(2)});
    for (auto& look : out.card.look)
        if (rng.unit() < 0.75) look = rng.uniform(-1, 1);
    out.card.novelty = rng.uniform(-1, 1);
    const auto events = 5 + rng.index(6);
    for (std::size_t i = 0; i < events; ++i) {
        GameEvent event;
        event.phase = i == 0 ? Phase::core : PHASES[rng.index(PHASES.size())];
        event.repeats = rng.unit() < (event.phase == Phase::core ? 0.8 : 0.2);
        const auto count = 1 + rng.index(3);
        for (std::size_t c = 0; c < count; ++c) event.claims.push_back(random_claim(rng, concerns, inside, true));
        out.reading.events.push_back(std::move(event));
    }
    std::ranges::stable_sort(out.reading.events, {}, [](const GameEvent& e) { return static_cast<int>(e.phase); });
    return out;
}

/** 全員を深く分析したときの向きに対する、ある決め方の成績。 */
struct Score {
    int clear = 0, right = 0, wrong = 0, silent = 0;
    double off = 0;
    int offCount = 0;
    void add(Lean truth, double truth_net, std::optional<Lean> lean, std::optional<double> net) {
        if (net) {
            off += std::abs(*net - truth_net);
            ++offCount;
        }
        if (truth == Lean::unclear) return;
        ++clear;
        if (!lean || *lean == Lean::unclear) ++silent;
        else ++(*lean == truth ? right : wrong);
    }
    void print(const char* name) const {
        std::printf("  %-34s 当たり %5.1f%%  逆 %5.1f%%  言えない %5.1f%%", name, 100.0 * right / clear, 100.0 * wrong / clear, 100.0 * silent / clear);
        if (offCount) std::printf("  差のずれ %5.1fpt", 100 * off / offCount);
        std::printf("\n");
    }
};

struct Total {
    Score first, two, no_audit, fans;
    std::size_t keen = 0, missed = 0, missed_first = 0, deep = 0, people = 0, pairs_two = 0, pairs_full = 0;
    double ms_two = 0, ms_full = 0;
    int runs = 0;

    void print(const std::string& name) const {
        std::printf("%s: %d 組 (うち全員を深く分析して向きがはっきりした組 %d)\n", name.c_str(), runs, two.clear);
        first.print("全員 初見のみ");
        two.print("二段階");
        no_audit.print("二段階 (抜き取りなし)");
        fans.print("候補ごとのファンの平均点");
        std::printf("  強く好む人の取りこぼし: 二段階 %.1f%%、初見のみ %.1f%% (全 %zu 人)\n", 100.0 * static_cast<double>(missed) / static_cast<double>(keen),
                    100.0 * static_cast<double>(missed_first) / static_cast<double>(keen), keen);
        std::printf("  深く分析した人 %.1f%%、経験エンジンに聞いた組 %.0f / %.0f、計算 %.2f / %.2f ミリ秒 (二段階 / 全員)\n",
                    100.0 * static_cast<double>(deep) / static_cast<double>(people), static_cast<double>(pairs_two) / runs,
                    static_cast<double>(pairs_full) / runs, ms_two / runs, ms_full / runs);
    }
};

template <class Fn>
auto timed(double& ms, Fn&& fn) {
    const auto start = std::chrono::steady_clock::now();
    auto out = fn();
    ms += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    return out;
}

} // namespace

int main(int argc, char** argv) {
    const int runs = argc > 1 ? std::atoi(argv[1]) : 200;
    const auto root = di::env::get("DI_REPO_ROOT").value_or(".");
    const auto panel = build_panel(load_personas(di::integrations::HistrioClient(""), root).traits, 20261231);
    const auto evaluate = local_evaluator(panel.experiences);
    Total all;
    for (const double rho : {0.0, 0.5, 0.9}) {
        Total total;
        for (int r = 0; r < runs; ++r) {
            SurveyRng rng(static_cast<std::uint64_t>(r) * 1000 + static_cast<std::uint64_t>(rho * 10));
            const auto& concerns = panel.experiences.front().concerns;
            const std::vector<Candidate> pair{random_candidate(rng, concerns, "a", rho), random_candidate(rng, concerns, "b", rho)};
            EngagementOptions options;
            options.seed = rng.next();
            auto blind = options;
            blind.rule.auditRate = 0;
            blind.rule.auditMin = 0;
            double ms_two = 0, ms_full = 0;
            const auto full = timed(ms_full, [&] { return analyze_engagement(panel, pair, evaluate, options, EngagementMode::all_deep); });
            const auto two = timed(ms_two, [&] { return analyze_engagement(panel, pair, evaluate, options, EngagementMode::two_stage); });
            const auto no_audit = analyze_engagement(panel, pair, evaluate, blind, EngagementMode::two_stage);
            const auto rows = compare_conditions(panel, pair, evaluate, options);
            const auto& truth = full.deepPairs.at(0);
            const auto lean_of = [](const EngagementResult& e) { return e.deepPairs.empty() ? std::nullopt : std::optional(e.deepPairs[0].lean); };
            const auto net_of = [](const EngagementResult& e) { return e.deepPairs.empty() ? std::nullopt : std::optional(e.deepPairs[0].net.mid); };
            std::optional<Lean> fans;
            if (const auto &a = two.candidates[0].deepOfKeen, &b = two.candidates[1].deepOfKeen; a && b) {
                const double gap = b->mean - a->mean;
                fans = std::abs(gap) <= options.params.tieMargin ? Lean::unclear : gap > 0 ? Lean::support : Lean::against;
            }
            for (auto* t : {&total, &all}) {
                t->first.add(truth.lean, truth.net.mid, full.firstPairs.at(0).lean, full.firstPairs.at(0).net.mid);
                t->two.add(truth.lean, truth.net.mid, lean_of(two), net_of(two));
                t->no_audit.add(truth.lean, truth.net.mid, lean_of(no_audit), net_of(no_audit));
                t->fans.add(truth.lean, truth.net.mid, fans, std::nullopt);
                t->keen += rows[2].keen;
                t->missed += rows[2].missedKeen;
                t->missed_first += rows[0].missedKeen;
                t->deep += two.cost.deepPeople;
                t->people += two.cost.people;
                t->pairs_two += two.cost.pairs();
                t->pairs_full += full.cost.pairs();
                t->ms_two += ms_two;
                t->ms_full += ms_full;
                ++t->runs;
            }
        }
        total.print("初見と中身の結びつき " + std::to_string(rho).substr(0, 3));
    }
    all.print("全部");
    return 0;
}
