#include "flow/rediscussion.hpp"

#include "base/crypto.hpp"
#include "flow/db/connection.hpp"
#include "flow/discussion_paper.hpp"
#include "flow/paper_markdown.hpp"
#include "flow/paper_revisions.hpp"

namespace di::flow {

std::optional<std::string> open_rediscussion_draft(const std::string& session_id) {
    auto db = db::get_flow_db();
    return db->transaction([&]() -> std::optional<std::string> {
        const auto paper = get_paper_snapshot(session_id);
        if (!paper || (paper->flow != "discussion" && paper->flow != "improvement")) return std::nullopt;
        if (paper->status == "draft") return session_id;
        // 対応表の名前は Discord のスレッドで使い始めた当時のまま (既存のデータを引き継ぐため変えない)。
        const auto opened = db->get("SELECT session_id FROM discord_flow_run WHERE thread_id = ?", {session_id});
        if (opened && get_draft_paper(opened->str("session_id"))) return opened->str("session_id");
        const std::string next = "rediscussion-" + crypto::uuid_v4();
        const std::string body_md = strip_progress(paper->bodyMd);
        persist_draft_paper({next, paper->theme, paper->tags, paper->mechanics, paper->supplement, body_md}, paper->flow);
        append_revision({next, body_md, "前回のペーパーから再議論の草案を作成", "initial"});
        db->run(
            "INSERT INTO discord_flow_run (thread_id, session_id, previous_session_id) VALUES (?, ?, ?) "
            "ON CONFLICT(thread_id) DO UPDATE SET session_id=excluded.session_id, previous_session_id=excluded.previous_session_id",
            {session_id, next, session_id});
        return next;
    });
}

} // namespace di::flow
