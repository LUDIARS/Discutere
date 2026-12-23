#include "opinion_survey/sampling.hpp"

#include <algorithm>
#include <cmath>
#include <set>
#include <stdexcept>

#include "opinion_survey/calibration.hpp"
#include "opinion_survey/respondent_axes.hpp"

namespace di::opinion_survey {
namespace {

bool in_range(double value, double lo, double hi) { return std::isfinite(value) && value >= lo && value <= hi; }

template <class T>
bool unique_ids(const std::vector<T>& items) {
    std::set<std::string> ids;
    return std::ranges::all_of(items, [&](const T& item) { return !item.id.empty() && ids.insert(item.id).second; });
}

double trait_effect(const std::vector<double>& traits, double RespondentAxis::* member) {
    double sum = 0;
    for (std::size_t i = 0; i < RESPONDENT_AXES.size(); ++i) sum += traits[i] * (RESPONDENT_AXES[i].*member);
    return sum;
}

/** 感想の軸ごとの平均の向きと気分 (割り当てはここからのずれとして効かせる)。 */
struct PoolMean {
    std::vector<double> pull;
    double mood = 0;
};

PoolMean pool_mean(const std::vector<ImpressionTag>& tags, std::size_t axes) {
    PoolMean mean{std::vector<double>(axes, 0.0), 0};
    if (tags.empty()) return mean;
    for (const auto& tag : tags) {
        if (tag.axis) mean.pull[*tag.axis] += tag.pull;
        mean.mood += tag.mood;
    }
    const auto n = static_cast<double>(tags.size());
    for (auto& pull : mean.pull) pull /= n;
    mean.mood /= n;
    return mean;
}

/**
 * 人格の関心を施策の軸の好みに写す。high へ動かすと良くなる関心は求める強さで、損なわれる関心は警戒で効き、
 * low へ動かすときはその逆になる。両側の差の半分を取ると、関心ごとに 影響 × (求める強さ + 警戒) / 2 になる。
 * 人格どうしの差だけを使うので、軸ごとに平均 0・標準偏差 1 へ揃える。人格がほとんど違わない軸は nullopt のまま。
 */
std::vector<std::vector<std::optional<double>>> concern_pulls(const Plan& plan, const std::vector<PersonaTrait>& personas) {
    constexpr double kSameForAll = 0.02;
    std::vector<std::vector<std::optional<double>>> out(personas.size(), std::vector<std::optional<double>>(plan.axes.size()));
    for (std::size_t a = 0; a < plan.axes.size(); ++a) {
        double sum = 0, squares = 0, count = 0;
        for (std::size_t p = 0; p < personas.size(); ++p) {
            if (personas[p].concerns.empty()) continue;
            double pull = 0;
            for (const auto& stake : plan.axes[a].stakes) {
                const auto it = std::ranges::find(personas[p].concerns, stake.concern, &PersonaConcern::id);
                if (it != personas[p].concerns.end()) pull += stake.effect * (it->seek + it->guard) / 2;
            }
            out[p][a] = pull;
            sum += pull;
            squares += pull * pull;
            count += 1;
        }
        const double mean = count > 0 ? sum / count : 0;
        const double sd = count > 0 ? std::sqrt(std::max(0.0, squares / count - mean * mean)) : 0;
        for (auto& row : out)
            if (sd < kSameForAll) row[a] = std::nullopt;
            else if (row[a]) row[a] = (*row[a] - mean) / sd;
    }
    return out;
}

class Panel {
public:
    Panel(const Plan& plan, const Population& population, const ModelParams& model)
        : plan_(plan), population_(population), model_(model), mean_(pool_mean(population.impressions, plan.axes.size())),
          concern_pulls_(concern_pulls(plan, population.personas)) {
        double total = 0, usual = 0;
        for (const auto& segment : plan.segments) {
            shares_.push_back(segment.share);
            total += segment.share;
            usual += segment.share * segment.profile[EXPERIENCE_AXIS];
        }
        const auto voices = static_cast<double>(population.impressions.size());
        mood_shift_ = voices / (voices + PRIOR_WEIGHT_VOICES) * (mean_.mood - usual / total);
    }

