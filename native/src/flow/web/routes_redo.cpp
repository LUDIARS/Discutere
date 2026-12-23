#include "flow/web/routes_internal.hpp"
#include "flow/discussion_redo.hpp"
#include "flow/rediscussion.hpp"
#include "flow/running_sessions.hpp"

// 終わった・止まった議論の続け方 (やり直し / 再議論の草案)。
namespace di::flow::web {

namespace routes_detail {

namespace {

http::Response redo_refused(const std::string& reason) {
    if (reason == "no-paper") return json_error("対象の議論が見つかりません", 404);
    if (reason == "running") return json_error("この議論は進行中です。終わるまでお待ちください", 409);
    if (reason == "concluded") return json_error("結論が出ています。「再議論の下書きを作る」を使ってください", 409);
    if (reason == "not-started") return json_error("まだ開始していない下書きです", 409);
    return json_error("この議論タイプはやり直せません", 400);
}

bool running_locked(const std::string& session_id) { return state().running.contains(session_id) || is_session_running(session_id); }

/** 進行中の印を外す (自分が置いた印のときだけ)。 */
void release_claim(const std::string& session_id, const std::shared_ptr<FlowRunState>& claim) {
    std::lock_guard lock(state().m);
    const auto it = state().running.find(session_id);
    if (it != state().running.end() && it->second == claim) state().running.erase(it);
}

} // namespace

http::Response handle_redo(http::Request& req) {
    const auto web_deps = current_deps();
    if (!web_deps) return not_initialized();
    const std::string session_id = req.param("session");
    const auto paper = get_paper_snapshot(session_id);
    RedoInput input;
    if (paper) input.paper = RedoPaper{paper->status, paper->flow};
    input.concluded = paper && has_flow_conclusion(session_id);
    // 同時に 2 回押されても 1 つだけ通すため、判定と印付けを同じ lock の中で行う。
    const auto claim = std::make_shared<FlowRunState>();
    {
        std::lock_guard lock(state().m);
        input.running = running_locked(session_id);
        const auto decision = decide_redo(input);
        if (!decision.ok) return redo_refused(decision.reason);
        state().running[session_id] = claim;
        state().finished.erase(session_id);
    }
    try {
        PaperContent fallback;
        fallback.theme = paper->theme;
        fallback.tags = paper->tags;
        fallback.supplement = paper->supplement;
        fallback.mechanics = paper->mechanics;
        const PaperDraft draft = with_derived_structure(strip_progress(paper->bodyMd), fallback);
        auto entry = std::make_shared<WebPaperReview>();
        entry->flow = paper->flow;
        entry->ready = true;
        entry->draft = draft;
        entry->info = stored_paper_review_info(session_id);
        if (start_approved_flow(session_id, entry, draft, web_deps)) return http::Response::json(Json{{"ok", true}, {"sessionId", session_id}});
        // 積めなかったときは承認待ちに戻される。開始済みの議論なので、その印は残さない。
        std::lock_guard lock(state().m);
        const auto it = state().reviews.find(session_id);
        if (it != state().reviews.end() && it->second == entry) state().reviews.erase(it);
        return json_error(kBusyMessage, 503);
    } catch (...) {
        release_claim(session_id, claim);
        throw;
    }
}

http::Response handle_rediscuss(http::Request& req) {
    if (!current_deps()) return not_initialized();
    const std::string session_id = req.param("session");
    {
        std::lock_guard lock(state().m);
        if (running_locked(session_id)) return redo_refused("running");
    }
    const auto draft_id = open_rediscussion_draft(session_id);
    if (!draft_id) return json_error("再議論できる議論が見つかりません", 404);
    return http::Response::json(Json{{"ok", true}, {"sessionId", *draft_id}});
}

} // namespace routes_detail
} // namespace di::flow::web
