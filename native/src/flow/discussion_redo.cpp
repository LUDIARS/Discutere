#include "flow/discussion_redo.hpp"

namespace di::flow {

RedoDecision decide_redo(const RedoInput& input) {
    if (!input.paper) return {false, "no-paper"};
    if (input.paper->status != "started") return {false, "not-started"};
    // やり直せる議論タイプ (完走型でペーパーを使うもの)
    if (input.paper->flow != "discussion" && input.paper->flow != "improvement") return {false, "unsupported-flow"};
    if (input.concluded) return {false, "concluded"};
    if (input.running) return {false, "running"};
    return {true, ""};
}

} // namespace di::flow
