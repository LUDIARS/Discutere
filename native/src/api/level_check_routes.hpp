#pragma once
// 単発のレベル診断 (spec/feature/level-check.md)。議論・学習・KG への書き込みは起動しない。
//
//   GET  /level-check       画面
//   POST /api/level-check   {levelText, baselineText?, references?, playModel?} → {ok, result:{logic_differences, design_gap}}
//
// 認証はほかの HTTP 画面と同じく loopback 信頼。
#include <chrono>
#include <cstddef>
#include <optional>

#include "infra/http.hpp"
#include "level_check/tool.hpp"

namespace di::api {

/** 本文の上限 (文書 64,000 文字を UTF-8 で送れる大きさ + 模型)。 */
inline constexpr std::size_t kLevelCheckMaxBody = 512u << 10;

/** timeout はテスト用 (省略時は診断の既定)。deps.llm が無ければ 503 を返す。 */
http::Router level_check_routes(level_check::LevelCheckDependencies deps, std::optional<std::chrono::milliseconds> timeout = std::nullopt);

} // namespace di::api
