#pragma once
// 調査 1 件の進行。呼んだスレッドで最後まで進める (HTTP からは background_executor に渡す)。
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "flow/voice_cache.hpp"
#include "opinion_survey/elicit.hpp"
#include "opinion_survey/personas.hpp"
#include "opinion_survey/types.hpp"
#include "persona_engine/llm/client.hpp"

namespace di::opinion_survey {

struct SurveyDeps {
    persona_engine::LLMClientPtr llm;
    std::optional<std::string> model;
    /** KG に取り込み済みの感想の検索 (無ければ貼り付けた感想だけを使う)。 */
    flow::ListExternalVoicesFn listExternalVoices;
    std::function<PersonaLoad()> loadPersonas;
    /** 軸の stakes に使える関心の一覧。 */
    std::function<std::vector<ConcernInfo>()> loadConcerns;
    SurveyOptions options;
    /** 1 調査で使う感想の上限。 */
    int maxVoices = 120;
    /** 直接回答の見比べに使う人数 (0 で省く)。 */
    int crossCheckRespondents = 12;
};

/** 議題・タグ・貼り付けた感想などを検査して保存用の JSON にする。不正なら std::runtime_error。 */
Json normalize_request(const Json& body);

/** 軸・施策・経験則表の案を作り planned にする。失敗は failed として記録する (投げない)。 */
void plan_survey(const std::string& id, const SurveyDeps& deps);

/** planned の案で分析し done にする。失敗は failed として記録する (投げない)。 */
void run_survey_job(const std::string& id, const SurveyDeps& deps);

/** 保存した入力から同じ結果を計算し直す (行列の書き出し用)。計算の版が違えば std::runtime_error。 */
SurveyResult replay_survey(const Json& input);

/** 使う感想を集める。[synthetic] の付いた合成の声は実際の感想ではないので外す。機密 / 内部タグなら KG を見ない。 */
std::vector<std::string> collect_voices(const Json& request, const SurveyDeps& deps);

/** 結果を人が読む文書にする。 */
std::string survey_report(const std::string& topic, const Json& result);

} // namespace di::opinion_survey
