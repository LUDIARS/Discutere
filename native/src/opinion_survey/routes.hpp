#pragma once
// Di 2.0 の入口 (spec/feature/opinion-survey/DESIGN.md §10)。従来の議論 (/flow) とは別の経路。
//
//   GET    /survey                    画面
//   POST   /api/survey                {topic, gameTitle?, statusQuo?, policies?, axes?, tags?, voices?, autoRun?} → 202
//   GET    /api/survey                一覧
//   GET    /api/survey/:id            状態・案・結果
//   POST   /api/survey/:id/run        {plan?} 案 (直したもの) で分析を始める → 202
//   GET    /api/survey/:id/matrix     賛否行列 (CSV)
//   GET    /api/survey/:id/report     報告 (Markdown)
//   DELETE /api/survey/:id
//
// 認証はほかの HTTP 画面と同じく loopback 信頼。
#include <chrono>

#include "infra/http.hpp"
#include "opinion_survey/runner.hpp"

namespace di::opinion_survey {

inline constexpr std::size_t kSurveyMaxBody = 1u << 20;

void set_survey_deps(SurveyDeps deps);
http::Router survey_routes();

/** テスト用: 積んだ仕事が終わるまで待つ。 */
bool wait_surveys_idle_for_test(std::chrono::milliseconds timeout);

} // namespace di::opinion_survey
