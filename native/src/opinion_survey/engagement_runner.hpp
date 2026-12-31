#pragma once
// 二段階の評価 1 件の進行。呼んだスレッドで最後まで進める (HTTP からは background_executor に渡す)。
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "opinion_survey/engagement.hpp"
#include "opinion_survey/engagement_elicit.hpp"
#include "opinion_survey/engagement_eval.hpp"
#include "opinion_survey/personas.hpp"
#include "persona_engine/llm/client.hpp"

namespace di::opinion_survey {

struct EngagementDeps {
    persona_engine::LLMClientPtr llm;
    std::optional<std::string> model;
    std::function<PersonaLoad()> loadPersonas;
    std::function<std::vector<ConcernInfo>()> loadConcerns;
    /** Histrio に聞く EvaluateFn を作る。未設定なら写しで計算する。 */
    std::function<EvaluateFn(const std::vector<PersonaTrait>& experiences, const std::string& catalog, std::shared_ptr<EvaluateStats> stats)> remote;
    EngagementOptions options;
};

/** 議題と候補を検査して保存用の JSON にする。どの候補にも 画面の説明・コンセプト・仕様 が要る。不正なら std::runtime_error。 */
Json normalize_engagement_request(const Json& body);
std::vector<EngagementCandidate> engagement_candidates(const Json& request);

/** 読み取り → 評価 → 集計 を行い done にする。失敗は failed として記録する (投げない)。 */
void run_engagement_job(const std::string& id, const EngagementDeps& deps);

/** 結果を人が読む文書にする。 */
std::string engagement_report(const std::string& topic, const Json& result);

} // namespace di::opinion_survey
