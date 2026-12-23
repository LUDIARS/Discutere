#pragma once
// Plan / 印 / 結果 と JSON の行き来。LLM の応答・HTTP・DB の値はここで検査してから計算へ渡す。
#include <string>
#include <vector>

#include "base/json.hpp"
#include "opinion_survey/analysis.hpp"
#include "opinion_survey/types.hpp"

namespace di::opinion_survey {

/** 読む上限 (LLM の応答・編集された Plan)。 */
inline constexpr JsonLimits kPlanJsonLimits{512u << 10, 20'000, 16};

Json to_json(const Plan& plan);
/** 経験則表が無い Plan も読む (rules が空)。形が不正なら std::runtime_error (理由つき)。 */
Plan plan_from_json(const Json& json);

Json tags_to_json(const std::vector<ImpressionTag>& tags);
std::vector<ImpressionTag> tags_from_json(const Json& json, std::size_t axes);

/** 画面と報告が読む結果。回答者ごとの行は入れない。 */
Json result_to_json(const SurveyResult& result);

/** 理由を 1 行の日本語にする。 */
std::string reason_text(const Plan& plan, std::size_t policy, ReasonKind kind, std::size_t index, double amount);

/** 賛否行列の CSV (1 行 = 1 人 × 1 案)。 */
std::string matrix_csv(const SurveyResult& result);

} // namespace di::opinion_survey
