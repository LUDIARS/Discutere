#pragma once
// 調査 1 件の保存 (フロー DB の opinion_survey 表と、二段階の評価の opinion_engagement 表)。列は同じ。
// 結果と行列には感想の本文を入れない。貼り付けた感想は、案を直してやり直せるよう request_json に残し、調査を消すと一緒に消える。
#include <optional>
#include <string>
#include <vector>

#include "base/json.hpp"

namespace di::opinion_survey {

/** どちらの表か。 */
enum class SurveyKind { survey, engagement };

/** 進み方: planning → planned → running → done。失敗は failed。 */
struct SurveyRow {
    std::string id;
    std::string topic;
    std::string status;
    Json request;
    Json plan;
    /** 行列を作り直すための入力 (混ぜる前の Plan・印・人格・seed)。 */
    Json input;
    Json result;
    std::string error;
    std::int64_t createdAt = 0;
    std::int64_t updatedAt = 0;
};

void insert_survey(const SurveyRow& row, SurveyKind kind = SurveyKind::survey);
std::optional<SurveyRow> get_survey(const std::string& id, SurveyKind kind = SurveyKind::survey);
/** plan / input / result / error は nullopt なら変えない。 */
struct SurveyChange {
    std::optional<std::string> status = std::nullopt;
    std::optional<Json> plan = std::nullopt;
    std::optional<Json> input = std::nullopt;
    std::optional<Json> result = std::nullopt;
    std::optional<std::string> error = std::nullopt;
};
/** expected を渡すと、今の status がそれのときだけ変える。変えたら true。 */
bool update_survey(const std::string& id, const SurveyChange& change, const std::vector<std::string>& expected = {},
                   SurveyKind kind = SurveyKind::survey);

struct SurveySummary {
    std::string id;
    std::string topic;
    std::string status;
    std::int64_t updatedAt = 0;
};
std::vector<SurveySummary> list_surveys(int limit, SurveyKind kind = SurveyKind::survey);
bool delete_survey(const std::string& id, SurveyKind kind = SurveyKind::survey);

} // namespace di::opinion_survey
