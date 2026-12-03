#include "flow/dialectic/issue_context.hpp"

#include "flow/dialectic/premise_rules.hpp"

namespace di::flow::dialectic {

std::string issue_context_prefix(const IssueRecord& issue, const std::optional<std::string>& voices_block) {
    std::string out = premise_rules_text() + "\n\n# 論点 " + std::to_string(issue.ordinal) + "\n" + issue.title + "\n\n";
    if (voices_block && !voices_block->empty()) out += *voices_block + "\n\n";
    return out;
}

} // namespace di::flow::dialectic
