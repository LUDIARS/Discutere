#include "opinion_scores/store.hpp"

namespace di::opinion_scores {

void ensure_opinion_score_table(sql::Database& db) {
    db.exec(
        "CREATE TABLE IF NOT EXISTS opinion_scores (\n"
        "       target_id TEXT PRIMARY KEY,\n"
        "       target_kind TEXT NOT NULL,\n"
        "       score INTEGER NOT NULL DEFAULT 0,\n"
        "       updated_at INTEGER NOT NULL\n"
        "     );");
}

std::int64_t get_opinion_score(sql::Database& db, const std::string& target_id) {
    auto row = db.get("SELECT score FROM opinion_scores WHERE target_id = ?", {target_id});
    return row ? row->i64("score") : 0;
}

} // namespace di::opinion_scores
