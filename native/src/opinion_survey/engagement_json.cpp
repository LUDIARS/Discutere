#include "opinion_survey/engagement_json.hpp"

#include <algorithm>
#include <cmath>

#include "opinion_survey/engagement_elicit.hpp"

namespace di::opinion_survey {
namespace {

Json summary_json(const ScoreSummary& s) {
    return {{"people", s.people}, {"mean", s.mean}, {"strongShare", s.strongShare}, {"bands", s.bands}};
}
Json summary_json(const std::optional<ScoreSummary>& s) { return s ? summary_json(*s) : Json(nullptr); }

std::string factor_label(const std::vector<ConcernInfo>& concerns, FactorKind kind, const std::string& id) {
    if (kind == FactorKind::novelty) return "見慣れなさ";
    if (kind == FactorKind::look) {
        const auto it = std::ranges::find(LOOK_AXES, id, &LookAxis::id);
        return it == LOOK_AXES.end() ? id : std::string(it->label);
    }
    return concern_label(concerns, id);
}

std::string_view mode_id(EngagementMode mode) {
    return mode == EngagementMode::first_only ? "first_only" : mode == EngagementMode::all_deep ? "all_deep" : "two_stage";
}
std::string_view mode_label(EngagementMode mode) {
    return mode == EngagementMode::first_only ? "全員 初見のみ" : mode == EngagementMode::all_deep ? "全員 深く分析" : "二段階";
}

std::string pair_lean_label(const PairResult& pair, const std::vector<Candidate>& candidates) {
    if (pair.lean == Lean::unclear) return "はっきりしない";
    return candidates[pair.lean == Lean::support ? pair.b : pair.a].label + " を好む側が多い";
}

Json pairs_json(const std::vector<PairResult>& pairs, const std::vector<Candidate>& candidates) {
    Json out = Json::array();
    for (const auto& p : pairs)
        out.push_back({{"a", candidates[p.a].id}, {"b", candidates[p.b].id}, {"people", p.people}, {"preferA", p.preferA}, {"tie", p.tie},
                       {"preferB", p.preferB}, {"meanA", p.meanA}, {"meanB", p.meanB}, {"net", {{"mid", p.net.mid}, {"lo", p.net.lo}, {"hi", p.net.hi}}},
                       {"lean", p.lean == Lean::support ? "b" : p.lean == Lean::against ? "a" : "unclear"},
                       {"leanLabel", pair_lean_label(p, candidates)}, {"wholePanel", p.wholePanel}});
    return out;
}

/** その人がいちばん気にする関心 2 つ。型の名前 (番号) だけでは、どんな人か分からないため。 */
std::string cares_text(const PersonaTrait& persona, const std::vector<ConcernInfo>& concerns) {
    auto sorted = persona.concerns;
    std::ranges::stable_sort(sorted, std::ranges::greater{}, [](const PersonaConcern& c) { return std::max(c.seek, c.guard); });
    std::string out;
    for (std::size_t i = 0; i < sorted.size() && i < 2; ++i) out += (i ? "、" : "") + concern_label(concerns, sorted[i].id);
    return out;
}

/** 初見で強く好んだ人から、深層の点の 上・中・下 を 1 人ずつ。人格がどう受け取ったかの例で、代表値ではない。 */
Json examples_json(const Panel& panel, const Candidate& candidate, const std::vector<FirstLook>& firsts,
                   const std::vector<std::optional<DeepLook>>& deeps, const EngagementOptions& options, const std::vector<ConcernInfo>& concerns) {
    std::vector<std::size_t> keen;
    for (std::size_t i = 0; i < deeps.size(); ++i)
        if (deeps[i] && deeps[i]->engagement && firsts[i].affinity >= options.rule.threshold) keen.push_back(i);
    std::ranges::stable_sort(keen, std::ranges::greater{}, [&](std::size_t i) { return *deeps[i]->engagement; });
    std::vector<std::size_t> picks;
    if (!keen.empty()) picks = {keen.front(), keen[keen.size() / 2], keen.back()};
    picks.erase(std::ranges::unique(picks).begin(), picks.end());
    Json out = Json::array();
    for (const auto i : picks) {
        const auto& person = panel.people[i];
        const auto& deep = *deeps[i];
        const auto title = [&](const std::optional<std::size_t>& at) { return at ? Json(candidate.reading.events[deep.curve[*at].event].title) : Json(nullptr); };
        Json curve = Json::array();
        for (const auto& point : deep.curve) {
            Json item{{"event", point.event}, {"mood", point.mood}, {"value", point.value}, {"surprise", point.surprise},
                      {"emotion", emotion_id(point.emotion)}, {"emotionLabel", emotion_label(point.emotion)}, {"refused", point.refused}};
            item["reason"] = point.reason ? Json(concern_label(concerns, point.reason->concern) + (point.reason->direction > 0 ? "が良くなる" : "が損なわれる"))
                                          : Json(nullptr);
            curve.push_back(std::move(item));
        }
        out.push_back({{"person", person.id}, {"experience", panel.experiences[person.experience].label}, {"script", panel.scripts[person.script].label},
                       {"cares", cares_text(panel.experiences[person.experience], concerns)},
                       {"first", firsts[i].affinity}, {"engagement", *deep.engagement}, {"revisit", deep.revisit},
                       {"peak", title(deep.peak)}, {"leave", title(deep.leave)}, {"recover", title(deep.recover)}, {"curve", curve}});
    }
    return out;
}

Json candidate_json(const Panel& panel, const Candidate& candidate, const CandidateResult& r, const std::vector<FirstLook>& firsts,
                    const std::vector<std::optional<DeepLook>>& deeps, const EngagementOptions& options, const std::vector<ConcernInfo>& concerns) {
    Json factors = Json::array(), curve = Json::array(), missing = Json::array();
    for (const auto& f : r.factors)
        factors.push_back({{"kind", f.kind == FactorKind::concern ? "concern" : f.kind == FactorKind::look ? "look" : "novelty"}, {"id", f.id},
                           {"label", factor_label(concerns, f.kind, f.id)}, {"side", f.side}, {"share", f.share}});
    for (const auto& c : r.curve) {
        const auto& event = candidate.reading.events[c.event];
        curve.push_back({{"event", c.event}, {"phase", phase_id(event.phase)}, {"phaseLabel", phase_label(event.phase)}, {"title", event.title},
                         {"quote", event.quote}, {"repeats", event.repeats}, {"mood", c.mood}, {"value", c.value}, {"emotion", emotion_id(c.emotion)},
                         {"emotionLabel", emotion_label(c.emotion)}, {"emotionShare", c.emotionShare}, {"leaveShare", c.leaveShare}});
    }
    for (const auto phase : r.missing) missing.push_back(std::string(phase_label(phase)));
    return {{"id", candidate.id},
            {"label", candidate.label},
            {"specVersion", candidate.specVersion},
            {"first", summary_json(r.first)},
            {"firstHalfWidth", r.firstHalfWidth},
            {"factors", factors},
            {"deepOfKeen", summary_json(r.deepOfKeen)},
            {"deepOfAll", summary_json(r.deepOfAll)},
            {"hiddenKeen", r.hiddenKeen ? Json(*r.hiddenKeen) : Json(nullptr)},
            {"liking", r.curve.empty() ? Json(nullptr) : Json{{"before", r.likingBefore}, {"after", r.likingAfter}}},
            {"curve", curve},
            {"missing", missing},
            {"examples", examples_json(panel, candidate, firsts, deeps, options, concerns)},
            {"card", to_json(candidate.card)}};
}

Json cost_json(const EngagementCost& cost) {
    return {{"people", cost.people}, {"deepPeople", cost.deepPeople}, {"firstPairs", cost.firstPairs}, {"deepPairs", cost.deepPairs}, {"pairs", cost.pairs()}};
}

} // namespace

std::string concern_label(const std::vector<ConcernInfo>& concerns, const std::string& id) {
    const auto it = std::ranges::find(concerns, id, &ConcernInfo::id);
    return it == concerns.end() ? id : it->label;
}

Json engagement_result_json(const Panel& panel, const std::vector<Candidate>& candidates, const EngagementResult& result,
                            const EngagementOptions& options, const std::vector<ConcernInfo>& concerns) {
    Json list = Json::array(), strata = Json::array();
    for (std::size_t c = 0; c < candidates.size(); ++c)
        list.push_back(candidate_json(panel, candidates[c], result.candidates[c], result.firsts[c], result.deeps[c], options, concerns));
    for (const auto& s : result.selection.strata) strata.push_back({{"people", s.people}, {"sampled", s.sampled}});
    return {{"engineVersion", ENGAGEMENT_VERSION},
            {"seed", std::to_string(options.seed)},
            {"people", panel.people.size()},
            {"candidates", list},
            {"selection", {{"threshold", options.rule.threshold}, {"strongAt", options.params.strongAt}, {"strong", result.selection.strong},
                           {"uncertain", result.selection.uncertain}, {"audited", result.selection.audited}, {"strata", strata},
                           {"coversPanel", result.selection.coversPanel}}},
            {"firstPairs", pairs_json(result.firstPairs, candidates)},
            {"deepPairs", pairs_json(result.deepPairs, candidates)},
            {"cost", cost_json(result.cost)}};
}

Json conditions_json(const std::vector<ConditionRow>& rows, const std::vector<Candidate>& candidates) {
    Json out = Json::array();
    for (const auto& row : rows) {
        Json pairs = Json::array();
        std::size_t at = 0;
        for (std::size_t a = 0; a < candidates.size(); ++a)
            for (std::size_t b = a + 1; b < candidates.size(); ++b, ++at) {
                Json item{{"a", candidates[a].id}, {"b", candidates[b].id}, {"net", row.net[at] ? Json(*row.net[at]) : Json(nullptr)}};
                PairResult pair;
                pair.a = a;
                pair.b = b;
                pair.lean = row.lean[at].value_or(Lean::unclear);
                item["leanLabel"] = row.lean[at] ? pair_lean_label(pair, candidates) : "出せていない";
                pairs.push_back(std::move(item));
            }
        out.push_back({{"mode", mode_id(row.mode)}, {"label", mode_label(row.mode)}, {"pairs", pairs}, {"cost", cost_json(row.cost)},
                       {"keen", row.keen}, {"missedKeen", row.missedKeen}});
    }
    return out;
}

} // namespace di::opinion_survey
