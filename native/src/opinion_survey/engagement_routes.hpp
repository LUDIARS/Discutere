#pragma once
// 二段階の評価の入口 (spec/feature/opinion-survey/TWO-STAGE.md §6)。意見調査 (/survey) とは別の経路と表を使う。
//
//   GET    /engagement                  画面
//   POST   /api/engagement              {topic, candidates: [{label?, visual, concept, spec, specVersion?}], compare?} → 202
//   GET    /api/engagement              一覧
//   GET    /api/engagement/:id          状態・結果
//   GET    /api/engagement/:id/report   報告 (Markdown)
//   DELETE /api/engagement/:id
//
// 認証はほかの HTTP 画面と同じく loopback 信頼。
#include <chrono>

#include "infra/http.hpp"
#include "opinion_survey/engagement_runner.hpp"

namespace di::opinion_survey {

inline constexpr std::size_t kEngagementMaxBody = 1u << 19;

void set_engagement_deps(EngagementDeps deps);
http::Router engagement_routes();

/** テスト用: 積んだ仕事が終わるまで待つ。 */
bool wait_engagements_idle_for_test(std::chrono::milliseconds timeout);

} // namespace di::opinion_survey