    /** voice_rng を分けるのは、感想を抜いた計算でもほかの引きを同じにするため (何が答えを変えたかを人ごとに比べる)。 */
    Respondent draw(int id, int random_profiles, SurveyRng& rng, SurveyRng& voice_rng) const {
        Respondent r;
        r.id = id;
        r.segment = rng.weighted(shares_);
        const auto& segment = plan_.segments[r.segment];
        const PersonaTrait* persona = nullptr;
        if (!population_.personas.empty()) {
            r.persona = rng.index(population_.personas.size());
            persona = &population_.personas[r.persona];
        }
        for (std::size_t i = 0; i < RESPONDENT_AXES.size(); ++i) {
            double value = segment.profile[i] + rng.normal(0, model_.traitNoise);
            if (persona) value += model_.personaWeight * persona->shift[i];
            r.traits.push_back(std::clamp(value, -1.0, 1.0));
        }

        std::vector<double> nudge(plan_.axes.size(), 0.0);
        if (!population_.impressions.empty() && model_.impressionsPerPerson > 0) {
            double mood = 0;
            for (int k = 0; k < model_.impressionsPerPerson; ++k) {
                const auto at = voice_rng.index(population_.impressions.size());
                const auto& tag = population_.impressions[at];
                r.impressions.push_back(tag.voiceIndex);
                if (tag.axis) nudge[*tag.axis] += tag.pull;
                mood += tag.mood;
            }
            const auto n = static_cast<double>(model_.impressionsPerPerson);
            for (std::size_t a = 0; a < nudge.size(); ++a) nudge[a] = nudge[a] / n - mean_.pull[a];
            // 平均の気分は件数に応じて全体を寄せ、1 件ずつの差は割り当てた人だけを動かす (blend_material と同じ考え方)。
            r.traits[EXPERIENCE_AXIS] =
                std::clamp(r.traits[EXPERIENCE_AXIS] + mood_shift_ + mood / n - mean_.mood, -1.0, 1.0);
        }

        const double intensity = std::max(0.2, 1.0 + trait_effect(r.traits, &RespondentAxis::onIntensity));
        for (std::size_t a = 0; a < plan_.axes.size(); ++a) {
            const auto& rule = plan_.rules[r.segment][a];
            // 「どれだけ割れるか」は経験則表、「誰がどちらへ寄るか」は人格の関心と人ごとの偶然が決める。
            double apart = rng.normal();
            if (persona && concern_pulls_[r.persona][a])
                apart = std::sqrt(model_.concernShare) * *concern_pulls_[r.persona][a] + std::sqrt(1 - model_.concernShare) * apart;
            const double own = rule.pull + rule.spread * apart + model_.impressionWeight * nudge[a];
            r.preference.push_back(own * intensity);
        }

        const double satisfaction = model_.baseSatisfaction + model_.moodWeight * r.traits[EXPERIENCE_AXIS];
        r.statusQuoLikert = to_likert(satisfaction + rng.normal(0, model_.responseNoise));
        for (std::size_t p = 0; p < plan_.policies.size(); ++p) r.answers.push_back(answer(r, plan_.policies[p].levels, p, rng));
        constexpr double kSteps[] = {-1.0, -0.5, 0.0, 0.5, 1.0};
        for (int k = 0; k < random_profiles; ++k) {
            std::vector<double> levels;
            // 一度に動かすのは半分ほどの軸にする (部分プロファイル)。全部動かすと、どの軸に答えたのか分からなくなる。
            for (const auto& axis : plan_.axes) {
                const bool moves = rng.unit() < 0.5;
                const double step = kSteps[rng.index(5)];
                levels.push_back(moves ? step : axis.statusQuo);
            }
            r.answers.push_back(answer(r, std::move(levels), std::nullopt, rng));
        }
        return r;
    }

private:
    Answer answer(const Respondent& r, std::vector<double> levels, std::optional<std::size_t> policy, SurveyRng& rng) const {
        Answer out;
        out.policy = policy;
        double change = 0;
        for (std::size_t a = 0; a < plan_.axes.size(); ++a) change += std::abs(levels[a] - plan_.axes[a].statusQuo);
        // 動いた軸の望ましさは足さずに平均する。足すと、軸を多く動かす案ほど全員が両極端の答えになる。
        const double blend = 1.0 / (model_.neutralWeight + change);
        double utility = 0;
        std::vector<Reason> parts;
        const auto consider = [&](ReasonKind kind, std::size_t index, double amount) {
            utility += amount;
            parts.push_back({kind, index, amount});
        };
        for (std::size_t a = 0; a < plan_.axes.size(); ++a) {
            consider(ReasonKind::axis, a, blend * r.preference[a] * (levels[a] - plan_.axes[a].statusQuo));
        }
        change /= static_cast<double>(plan_.axes.size());
        const double resist = std::max(0.0, 1.0 + trait_effect(r.traits, &RespondentAxis::onChange));
        consider(ReasonKind::change, 0, -model_.changeCost * resist * change);
        // 自分で使ったときの良し悪し。選べる施策なら、合わない人は使わずに済むので、賛否では不満がその分だけ軽くなる。
        const double own = utility;
        if (policy && own < 0) {
            const double spared = 1.0 - plan_.policies[*policy].optional;
            for (auto& part : parts) part.amount *= spared;
            utility *= spared;
        }
        const double spared_amount = utility - own;
        if (policy) {
            const auto& effects = plan_.policies[*policy].sideEffects;
            for (std::size_t e = 0; e < effects.size(); ++e) {
                if (!effects[e].segmentId.empty() && effects[e].segmentId != plan_.segments[r.segment].id) continue;
                consider(ReasonKind::side_effect, e, -model_.sideEffectScale * effects[e].strength);
            }
        }
        utility += rng.normal(0, model_.responseNoise);
        out.utility = utility;
        out.likert = to_likert(utility);
        // 理由は、答えと同じ向きに効いたものから選ぶ。無ければ (答えの揺れだけで決まった人) 理由なし = amount 0。
        const int side = out.likert >= 4 ? 1 : out.likert <= 2 ? -1 : 0;
        for (const auto& part : parts)
            if ((side == 0 || part.amount * side > 0) && std::abs(part.amount) > std::abs(out.top.amount)) out.top = part;
        out.levels = std::move(levels);

        // 周りの割合 r がこれ以上なら 効用 - 壁 + 影響 * r >= 0 になる (Granovetter の閾値)。
        const double hurdle = std::max(0.0, model_.hurdle * (1.0 + trait_effect(r.traits, &RespondentAxis::onHurdle)));
        const double social = std::max(0.0, model_.social * (1.0 + trait_effect(r.traits, &RespondentAxis::onSocial)));
        const double lack = hurdle - (utility - spared_amount);
        if (lack <= 0) {
            out.threshold = 0.0;
        } else if (social > 0 && lack <= social) {
            // アンケートの選択肢に合わせて 5% 刻みに切り上げる。
            out.threshold = std::min(1.0, std::ceil(lack / social * 20.0) / 20.0);
        }
        return out;
    }

