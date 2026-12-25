#include "opinion_survey/sampling.hpp"

#include <algorithm>
#include <cmath>
#include <set>
#include <stdexcept>

#include "opinion_survey/calibration.hpp"
#include "opinion_survey/respondent_axes.hpp"

namespace di::opinion_survey {
namespace {

/** 対称の計算で、変化の手間に掛ける倍率 (v2.1 の大きさに対して)。 */
constexpr double SYMMETRIC_CHANGE_SCALE = 0.35;
/** 行動の層を入れたときの、変化を嫌う人の抵抗の倍率 (対称の計算が数えた分を含む)。 */
constexpr double BEHAVIORAL_RESIST_SCALE = 0.45;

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
    std::vector<double> axis_counts(axes, 0.0);
    for (const auto& tag : tags) {
        if (tag.axis) {
            mean.pull[*tag.axis] += tag.pull;
            axis_counts[*tag.axis] += 1.0;
        }
        mean.mood += tag.mood;
    }
    // 軸ごとにその軸へ言及した件数で割る (全件数で割ると軸数に比例して希釈される)。
    for (std::size_t a = 0; a < axes; ++a)
        if (axis_counts[a] > 0) mean.pull[a] /= axis_counts[a];
    mean.mood /= static_cast<double>(tags.size());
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
        // 人生脚本 (concerns 空) と経験エンジン (concerns あり) が両方あるときは 2 軸合成する。
        for (std::size_t i = 0; i < population.personas.size(); ++i) {
            if (population.personas[i].concerns.empty()) script_personas_.push_back(i);
            else exp_personas_.push_back(i);
        }
        composite_personas_ = !script_personas_.empty() && !exp_personas_.empty();

        // 読む深さの切れ目。層の割合と軸の平均から作った仮の人たちの点を並べ、割合がほぼ狙いどおりになる位置で切る
        // (本番の乱数は使わない。人格と市場によるずれは入れていないので、実際の割合は少し動く)。
        if (model_.view.enabled) {
            SurveyRng cut_rng(0x76696577ull);
            std::vector<double> scores;
            for (int i = 0; i < 4000; ++i) {
                const auto& profile = plan_.segments[cut_rng.weighted(shares_)].profile;
                std::vector<double> traits;
                for (const double mean : profile) traits.push_back(std::clamp(mean + cut_rng.normal(0, model_.traitNoise), -1.0, 1.0));
                scores.push_back(view_score(traits) + cut_rng.normal(0, VIEW_NOISE));
            }
            std::ranges::sort(scores);
            const auto at = [&](double q) {
                return scores[std::min(scores.size() - 1, static_cast<std::size_t>(std::clamp(q, 0.0, 1.0) * static_cast<double>(scores.size())))];
            };
            const double none = std::clamp(model_.view.noneShare, 0.0, 1.0);
            const double full = std::clamp(model_.view.fullShare, 0.0, 1.0 - none);
            view_cut_none_ = none <= 0 ? -1e9 : at(none);
            view_cut_full_ = full <= 0 ? 1e9 : at(1.0 - full);
        }

        // Fehr-Schmidt 不公平回避のため、各施策 × セグメントの平均合理的効用を事前計算しておく。
        policy_rat_max_.assign(plan_.policies.size(), 0.0);
        policy_rat_min_.assign(plan_.policies.size(), 0.0);
        for (std::size_t p = 0; p < plan_.policies.size(); ++p) {
            const auto& pol = plan_.policies[p];
            double change = 0.0;
            for (std::size_t a = 0; a < plan_.axes.size(); ++a) change += std::abs(pol.levels[a] - plan_.axes[a].statusQuo);
            const double blend = 1.0 / (model_.neutralWeight + change);
            const double se_blend = model_.symmetricSideEffects ? std::max(blend, 0.30) : 1.0;
            const double spared = 1.0 - pol.optional;
            double hi = -1e9, lo = 1e9;
            for (std::size_t s = 0; s < plan_.segments.size(); ++s) {
                const auto& seg = plan_.segments[s];
                const double intensity = std::max(0.2, 1.0 + trait_effect(seg.profile, &RespondentAxis::onIntensity));
                double u = 0.0;
                for (std::size_t a = 0; a < plan_.axes.size(); ++a) {
                    const double pref = (plan_.rules[s][a].pull + plan_.axes[a].goalEffect * seg.profile[GOAL_AXIS]) * intensity;
                    u += blend * pref * (pol.levels[a] - plan_.axes[a].statusQuo);
                }
                // answer() の rat_own と同じ基準にする (変化の手間を入れる)。抜くと、全員が「いちばん得をする層より不利」になる。
                const double avg_change = change / static_cast<double>(plan_.axes.size());
                u += change_cost(trait_effect(seg.profile, &RespondentAxis::onChange), avg_change);
                if (u < 0.0) u *= spared;
                for (const auto& ef : pol.sideEffects) {
                    if (!ef.segmentId.empty() && ef.segmentId != seg.id) continue;
                    const double scope_scale = ef.scope == "personal" ? spared : 1.0;
                    u -= se_blend * model_.sideEffectScale * ef.strength * scope_scale;
                }
                hi = std::max(hi, u);
                lo = std::min(lo, u);
            }
            policy_rat_max_[p] = hi > -1e8 ? hi : 0.0;
            policy_rat_min_[p] = lo < 1e8 ? lo : 0.0;
        }
    }

