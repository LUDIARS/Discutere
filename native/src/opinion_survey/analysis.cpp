#include "opinion_survey/analysis.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <numeric>
#include <stdexcept>
#include <tuple>

#include "opinion_survey/respondent_axes.hpp"
#include "opinion_survey/sampling.hpp"

namespace di::opinion_survey {
namespace {

Interval interval(const std::vector<double>& values) { return {median(values), quantile(values, 0.05), quantile(values, 0.95)}; }

/** total を渡すと、数えられなかった回も分母に入れる (1〜2 回だけの一致を「そろった」と言わないため)。 */
double sign_share(const std::vector<double>& values, std::size_t total = 0) {
    if (values.empty()) return 0;
    const double mid = median(values);
    const auto same = std::ranges::count_if(values, [&](double v) { return v * mid > 0; });
    return static_cast<double>(same) / static_cast<double>(std::max(total, values.size()));
}

int side_of(const Answer& answer) { return answer.likert >= 4 ? 1 : answer.likert <= 2 ? -1 : 0; }

/** 1 施策の回答の集計 (事後重み対応)。 */
struct Tally {
    double support = 0, neutral = 0, against = 0, strongAgainst = 0;
    double rationalNet = 0, longTermNet = 0;
    BiasBreakdown bias;
    std::vector<std::optional<double>> thresholds;
    std::vector<double> weights;
    double net() const { return support - against; }
};

Tally tally(const std::vector<Respondent>& panel, std::size_t policy, const std::string* market_id = nullptr) {
    Tally t;
    double total_w = 0;
    for (const auto& r : panel) {
        if (market_id && r.marketId != *market_id) continue;
        const double w = market_id ? 1.0 : std::max(0.0, r.sampleWeight);
        const auto& answer = r.answers[policy];
        if (answer.likert >= 4) t.support += w;
        else if (answer.likert <= 2) t.against += w;
        else t.neutral += w;
        if (answer.likert == 1) t.strongAgainst += w;
        const int rat_side = answer.rationalLikert >= 4 ? 1 : answer.rationalLikert <= 2 ? -1 : 0;
        const int lt_side = answer.longTermLikert >= 4 ? 1 : answer.longTermLikert <= 2 ? -1 : 0;
        t.rationalNet += w * rat_side;
        t.longTermNet += w * lt_side;
        t.bias.lossAversion += w * answer.bias.lossAversion;
        t.bias.sunkCost += w * answer.bias.sunkCost;
        t.bias.inequity += w * answer.bias.inequity;
        t.bias.presentBias += w * answer.bias.presentBias;
        t.bias.defaultEffect += w * answer.bias.defaultEffect;
        t.bias.probabilitySalience += w * answer.bias.probabilitySalience;
        t.thresholds.push_back(answer.threshold);
        t.weights.push_back(w);
        total_w += w;
    }
    if (total_w > 0) {
        for (double* v : {&t.support, &t.neutral, &t.against, &t.strongAgainst, &t.rationalNet, &t.longTermNet,
                          &t.bias.lossAversion, &t.bias.sunkCost, &t.bias.inequity, &t.bias.presentBias,
                          &t.bias.defaultEffect, &t.bias.probabilitySalience})
            *v /= total_w;
    }
    return t;
}

double satisfied_share(const std::vector<Respondent>& panel) {
    double yes_w = 0, total_w = 0;
    for (const auto& r : panel) {
        const double w = std::max(0.0, r.sampleWeight);
        if (r.statusQuoLikert >= 4) yes_w += w;
        total_w += w;
    }
    return total_w > 0 ? yes_w / total_w : 0;
}

/** 施策と無関係な「新しさ志向」で 5 等分し、層ごとの 賛成 - 反対 を出す (事後重み対応)。 */
std::array<double, BANDS> net_by_band(const std::vector<Respondent>& panel, std::size_t policy) {
    std::vector<std::size_t> order(panel.size());
    std::iota(order.begin(), order.end(), std::size_t{0});
    std::ranges::stable_sort(order, [&](std::size_t a, std::size_t b) {
        return panel[a].traits[NOVELTY_AXIS] > panel[b].traits[NOVELTY_AXIS];
    });
    double total_w = 0;
    for (const auto idx : order) total_w += std::max(0.0, panel[idx].sampleWeight);
    std::array<double, BANDS> net{};
    std::array<double, BANDS> weight_sum{};
    double cum_w = 0;
    for (const auto idx : order) {
        const double w = std::max(0.0, panel[idx].sampleWeight);
        const double mid_frac = total_w > 0 ? (cum_w + 0.5 * w) / total_w : 0.0;
        const auto band = std::min<std::size_t>(BANDS - 1, static_cast<std::size_t>(mid_frac * static_cast<double>(BANDS)));
        net[band] += w * side_of(panel[idx].answers[policy]);
        weight_sum[band] += w;
        cum_w += w;
    }
    for (std::size_t b = 0; b < BANDS; ++b)
        if (weight_sum[b] > 0) net[b] /= weight_sum[b];
    return net;
}

std::optional<std::vector<double>> axis_effects(const Plan& plan, const std::vector<Respondent>& panel) {
    const auto data = build_regressors(plan, panel);
    const auto fit = fit_logistic(data.x, data.approve, data.cluster, 1e-4, data.sampleWeight);
    if (!fit.converged) return std::nullopt;
    std::vector<double> out(plan.axes.size(), 0.0);
    for (std::size_t a = 0; a < out.size(); ++a) out[a] = fit.ame[a + 1];
    return out;
}

/** 揺らしたやり直しの集計。[施策][回] で持つ。 */
struct Replicas {
    std::vector<std::vector<double>> support, neutral, against, strongAgainst, net, reach, best;
    std::vector<std::vector<double>> rationalNet, behavioralGap, longTermNet;
    std::vector<std::array<std::vector<double>, ADOPTER_GROUPS>> groups;
    std::vector<std::array<std::vector<double>, BANDS>> bandNets;
    std::vector<std::vector<DiffusionShape>> shapes;
    /** [軸][回] */
    std::vector<std::vector<double>> effects, wantsHigh;
    /** [軸][セグメント][回] / [施策][セグメント][回] */
    std::vector<std::vector<std::vector<double>>> segmentEffects, segmentNets, segmentLeans;
    /** 国・地域別: [市場][施策][回] */
    std::vector<std::vector<std::vector<double>>> marketSupport, marketNeutral, marketAgainst, marketNet, marketLean;
    std::vector<double> satisfied;
    std::vector<int> factionCounts;
    int convergedReplications = 0;
};

Replicas replicate(const Plan& plan, const Population& population, const SurveyOptions& options, int repl_respondents) {
    const auto policies = plan.policies.size();
    const auto markets = plan.markets.size();
    Replicas out;
    for (auto* field : {&out.support, &out.neutral, &out.against, &out.strongAgainst, &out.net, &out.reach, &out.best,
                        &out.rationalNet, &out.behavioralGap, &out.longTermNet})
        field->resize(policies);
    out.groups.resize(policies);
    out.bandNets.resize(policies);
    out.shapes.resize(policies);
    out.effects.resize(plan.axes.size());
    out.wantsHigh.resize(plan.axes.size());
    out.segmentEffects.assign(plan.axes.size(), std::vector<std::vector<double>>(plan.segments.size()));
    out.segmentNets.assign(policies, std::vector<std::vector<double>>(plan.segments.size()));
    out.segmentLeans.assign(policies, std::vector<std::vector<double>>(plan.segments.size()));
    if (markets > 0) {
        out.marketSupport.assign(markets, std::vector<std::vector<double>>(policies));
        out.marketNeutral.assign(markets, std::vector<std::vector<double>>(policies));
        out.marketAgainst.assign(markets, std::vector<std::vector<double>>(policies));
        out.marketNet.assign(markets, std::vector<std::vector<double>>(policies));
        out.marketLean.assign(markets, std::vector<std::vector<double>>(policies));
    }
    SurveyRng rng(options.seed ^ 0xA5A5A5A5A5A5A5A5ull);
    const int faction_stride = std::max(1, options.replications / 20);
    for (int i = 0; i < options.replications; ++i) {
        const auto shaken = perturb(plan, options.model, options.perturbation, rng);
        const auto panel = run_survey(shaken.plan, population, shaken.model, repl_respondents, options.randomProfiles, rng.next());
        std::vector<double> nets;
        for (std::size_t p = 0; p < policies; ++p) {
            const auto t = tally(panel, p);
            const auto d = analyze_diffusion(t.thresholds, t.weights);
            out.support[p].push_back(t.support);
            out.neutral[p].push_back(t.neutral);
            out.against[p].push_back(t.against);
            out.strongAgainst[p].push_back(t.strongAgainst);
            out.net[p].push_back(t.net());
            out.rationalNet[p].push_back(t.rationalNet);
            out.behavioralGap[p].push_back(t.net() - t.rationalNet);
            out.longTermNet[p].push_back(t.longTermNet);
            out.reach[p].push_back(d.reach);
            out.shapes[p].push_back(d.shape);
            for (std::size_t g = 0; g < ADOPTER_GROUPS; ++g) out.groups[p][g].push_back(d.groups[g]);
            const auto bands = net_by_band(panel, p);
            for (std::size_t b = 0; b < BANDS; ++b) out.bandNets[p][b].push_back(bands[b]);
            nets.push_back(t.net());

            std::vector<double> net(plan.segments.size(), 0.0), people_w(plan.segments.size(), 0.0);
            for (const auto& r : panel) {
                const double w = std::max(0.0, r.sampleWeight);
                net[r.segment] += w * side_of(r.answers[p]);
                people_w[r.segment] += w;
            }
            for (std::size_t s = 0; s < net.size(); ++s)
                if (people_w[s] > 0) {
                    out.segmentNets[p][s].push_back(net[s] / people_w[s]);
                    out.segmentLeans[p][s].push_back(net[s] / people_w[s] - t.net());
                }

            for (std::size_t m = 0; m < markets; ++m) {
                const auto mt = tally(panel, p, &plan.markets[m].id);
                out.marketSupport[m][p].push_back(mt.support);
                out.marketNeutral[m][p].push_back(mt.neutral);
                out.marketAgainst[m][p].push_back(mt.against);
                out.marketNet[m][p].push_back(mt.net());
                out.marketLean[m][p].push_back(mt.net() - t.net());
            }
        }
        const auto best = static_cast<std::size_t>(std::ranges::max_element(nets) - nets.begin());
        for (std::size_t p = 0; p < policies; ++p) out.best[p].push_back(p == best ? 1 : 0);
        // 収束しなかったリプリケーションは 0 を混ぜずにスキップする。
        if (const auto effects = axis_effects(shaken.plan, panel)) {
            ++out.convergedReplications;
            for (std::size_t a = 0; a < effects->size(); ++a) out.effects[a].push_back((*effects)[a]);
        }
        double total_w = 0;
        for (const auto& r : panel) total_w += std::max(0.0, r.sampleWeight);
        for (std::size_t a = 0; a < plan.axes.size(); ++a) {
            double high_w = 0;
            for (const auto& r : panel)
                if (r.preference[a] > 0) high_w += std::max(0.0, r.sampleWeight);
            out.wantsHigh[a].push_back(total_w > 0 ? high_w / total_w : 0.0);
        }
        for (std::size_t s = 0; s < plan.segments.size(); ++s) {
            // 層ごとの行は少ないので、分離しても止まらない線形確率モデルで読む。人が少なすぎる回は数えない。
            const auto part = build_regressors(shaken.plan, panel, s);
            if (part.x.rows < 5 * part.x.cols) continue;
            const auto fit = fit_linear(part.x, part.approve, part.cluster, 1e-6, part.sampleWeight);
            if (!fit.converged) continue;
            for (std::size_t a = 0; a < plan.axes.size(); ++a) out.segmentEffects[a][s].push_back(fit.beta[a + 1]);
        }
        if (i % faction_stride == 0) out.factionCounts.push_back(detect_faction_count(shaken.plan, panel, rng.next()));
        out.satisfied.push_back(satisfied_share(panel));
    }
    return out;
}

double mean(const std::vector<double>& values) {
    return values.empty() ? 0 : std::accumulate(values.begin(), values.end(), 0.0) / static_cast<double>(values.size());
}

std::vector<ReasonCount> count_reasons(const std::vector<Respondent>& panel, std::size_t policy) {
    std::map<std::tuple<int, int, std::size_t>, ReasonCount> counts;
    std::map<std::tuple<int, int, std::size_t>, double> clearest;
    for (const auto& r : panel) {
        const auto& answer = r.answers[policy];
        const int side = side_of(answer);
        if (answer.top.amount == 0) continue;
        const std::tuple key{side, static_cast<int>(answer.top.kind), answer.top.index};
        auto& entry = counts[key];
        entry.side = side;
        entry.kind = answer.top.kind;
        entry.index = answer.top.index;
        ++entry.count;
        // 代表は、向きと理由の向きがそろっていて最もはっきりした人にする。
        const double clear = side == 0 ? -std::abs(answer.utility) : side * answer.top.amount;
        if (entry.count == 1 || clear > clearest[key]) {
            clearest[key] = clear;
            entry.respondent = r.id;
        }
    }
    std::vector<ReasonCount> out;
    for (const auto& [key, entry] : counts) out.push_back(entry);
    std::ranges::stable_sort(out, [](const ReasonCount& a, const ReasonCount& b) { return a.count > b.count; });
    return out;
}

Verdict judge(const DirectionResult& d) {
    bool up = false, down = false;
    for (std::size_t s = 0; s < d.bySegment.size(); ++s) {
        if (!clear_side(d.bySegment[s], d.segmentSignShare[s])) continue;
        (d.bySegment[s].mid > 0 ? up : down) = true;
    }
    if (d.signShare < SURE || !d.linearAgrees) return up && down ? Verdict::split : Verdict::undecided;
    if (d.check.status == RealityStatus::mismatch) return Verdict::contradicted;
    if (d.atEnd) return Verdict::kept;
    const double size = std::abs(d.effect.mid);
    return size >= 0.10 ? Verdict::strong : size >= 0.05 ? Verdict::medium : Verdict::weak;
}

std::string judge_chasm(double share) { return share >= 0.8 ? "yes" : share <= 0.2 ? "no" : "undecided"; }

std::vector<Ablation> ablate(const Plan& plan, const Population& population, const SurveyOptions& options, int respondents,
                             const std::vector<Respondent>& base) {
    const auto base_effects = axis_effects(plan, base).value_or(std::vector<double>(plan.axes.size(), 0.0));
    std::vector<Ablation> out;
    const auto measure = [&](std::string id, std::string label, const Plan& p, const Population& pop, const ModelParams& model) {
        const auto panel = run_survey(p, pop, model, respondents, options.randomProfiles, options.seed);
        Ablation a{std::move(id), std::move(label), {}, {}, 0};
        double changed_w = 0, total_w = 0;
        for (std::size_t r = 0; r < panel.size(); ++r) {
            const double w = std::max(0.0, panel[r].sampleWeight);
            for (std::size_t i = 0; i < p.policies.size(); ++i) {
                changed_w += side_of(panel[r].answers[i]) != side_of(base[r].answers[i]) ? w : 0;
                total_w += w;
            }
        }
        a.answersChanged = total_w > 0 ? changed_w / total_w : 0;
        for (std::size_t i = 0; i < p.policies.size(); ++i) a.netChange.push_back(tally(panel, i).net() - tally(base, i).net());
        const auto effects = axis_effects(p, panel).value_or(std::vector<double>(plan.axes.size(), 0.0));
        for (std::size_t i = 0; i < effects.size(); ++i) a.effectChange.push_back(effects[i] - base_effects[i]);
        out.push_back(std::move(a));
    };

    Plan no_rules = plan;
    for (auto& row : no_rules.rules)
        for (auto& cell : row) cell.pull = 0;
    measure("rules", "LLM の経験則", no_rules, population, options.model);
    ModelParams no_persona = options.model;
    no_persona.personaWeight = 0;
    no_persona.concernShare = 0;
    measure("personas", "Histrio の人格", plan, population, no_persona);
    if (!population.impressions.empty()) {
        Population no_voices = population;
        no_voices.impressions.clear();
        measure("impressions", "感想のばらつき", plan, no_voices, options.model);
    }
    ModelParams no_side = options.model;
    no_side.sideEffectScale = 0;
    measure("side_effects", "副作用の見積もり", plan, population, no_side);
    if (options.model.behavioralModel) {
        ModelParams rational_only = options.model;
        rational_only.behavioralModel = false;
        measure("behavioral_bias", "行動経済学バイアス (非合理なズレ)", plan, population, rational_only);
    }
    if (options.model.view.enabled) {
        ModelParams all_read = options.model;
        all_read.view.enabled = false;
        measure("limited_view", "読む深さの限り (全員が全部読んだ場合との差)", plan, population, all_read);
    }
    return out;
}

/** 1 ポイントに丸めた 賛成 - 反対 の高い順の順位 (1 から、同じ値は同順位)。 */
std::vector<int> ranks_of(const std::vector<double>& nets) {
    std::vector<int> out;
    for (const double net : nets)
        out.push_back(1 + static_cast<int>(std::ranges::count_if(nets, [&](double other) {
            return std::round(other * 100) > std::round(net * 100);
        })));
    return out;
}

LimitedViewResult what_if_limited(const Plan& plan, const Population& population, const SurveyOptions& options, int respondents,
                                  const std::vector<Respondent>& base) {
    LimitedViewResult out;
    out.assumed = options.model.view;
    out.assumed.enabled = true;
    const std::size_t count = plan.policies.size();
    std::vector<double> base_net, base_neutral;
    for (std::size_t i = 0; i < count; ++i) {
        const auto t = tally(base, i);
        base_net.push_back(t.net());
        base_neutral.push_back(t.neutral);
    }
    const auto base_rank = ranks_of(base_net);
    out.policies.resize(count);

    // 既定の割合、読む人が少ない場合、多い場合。乱数の系列は同じなので、多い場合に読む人は少ない場合に読む人を含む。
    // 多い場合の「中身を読む人」は 41%: 共有されたリンクの 59% は一度も開かれていなかった (Gabielkov ら 2016, ACM SIGMETRICS)。
    const double none = std::clamp(out.assumed.noneShare, 0.0, 1.0), full = std::clamp(out.assumed.fullShare, 0.0, 1.0 - none);
    const std::array<std::pair<double, double>, 3> settings{{{none, full},
                                                              {std::min(0.9, none + 0.15), std::max(0.05, full - 0.10)},
                                                              {std::max(0.05, none - 0.15), std::max(full, LIMITED_VIEW_MOST_READERS)}}};
    for (std::size_t k = 0; k < settings.size(); ++k) {
        ModelParams model = options.model;
        model.view = out.assumed;
        model.view.noneShare = settings[k].first;
        model.view.fullShare = settings[k].second;
        const auto panel = run_survey(plan, population, model, respondents, options.randomProfiles, options.seed);
        std::vector<double> nets;
        for (std::size_t i = 0; i < count; ++i) {
            const auto t = tally(panel, i);
            nets.push_back(t.net());
            const double change = t.net() - base_net[i];
            auto& policy = out.policies[i];
            if (k == 0) {
                policy.netChange = {change, change, change};
                policy.neutralChange = t.neutral - base_neutral[i];
            } else {
                policy.netChange.lo = std::min(policy.netChange.lo, change);
                policy.netChange.hi = std::max(policy.netChange.hi, change);
            }
        }
        const auto rank = ranks_of(nets);
        out.rankChanged = out.rankChanged || rank != base_rank;
        if (k != 0) continue;

        double total_w = 0, changed_w = 0;
        std::array<double, 3> level_w{};
        for (std::size_t r = 0; r < panel.size(); ++r) {
            const double w = std::max(0.0, panel[r].sampleWeight);
            total_w += w;
            level_w[static_cast<std::size_t>(panel[r].view)] += w;
            for (std::size_t i = 0; i < count; ++i) changed_w += side_of(panel[r].answers[i]) != side_of(base[r].answers[i]) ? w : 0;
        }
        if (total_w > 0) {
            out.noneShare = level_w[0] / total_w;
            out.glanceShare = level_w[1] / total_w;
            out.fullShare = level_w[2] / total_w;
            out.answersChanged = changed_w / (total_w * static_cast<double>(std::max<std::size_t>(1, count)));
        }
        for (std::size_t i = 0; i < count; ++i) {
            out.policies[i].rank = base_rank[i];
            out.policies[i].rankLimited = rank[i];
            // いちばん多く見られた点。軸と副作用を 1 本の表に並べて数える。
            std::vector<double> seen(plan.axes.size() + plan.policies[i].sideEffects.size(), 0.0);
            double glance_w = 0;
            for (const auto& r : panel) {
                const auto& focus = r.answers[i].focus;
                if (!focus) continue;
                const double w = std::max(0.0, r.sampleWeight);
                seen[focus->kind == ReasonKind::axis ? focus->index : plan.axes.size() + focus->index] += w;
                glance_w += w;
            }
            if (glance_w <= 0) continue;
            const auto top = static_cast<std::size_t>(std::ranges::max_element(seen) - seen.begin());
            out.policies[i].focus = top < plan.axes.size() ? Reason{ReasonKind::axis, top, 0} : Reason{ReasonKind::side_effect, top - plan.axes.size(), 0};
            out.policies[i].focusShare = seen[top] / glance_w;
        }
    }
    return out;
}

} // namespace

bool clear_side(const Interval& value, double sign_share) { return sign_share >= SURE && std::abs(value.mid) >= 0.05; }

std::string_view verdict_id(Verdict verdict) {
    switch (verdict) {
    case Verdict::strong: return "strong";
    case Verdict::medium: return "medium";
    case Verdict::weak: return "weak";
    case Verdict::split: return "split";
    case Verdict::kept: return "kept";
    case Verdict::undecided: return "undecided";
    case Verdict::contradicted: return "contradicted";
    }
    return "undecided";
}

std::string_view verdict_label(Verdict verdict) {
    switch (verdict) {
    case Verdict::strong: return "強い";
    case Verdict::medium: return "中くらい";
    case Verdict::weak: return "弱い";
    case Verdict::split: return "層で割れる";
    case Verdict::kept: return "今のままを支持";
    case Verdict::undecided: return "判定不能";
    case Verdict::contradicted: return "保留 (実際の感想と逆)";
    }
    return "";
}

std::vector<std::string> regressor_names(const Plan& plan) {
    std::vector<std::string> names{"intercept"};
    for (const auto& axis : plan.axes) names.push_back("axis:" + axis.id);
    names.emplace_back("change");
    for (const auto& axis : RESPONDENT_AXES) names.push_back("person:" + std::string(axis.id));
    return names;
}

Regressors build_regressors(const Plan& plan, const std::vector<Respondent>& panel, std::optional<std::size_t> segment) {
    const std::size_t axes = plan.axes.size();
    std::size_t rows = 0;
    const auto wanted = [&](const Respondent& r) { return !segment || r.segment == *segment; };
    for (const auto& r : panel)
        if (wanted(r)) rows += static_cast<std::size_t>(std::ranges::count_if(r.answers, [](const Answer& a) { return !a.policy; }));
    Regressors out;
    out.x = Matrix(rows, 1 + axes + 1 + RESPONDENT_AXES.size());
    // どの軸も端にいて片側にしか動けないと、変化量は軸の列の足し合わせになり、分けて推定できない。そのときは列を空にする。
    const bool separable = std::ranges::any_of(plan.axes, [](const PolicyAxis& a) { return std::abs(a.statusQuo) < AT_END; });
    std::size_t row = 0;
    for (const auto& r : panel) {
        if (!wanted(r)) continue;
        for (const auto& answer : r.answers) {
            if (answer.policy) continue;
            out.x.at(row, 0) = 1;
            double change = 0;
            for (std::size_t a = 0; a < axes; ++a) {
                const double moved = answer.levels[a] - plan.axes[a].statusQuo;
                out.x.at(row, 1 + a) = moved;
                change += std::abs(moved);
            }
            if (separable) out.x.at(row, 1 + axes) = change / static_cast<double>(axes);
            for (std::size_t t = 0; t < RESPONDENT_AXES.size(); ++t) out.x.at(row, 2 + axes + t) = r.traits[t];
            out.approve.push_back(answer.likert >= 4 ? 1 : 0);
            out.score.push_back(answer.likert);
            out.cluster.push_back(r.id);
            out.sampleWeight.push_back(std::max(0.0, r.sampleWeight));
            ++row;
        }
    }
    return out;
}

SurveyResult analyze_survey(const SurveyInput& input) {
    const auto& o = input.options;
    if (auto problem = plan_problem(input.plan); !problem.empty()) throw std::invalid_argument(problem);
    constexpr int kMaxRespondents = PER_MARKET_RESPONDENTS * MAX_MARKETS;
    if (o.respondents < 100 || o.respondents > kMaxRespondents || o.replications < 20 || o.replications > 500 ||
        o.replicationRespondents < 100 || o.replicationRespondents > kMaxRespondents || o.randomProfiles < 2 || o.randomProfiles > 20)
        throw std::invalid_argument("回答者数かやり直しの回数が範囲外です");

    // 国・地域別モードで既定の単一市場人数がそのまま渡されたときは、1 市場あたり固定人数へ自動展開する。
    int effective_respondents = o.respondents;
    int effective_repl_respondents = o.replicationRespondents;
    if (!input.plan.markets.empty()) {
        const int m = static_cast<int>(input.plan.markets.size());
        if (effective_respondents == SINGLE_MARKET_RESPONDENTS) effective_respondents = PER_MARKET_RESPONDENTS * m;
        if (effective_repl_respondents == SINGLE_MARKET_REPL_RESPONDENTS) effective_repl_respondents = PER_MARKET_REPL_RESPONDENTS * m;
    }

    SurveyResult result;
    result.materialVoices = static_cast<int>(input.material.size());
    result.holdoutVoices = static_cast<int>(input.holdout.size());
    result.blended = blend_material(input.plan, input.material);
    result.symmetricSideEffects = input.options.model.symmetricSideEffects;
    result.behavioralModel = input.options.model.behavioralModel;
    const Plan& plan = result.blended;
    const Population population{input.personas, input.material};

    result.panel = run_survey(plan, population, o.model, effective_respondents, o.randomProfiles, o.seed);
    const auto& panel = result.panel;
    const auto replicas = replicate(plan, population, o, effective_repl_respondents);

    const auto data = build_regressors(plan, panel);
    const auto logistic = fit_logistic(data.x, data.approve, data.cluster, 1e-4, data.sampleWeight);
    const auto linear = fit_linear(data.x, data.score, data.cluster, 1e-6, data.sampleWeight);
    result.fit = {data.x.rows, logistic.r2, linear.r2, regressor_names(plan), logistic.beta, logistic.se,
                  replicas.convergedReplications, o.replications};
    result.satisfied = interval(replicas.satisfied);
    result.multidim = analyze_multidim(plan, panel, o.seed);
    if (!replicas.factionCounts.empty()) {
        const int base_k = std::max<int>(1, static_cast<int>(result.multidim.clusters.size()));
        const auto total_fc = static_cast<double>(replicas.factionCounts.size());
        const auto split_n = std::ranges::count_if(replicas.factionCounts, [](int k) { return k >= 2; });
        const auto same_n = std::ranges::count(replicas.factionCounts, base_k);
        result.multidim.factionSplitShare = static_cast<double>(split_n) / total_fc;
        result.multidim.clusterKShare = static_cast<double>(same_n) / total_fc;
        result.multidim.clusterStable =
            base_k >= 2 ? (result.multidim.factionSplitShare >= 0.5 && result.multidim.clusterKShare >= 0.5)
                        : (result.multidim.factionSplitShare < 0.5);
    }

    for (std::size_t a = 0; a < plan.axes.size(); ++a) {
        DirectionResult d;
        d.axis = a;
        d.effect = interval(replicas.effects[a]);
        d.signShare = sign_share(replicas.effects[a], static_cast<std::size_t>(o.replications));
        d.linearAgrees = linear.converged && linear.beta[a + 1] * d.effect.mid > 0;
        for (const auto& effects : replicas.segmentEffects[a]) {
            d.bySegment.push_back(interval(effects));
            d.segmentSignShare.push_back(sign_share(effects, static_cast<std::size_t>(o.replications)));
        }
        d.check = check_axis(input.holdout, a, median(replicas.wantsHigh[a]));
        d.atEnd = plan.axes[a].statusQuo * (d.effect.mid >= 0 ? 1 : -1) >= AT_END;
        d.verdict = judge(d);
        result.directions.push_back(std::move(d));
    }

    ModelParams strict = o.model, optimistic = o.model;
    strict.sideEffectScale *= 1.5;
    strict.changeCost *= 1.5;
    optimistic.sideEffectScale *= 0.5;
    optimistic.changeCost *= 0.5;
    const auto strict_panel = run_survey(plan, population, strict, effective_respondents, o.randomProfiles, o.seed);
    const auto optimistic_panel = run_survey(plan, population, optimistic, effective_respondents, o.randomProfiles, o.seed);

    for (std::size_t p = 0; p < plan.policies.size(); ++p) {
        PolicyResult r;
        r.policy = p;
        r.support = interval(replicas.support[p]);
        r.neutral = interval(replicas.neutral[p]);
        r.against = interval(replicas.against[p]);
        r.strongAgainst = interval(replicas.strongAgainst[p]);
        r.rationalNet = interval(replicas.rationalNet[p]);
        r.behavioralGap = interval(replicas.behavioralGap[p]);
        r.longTermNet = interval(replicas.longTermNet[p]);
        r.signShare = sign_share(replicas.net[p]);
        r.bestShare = mean(replicas.best[p]);
        double loud_w = 0, loud_against_w = 0;
        for (const auto& person : panel) {
            if (person.traits[INVOLVEMENT_AXIS] < 0.3) continue;
            const double w = std::max(0.0, person.sampleWeight);
            loud_w += w;
            if (person.answers[p].likert == 1) loud_against_w += w;
        }
        r.loudStrongAgainst = loud_w > 0 ? loud_against_w / loud_w : 0;
        for (const auto& nets : replicas.segmentNets[p]) {
            r.netBySegment.push_back(interval(nets));
            r.segmentSignShare.push_back(sign_share(nets, static_cast<std::size_t>(o.replications)));
        }
        for (const auto& leans : replicas.segmentLeans[p]) {
            r.leanBySegment.push_back(interval(leans));
            r.segmentLeanShare.push_back(sign_share(leans, static_cast<std::size_t>(o.replications)));
        }
        // 新しさ志向 5 層の賛否は 1 回の試行ではなく、リプリケーションの中央値から読む。
        for (std::size_t b = 0; b < BANDS; ++b) r.netByBand[b] = median(replicas.bandNets[p][b]);
        r.bandSlope = theil_sen({r.netByBand.begin(), r.netByBand.end()});
        SupportShape shape{r.netByBand, r.support.mid, r.against.mid, false, false, r.signShare};
        for (std::size_t s = 0; s < r.netBySegment.size(); ++s)
            if (clear_side(r.netBySegment[s], r.segmentSignShare[s])) (r.netBySegment[s].mid > 0 ? shape.segmentFor : shape.segmentAgainst) = true;
        r.pattern = classify_support(shape);
        r.strictNet = tally(strict_panel, p).net();
        r.optimisticNet = tally(optimistic_panel, p).net();
        const auto base_tally = tally(panel, p);
        r.biasBreakdown = base_tally.bias;
        r.diffusion = analyze_diffusion(base_tally.thresholds, base_tally.weights);
        for (std::size_t g = 0; g < ADOPTER_GROUPS; ++g) r.groups[g] = interval(replicas.groups[p][g]);
        r.reach = interval(replicas.reach[p]);
        const auto& shapes = replicas.shapes[p];
        const auto share_of = [&](DiffusionShape candidate) {
            return static_cast<double>(std::ranges::count(shapes, candidate)) / static_cast<double>(shapes.size());
        };
        // 形は 1 回の計算ではなく、やり直しでいちばん多く出たものを見せる。
        r.shape = r.diffusion.shape;
        for (const auto candidate : shapes)
            if (share_of(candidate) > share_of(r.shape)) r.shape = candidate;
        r.shapeShare = share_of(r.shape);
        r.chasmShare = share_of(DiffusionShape::chasm);
        r.chasm = judge_chasm(r.chasmShare);
        r.reasons = count_reasons(panel, p);
        result.policies.push_back(std::move(r));
    }

    if (!plan.markets.empty()) {
        double total_share = 0;
        for (const auto& m : plan.markets) total_share += m.marketShare;
        for (std::size_t m = 0; m < plan.markets.size(); ++m) {
            MarketResult mr;
            mr.id = plan.markets[m].id;
            mr.label = plan.markets[m].label;
            mr.marketShare = total_share > 0 ? plan.markets[m].marketShare / total_share : 0;
            mr.respondents = static_cast<int>(std::ranges::count_if(panel, [&](const Respondent& r) { return r.marketId == mr.id; }));
            for (std::size_t p = 0; p < plan.policies.size(); ++p) {
                mr.policies.push_back({p, interval(replicas.marketSupport[m][p]), interval(replicas.marketNeutral[m][p]),
                                       interval(replicas.marketAgainst[m][p]), interval(replicas.marketNet[m][p]),
                                       interval(replicas.marketLean[m][p]),
                                       sign_share(replicas.marketLean[m][p], static_cast<std::size_t>(o.replications))});
            }
            result.byMarket.push_back(std::move(mr));
        }
    }

    result.ablations = ablate(plan, population, o, effective_respondents, panel);
    if (!o.model.view.enabled) result.limitedView = what_if_limited(plan, population, o, effective_respondents, panel);
    return result;
}

} // namespace di::opinion_survey
