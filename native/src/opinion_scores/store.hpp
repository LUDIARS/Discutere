#pragma once
// 議論意見の内部スコア (KG の opinion_scores 表)。
//
// 以前は Discord の絵文字リアクションでも加点していた。保存済みの点はそのまま読み、新しい加点は
// 合意スコアラー (persona_engine/scoring) だけが行う。
#include <cstdint>
#include <string>

#include "base/sqlite.hpp"

namespace di::opinion_scores {

void ensure_opinion_score_table(sql::Database& db);

/** 対象の点。無ければ 0。 */
std::int64_t get_opinion_score(sql::Database& db, const std::string& target_id);

} // namespace di::opinion_scores
