#include "opinion_survey/engagement.hpp"

#include <algorithm>
#include <cmath>
#include <numeric>
#include <set>
#include <stdexcept>
#include <utility>

#include "opinion_survey/respondent_axes.hpp"
#include "opinion_survey/rng.hpp"
#include "opinion_survey/trend.hpp"

namespace di::opinion_survey {
namespace {

struct PhaseName {
    Phase phase;
    std::string_view id;
    std::string_view label;
};
constexpr std::array<PhaseName, PHASES.size()> kPhaseNames{{
    {Phase::onboarding, "onboarding", "始めたばかり"},
    {Phase::core, "core", "中核の遊び"},
    {Phase::progress, "progress", "進行・成長"},
    {Phase::challenge, "challenge", "難所"},
    {Phase::failure, "failure", "失敗したとき"},
    {Phase::retry, "retry", "再挑戦"},
    {Phase::reward, "reward", "報酬"},
    {Phase::economy, "economy", "お金と手間"},
    {Phase::social, "social", "ほかの人との関わり"},
    {Phase::revisit, "revisit", "また戻る理由"},
}};

/** ID と seed だけから決まる値。同じ人は、パネルの並びが変わっても同じになる。 */
std::uint64_t person_seed(std::string_view id, std::uint64_t seed) {
    std::uint64_t hash = 14695981039346656037ull;
    for (const char c : id) hash = (hash ^ static_cast<unsigned char>(c)) * 1099511628211ull;
    return hash ^ (seed * 0x9E3779B97F4A7C15ull);
}

double to_score(double raw, double gain) { return 50 * (1 + std::tanh(gain * raw)); }

/** 揺らす回数。型 48 個を入れ替えるだけなので軽い。 */
constexpr int kBootstrap = 400;

struct Tally {
    double a = 0, tie = 0, b = 0, sum_a = 0, sum_b = 0, total = 0;
    void add(const PairScore& s, double margin, double times = 1) {
        const double w = s.weight * times;
        const double diff = s.b - s.a;
        (std::abs(diff) <= margin ? tie : diff > 0 ? b : a) += w;
        sum_a += w * s.a;
        sum_b += w * s.b;
        total += w;
    }
};

ScoreSummary summarize(const std::vector<std::pair<double, double>>& scores, double strong_at) {
    ScoreSummary out;
    double total = 0;
    for (const auto& [score, weight] : scores) {
        out.mean += score * weight;
        if (score >= strong_at) out.strongShare += weight;
        out.bands[std::min<std::size_t>(out.bands.size() - 1, static_cast<std::size_t>(score / 20))] += weight;
        total += weight;
    }
    out.people = scores.size();
    if (total <= 0) return out;
    out.mean /= total;
    out.strongShare /= total;
    for (auto& band : out.bands) band /= total;
    return out;
}

/** 深く分析した人の重み。覆えていないときの抜き取りの人と、分析していない人は 0。 */
double deep_weight(const Panel& panel, const Selection& selection, std::size_t person) {
    const auto& pick = selection.picks[person];
    if (pick.probability <= 0) return 0;
    if (!selection.coversPanel && pick.route == Route::audit) return 0;
    return panel.people[person].weight / pick.probability;
}

Emotion read_emotion(const GameEvent& event, const CurvePoint& point, const PersonaOpinion& verdict, double fatigue, double mood_before) {
    // 飽きを除けば嫌ではない場面なら、不満ではなく飽き。
    const double fresh = point.value + (event.repeats ? fatigue : 0);
    if (point.refused) return Emotion::frustration;
    if (point.value <= -0.1) return fresh > -0.1 ? Emotion::boredom : Emotion::frustration;
    if (event.repeats && fatigue >= 0.15 && point.value < 0.1) return Emotion::boredom;
    if (mood_before < -0.05 && point.mood - mood_before >= 0.1) return Emotion::recovery;
    if ((event.phase == Phase::challenge || event.phase == Phase::failure) && verdict.conflict >= 0.4) return Emotion::tension;
    if (point.value < 0.1) return Emotion::flat;
    switch (event.phase) {
    case Phase::challenge:
    case Phase::retry:
    case Phase::reward:
    case Phase::progress: return Emotion::achievement;
    case Phase::onboarding:
    case Phase::revisit: return Emotion::hope;
    default: return Emotion::fun;
    }
}

} // namespace

std::string_view phase_id(Phase phase) { return std::ranges::find(kPhaseNames, phase, &PhaseName::phase)->id; }
std::string_view phase_label(Phase phase) { return std::ranges::find(kPhaseNames, phase, &PhaseName::phase)->label; }
std::optional<Phase> phase_from(std::string_view id) {
    const auto it = std::ranges::find(kPhaseNames, id, &PhaseName::id);
    return it == kPhaseNames.end() ? std::nullopt : std::optional(it->phase);
}

std::string_view mode_id(EngagementMode mode) {
    return mode == EngagementMode::first_only ? "first_only" : mode == EngagementMode::all_deep ? "all_deep" : "two_stage";
}

std::optional<EngagementMode> mode_from(std::string_view id) {
    for (const auto mode : {EngagementMode::first_only, EngagementMode::all_deep, EngagementMode::two_stage})
        if (mode_id(mode) == id) return mode;
    return std::nullopt;
}

std::string_view emotion_id(Emotion emotion) {
    constexpr std::array<std::string_view, 8> ids{"hope", "fun", "tension", "achievement", "frustration", "boredom", "recovery", "flat"};
    return ids[static_cast<std::size_t>(emotion)];
}
std::string_view emotion_label(Emotion emotion) {
    constexpr std::array<std::string_view, 8> labels{"期待", "楽しさ", "緊張", "達成", "不満", "飽き", "回復", "平坦"};
    return labels[static_cast<std::size_t>(emotion)];
}

std::vector<Phase> missing_phases(const SpecReading& reading) {
    std::vector<Phase> out;
    for (const auto phase : PHASES)
        if (std::ranges::find(reading.events, phase, &GameEvent::phase) == reading.events.end()) out.push_back(phase);
    return out;
}

Panel build_panel(const std::vector<PersonaTrait>& personas, std::uint64_t seed) {
    Panel out;
    for (const auto& persona : personas) (persona.concerns.empty() ? out.scripts : out.experiences).push_back(persona);
    if (out.experiences.empty() || out.scripts.empty()) throw std::invalid_argument("経験の型と人生脚本の型の両方が要ります");
    const auto trait = [](const PersonaTrait& persona, std::size_t axis) { return axis < persona.shift.size() ? persona.shift[axis] : 0.0; };
    for (std::size_t e = 0; e < out.experiences.size(); ++e)
        for (std::size_t s = 0; s < out.scripts.size(); ++s) {
            const auto &lived = out.experiences[e], &script = out.scripts[s];
            PanelPerson person;
            person.id = lived.id + "+" + script.id;
            person.experience = e;
            person.script = s;
            SurveyRng rng(person_seed(person.id, seed));
            for (auto& taste : person.taste) taste = rng.uniform(-1, 1);
            person.residual = rng.normal();
            const auto both = [&](std::size_t axis) { return std::clamp(trait(lived, axis) + trait(script, axis), -1.0, 1.0); };
            person.novelty = both(NOVELTY_AXIS);
            person.attachment = both(ATTACHMENT_AXIS);
            person.involvement = both(INVOLVEMENT_AXIS);
            out.people.push_back(std::move(person));
        }
    return out;
}

FirstLook first_look(const PanelPerson& person, const FirstLookCard& card, const PersonaOpinion& verdict, const EngagementParams& params) {
    FirstLook out;
    out.liking = verdict.position;
    double sum = 0, weights = 0;
    if (!verdict.undetermined) {
        sum += params.firstConcern * verdict.position;
        weights += params.firstConcern;
        for (const auto& reason : verdict.reasons)
            out.factors.push_back({FactorKind::concern, reason.concern, params.firstConcern * reason.direction * reason.pull});
    }
    // 読み取れた軸だけで合わせる。読み取れない軸を「好みと合わない」に数えない。
    double match = 0, shown = 0;
    for (std::size_t k = 0; k < LOOK_AXES.size(); ++k) {
        if (!card.look[k]) continue;
        match += person.taste[k] * *card.look[k];
        shown += std::abs(*card.look[k]);
    }
    if (shown > 0) {
        sum += params.firstLook * match / shown;
        weights += params.firstLook;
        for (std::size_t k = 0; k < LOOK_AXES.size(); ++k)
            if (card.look[k] && *card.look[k] != 0)
                out.factors.push_back({FactorKind::look, std::string(LOOK_AXES[k].id), params.firstLook * person.taste[k] * *card.look[k] / shown});
    }
    sum += params.firstNovelty * person.novelty * card.novelty;
    weights += params.firstNovelty * std::abs(card.novelty);
    if (card.novelty != 0) out.factors.push_back({FactorKind::novelty, "novelty", params.firstNovelty * person.novelty * card.novelty});
    if (weights <= 0) throw std::invalid_argument("初見のカードに、好みを決める材料がありません");
    out.affinity = to_score(sum / weights + params.residual * person.residual, params.firstGain);
    std::ranges::stable_sort(out.factors, [](const Factor& a, const Factor& b) { return std::abs(a.amount) > std::abs(b.amount); });
    if (out.factors.size() > 4) out.factors.resize(4);

    // 不確かさ: 良い点と悪い点が釣り合う・関心に触れていない・推測に頼っている ほど広い。
    double guessed = 0, claimed = 0;
    for (const auto& claim : card.claims) {
        claimed += claim.claim.strength;
        if (card.observations[claim.observation].inferred) guessed += claim.claim.strength;
    }
    const double unseen = static_cast<double>(std::ranges::count_if(card.look, [](const auto& v) { return !v; })) / static_cast<double>(LOOK_AXES.size());
    out.halfWidth = 5 + 10 * verdict.conflict + 8 * (1 - verdict.stake) + 8 * (claimed > 0 ? guessed / claimed : 1) + 4 * unseen;
    return out;
}

Selection select_people(const std::vector<std::vector<FirstLook>>& firsts, const SelectionRule& rule, std::uint64_t seed) {
    if (firsts.empty() || firsts.front().empty()) throw std::invalid_argument("選ぶ人がいません");
    const std::size_t people = firsts.front().size();
    Selection out;
    out.picks.resize(people);
    std::vector<double> best(people, 0), gap(people, INFINITY);
    for (std::size_t i = 0; i < people; ++i)
        for (const auto& looks : firsts) {
            best[i] = std::max(best[i], looks[i].affinity);
            // 上に振れれば届くか。届くまでの遠さを不確かさで割り、近い順に足す。
            const double needed = rule.threshold - looks[i].affinity;
            if (needed <= looks[i].halfWidth) gap[i] = std::min(gap[i], needed / looks[i].halfWidth);
        }
    std::vector<std::size_t> near;
    for (std::size_t i = 0; i < people; ++i) {
        if (best[i] >= rule.threshold) {
            out.picks[i] = {Route::strong, 1, 0};
            ++out.strong;
        } else if (std::isfinite(gap[i])) {
            near.push_back(i);
        }
    }
    std::ranges::stable_sort(near, {}, [&](std::size_t i) { return gap[i]; });
    const auto cap = static_cast<std::size_t>(rule.uncertainCap * static_cast<double>(people));
    if (near.size() > cap) near.resize(cap);
    for (const auto i : near) out.picks[i] = {Route::uncertain, 1, 0};
    out.uncertain = near.size();

    // 残りは中くらいと低い層に分け、層ごとに無作為に抜く。抽出率は元の構成へ戻すために残す。
    std::array<std::vector<std::size_t>, 2> strata;
    for (std::size_t i = 0; i < people; ++i)
        if (out.picks[i].route == Route::skipped) strata[best[i] >= 50 ? 0 : 1].push_back(i);
    SurveyRng rng(seed ^ 0xA0D17ull);
    out.coversPanel = true;
    for (std::size_t h = 0; h < strata.size(); ++h) {
        auto& pool = strata[h];
        const auto size = pool.size();
        const auto wanted = std::min(size, std::max(rule.auditMin, static_cast<std::size_t>(std::ceil(rule.auditRate * static_cast<double>(size)))));
        out.strata[h] = {size, wanted};
        if (size > 0 && wanted == 0) out.coversPanel = false;
        for (std::size_t k = 0; k < wanted; ++k) std::swap(pool[k], pool[k + rng.index(size - k)]);
        for (std::size_t k = 0; k < size; ++k) out.picks[pool[k]].stratum = static_cast<int>(h);
        for (std::size_t k = 0; k < wanted; ++k)
            out.picks[pool[k]] = {Route::audit, static_cast<double>(wanted) / static_cast<double>(size), static_cast<int>(h)};
        out.audited += wanted;
    }
    return out;
}

Selection select_everyone(std::size_t people) {
    Selection out;
    out.picks.assign(people, {Route::everyone, 1, 0});
    out.everyone = people;
    out.coversPanel = true;
    return out;
}

DeepLook deep_look(const PanelPerson& person, const FirstLook& first, const SpecReading& reading, const std::vector<PersonaOpinion>& verdicts,
                   const PersonaOpinion& after, const EngagementParams& params) {
    DeepLook out;
    out.likingBefore = first.liking;
    out.likingAfter = after.position;
    // 遊ぶ前の気分と期待は、初見の好みから始める。
    const double hoped = (first.affinity - 50) / 50;
    double mood = 0.5 * hoped, expectation = hoped, fatigue = 0, refusal = 0;
    double sum = 0, peak = -1, best = -1, lowest = 0;
    bool has_core = false;
    for (std::size_t i = 0; i < reading.events.size(); ++i) {
        const auto& event = reading.events[i];
        const auto& verdict = verdicts[i];
        if (verdict.undetermined) continue;
        has_core = has_core || event.phase == Phase::core;
        // 新しいものを好む人ほど、同じ場面の繰り返しに早く飽きる。
        if (event.repeats) fatigue += params.fatigueStep * (1 + 0.5 * person.novelty);
        CurvePoint point;
        point.event = i;
        point.value = std::max(-1.0, verdict.position - (event.repeats ? fatigue : 0));
        point.surprise = point.value - expectation;
        // 期待外れは、上回ったときより重く効く。今あるものへの愛着が強い人ほど重い。
        const double weight = point.surprise >= 0 ? params.surpriseUp : params.surpriseDown * (1 + 0.5 * person.attachment);
        const double felt = std::clamp(point.value + weight * point.surprise, -1.0, 1.0);
        const double before = mood;
        mood += params.moodRate * (felt - mood);
        expectation += params.expectationRate * (point.value - expectation);
        point.mood = mood;
        point.refused = verdict.refusal >= 0.5;
        point.emotion = read_emotion(event, point, verdict, fatigue, before);
        if (!verdict.reasons.empty()) point.reason = verdict.reasons.front();
        refusal = std::max(refusal, verdict.refusal);
        const auto at = out.curve.size();
        if (point.value > 0 && point.mood > best) {
            out.peak = at;
            best = point.mood;
        }
        if (point.refused || point.mood < std::min(lowest, -0.2)) out.leave = at;
        if (before < -0.05 && point.mood - before >= 0.1) out.recover = at;
        peak = std::max(peak, mood);
        lowest = std::min(lowest, mood);
        sum += mood;
        out.curve.push_back(std::move(point));
    }
    if (out.curve.empty()) return out;
    const auto count = static_cast<double>(out.curve.size());
    out.revisit = std::clamp(mood - fatigue - (refusal >= 0.5 ? refusal : 0), -1.0, 1.0);
    if (out.curve.size() < MIN_DEEP_EVENTS || !has_core) return out;
    double raw = params.deepMean * sum / count + params.deepPeak * peak + params.deepEnd * mood;
    // 取り返しのつかない損は、ほかの場面の楽しさでは埋め合わせない (Histrio の refusal と同じ形)。
    if (refusal > 0) raw = std::min(raw, (1 - refusal) * raw - refusal);
    out.engagement = to_score(raw, params.deepGain * (1 + 0.3 * person.involvement));
    return out;
}

std::optional<PairResult> compare_pair(const std::vector<PairScore>& scores, double tie_margin, std::uint64_t seed) {
    Tally all;
    std::size_t clusters = 0;
    for (const auto& s : scores) {
        all.add(s, tie_margin);
        clusters = std::max(clusters, s.cluster + 1);
    }
    if (all.total <= 0) return std::nullopt;
    PairResult out;
    out.people = scores.size();
    out.preferA = all.a / all.total;
    out.tie = all.tie / all.total;
    out.preferB = all.b / all.total;
    out.meanA = all.sum_a / all.total;
    out.meanB = all.sum_b / all.total;

    SurveyRng rng(seed ^ 0xB0075ull);
    std::vector<double> nets, times(clusters);
    for (int r = 0; r < kBootstrap; ++r) {
        std::ranges::fill(times, 0.0);
        for (std::size_t c = 0; c < clusters; ++c) times[rng.index(clusters)] += 1;
        Tally one;
        for (const auto& s : scores)
            if (times[s.cluster] > 0) one.add(s, tie_margin, times[s.cluster]);
        if (one.total > 0) nets.push_back((one.b - one.a) / one.total);
    }
    out.net = {out.preferB - out.preferA, quantile(nets, 0.05), quantile(nets, 0.95)};
    const bool crosses = out.net.lo <= 0 && out.net.hi >= 0;
    out.lean = crosses ? Lean::unclear : read_lean(out.preferB, out.preferA).lean;
    return out;
}

std::vector<PairScore> weighted_scores(const Panel& panel, const Selection& selection, const std::vector<std::optional<double>>& a,
                                       const std::vector<std::optional<double>>& b) {
    std::vector<PairScore> out;
    for (std::size_t i = 0; i < panel.people.size(); ++i) {
        const double weight = deep_weight(panel, selection, i);
        if (weight > 0 && a[i] && b[i]) out.push_back({*a[i], *b[i], weight, panel.people[i].experience});
    }
    return out;
}

namespace {

/** 初見で強く好んだ人の感情曲線を、場面ごとに平均する。 */
std::vector<CurveMean> mean_curve(const std::vector<const DeepLook*>& deeps, std::size_t events) {
    struct Sum {
        double mood = 0, value = 0, leave = 0, count = 0;
        std::array<double, 8> emotions{};
    };
    std::vector<Sum> sums(events);
    for (const auto* deep : deeps)
        for (std::size_t at = 0; at < deep->curve.size(); ++at) {
            const auto& point = deep->curve[at];
            auto& sum = sums[point.event];
            sum.mood += point.mood;
            sum.value += point.value;
            sum.leave += deep->leave == at ? 1 : 0;
            sum.count += 1;
            sum.emotions[static_cast<std::size_t>(point.emotion)] += 1;
        }
    std::vector<CurveMean> out;
    for (std::size_t e = 0; e < events; ++e) {
        const auto& sum = sums[e];
        if (sum.count <= 0) continue;
        const auto top = std::ranges::max_element(sum.emotions);
        out.push_back({e, sum.mood / sum.count, sum.value / sum.count, static_cast<Emotion>(top - sum.emotions.begin()), *top / sum.count,
                       sum.leave / sum.count});
    }
    return out;
}

std::vector<std::optional<double>> engagement_scores(const std::vector<std::optional<DeepLook>>& deeps) {
    std::vector<std::optional<double>> out(deeps.size());
    for (std::size_t i = 0; i < deeps.size(); ++i)
        if (deeps[i]) out[i] = deeps[i]->engagement;
    return out;
}

/** 人ごとに、いちばん効いた魅力と阻害を 1 つずつ数える。 */
std::vector<FactorShare> factor_shares(const std::vector<FirstLook>& firsts) {
    std::vector<FactorShare> out;
    for (const auto& look : firsts)
        for (const int side : {1, -1}) {
            const auto it = std::ranges::find_if(look.factors, [&](const Factor& f) { return f.amount * side > 0; });
            if (it == look.factors.end()) continue;
            auto known = std::ranges::find_if(out, [&](const FactorShare& s) { return s.kind == it->kind && s.id == it->id && s.side == side; });
            if (known == out.end()) known = out.insert(out.end(), {it->kind, it->id, side, 0});
            known->share += 1 / static_cast<double>(firsts.size());
        }
    std::ranges::stable_sort(out, std::ranges::greater{}, &FactorShare::share);
    return out;
}

CandidateResult summarize_candidate(const Panel& panel, const Candidate& candidate, const std::vector<FirstLook>& firsts,
                                    const std::vector<std::optional<DeepLook>>& deeps, const Selection& selection, bool deep,
                                    const EngagementOptions& options) {
    const double strong_at = options.params.strongAt;
    CandidateResult out;
    std::vector<std::pair<double, double>> first, keen, everyone;
    std::vector<const DeepLook*> keen_looks;
    double total = 0, hidden = 0, hidden_total = 0;
    for (std::size_t i = 0; i < panel.people.size(); ++i) {
        const double weight = panel.people[i].weight;
        first.emplace_back(firsts[i].affinity, weight);
        out.firstHalfWidth += firsts[i].halfWidth * weight;
        total += weight;
        if (!deeps[i]) continue;
        const bool liked = firsts[i].affinity >= options.rule.threshold;
        if (liked) {
            keen_looks.push_back(&*deeps[i]);
            out.likingBefore += deeps[i]->likingBefore;
            out.likingAfter += deeps[i]->likingAfter;
        }
        if (!deeps[i]->engagement) continue;
        if (liked) keen.emplace_back(*deeps[i]->engagement, weight);
        const double back = deep_weight(panel, selection, i);
        if (back <= 0) continue;
        everyone.emplace_back(*deeps[i]->engagement, back);
        hidden_total += back;
        if (!liked && *deeps[i]->engagement >= strong_at) hidden += back;
    }
    out.first = summarize(first, strong_at);
    out.firstHalfWidth /= total;
    out.factors = factor_shares(firsts);
    if (!deep) return out;
    out.missing = missing_phases(candidate.reading);
    if (!keen_looks.empty()) {
        out.likingBefore /= static_cast<double>(keen_looks.size());
        out.likingAfter /= static_cast<double>(keen_looks.size());
    }
    out.curve = mean_curve(keen_looks, candidate.reading.events.size());
    if (!keen.empty()) out.deepOfKeen = summarize(keen, strong_at);
    if (selection.coversPanel && !everyone.empty()) {
        out.deepOfAll = summarize(everyone, strong_at);
        out.hiddenKeen = hidden / hidden_total;
    }
    return out;
}

} // namespace

EngagementResult analyze_engagement(const Panel& panel, const std::vector<Candidate>& candidates, const EvaluateFn& evaluate,
                                    const EngagementOptions& options, EngagementMode mode) {
    if (candidates.empty()) throw std::invalid_argument("候補がありません");
    EngagementResult out;
    out.mode = mode;
    out.cost.people = panel.people.size();
    const auto ask = [&](const std::vector<std::size_t>& personas, const std::vector<std::vector<Claim>>& items, std::size_t& pairs) {
        pairs += personas.size() * items.size();
        auto verdicts = evaluate(personas, items);
        if (verdicts.size() != personas.size() || std::ranges::any_of(verdicts, [&](const auto& row) { return row.size() != items.size(); }))
            throw std::runtime_error("経験エンジンの答えの数が合いません");
        return verdicts;
    };

    // Stage 1: 全員。渡すのは初見のカードの論点だけで、仕様の読み取りには触れない。
    std::vector<std::vector<Claim>> cards;
    for (const auto& candidate : candidates) {
        std::vector<Claim> claims;
        for (const auto& grounded : candidate.card.claims) claims.push_back(grounded.claim);
        cards.push_back(merge_claims(claims));
    }
    std::vector<std::size_t> everyone(panel.experiences.size());
    std::iota(everyone.begin(), everyone.end(), 0);
    const auto first_verdicts = ask(everyone, cards, out.cost.firstPairs);
    for (std::size_t c = 0; c < candidates.size(); ++c) {
        auto& looks = out.firsts.emplace_back();
        for (const auto& person : panel.people)
            looks.push_back(first_look(person, candidates[c].card, first_verdicts[person.experience][c], options.params));
    }
    out.deeps.assign(candidates.size(), std::vector<std::optional<DeepLook>>(panel.people.size()));

    const auto each_pair = [&](std::vector<PairResult>& pairs, const auto& scores_of, bool whole, std::uint64_t salt) {
        for (std::size_t a = 0; a < candidates.size(); ++a)
            for (std::size_t b = a + 1; b < candidates.size(); ++b) {
                auto pair = compare_pair(scores_of(a, b), options.params.tieMargin, options.seed ^ salt);
                if (!pair) continue;
                pair->a = a;
                pair->b = b;
                pair->wholePanel = whole;
                pairs.push_back(*pair);
            }
    };
    each_pair(out.firstPairs, [&](std::size_t a, std::size_t b) {
        std::vector<PairScore> scores;
        for (std::size_t i = 0; i < panel.people.size(); ++i)
            scores.push_back({out.firsts[a][i].affinity, out.firsts[b][i].affinity, panel.people[i].weight, panel.people[i].experience});
        return scores;
    }, true, 1);

    const bool deep = mode != EngagementMode::first_only;
    if (deep) {
        out.selection = mode == EngagementMode::all_deep ? select_everyone(panel.people.size())
                                                         : select_people(out.firsts, options.rule, options.seed);
        out.cost.deepPeople = out.selection.deep();
        // Stage 2: 選ばれた同じ人だけ。経験の型が同じ人の答えは使い回す。
        std::vector<std::size_t> chosen, row_of(panel.experiences.size());
        for (std::size_t i = 0; i < panel.people.size(); ++i)
            if (out.selection.picks[i].route != Route::skipped) chosen.push_back(panel.people[i].experience);
        std::ranges::sort(chosen);
        chosen.erase(std::ranges::unique(chosen).begin(), chosen.end());
        for (std::size_t r = 0; r < chosen.size(); ++r) row_of[chosen[r]] = r;
        for (std::size_t c = 0; c < candidates.size() && !chosen.empty(); ++c) {
            const auto& events = candidates[c].reading.events;
            std::vector<std::vector<Claim>> items;
            auto known = cards[c];
            for (const auto& event : events) {
                items.push_back(merge_claims(event.claims));
                known.insert(known.end(), event.claims.begin(), event.claims.end());
            }
            items.push_back(merge_claims(known));
            auto verdicts = ask(chosen, items, out.cost.deepPairs);
            for (std::size_t i = 0; i < panel.people.size(); ++i) {
                if (out.selection.picks[i].route == Route::skipped) continue;
                const auto& row = verdicts[row_of[panel.people[i].experience]];
                out.deeps[c][i] = deep_look(panel.people[i], out.firsts[c][i], candidates[c].reading, row, row.back(), options.params);
            }
        }
        std::vector<std::vector<std::optional<double>>> scores;
        for (const auto& deeps : out.deeps) scores.push_back(engagement_scores(deeps));
        each_pair(out.deepPairs, [&](std::size_t a, std::size_t b) { return weighted_scores(panel, out.selection, scores[a], scores[b]); },
                  out.selection.coversPanel, 2);
    }
    for (std::size_t c = 0; c < candidates.size(); ++c)
        out.candidates.push_back(summarize_candidate(panel, candidates[c], out.firsts[c], out.deeps[c], out.selection, deep, options));
    return out;
}

std::vector<ConditionRow> compare_conditions(const Panel& panel, const std::vector<Candidate>& candidates, const EvaluateFn& evaluate,
                                             const EngagementOptions& options) {
    const auto full = analyze_engagement(panel, candidates, evaluate, options, EngagementMode::all_deep);
    std::vector<bool> keen(panel.people.size(), false);
    for (const auto& deeps : full.deeps)
        for (std::size_t i = 0; i < deeps.size(); ++i)
            if (deeps[i] && deeps[i]->engagement && *deeps[i]->engagement >= options.params.strongAt) keen[i] = true;

    std::vector<ConditionRow> out;
    for (const auto mode : {EngagementMode::first_only, EngagementMode::all_deep, EngagementMode::two_stage}) {
        const auto result = mode == EngagementMode::all_deep ? full : analyze_engagement(panel, candidates, evaluate, options, mode);
        ConditionRow row;
        row.mode = mode;
        row.cost = result.cost;
        const auto& pairs = mode == EngagementMode::first_only ? result.firstPairs : result.deepPairs;
        for (std::size_t a = 0; a < candidates.size(); ++a)
            for (std::size_t b = a + 1; b < candidates.size(); ++b) {
                const auto it = std::ranges::find_if(pairs, [&](const PairResult& p) { return p.a == a && p.b == b; });
                row.net.push_back(it == pairs.end() ? std::nullopt : std::optional(it->net.mid));
                row.lean.push_back(it == pairs.end() ? std::nullopt : std::optional(it->lean));
            }
        for (std::size_t i = 0; i < keen.size(); ++i) {
            if (!keen[i]) continue;
            ++row.keen;
            // 初見だけの条件では「初見で強く好む」と出たか、二段階では選抜 (強い・不確か) に入ったか。抜き取りで偶然入った人は、拾えたと数えない。
            const bool caught = mode == EngagementMode::first_only
                                    ? std::ranges::any_of(result.firsts, [&](const auto& looks) { return looks[i].affinity >= options.params.strongAt; })
                                    : result.selection.picks[i].route != Route::audit && result.selection.picks[i].route != Route::skipped;
            if (!caught) ++row.missedKeen;
        }
        out.push_back(std::move(row));
    }
    return out;
}

} // namespace di::opinion_survey
