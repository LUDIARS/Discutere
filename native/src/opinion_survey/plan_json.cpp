#include "opinion_survey/plan_json.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <stdexcept>

#include "base/strings.hpp"
#include "opinion_survey/respondent_axes.hpp"

namespace di::opinion_survey {
namespace {

std::string text(const Json& object, std::string_view key, std::int64_t max, bool required = true) {
    auto value = str::js_slice(str::trim(str::collapse_whitespace(json_string(object, key))), 0, max);
    if (required && value.empty()) throw std::runtime_error("「" + std::string(key) + "」がありません");
    return value;
}

std::string identifier(const Json& object, std::string_view key = "id") {
    auto id = str::trim(json_string(object, key));
    const bool ok = !id.empty() && id.size() <= 40 && std::ranges::all_of(id, [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-';
    });
    if (!ok) throw std::runtime_error("ID は半角英数字と _ - だけにしてください: " + str::js_slice(id, 0, 40));
    return id;
}

double number(const Json& object, std::string_view key, double lo, double hi) {
    const auto value = json_opt_number(object, key);
    if (!value || !std::isfinite(*value)) throw std::runtime_error("「" + std::string(key) + "」が数値ではありません");
    if (*value < lo || *value > hi) throw std::runtime_error("「" + std::string(key) + "」が範囲外です");
    return *value;
}

Json interval_json(const Interval& v) { return Json{{"mid", v.mid}, {"lo", v.lo}, {"hi", v.hi}}; }

std::string_view kind_id(ReasonKind kind) {
    switch (kind) {
    case ReasonKind::axis: return "axis";
    case ReasonKind::side_effect: return "side_effect";
    case ReasonKind::change: return "change";
    case ReasonKind::mood: return "mood";
    case ReasonKind::sunk_cost: return "sunk_cost";
    case ReasonKind::inequity: return "inequity";
    case ReasonKind::default_reactance: return "default_reactance";
    }
    return "axis";
}

Json diffusion_json(const Diffusion& d) {
    Json out{{"shape", shape_id(d.shape)}, {"shapeLabel", shape_label(d.shape)}, {"reach", d.reach}, {"ceiling", d.ceiling},
             {"curve", d.curve}};
    out["tipping"] = d.tipping ? Json(*d.tipping) : Json(nullptr);
    out["textbookGap"] = d.textbookGap ? Json(*d.textbookGap) : Json(nullptr);
    return out;
}

/** toward = -1 なら符号を逆にして、「寄せる側」へ動かしたときの値にする。 */
Json interval_toward(const Interval& i, int toward) {
    return interval_json(toward >= 0 ? i : Interval{-i.mid, -i.hi, -i.lo});
}

Json segments_json(const Plan& plan, const std::vector<Interval>& values, const std::vector<double>& sign_shares, int toward) {
    Json out = Json::array();
    for (std::size_t s = 0; s < plan.segments.size(); ++s)
        out.push_back({{"id", plan.segments[s].id}, {"label", plan.segments[s].label}, {"value", interval_toward(values[s], toward)},
                       {"clear", clear_side(values[s], sign_shares[s])}});
    return out;
}

Json policy_json(const Plan& plan, const PolicyResult& r, bool behavioral) {
    const auto& policy = plan.policies[r.policy];
    Json out{{"id", policy.id},
             {"label", policy.label},
             {"support", interval_json(r.support)},
             {"neutral", interval_json(r.neutral)},
             {"against", interval_json(r.against)},
             {"strongAgainst", interval_json(r.strongAgainst)},
             {"loudStrongAgainst", r.loudStrongAgainst},
             {"signShare", r.signShare},
             {"bestShare", r.bestShare},
             {"bySegment", segments_json(plan, r.netBySegment, r.segmentSignShare, 1)},
             {"leanBySegment", segments_json(plan, r.leanBySegment, r.segmentLeanShare, 1)},
             {"netByBand", r.netByBand},
             {"bandSlope", r.bandSlope},
             {"pattern", pattern_id(r.pattern)},
             {"patternLabel", pattern_label(r.pattern)},
             {"strictNet", r.strictNet},
             {"optimisticNet", r.optimisticNet},
             {"diffusion", diffusion_json(r.diffusion)},
             {"reach", interval_json(r.reach)},
             {"shape", shape_id(r.shape)},
             {"shapeLabel", shape_label(r.shape)},
             {"shapeShare", r.shapeShare},
             {"chasmShare", r.chasmShare},
             {"chasm", r.chasm}};
    Json groups = Json::array();
    for (std::size_t g = 0; g < ADOPTER_GROUPS; ++g)
        groups.push_back({{"id", ADOPTER_GROUP_IDS[g]}, {"label", ADOPTER_GROUP_LABELS[g]}, {"share", interval_json(r.groups[g])}});
    out["groups"] = std::move(groups);
    // 行動の層を切った計算では 0 になるだけなので、入れたときだけ書く (報告と画面は、この欄があるときだけ節を出す)。
    if (behavioral) {
        out["rationalNet"] = interval_json(r.rationalNet);
        out["behavioralGap"] = interval_json(r.behavioralGap);
        out["longTermNet"] = interval_json(r.longTermNet);
        out["biasBreakdown"] = {{"lossAversion", r.biasBreakdown.lossAversion},
                                {"sunkCost", r.biasBreakdown.sunkCost},
                                {"inequity", r.biasBreakdown.inequity},
                                {"presentBias", r.biasBreakdown.presentBias},
                                {"defaultEffect", r.biasBreakdown.defaultEffect},
                                {"probabilitySalience", r.biasBreakdown.probabilitySalience},
                                {"total", r.biasBreakdown.total()}};
    }
    Json reasons = Json::array();
    for (const auto& reason : r.reasons) {
        if (reasons.size() >= 12) break;
        reasons.push_back({{"side", reason.side},
                           {"kind", kind_id(reason.kind)},
                           {"count", reason.count},
                           {"text", reason_text(plan, r.policy, reason.kind, reason.index, reason.side)}});
    }
    out["reasons"] = std::move(reasons);
    Json losses = Json::array();
    for (const auto& effect : policy.sideEffects) losses.push_back(effect.label);
    out["sideEffects"] = std::move(losses);
    return out;
}

/** 計算した 賛成 - 反対 の高い順の順位 (1 から)。1 ポイントに丸めて同じなら、rank〜rankTo の同順位にする。 */
void add_ranks(const std::vector<PolicyResult>& results, Json& policies) {
    const auto net = [](const PolicyResult& r) { return std::round((r.support.mid - r.against.mid) * 100); };
    for (std::size_t p = 0; p < results.size(); ++p) {
        const auto better = std::ranges::count_if(results, [&](const PolicyResult& other) { return net(other) > net(results[p]); });
        const auto same = std::ranges::count_if(results, [&](const PolicyResult& other) { return net(other) == net(results[p]); });
        policies[p]["rank"] = better + 1;
        policies[p]["rankTo"] = better + same;
    }
}

std::string fixed(double value) {
    std::array<char, 32> buffer{};
    std::snprintf(buffer.data(), buffer.size(), "%.3f", value);
    return buffer.data();
}

} // namespace

Json to_json(const Plan& plan) {
    Json axes = Json::array(), policies = Json::array(), segments = Json::array(), rules = Json::array();
    for (const auto& a : plan.axes) {
        Json stakes = Json::array();
        for (const auto& s : a.stakes) stakes.push_back({{"concern", s.concern}, {"effect", s.effect}});
        axes.push_back({{"id", a.id}, {"label", a.label}, {"low", a.low}, {"high", a.high}, {"statusQuo", a.statusQuo},
                        {"why", a.why}, {"stakes", stakes}, {"goalEffect", a.goalEffect}});
    }
    for (const auto& p : plan.policies) {
        Json levels = Json::object(), effects = Json::array();
        for (std::size_t a = 0; a < plan.axes.size(); ++a) levels[plan.axes[a].id] = p.levels[a];
        for (const auto& e : p.sideEffects)
            effects.push_back({{"label", e.label}, {"segment", e.segmentId}, {"strength", e.strength},
                               {"scope", e.scope.empty() ? std::string("external") : e.scope}});
        Json pol_json{{"id", p.id}, {"label", p.label}, {"levels", levels}, {"optional", p.optional}, {"sideEffects", effects}};
        const auto& bp = p.behavioral;
        const bool has_beh = (!bp.defaultMode.empty() && bp.defaultMode != "auto") || bp.sunkCostThreat > 0 ||
                             bp.inequityTrigger > 0 || bp.delayedBenefit > 0 || bp.delayedCost > 0 ||
                             std::abs(bp.probabilitySalience) > 1e-9;
        if (has_beh) {
            pol_json["behavioral"] = {{"defaultMode", bp.defaultMode.empty() ? std::string("auto") : bp.defaultMode},
                                      {"sunkCostThreat", bp.sunkCostThreat},
                                      {"inequityTrigger", bp.inequityTrigger},
                                      {"delayedBenefit", bp.delayedBenefit},
                                      {"delayedCost", bp.delayedCost},
                                      {"probabilitySalience", bp.probabilitySalience}};
        }
        policies.push_back(std::move(pol_json));
    }
    for (const auto& s : plan.segments) {
        Json profile = Json::object();
        for (std::size_t i = 0; i < RESPONDENT_AXES.size(); ++i) profile[std::string(RESPONDENT_AXES[i].id)] = s.profile[i];
        segments.push_back({{"id", s.id}, {"label", s.label}, {"share", s.share}, {"profile", profile}});
    }
    for (std::size_t s = 0; s < plan.rules.size(); ++s)
        for (std::size_t a = 0; a < plan.rules[s].size(); ++a) {
            const auto& cell = plan.rules[s][a];
            rules.push_back({{"segment", plan.segments[s].id}, {"axis", plan.axes[a].id}, {"pull", cell.pull},
                             {"spread", cell.spread}, {"basis", cell.basis}});
        }
    Json out{{"topic", plan.topic}, {"axes", axes}, {"policies", policies}, {"segments", segments}, {"rules", rules}};
    if (!plan.markets.empty()) {
        Json markets = Json::array();
        for (const auto& m : plan.markets) {
            Json entry{{"id", m.id}, {"label", m.label}, {"marketShare", m.marketShare}};
            if (!m.segmentShares.empty()) {
                Json seg = Json::object();
                for (std::size_t s = 0; s < plan.segments.size() && s < m.segmentShares.size(); ++s)
                    seg[plan.segments[s].id] = m.segmentShares[s];
                entry["segmentShares"] = std::move(seg);
            }
            if (!m.traitShift.empty()) {
                Json shift = Json::object();
                for (std::size_t i = 0; i < RESPONDENT_AXES.size() && i < m.traitShift.size(); ++i)
                    shift[std::string(RESPONDENT_AXES[i].id)] = m.traitShift[i];
                entry["traitShift"] = std::move(shift);
            }
            markets.push_back(std::move(entry));
        }
        out["markets"] = std::move(markets);
    }
    return out;
}

Plan plan_from_json(const Json& json) {
    if (!json.is_object()) throw std::runtime_error("JSON オブジェクトではありません");
    Plan plan;
    plan.topic = text(json, "topic", 400, false);
    for (const auto& raw : json_array(json, "axes")) {
        if (plan.axes.size() >= 8) throw std::runtime_error("施策の軸は 8 本までです");
        PolicyAxis axis{identifier(raw), text(raw, "label", 40), text(raw, "low", 60), text(raw, "high", 60),
                        number(raw, "statusQuo", -1, 1), text(raw, "why", 200, false), {}, 0.0};
        if (raw.contains("goalEffect")) axis.goalEffect = number(raw, "goalEffect", -1, 1);
        for (const auto& stake : json_array(raw, "stakes")) {
            if (axis.stakes.size() >= 8) throw std::runtime_error("関心は 1 軸 8 件までです");
            axis.stakes.push_back({identifier(stake, "concern"), number(stake, "effect", -1, 1)});
        }
        plan.axes.push_back(std::move(axis));
    }
    for (const auto& raw : json_array(json, "segments")) {
        if (plan.segments.size() >= 12) throw std::runtime_error("セグメントは 12 個までです");
        Segment segment{identifier(raw), text(raw, "label", 60), number(raw, "share", 0, 1), {}};
        const auto& profile = json_object(raw, "profile");
        for (const auto& axis : RESPONDENT_AXES) segment.profile.push_back(number(profile, axis.id, -1, 1));
        plan.segments.push_back(std::move(segment));
    }
    for (const auto& raw : json_array(json, "policies")) {
        if (plan.policies.size() >= 12) throw std::runtime_error("施策は 12 件までです");
        Policy policy{identifier(raw), text(raw, "label", 80), {}, {}, 0.0, {}};
        const auto& levels = json_object(raw, "levels");
        for (const auto& axis : plan.axes) policy.levels.push_back(number(levels, axis.id, -1, 1));
        for (const auto& effect : json_array(raw, "sideEffects")) {
            if (policy.sideEffects.size() >= 6) throw std::runtime_error("副作用は 1 施策 6 件までです");
            auto segment = str::trim(json_string(effect, "segment"));
            if (segment == "all") segment.clear();
            std::string scope = "external";
            if (effect.contains("scope") && !effect["scope"].is_null()) {
                scope = str::trim(json_string(effect, "scope"));
                if (scope.empty()) scope = "external";
                if (scope != "personal" && scope != "external")
                    throw std::runtime_error("副作用の scope は personal か external にしてください");
            }
            policy.sideEffects.push_back({text(effect, "label", 100), std::move(segment), number(effect, "strength", 0, 2), std::move(scope)});
        }
        if (raw.contains("optional")) policy.optional = number(raw, "optional", 0, 1);
        if (raw.contains("behavioral") && raw["behavioral"].is_object()) {
            const auto& b = raw["behavioral"];
            if (b.contains("defaultMode") && !b["defaultMode"].is_null()) {
                auto mode = str::trim(json_string(b, "defaultMode"));
                if (mode.empty()) mode = "auto";
                if (mode != "auto" && mode != "mandatory" && mode != "opt_in" && mode != "opt_out")
                    throw std::runtime_error("defaultMode は auto / mandatory / opt_in / opt_out にしてください");
                policy.behavioral.defaultMode = std::move(mode);
            }
            if (b.contains("sunkCostThreat")) policy.behavioral.sunkCostThreat = number(b, "sunkCostThreat", 0, 1);
            if (b.contains("inequityTrigger")) policy.behavioral.inequityTrigger = number(b, "inequityTrigger", 0, 1);
            if (b.contains("delayedBenefit")) policy.behavioral.delayedBenefit = number(b, "delayedBenefit", 0, 1);
            if (b.contains("delayedCost")) policy.behavioral.delayedCost = number(b, "delayedCost", 0, 1);
            if (b.contains("probabilitySalience")) policy.behavioral.probabilitySalience = number(b, "probabilitySalience", -1, 1);
        }
        plan.policies.push_back(std::move(policy));
    }
    const auto& rules = json_array(json, "rules");
    if (!rules.empty()) {
        plan.rules.assign(plan.segments.size(), std::vector<RuleCell>(plan.axes.size()));
        std::vector<bool> seen(plan.segments.size() * plan.axes.size(), false);
        for (const auto& raw : rules) {
            const auto s = std::ranges::find(plan.segments, json_string(raw, "segment"), &Segment::id) - plan.segments.begin();
            const auto a = std::ranges::find(plan.axes, json_string(raw, "axis"), &PolicyAxis::id) - plan.axes.begin();
            if (s == std::ssize(plan.segments) || a == std::ssize(plan.axes)) throw std::runtime_error("経験則表に知らないセグメントか軸があります");
            const auto si = static_cast<std::size_t>(s), ai = static_cast<std::size_t>(a);
            const auto basis = json_string(raw, "basis");
            plan.rules[si][ai] = {number(raw, "pull", -2, 2), number(raw, "spread", 0, 2),
                                  basis == "play" || basis == "learned" ? basis : "guess"};
            seen[si * plan.axes.size() + ai] = true;
        }
        if (!std::ranges::all_of(seen, [](bool v) { return v; })) throw std::runtime_error("経験則表に埋まっていないマスがあります");
    }
    for (const auto& raw : json_array(json, "markets")) {
        if (plan.markets.size() >= static_cast<std::size_t>(MAX_MARKETS)) throw std::runtime_error("市場は 6 個までです");
        Market m;
        m.id = identifier(raw);
        m.label = text(raw, "label", 60);
        m.marketShare = number(raw, "marketShare", 0, 1);
        if (raw.contains("segmentShares") && raw["segmentShares"].is_object()) {
            const auto& seg = raw["segmentShares"];
            for (const auto& s : plan.segments) m.segmentShares.push_back(number(seg, s.id, 0, 1));
        }
        if (raw.contains("traitShift") && raw["traitShift"].is_object()) {
            const auto& shift = raw["traitShift"];
            for (const auto& axis : RESPONDENT_AXES)
                m.traitShift.push_back(shift.contains(axis.id) ? number(shift, axis.id, -1, 1) : 0.0);
        }
        plan.markets.push_back(std::move(m));
    }
    return plan;
}

Json tags_to_json(const std::vector<ImpressionTag>& tags) {
    Json out = Json::array();
    for (const auto& t : tags)
        out.push_back({{"voice", t.voiceIndex}, {"axis", t.axis ? Json(*t.axis) : Json(nullptr)}, {"pull", t.pull}, {"mood", t.mood}});
    return out;
}

std::vector<ImpressionTag> tags_from_json(const Json& json, std::size_t axes) {
    std::vector<ImpressionTag> out;
    if (!json.is_array()) return out;
    for (const auto& raw : json) {
        ImpressionTag tag;
        const auto voice = json_int(raw, "voice", -1);
        if (voice < 0) throw std::runtime_error("感想の番号が不正です");
        tag.voiceIndex = static_cast<std::size_t>(voice);
        if (raw.contains("axis") && !raw["axis"].is_null()) {
            const auto axis = json_int(raw, "axis", -1);
            if (axis < 0 || static_cast<std::size_t>(axis) >= axes) throw std::runtime_error("感想の軸が不正です");
            tag.axis = static_cast<std::size_t>(axis);
        }
        tag.pull = number(raw, "pull", -1, 1);
        tag.mood = number(raw, "mood", -1, 1);
        out.push_back(tag);
    }
    return out;
}

std::string reason_text(const Plan& plan, std::size_t policy, ReasonKind kind, std::size_t index, double amount) {
    const auto& p = plan.policies[policy];
    if (kind == ReasonKind::side_effect && index < p.sideEffects.size()) return p.sideEffects[index].label;
    if (kind == ReasonKind::axis) {
        const auto& axis = plan.axes[index];
        const double moved = p.levels[index] - axis.statusQuo;
        const auto& toward = moved >= 0 ? axis.high : axis.low;
        return axis.label + "が「" + toward + "」へ寄るの" + (amount > 0 ? "が合う" : amount < 0 ? "が合わない" : "を決めきれない");
    }
    if (kind == ReasonKind::change) return "今から変わること自体が負担";
    if (kind == ReasonKind::sunk_cost) return "これまでの投資や積み上げが目減りする";
    if (kind == ReasonKind::inequity) return "他の層との不公平感が大きい";
    if (kind == ReasonKind::default_reactance) return "初期設定で勝手に変わることへの抵抗感";
    return "直近の体験に左右されている";
}

Json result_to_json(const SurveyResult& result) {
    const auto& plan = result.blended;
    Json directions = Json::array(), policies = Json::array(), ablations = Json::array();
    for (const auto& d : result.directions) {
        const auto& axis = plan.axes[d.axis];
        const int toward = d.effect.mid >= 0 ? 1 : -1;
        directions.push_back({{"id", axis.id},
                              {"label", axis.label},
                              {"toward", toward > 0 ? axis.high : axis.low},
                              {"towardSide", toward > 0 ? "high" : "low"},
                              {"effect", interval_toward(d.effect, toward)},
                              {"signShare", d.signShare},
                              {"atEnd", d.atEnd},
                              {"linearAgrees", d.linearAgrees},
                              {"verdict", verdict_id(d.verdict)},
                              {"verdictLabel", verdict_label(d.verdict)},
                              {"bySegment", segments_json(plan, d.bySegment, d.segmentSignShare, toward)},
                              {"check",
                               {{"status", reality_id(d.check.status)},
                                {"label", reality_label(d.check.status)},
                                {"voicesLow", d.check.voicesLow},
                                {"voicesHigh", d.check.voicesHigh},
                                {"observedHigh", d.check.observedHigh ? Json(*d.check.observedHigh) : Json(nullptr)},
                                {"observedLo", d.check.observedLo},
                                {"observedHi", d.check.observedHi},
                                {"simulatedHigh", d.check.simulatedHigh}}}});
    }
    for (const auto& p : result.policies) policies.push_back(policy_json(plan, p, result.behavioralModel));
    add_ranks(result.policies, policies);
    for (const auto& a : result.ablations)
        ablations.push_back({{"id", a.id}, {"label", a.label}, {"netChange", a.netChange}, {"effectChange", a.effectChange},
                             {"answersChanged", a.answersChanged}});

    Json interactions = Json::array();
    for (const auto& entry : result.multidim.interactions) {
        interactions.push_back({{"respondentAxis", entry.respondentAxisId},
                                {"policyAxis", entry.policyAxisId},
                                {"effect", entry.effect},
                                {"se", entry.se},
                                {"tValue", entry.tValue},
                                {"significant", entry.significant}});
    }
    Json clusters = Json::array();
    for (const auto& c : result.multidim.clusters) {
        const std::string dom_id = c.dominantSegment < plan.segments.size() ? plan.segments[c.dominantSegment].id : "";
        const std::string dom_label = c.dominantSegment < plan.segments.size() ? plan.segments[c.dominantSegment].label : "";
        clusters.push_back({{"id", c.id},
                            {"share", c.share},
                            {"count", c.count},
                            {"projection", c.projection},
                            {"policyNet", c.policyNet},
                            {"dominantSegment", dom_id},
                            {"dominantSegmentLabel", dom_label}});
    }
    Json multidim{{"pls",
                   {{"components", result.multidim.pls.components},
                    {"columns", result.multidim.plsColumns},
                    {"xVariance", result.multidim.pls.xVariance},
                    {"yVariance", result.multidim.pls.yVariance},
                    {"vip", result.multidim.pls.vip},
                    {"beta", result.multidim.pls.beta}}},
                  {"interactions", interactions},
                  {"silhouette", result.multidim.silhouette},
                  {"factionSplitShare", result.multidim.factionSplitShare},
                  {"clusterKShare", result.multidim.clusterKShare},
                  {"clusterStable", result.multidim.clusterStable},
                  {"clusters", clusters},
                  {"svdVariance", result.multidim.svdVariance},
                  {"svdTopAxes", result.multidim.svdTopAxes}};

    Json by_market = Json::array();
    for (const auto& m : result.byMarket) {
        Json mpolicies = Json::array();
        for (const auto& mp : m.policies) {
            mpolicies.push_back({{"id", plan.policies[mp.policy].id},
                                 {"label", plan.policies[mp.policy].label},
                                 {"support", interval_json(mp.support)},
                                 {"neutral", interval_json(mp.neutral)},
                                 {"against", interval_json(mp.against)},
                                 {"net", interval_json(mp.net)},
                                 {"lean", {{"value", interval_json(mp.lean)}, {"clear", clear_side(mp.lean, mp.leanShare)}}}});
        }
        by_market.push_back({{"id", m.id},
                             {"label", m.label},
                             {"marketShare", m.marketShare},
                             {"respondents", m.respondents},
                             {"policies", std::move(mpolicies)}});
    }

    // 全員が全部読むわけではないとしたときの試算。本番が限られた見え方の計算なら null (差は ablations に出る)。
    Json limited = nullptr;
    if (result.limitedView) {
        const auto& v = *result.limitedView;
        Json rows = Json::array();
        for (std::size_t p = 0; p < v.policies.size(); ++p) {
            const auto& row = v.policies[p];
            Json focus = nullptr;
            if (row.focus)
                focus = {{"kind", row.focus->kind == ReasonKind::axis ? "axis" : "side_effect"},
                         {"label", row.focus->kind == ReasonKind::axis ? plan.axes[row.focus->index].label
                                                                       : plan.policies[p].sideEffects[row.focus->index].label},
                         {"share", row.focusShare}};
            rows.push_back({{"id", plan.policies[p].id},
                            {"netChange", interval_json(row.netChange)},
                            {"neutralChange", row.neutralChange},
                            {"rank", row.rank},
                            {"rankLimited", row.rankLimited},
                            {"focus", focus}});
        }
        limited = {{"assumed", {{"none", v.assumed.noneShare}, {"full", v.assumed.fullShare}, {"misread", v.assumed.misread},
                                {"stateFill", v.assumed.stateFill}, {"capacityMin", v.assumed.capacityMin}, {"capacityMax", v.assumed.capacityMax},
                                {"mostReaders", LIMITED_VIEW_MOST_READERS}}},
                   {"shares", {{"none", v.noneShare}, {"glance", v.glanceShare}, {"full", v.fullShare}}},
                   {"answersChanged", v.answersChanged},
                   {"rankChanged", v.rankChanged},
                   {"policies", rows}};
    }
    return Json{{"engineVersion", ENGINE_VERSION},
                {"model", {{"symmetricSideEffects", result.symmetricSideEffects}, {"behavioralModel", result.behavioralModel}}},
                {"limitedView", limited},
                {"respondents", result.panel.size()},
                {"satisfied", interval_json(result.satisfied)},
                {"policies", policies},
                {"directions", directions},
                {"ablations", ablations},
                {"multidim", std::move(multidim)},
                {"byMarket", std::move(by_market)},
                {"fit",
                 {{"rows", result.fit.rows},
                  {"pseudoR2", result.fit.pseudoR2},
                  {"linearR2", result.fit.linearR2},
                  {"columns", result.fit.columns},
                  {"beta", result.fit.beta},
                  {"se", result.fit.se},
                  {"convergedReplications", result.fit.convergedReplications},
                  {"totalReplications", result.fit.totalReplications}}},
                {"materialVoices", result.materialVoices},
                {"holdoutVoices", result.holdoutVoices}};
}

std::string matrix_csv(const SurveyResult& result) {
    const auto& plan = result.blended;
    const bool multi_market = !plan.markets.empty();
    const bool has_script = std::ranges::any_of(result.panel, [](const Respondent& r) { return r.scriptPersona.has_value(); });
    std::string out = "respondent,segment,persona";
    if (has_script) out += ",script_persona";
    if (multi_market) out += ",market,sample_weight";
    for (const auto& axis : RESPONDENT_AXES) out += ",person_" + std::string(axis.id);
    out += ",item";
    for (const auto& axis : plan.axes) out += ",axis_" + axis.id;
    out += ",likert,approve,threshold\n";
    for (const auto& r : result.panel) {
        std::string head = std::to_string(r.id) + "," + plan.segments[r.segment].id + "," + std::to_string(r.persona);
        if (has_script) head += "," + (r.scriptPersona ? std::to_string(*r.scriptPersona) : "");
        if (multi_market) head += "," + r.marketId + "," + fixed(r.sampleWeight);
        for (const double v : r.traits) head += "," + fixed(v);
        int profile = 0;
        for (const auto& answer : r.answers) {
            out += head + "," + (answer.policy ? plan.policies[*answer.policy].id : "random-" + std::to_string(++profile));
            for (const double v : answer.levels) out += "," + fixed(v);
            out += "," + std::to_string(answer.likert) + "," + (answer.likert >= 4 ? "1" : "0") + ",";
            out += answer.threshold ? fixed(*answer.threshold) : "never";
            out += "\n";
        }
    }
    return out;
}

} // namespace di::opinion_survey
