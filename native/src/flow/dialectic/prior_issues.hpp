#pragma once
// @spec spec/feature/claude-context-fork.md §4 — 第 2 段: 終わった論点の結論を、後の論点の共有文脈 (親セッション) に入れる。
// まとめは論点の決着から決定的に作った 1 行 (settlement_to_round_summary) をそのまま使い、LLM は呼ばない。
#include <cstddef>
#include <optional>
#include <string>
#include <vector>

#include "flow/paper_markdown.hpp"

namespace di::flow::dialectic {

/** 節の長さの上限 (JS 文字数)。超えたら古い論点から省く。 */
inline constexpr std::size_t PRIOR_ISSUES_MAX_CHARS = 2000;

/**
 * 論点 current_ordinal より前に終わった論点の結論の節。前の論点が無ければ nullopt。
 * 決着済みと未決 (outcome=="none" 等) を別見出しに分け、新しい論点を優先して残す。上限を超えた古い論点は区分ごとに件数を書く。
 */
std::optional<std::string> render_prior_issues_block(const std::vector<RoundSummary>& rounds, int current_ordinal,
                                                     std::size_t max_chars = PRIOR_ISSUES_MAX_CHARS);

} // namespace di::flow::dialectic
