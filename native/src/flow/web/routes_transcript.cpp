#include "flow/web/routes_internal.hpp"
#include "flow/transcript/digest.hpp"
#include "flow/transcript/html.hpp"

// 議論の書き出し (チャット風 HTML / まとめの文章)。
namespace di::flow::web {

namespace routes_detail {

namespace {

std::string flow_label_of(const std::string& flow) {
    const auto& p = project_premises();
    if (flow == "improvement") return p.improvement.label;
    if (flow == "discussion") return p.discussion.label;
    return flow;
}

http::Response download(std::string body, const std::string& content_type, const std::string& file_name) {
    http::Response res;
    res.status = 200;
    res.body = std::move(body);
    res.headers.set("Content-Type", content_type);
    res.headers.set("Content-Disposition", "attachment; filename=\"" + file_name + "\"");
    return res;
}

} // namespace

http::Response handle_transcript(http::Request& req) {
    const std::string session_id = req.param("session");
    const auto paper = get_paper_snapshot(session_id);
    if (!paper || paper->status == "draft") return json_error("書き出せる議論が見つかりません", 404);
    const auto format = req.query("format").value_or("html");
    if (format != "html" && format != "text") return json_error("format は html か text です", 400);
    auto snapshot = transcript::load_transcript_snapshot(session_id);
    const std::string label = flow_label_of(paper->flow);
    if (format == "text")
        return download(transcript::render_transcript_digest({paper->theme, label, std::move(snapshot)}), "text/plain; charset=utf-8",
                        transcript::transcript_file_stem(session_id) + ".txt");
    transcript::TranscriptHtmlInput html;
    html.theme = paper->theme;
    html.flowLabel = label;
    html.generatedAtMs = time::now_ms();
    html.snapshot = std::move(snapshot);
    return download(transcript::render_transcript_html(html), "text/html; charset=utf-8", transcript::transcript_file_stem(session_id) + ".html");
}

} // namespace routes_detail
} // namespace di::flow::web