    /**
     * voice_rng を分けるのは、感想を抜いた計算でもほかの引きを同じにするため (何が答えを変えたかを人ごとに比べる)。
     * view_rng も同じ理由で分ける。読む深さによらず 1 人あたり同じ数だけ引くので、読む人の割合を変えても同じ人は同じ点を見る。
     */
    Respondent draw(int id, int random_profiles, SurveyRng& rng, SurveyRng& voice_rng, SurveyRng& view_rng,
                    const Market* market = nullptr, double sample_weight = 1.0) const {
        Respondent r;
        r.id = id;
        r.sampleWeight = sample_weight;
        if (market) r.marketId = market->id;
        const auto& seg_shares = (market && !market->segmentShares.empty()) ? market->segmentShares : shares_;
        r.segment = rng.weighted(seg_shares);
        const auto& segment = plan_.segments[r.segment];

        const PersonaTrait* script_persona = nullptr;
        const PersonaTrait* exp_persona = nullptr;
        if (composite_personas_) {
            const std::size_t s_idx = script_personas_[rng.index(script_personas_.size())];
            const std::size_t e_idx = exp_personas_[rng.index(exp_personas_.size())];
            script_persona = &population_.personas[s_idx];
            exp_persona = &population_.personas[e_idx];
            r.persona = e_idx;
            r.scriptPersona = s_idx;
        } else if (!population_.personas.empty()) {
            r.persona = rng.index(population_.personas.size());
            exp_persona = &population_.personas[r.persona];
        }
        for (std::size_t i = 0; i < RESPONDENT_AXES.size(); ++i) {
            double value = segment.profile[i] + rng.normal(0, model_.traitNoise);
            if (market && i < market->traitShift.size()) value += market->traitShift[i];
            if (script_persona && exp_persona) {
                value += model_.personaWeight * (script_persona->shift[i] + exp_persona->shift[i]);
            } else if (exp_persona) {
                value += model_.personaWeight * exp_persona->shift[i];
            }
            r.traits.push_back(std::clamp(value, -1.0, 1.0));
        }

        std::vector<double> nudge(plan_.axes.size(), 0.0);
        if (!population_.impressions.empty() && model_.impressionsPerPerson > 0) {
            std::vector<double> axis_hits(plan_.axes.size(), 0.0);
            double mood = 0;
            for (int k = 0; k < model_.impressionsPerPerson; ++k) {
                const auto at = voice_rng.index(population_.impressions.size());
                const auto& tag = population_.impressions[at];
                r.impressions.push_back(tag.voiceIndex);
                if (tag.axis) {
                    nudge[*tag.axis] += tag.pull;
                    axis_hits[*tag.axis] += 1.0;
                }
                mood += tag.mood;
            }
            const auto n = static_cast<double>(model_.impressionsPerPerson);
            // その軸に言及した感想が 1 件以上あるときだけ、その軸の平均からのずれを加える。
            for (std::size_t a = 0; a < nudge.size(); ++a)
                nudge[a] = axis_hits[a] > 0 ? (nudge[a] / axis_hits[a] - mean_.pull[a]) : 0.0;
            // 平均の気分は件数に応じて全体を寄せ、1 件ずつの差は割り当てた人だけを動かす (blend_material と同じ考え方)。
            r.traits[EXPERIENCE_AXIS] =
                std::clamp(r.traits[EXPERIENCE_AXIS] + mood_shift_ + mood / n - mean_.mood, -1.0, 1.0);
        }

        const double intensity = std::max(0.2, 1.0 + trait_effect(r.traits, &RespondentAxis::onIntensity));
        for (std::size_t a = 0; a < plan_.axes.size(); ++a) {
            const auto& rule = plan_.rules[r.segment][a];
            // 「どれだけ割れるか」は経験則表、「誰がどちらへ寄るか」は人格の関心と人ごとの偶然が決める。
            double apart = rng.normal();
            if (exp_persona && concern_pulls_[r.persona][a])
                apart = std::sqrt(model_.concernShare) * *concern_pulls_[r.persona][a] + std::sqrt(1 - model_.concernShare) * apart;
            const double goal_pull = plan_.axes[a].goalEffect * r.traits[GOAL_AXIS];
            const double own = rule.pull + goal_pull + rule.spread * apart + model_.impressionWeight * nudge[a];
            r.preference.push_back(own * intensity);
        }

        if (model_.view.enabled) {
            const double score = view_score(r.traits) + view_rng.normal(0, VIEW_NOISE);
            r.view = score < view_cut_none_ ? ViewLevel::none : score >= view_cut_full_ ? ViewLevel::full : ViewLevel::glance;
            // 頭に置ける点の数。下限・中央・上限 を 1:2:1。読む深さによらず引く。
            const double u = view_rng.unit();
            const int lo = std::max(1, model_.view.capacityMin), hi = std::max(lo, model_.view.capacityMax);
            r.capacity = u < 0.25 ? lo : u < 0.75 ? (lo + hi) / 2 : hi;
        }

        const double satisfaction = model_.baseSatisfaction + model_.moodWeight * r.traits[EXPERIENCE_AXIS];
        r.statusQuoLikert = to_likert(satisfaction + rng.normal(0, model_.responseNoise));
        for (std::size_t p = 0; p < plan_.policies.size(); ++p)
            r.answers.push_back(model_.view.enabled ? limited_answer(r, p, rng, view_rng) : answer(r, plan_.policies[p].levels, p, rng));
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
    static std::string effective_default_mode(const Policy& p) {
        if (p.behavioral.defaultMode == "mandatory" || p.behavioral.defaultMode == "opt_in" ||
            p.behavioral.defaultMode == "opt_out")
            return p.behavioral.defaultMode;
        return "auto";
    }

    static double cpt_power(double x, double alpha) { return x > 0.0 ? std::pow(x, alpha) : 0.0; }

    /**
     * 変化の手間 (0 以下)。人ごとの抵抗 (現状への愛着ほど大きい) を必ず掛ける。愛着は賛否にここからしか効かないので、
     * 抜くと愛着の違いが答えから消える。symmetricSideEffects=false は v2.1 の大きさのまま。
     */
    double change_cost(double change_trait, double avg_change) const {
        const double resist = std::max(0.0, 1.0 + change_trait);
        return model_.symmetricSideEffects ? -SYMMETRIC_CHANGE_SCALE * model_.changeCost * resist * avg_change
                                           : -model_.changeCost * resist * avg_change;
    }

    /** 読む深さを決める点。熱量の高い人・今のままに愛着のある人ほど、告知を読む。 */
    static double view_score(const std::vector<double>& traits) { return traits[INVOLVEMENT_AXIS] + 0.5 * traits[ATTACHMENT_AXIS]; }

    /** その人に見えた分。どれも false なら何も読んでいない。 */
    struct Seen {
        std::vector<bool> effects;
        std::size_t count = 0;
        /** 見えた点の数 ÷ 見えうる点の数。 */
        double coverage = 0;
    };

    /**
     * 限られた見え方での答え。式は answer() のまま、見えた分だけを渡す。
     * 読んでいない人: 何も渡さない。1 点だけの人: 自分に効く大きさに比例して選んだ 1 点 (動く軸か副作用) だけを渡す。
     * 中身を読んだ人: 頭に置ける数まで、自分に効く順に渡す。
     */
    Answer limited_answer(const Respondent& r, std::size_t p, SurveyRng& rng, SurveyRng& view_rng) const {
        const auto& policy = plan_.policies[p];
        const double pick = view_rng.unit(), slip = view_rng.unit();

        // 見えうる点と、その人にとっての大きさ (全部読んだときの効用への寄与)。
        double change = 0;
        for (std::size_t a = 0; a < plan_.axes.size(); ++a) change += std::abs(policy.levels[a] - plan_.axes[a].statusQuo);
        const double blend = 1.0 / (model_.neutralWeight + change);
        const double se_blend = model_.symmetricSideEffects ? std::max(blend, 0.30) : 1.0;
        std::vector<Reason> items;
        for (std::size_t a = 0; a < plan_.axes.size(); ++a) {
            const double moved = policy.levels[a] - plan_.axes[a].statusQuo;
            if (std::abs(moved) >= 0.05) items.push_back({ReasonKind::axis, a, std::abs(blend * r.preference[a] * moved)});
        }
        for (std::size_t e = 0; e < policy.sideEffects.size(); ++e) {
            const auto& effect = policy.sideEffects[e];
            if (!effect.segmentId.empty() && effect.segmentId != plan_.segments[r.segment].id) continue;
            items.push_back({ReasonKind::side_effect, e, se_blend * model_.sideEffectScale * effect.strength});
        }
        const auto capacity = static_cast<std::size_t>(std::max(1, r.capacity));
        if (r.view == ViewLevel::full && items.size() <= capacity) return answer(r, policy.levels, p, rng);

        std::vector<Reason> kept;
        std::optional<Reason> focus;
        bool flipped = false;
        if (r.view == ViewLevel::full) {
            // 中身を読んでも、頭に置けるのは容量まで。自分に効く順に残す。
            kept = items;
            std::ranges::stable_sort(kept, [](const Reason& x, const Reason& y) { return x.amount > y.amount; });
            kept.resize(capacity);
        } else if (r.view == ViewLevel::glance && !items.empty()) {
            // 自分に関係の薄い点も、少しは目に入る。
            constexpr double kFloor = 0.05;
            double total = 0;
            for (const auto& item : items) total += item.amount + kFloor;
            double left = pick * total;
            std::size_t at = 0;
            for (; at + 1 < items.size(); ++at) {
                left -= items[at].amount + kFloor;
                if (left < 0) break;
            }
            focus = items[at];
            kept.push_back(items[at]);
            // 読み違い: 軸の向きを逆に受け取る。
            flipped = focus->kind == ReasonKind::axis && slip < model_.view.misread;
        }

        Seen seen;
        seen.effects.assign(policy.sideEffects.size(), false);
        seen.count = kept.size();
        seen.coverage = items.empty() ? 0.0 : static_cast<double>(kept.size()) / static_cast<double>(items.size());
        std::vector<double> levels;
        for (const auto& axis : plan_.axes) levels.push_back(axis.statusQuo);
        for (const auto& item : kept) {
            if (item.kind == ReasonKind::side_effect) {
                seen.effects[item.index] = true;
                continue;
            }
            const double moved = policy.levels[item.index] - plan_.axes[item.index].statusQuo;
            levels[item.index] = std::clamp(plan_.axes[item.index].statusQuo + (flipped ? -moved : moved), -1.0, 1.0);
        }
        auto out = answer(r, std::move(levels), p, rng, &seen);
        out.levels = policy.levels;
        out.focus = focus;
        out.held = kept.size();
        return out;
    }

    Answer answer(const Respondent& r, std::vector<double> levels, std::optional<std::size_t> policy, SurveyRng& rng,
                  const Seen* seen = nullptr) const {
        Answer out;
        out.policy = policy;
        double change = 0;
        for (std::size_t a = 0; a < plan_.axes.size(); ++a) change += std::abs(levels[a] - plan_.axes[a].statusQuo);
        // 動いた軸の望ましさは足さずに平均する。足すと、軸を多く動かす案ほど全員が両極端の答えになる。
        const double blend = 1.0 / (model_.neutralWeight + change);
        const double avg_change = change / static_cast<double>(plan_.axes.size());
        const double se_blend = model_.symmetricSideEffects ? std::max(blend, 0.30) : 1.0;

        std::vector<Reason> parts;
        double axis_gain = 0.0, axis_loss = 0.0;
        for (std::size_t a = 0; a < plan_.axes.size(); ++a) {
            const double g = blend * r.preference[a] * (levels[a] - plan_.axes[a].statusQuo);
            parts.push_back({ReasonKind::axis, a, g});
            if (g >= 0.0) axis_gain += g;
            else axis_loss += -g;
        }
        const double axis_net = axis_gain - axis_loss;

        // 1. 対称な合理的ベースライン (U_rat)
        const double change_trait = trait_effect(r.traits, &RespondentAxis::onChange);
        // behavioralModel=false の単独実行と behavioralModel=true 内の rationalUtility を厳密一致させる。
        const double obj_change_cost = change_cost(change_trait, avg_change);
        // 行動の層では、変化を嫌う人の抵抗を上乗せする。対称の計算では基準の側で数えた分を除き、二重に引かない。
        const double subj_scale =
            BEHAVIORAL_RESIST_SCALE - (model_.symmetricSideEffects ? SYMMETRIC_CHANGE_SCALE : 0.0);
        const double subj_change_cost =
            model_.behavioralModel ? -subj_scale * model_.changeCost * std::max(0.0, change_trait) * avg_change : 0.0;
        parts.push_back({ReasonKind::change, 0, obj_change_cost + subj_change_cost});

        const double rat_own = axis_net + obj_change_cost;
        const double opt = policy ? plan_.policies[*policy].optional : 0.0;
        const double rat_spared = 1.0 - opt;
        double rat_util = rat_own < 0.0 ? rat_own * rat_spared : rat_own;

        double side_effect_rat_sum = 0.0;
        if (policy) {
            const auto& effects = plan_.policies[*policy].sideEffects;
            for (std::size_t e = 0; e < effects.size(); ++e) {
                if (!effects[e].segmentId.empty() && effects[e].segmentId != plan_.segments[r.segment].id) continue;
                if (seen && !seen->effects[e]) continue;
                const double scope_scale = effects[e].scope == "personal" ? rat_spared : 1.0;
                const double se_amt = -se_blend * model_.sideEffectScale * effects[e].strength * scope_scale;
                side_effect_rat_sum += -se_amt;
                rat_util += se_amt;
                parts.push_back({ReasonKind::side_effect, e, se_amt});
            }
        }

        // 2. 行動経済学バイアス差分 (U_beh - U_rat)
        double utility = rat_util;
        double used_utility = rat_own - side_effect_rat_sum;
        double hurdle_default_shift = 0.0;

        if (model_.behavioralModel) {
            const double alpha = std::clamp(model_.cptAlpha, 0.5, 1.0);
            const double attach = r.traits[ATTACHMENT_AXIS];
            const double involve = r.traits[INVOLVEMENT_AXIS];
            const double social_t = r.traits[SOCIAL_AXIS];
            const double goal_t = r.traits[GOAL_AXIS];
            const double novelty_t = r.traits[NOVELTY_AXIS];

            // (a) CPT 価値関数・損失回避 (Tversky & Kahneman 1992; Brown et al. 2024 JEL λ ≈ 1.85)
            const double lambda_r =
                std::clamp(1.0 + (model_.lossAversion - 1.0) * (1.0 + 0.45 * attach + 0.20 * involve), 1.0, 3.2);
            const double cpt_axis =
                axis_net >= 0.0 ? cpt_power(axis_net, alpha) : -lambda_r * cpt_power(-axis_net, alpha);
            // Thaler (1985) 心的会計: 利得と損失が混在する施策では取り上げられる側の痛みがわずかに分離残存する。
            const double mixed_loss_sting = policy ? -0.15 * (lambda_r - 1.0) * std::min(axis_gain, axis_loss) : 0.0;
            const double se_loss_extra = -0.35 * (lambda_r - 1.0) * side_effect_rat_sum;

            double beh_own = cpt_axis + mixed_loss_sting + obj_change_cost + subj_change_cost;

            // (e) デフォルト効果・心理的リアクタンス (Johnson & Goldstein 2003)
            // 明示的に opt_in / opt_out が指定されたときだけ初期値の摩擦・リアクタンスを適用する (auto は中立)。
            const std::string mode = policy ? effective_default_mode(plan_.policies[*policy]) : std::string("auto");
            double eff_spared = rat_spared;
            double default_reactance = 0.0;
            if (policy) {
                if (mode == "opt_out") {
                    eff_spared = 1.0 - 0.55 * opt;
                    if (beh_own < 0.0) default_reactance = -0.5 * model_.defaultFriction * std::max(0.0, 0.5 + attach);
                    hurdle_default_shift = -model_.defaultFriction;
                } else if (mode == "opt_in") {
                    eff_spared = rat_spared;
                    hurdle_default_shift = model_.defaultFriction * std::max(0.2, 1.0 - 0.3 * novelty_t);
                }
            }
            const double beh_own_after_opt = beh_own < 0.0 ? beh_own * eff_spared : beh_own;
            const double opt_diff_from_rat_mode =
                beh_own < 0.0 ? beh_own * (eff_spared - rat_spared) : 0.0;
            out.bias.defaultEffect = opt_diff_from_rat_mode + default_reactance;
            if (std::abs(default_reactance) > 1e-9) parts.push_back({ReasonKind::default_reactance, 0, default_reactance});

            // 損失回避分の純差分 (default 変更による opt 差分を除いたもの)
            const double beh_own_at_rat_opt = beh_own < 0.0 ? beh_own * rat_spared : beh_own;
            const double rat_own_at_rat_opt = rat_own < 0.0 ? rat_own * rat_spared : rat_own;
            out.bias.lossAversion = (beh_own_at_rat_opt - rat_own_at_rat_opt) + se_loss_extra;

            // 軸理由・副作用理由を行動経済学適用後の実効大きさにスケール整合させる
            if (policy && beh_own < 0.0) {
                for (auto& part : parts)
                    if (part.kind == ReasonKind::axis || part.kind == ReasonKind::change) part.amount *= eff_spared;
            }
            if (policy && se_loss_extra < 0.0 && side_effect_rat_sum > 0.0) {
                const double se_mul = (side_effect_rat_sum - se_loss_extra) / side_effect_rat_sum;
                for (auto& part : parts)
                    if (part.kind == ReasonKind::side_effect) part.amount *= se_mul;
            }

            if (policy) {
                const auto& bp = plan_.policies[*policy].behavioral;
                // (b) サンクコスト・保有効果 (Arkes & Blumer 1985; Kahneman et al. 1990)
                if (bp.sunkCostThreat > 0.0) {
                    const double invest = std::clamp(0.5 + 0.35 * attach + 0.35 * involve, 0.0, 1.2);
                    out.bias.sunkCost = -model_.sunkCostWeight * bp.sunkCostThreat * invest;
                    parts.push_back({ReasonKind::sunk_cost, 0, out.bias.sunkCost});
                }
                // (c) Fehr-Schmidt 不公平回避 (Fehr & Schmidt 1999: 不利 α >> 有利 β = 0.25 α)
                if (bp.inequityTrigger > 0.0) {
                    const double alpha_i = model_.inequityAlpha * std::clamp(1.0 + 0.4 * social_t + 0.3 * goal_t, 0.2, 2.0);
                    const double beta_i = 0.25 * alpha_i;
                    const double disadv = std::max(0.0, policy_rat_max_[*policy] - rat_util);
                    const double adv = std::max(0.0, rat_util - policy_rat_min_[*policy]);
                    out.bias.inequity = bp.inequityTrigger * (-alpha_i * disadv - beta_i * adv);
                    parts.push_back({ReasonKind::inequity, 0, out.bias.inequity});
                }
                // (d) 現在バイアス (Laibson 1997 β-δ 割引)
                if (bp.delayedBenefit > 0.0 || bp.delayedCost > 0.0) {
                    const double beta_r = std::clamp(model_.presentBiasBeta + 0.15 * goal_t - 0.15 * novelty_t, 0.35, 1.0);
                    const double gain_mag = std::max(0.0, cpt_axis);
                    const double loss_mag = std::max(0.0, -cpt_axis) + side_effect_rat_sum - se_loss_extra;
                    out.bias.presentBias = -(1.0 - beta_r) * bp.delayedBenefit * gain_mag +
                                           (1.0 - beta_r) * bp.delayedCost * loss_mag;
                }
                // (f) 確率加重・確実性効果 (Tversky & Kahneman 1992)
                if (std::abs(bp.probabilitySalience) > 1e-9) {
                    const double s = bp.probabilitySalience;
                    out.bias.probabilitySalience =
                        s >= 0.0 ? model_.probabilitySalienceWeight * s * std::max(0.4, 1.0 + 0.3 * novelty_t)
                                 : model_.probabilitySalienceWeight * s * lambda_r;
                }
            }

            utility = rat_util + out.bias.total();
            // 使うかどうか (Granovetter 閾値) は、optional で不満回避する前の実効効用から判定する。
            used_utility = beh_own - side_effect_rat_sum + se_loss_extra + out.bias.sunkCost + out.bias.inequity +
                           out.bias.presentBias + out.bias.probabilitySalience;
            (void)beh_own_after_opt;
        } else {
            if (policy && rat_own < 0.0) {
                for (auto& part : parts)
                    if (part.kind == ReasonKind::axis || part.kind == ReasonKind::change) part.amount *= rat_spared;
            }
            utility = rat_util;
            used_utility = rat_own - side_effect_rat_sum;
        }

        // 見えていない部分は、そのときの気分で埋める。全部読んだ人には効かず、読んでいない人は気分だけで答える。
        if (seen) {
            const double fill = model_.view.stateFill * r.traits[EXPERIENCE_AXIS] * (1.0 - seen->coverage);
            rat_util += fill;
            utility += fill;
            used_utility += fill;
            if (std::abs(fill) > 1e-9) parts.push_back({ReasonKind::mood, 0, fill});
        }

        // 乱数は読む深さによらず 1 回引く (同じ人の、ほかの答えを変えないため)。読んでいない人の答えは揺らさない。
        const double drawn = rng.normal(0, model_.responseNoise);
        const double noise = seen && seen->count == 0 ? 0.0 : drawn;
        out.rationalUtility = rat_util + noise;
        out.rationalLikert = to_likert(out.rationalUtility);
        out.utility = utility + noise;
        out.likert = to_likert(out.utility);
        out.longTermUtility = (utility - out.bias.presentBias) + noise;
        out.longTermLikert = to_likert(out.longTermUtility);

        // 理由は、答えと同じ向きに効いたものから選ぶ。無ければ (答えの揺れだけで決まった人) 理由なし = amount 0。
        const int side = out.likert >= 4 ? 1 : out.likert <= 2 ? -1 : 0;
        for (const auto& part : parts)
            if ((side == 0 || part.amount * side > 0) && std::abs(part.amount) > std::abs(out.top.amount)) out.top = part;
        out.levels = std::move(levels);

        // 周りの割合 r がこれ以上なら 効用 - 壁 + 影響 * r >= 0 になる (Granovetter の閾値)。
        const double hurdle =
            std::max(0.0, model_.hurdle * (1.0 + trait_effect(r.traits, &RespondentAxis::onHurdle)) + hurdle_default_shift);
        const double social = std::max(0.0, model_.social * (1.0 + trait_effect(r.traits, &RespondentAxis::onSocial)));
        const double lack = hurdle - (used_utility + noise);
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
    std::vector<std::size_t> script_personas_;
    std::vector<std::size_t> exp_personas_;
    bool composite_personas_ = false;
    std::vector<double> policy_rat_max_;
    std::vector<double> policy_rat_min_;
    /** 読む深さの偶然のぶれ。熱量だけでは決まらない。 */
    static constexpr double VIEW_NOISE = 0.5;
    double view_cut_none_ = -1e9;
    double view_cut_full_ = 1e9;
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
        if (!in_range(axis.statusQuo, -1, 1) || !in_range(axis.goalEffect, -1, 1) ||
            !std::ranges::all_of(axis.stakes, [](const AxisStake& s) { return in_range(s.effect, -1, 1); }))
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
        const auto& bp = policy.behavioral;
        if (!bp.defaultMode.empty() && bp.defaultMode != "auto" && bp.defaultMode != "mandatory" &&
            bp.defaultMode != "opt_in" && bp.defaultMode != "opt_out")
            return "施策の defaultMode が不正です: " + policy.id;
        if (!in_range(bp.sunkCostThreat, 0, 1) || !in_range(bp.inequityTrigger, 0, 1) ||
            !in_range(bp.delayedBenefit, 0, 1) || !in_range(bp.delayedCost, 0, 1) ||
            !in_range(bp.probabilitySalience, -1, 1))
            return "施策の行動経済学プロファイルが範囲外です: " + policy.id;
        if (policy.levels.size() != plan.axes.size() ||
            !std::ranges::all_of(policy.levels, [](double v) { return in_range(v, -1, 1); }))
            return "施策の軸の値が不正です: " + policy.id;
        for (const auto& effect : policy.sideEffects) {
            if (!in_range(effect.strength, 0, 2)) return "副作用の大きさが範囲外です: " + policy.id;
            if (!effect.scope.empty() && effect.scope != "personal" && effect.scope != "external")
                return "副作用の範囲 (scope) が不正です: " + policy.id;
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
    if (!plan.markets.empty()) {
        if (plan.markets.size() > static_cast<std::size_t>(MAX_MARKETS)) return "市場数は最大 6 個までにしてください";
        if (!unique_ids(plan.markets)) return "市場 ID が空か重複しています";
        double market_total = 0;
        for (const auto& m : plan.markets) {
            if (!in_range(m.marketShare, 0, 1)) return "市場シェアが範囲外です: " + m.id;
            market_total += m.marketShare;
            if (!m.segmentShares.empty()) {
                if (m.segmentShares.size() != plan.segments.size()) return "市場のセグメント比の数が合いません: " + m.id;
                double seg_total = 0;
                for (const double v : m.segmentShares) {
                    if (!in_range(v, 0, 1)) return "市場のセグメント比が範囲外です: " + m.id;
                    seg_total += v;
                }
                if (seg_total <= 0) return "市場のセグメント比の合計が 0 です: " + m.id;
            }
            if (!m.traitShift.empty()) {
                if (m.traitShift.size() != RESPONDENT_AXES.size() ||
                    !std::ranges::all_of(m.traitShift, [](double v) { return in_range(v, -1, 1); }))
                    return "市場の特性シフトが不正です: " + m.id;
            }
        }
        if (market_total <= 0) return "市場シェアの合計が 0 です";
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
    SurveyRng view_rng(seed ^ 0x2545F4914F6CDD1Dull);
    const Panel panel(plan, population, model);
    std::vector<Respondent> out;
    out.reserve(static_cast<std::size_t>(std::max(0, n)));
    if (plan.markets.empty()) {
        for (int i = 0; i < n; ++i) out.push_back(panel.draw(i, random_profiles, rng, voice_rng, view_rng));
        return out;
    }
    // 国・地域別モード: 均等配分で各市場の精度を揃えた上で、marketShare による事後重み付け (Post-stratification) を行う。
    double total_share = 0;
    for (const auto& m : plan.markets) total_share += m.marketShare;
    const std::size_t markets = plan.markets.size();
    const int base = n / static_cast<int>(markets);
    const int rem = n % static_cast<int>(markets);
    int id = 0;
    for (std::size_t m = 0; m < markets; ++m) {
        const int count = base + (static_cast<int>(m) < rem ? 1 : 0);
        if (count <= 0) continue;
        const double weight = (plan.markets[m].marketShare / total_share) * (static_cast<double>(n) / static_cast<double>(count));
        for (int k = 0; k < count; ++k) {
            out.push_back(panel.draw(id++, random_profiles, rng, voice_rng, view_rng, &plan.markets[m], weight));
        }
    }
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
        out.plan.axes[a].goalEffect = std::clamp(out.plan.axes[a].goalEffect * scale(), -1.0, 1.0);
    }
    // セグメント構成比は揺らした後に合計 1.0 へ正規化する (天井クリップによる非対称歪みを防ぐ)。
    double share_sum = 0;
    for (auto& segment : out.plan.segments) {
        segment.share = std::max(1e-6, segment.share * scale());
        share_sum += segment.share;
    }
    if (share_sum > 0)
        for (auto& segment : out.plan.segments) segment.share /= share_sum;

    if (!out.plan.markets.empty()) {
        double msum = 0;
        for (auto& m : out.plan.markets) {
            m.marketShare = std::max(1e-6, m.marketShare * scale());
            msum += m.marketShare;
            if (!m.segmentShares.empty()) {
                double ssum = 0;
                for (auto& v : m.segmentShares) {
                    v = std::max(1e-6, v * scale());
                    ssum += v;
                }
                if (ssum > 0)
                    for (auto& v : m.segmentShares) v /= ssum;
            }
        }
        if (msum > 0)
            for (auto& m : out.plan.markets) m.marketShare /= msum;
    }

    for (auto& policy : out.plan.policies) {
        // optional の端点 (0 / 1) は構造的定義なので固定し、中間値 (0, 1) はロジット空間で対称に揺らす。
        if (policy.optional > 1e-6 && policy.optional < 1.0 - 1e-6) {
            const double logit = std::log(policy.optional / (1.0 - policy.optional)) + rng.uniform(-width, width) * 1.5;
            policy.optional = 1.0 / (1.0 + std::exp(-logit));
        }
        for (auto& effect : policy.sideEffects) effect.strength = std::clamp(effect.strength * scale(), 0.0, 2.0);
        policy.behavioral.sunkCostThreat = std::clamp(policy.behavioral.sunkCostThreat * scale(), 0.0, 1.0);
        policy.behavioral.inequityTrigger = std::clamp(policy.behavioral.inequityTrigger * scale(), 0.0, 1.0);
        policy.behavioral.delayedBenefit = std::clamp(policy.behavioral.delayedBenefit * scale(), 0.0, 1.0);
        policy.behavioral.delayedCost = std::clamp(policy.behavioral.delayedCost * scale(), 0.0, 1.0);
        policy.behavioral.probabilitySalience = std::clamp(policy.behavioral.probabilitySalience * scale(), -1.0, 1.0);
    }
    out.model.changeCost *= scale();
    out.model.hurdle *= scale();
    out.model.social *= scale();
    out.model.baseSatisfaction *= scale();
    out.model.moodWeight *= scale();
    out.model.responseNoise *= scale();
    out.model.neutralWeight = std::max(0.2, out.model.neutralWeight * scale());
    out.model.sideEffectScale = std::max(0.1, out.model.sideEffectScale * scale());
    out.model.personaWeight = std::max(0.0, out.model.personaWeight * scale());
    out.model.concernShare = std::clamp(out.model.concernShare * scale(), 0.05, 0.95);
    out.model.impressionWeight = std::max(0.0, out.model.impressionWeight * scale());
    out.model.lossAversion = std::clamp(1.0 + (out.model.lossAversion - 1.0) * scale(), 1.0, 3.2);
    out.model.sunkCostWeight = std::max(0.0, out.model.sunkCostWeight * scale());
    out.model.inequityAlpha = std::max(0.0, out.model.inequityAlpha * scale());
    out.model.presentBiasBeta = std::clamp(out.model.presentBiasBeta * scale(), 0.35, 1.0);
    out.model.defaultFriction = std::max(0.0, out.model.defaultFriction * scale());
    out.model.probabilitySalienceWeight = std::max(0.0, out.model.probabilitySalienceWeight * scale());
    return out;
}

} // namespace di::opinion_survey
