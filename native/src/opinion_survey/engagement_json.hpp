#pragma once
// 二段階の評価の結果を JSON にする。画面と報告はこの JSON だけを読む。
#include <string>
#include <vector>

#include "base/json.hpp"
#include "opinion_survey/engagement.hpp"

namespace di::opinion_survey {

/** 関心の表示名。無ければ id。 */
std::string concern_label(const std::vector<ConcernInfo>& concerns, const std::string& id);

Json engagement_result_json(const Panel& panel, const std::vector<Candidate>& candidates, const EngagementResult& result,
                            const EngagementOptions& options, const std::vector<ConcernInfo>& concerns);
/** 3 条件の比較。候補が 1 つだけなら向きの欄は空。 */
Json conditions_json(const std::vector<ConditionRow>& rows, const std::vector<Candidate>& candidates);

} // namespace di::opinion_survey
