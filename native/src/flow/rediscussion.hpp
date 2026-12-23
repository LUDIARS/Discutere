#pragma once
// 結論が出た (または止まった) 議論のペーパーから、再議論の草案を作る。以前のペーパー・発言・結論は残す。
#include <optional>
#include <string>

namespace di::flow {

/**
 * session_id の議論を元に再議論の草案を開き、その session id を返す。
 * まだ開始していない草案が既にあれば同じものを返す。元が無い・議論/改善でないなら nullopt。
 */
std::optional<std::string> open_rediscussion_draft(const std::string& session_id);

} // namespace di::flow
