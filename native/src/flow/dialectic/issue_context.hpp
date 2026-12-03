#pragma once
// @spec spec/feature/claude-context-fork.md — 発言の指示文の先頭のうち、同じ論点の発言で毎回同じ部分
// (前提ルール → これまでの論点の結論 → 論点 → 声)。
// 定立と応酬の指示文はこれで始まる。claude -p はこの部分を親セッションに置き、発言ごとに残りだけを送る。
#include <optional>
#include <string>

#include "flow/dialectic/store.hpp"

namespace di::flow::dialectic {

/**
 * 前提ルール・これまでの論点の結論・論点・声の節 (末尾は空行で、次の節の見出しがそのまま続く)。
 * prior_issues_block は render_prior_issues_block の結果 (無ければ節ごと省く)。
 */
std::string issue_context_prefix(const IssueRecord& issue, const std::optional<std::string>& voices_block,
                                 const std::optional<std::string>& prior_issues_block = std::nullopt);

} // namespace di::flow::dialectic
