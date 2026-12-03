#include "flow/dialectic/prior_issues.hpp"

#include <algorithm>

#include "base/strings.hpp"

namespace di::flow::dialectic {

namespace {

constexpr const char* HEADING =
    "# これまでの論点の結論\n"
    "前の論点で決着した内容。前提として扱い、蒸し返さない。この論点と関わるときだけ踏まえる。";

std::string render_entry(const RoundSummary& r) {
    std::string out = "- " + r.summary;
    for (const auto& a : r.aufhebung) out += "\n  止揚: " + a;
    return out;
}

} // namespace

std::optional<std::string> render_prior_issues_block(const std::vector<RoundSummary>& rounds, int current_ordinal,
                                                     std::size_t max_chars) {
    std::vector<const RoundSummary*> prior;
    for (const auto& r : rounds)
        if (r.round < current_ordinal && !r.summary.empty()) prior.push_back(&r);
    if (prior.empty()) return std::nullopt;
    std::stable_sort(prior.begin(), prior.end(), [](const RoundSummary* a, const RoundSummary* b) { return a->round < b->round; });

    // 新しい論点から上限まで残す (直前の論点ほど今の論点に効く)。
    std::vector<std::string> kept;
    std::size_t used = str::js_length(HEADING);
    std::size_t omitted = 0;
    for (auto it = prior.rbegin(); it != prior.rend(); ++it) {
        std::string entry = render_entry(**it);
        const std::size_t len = str::js_length(entry) + 1;
        if (omitted > 0 || used + len > max_chars) {
            omitted += 1;
            continue;
        }
        used += len;
        kept.push_back(std::move(entry));
    }
    std::reverse(kept.begin(), kept.end());

    std::string out = HEADING;
    if (omitted > 0) out += "\n- (より前の論点 " + std::to_string(omitted) + " 件は長さの上限で省略)";
    for (const auto& e : kept) out += "\n" + e;
    return out;
}

} // namespace di::flow::dialectic
