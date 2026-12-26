#pragma once
// 答えの分かっている合成データを作る補助。
#include <string>
#include <vector>

#include "opinion_survey/analysis.hpp"
#include "opinion_survey/respondent_axes.hpp"

namespace di::test::survey {

using namespace di::opinion_survey;

inline std::vector<double> flat_profile(double novelty = 0, double social = 0, double attachment = 0) {
    std::vector<double> profile(RESPONDENT_AXES.size(), 0.0);
    profile[0] = novelty;
    profile[1] = social;
    profile[2] = attachment;
    return profile;
}

/** pulls[セグメント][軸] を正解に持つ Plan。施策 "toward" は軸 0 を high に、"away" は low に動かす。 */
inline Plan known_plan(const std::vector<std::vector<double>>& pulls) {
    Plan plan;
    plan.topic = "合成データ";
    for (std::size_t a = 0; a < pulls.front().size(); ++a)
        plan.axes.push_back({"x" + std::to_string(a), "軸" + std::to_string(a), "低", "高", 0, "", {}});
    for (std::size_t s = 0; s < pulls.size(); ++s) {
        plan.segments.push_back({"s" + std::to_string(s), "層" + std::to_string(s), 1.0 / static_cast<double>(pulls.size()), flat_profile()});
        std::vector<RuleCell> row;
        for (const double pull : pulls[s]) row.push_back({pull, 0.3, "play"});
        plan.rules.push_back(row);
    }
    std::vector<double> toward(plan.axes.size(), 0.0), away(plan.axes.size(), 0.0);
    toward[0] = 1;
    away[0] = -1;
    plan.policies.push_back({"toward", "軸0を高く", toward, {}, 0.0, {}});
    plan.policies.push_back({"away", "軸0を低く", away, {}, 0.0, {}});
    return plan;
}

inline SurveyOptions quick(std::uint64_t seed = 7) {
    SurveyOptions o;
    o.seed = seed;
    o.respondents = 400;
    o.replications = 30;
    o.replicationRespondents = 300;
    return o;
}

inline std::vector<ImpressionTag> voices(std::size_t axis, double pull, double mood, int count) {
    std::vector<ImpressionTag> out;
    for (int i = 0; i < count; ++i) out.push_back({static_cast<std::size_t>(i), axis, pull, mood});
    return out;
}

} // namespace di::test::survey
