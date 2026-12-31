#pragma once
// 経験エンジンに 人格 × 論点 の賛否を聞く (Histrio POST /v1/evaluate)。
// 人格は登録せず、型の seed を渡す。同じ seed と同じカタログからは同じ人格になる。
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "integrations/histrio_client.hpp"
#include "opinion_survey/experience.hpp"
#include "opinion_survey/types.hpp"

namespace di::opinion_survey {

/** 経験エンジンに聞いた量。 */
struct EvaluateStats {
    std::size_t requests = 0;
    std::size_t pairs = 0;
};

/** 型の id → Histrio の seed (data/opinion-survey/persona-templates.json)。 */
std::map<std::string, std::string> load_persona_seeds(const std::string& repo_root);

/**
 * Histrio の上限 (人格 32・項目 32・組 512) に合わせて分けて聞く。
 * 1 回でも答えられないか、関心のカタログの版が expected_catalog と違えば std::runtime_error。途中から写しに切り替えない。
 */
EvaluateFn histrio_evaluator(integrations::HistrioClient client, std::vector<PersonaTrait> personas, std::map<std::string, std::string> seeds,
                             std::string expected_catalog, std::shared_ptr<EvaluateStats> stats = nullptr);

} // namespace di::opinion_survey