    const Plan& plan_;
    const Population& population_;
    const ModelParams& model_;
    PoolMean mean_;
    /** [人格][軸]。その軸に関心が掛からない人格は nullopt。 */
    std::vector<std::vector<std::optional<double>>> concern_pulls_;
    std::vector<double> shares_;
    double mood_shift_ = 0;
};

} // namespace

int to_likert(double utility) {
    if (utility < -1.0) return 1;
    if (utility < -0.3) return 2;
    if (utility <= 0.3) return 3;
    if (utility <= 1.0) return 4;
    return 5;
}

std::string plan_problem(const Plan& plan) {
    if (plan.axes.size() < 2 || plan.axes.size() > 8) return "施策の軸は 2〜8 本にしてください";
    if (plan.policies.empty() || plan.policies.size() > 12) return "施策は 1〜12 件にしてください";
    if (plan.segments.size() < 2 || plan.segments.size() > 12) return "セグメントは 2〜12 個にしてください";
    if (!unique_ids(plan.axes) || !unique_ids(plan.policies) || !unique_ids(plan.segments)) return "ID が空か重複しています";
    for (const auto& axis : plan.axes)
        if (!in_range(axis.statusQuo, -1, 1) || !std::ranges::all_of(axis.stakes, [](const AxisStake& s) { return in_range(s.effect, -1, 1); }))
            return "軸の値が範囲外です: " + axis.id;
    double total = 0;
    for (const auto& segment : plan.segments) {
        if (!in_range(segment.share, 0, 1)) return "セグメントの割合が範囲外です: " + segment.id;
        total += segment.share;
        if (segment.profile.size() != RESPONDENT_AXES.size() ||
            !std::ranges::all_of(segment.profile, [](double v) { return in_range(v, -1, 1); }))
            return "セグメントの軸の値が不正です: " + segment.id;
    }
    if (total <= 0) return "セグメントの割合の合計が 0 です";
    for (const auto& policy : plan.policies) {
        if (!in_range(policy.optional, 0, 1)) return "施策の選べる度合いが範囲外です: " + policy.id;
        if (policy.levels.size() != plan.axes.size() ||
            !std::ranges::all_of(policy.levels, [](double v) { return in_range(v, -1, 1); }))
            return "施策の軸の値が不正です: " + policy.id;
        for (const auto& effect : policy.sideEffects) {
            if (!in_range(effect.strength, 0, 2)) return "副作用の大きさが範囲外です: " + policy.id;
            if (!effect.segmentId.empty() &&
                std::ranges::none_of(plan.segments, [&](const Segment& s) { return s.id == effect.segmentId; }))
                return "副作用のセグメントがありません: " + policy.id;
        }
    }
    if (plan.rules.size() != plan.segments.size()) return "経験則表の行がセグメントと合いません";
    for (const auto& row : plan.rules) {
        if (row.size() != plan.axes.size()) return "経験則表の列が軸と合いません";
        for (const auto& cell : row)
            if (!in_range(cell.pull, -2, 2) || !in_range(cell.spread, 0, 2)) return "経験則表の値が範囲外です";
    }
    return {};
}

std::vector<Respondent> run_survey(const Plan& plan, const Population& population, const ModelParams& model, int n,
                                   int random_profiles, std::uint64_t seed) {
    if (auto problem = plan_problem(plan); !problem.empty()) throw std::invalid_argument(problem);
    for (const auto& persona : population.personas)
        if (persona.shift.size() != RESPONDENT_AXES.size()) throw std::invalid_argument("人格の軸の数が合いません: " + persona.id);
    for (const auto& tag : population.impressions)
        if (tag.axis && *tag.axis >= plan.axes.size()) throw std::invalid_argument("感想の軸が範囲外です");
    SurveyRng rng(seed);
    SurveyRng voice_rng(seed ^ 0x5DEECE66D1234567ull);
    const Panel panel(plan, population, model);
    std::vector<Respondent> out;
    out.reserve(static_cast<std::size_t>(std::max(0, n)));
    for (int i = 0; i < n; ++i) out.push_back(panel.draw(i, random_profiles, rng, voice_rng));
    return out;
}

Perturbed perturb(const Plan& plan, const ModelParams& model, double width, SurveyRng& rng) {
    Perturbed out{plan, model};
    // 係数の倍率に加え、根拠の弱いマスほど大きく上下させる (符号の取り違えも起こり得る前提にする)。
    const auto doubt = [](const std::string& basis) { return basis == "play" ? 0.15 : basis == "learned" ? 0.3 : 0.5; };
    const auto scale = [&] { return 1.0 + rng.uniform(-width, width); };
    for (std::size_t a = 0; a < plan.axes.size(); ++a) {
        // 同じ思い込みは全セグメントに共通して乗るので、軸で 1 つ引いてから、マスごとのずれを足す。
        const double shared = rng.normal();
        for (auto& row : out.plan.rules) {
            const double error = doubt(row[a].basis) * width / 0.35 * (0.7 * shared + 0.7 * rng.normal());
            row[a].pull = std::clamp(row[a].pull * scale() + error, -2.0, 2.0);
            row[a].spread = std::clamp(row[a].spread * scale(), 0.0, 2.0);
        }
    }
    for (auto& segment : out.plan.segments) segment.share = std::min(1.0, segment.share * scale());
    for (auto& policy : out.plan.policies) {
        policy.optional = std::min(1.0, policy.optional * scale());
        for (auto& effect : policy.sideEffects) effect.strength = std::min(2.0, effect.strength * scale());
    }
    out.model.changeCost *= scale();
    out.model.hurdle *= scale();
    out.model.social *= scale();
    out.model.baseSatisfaction *= scale();
    out.model.moodWeight *= scale();
    out.model.responseNoise *= scale();
    return out;
}

} // namespace di::opinion_survey
