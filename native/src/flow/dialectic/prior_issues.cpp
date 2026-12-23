#include "flow/dialectic/prior_issues.hpp"

#include <algorithm>

#include "base/strings.hpp"

namespace di::flow::dialectic {

namespace {

constexpr const char* SETTLED_HEADING =
    "# これまでの論点の結論\n"
    "前の論点で決着した内容。前提として扱い、蒸し返さない。この論点と関わるときだけ踏まえる。";

constexpr const char* UNDECIDED_HEADING =
    "# これまでの論点 (未決・結論なし)\n"
    "前の論点で決着しなかった内容。結論の前提には使わない (未決として扱う)。";

bool is_unsettled_round(const RoundSummary& r) {
    if (r.outcome) return *r.outcome == "none";
    return str::contains(r.summary, "【結論なし】") || str::contains(r.summary, "【未決】");
}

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

    struct KeptEntry {
        bool unsettled = false;
        std::string text;
    };

    // 新しい論点から上限まで残す (直前の論点ほど今の論点に効く)。
    std::vector<KeptEntry> kept;
    std::size_t used = 0;
    bool has_settled = false;
    bool has_unsettled = false;
    std::size_t omitted_settled = 0;
    std::size_t omitted_unsettled = 0;
    for (auto it = prior.rbegin(); it != prior.rend(); ++it) {
        const bool unsettled = is_unsettled_round(**it);
        std::string entry = render_entry(**it);
        std::size_t heading_add = 0;
        if (unsettled && !has_unsettled) heading_add = str::js_length(UNDECIDED_HEADING) + (has_settled ? 2 : 0);
        else if (!unsettled && !has_settled) heading_add = str::js_length(SETTLED_HEADING) + (has_unsettled ? 2 : 0);
        const std::size_t len = heading_add + str::js_length(entry) + 1;
        if ((omitted_settled + omitted_unsettled) > 0 || used + len > max_chars) {
            if (unsettled) ++omitted_unsettled;
            else ++omitted_settled;
            continue;
        }
        used += len;
        if (unsettled) has_unsettled = true;
        else has_settled = true;
        kept.push_back({unsettled, std::move(entry)});
    }
    std::reverse(kept.begin(), kept.end());

    std::vector<std::string> settled_lines;
    std::vector<std::string> undecided_lines;
    for (const auto& e : kept) (e.unsettled ? undecided_lines : settled_lines).push_back(e.text);

    std::string out;
    if (!settled_lines.empty() || omitted_settled > 0) {
        out = SETTLED_HEADING;
        if (omitted_settled > 0)
            out += "\n- (より前の論点 " + std::to_string(omitted_settled) + " 件は長さの上限で省略)";
        for (const auto& e : settled_lines) out += "\n" + e;
    }
    if (!undecided_lines.empty() || omitted_unsettled > 0) {
        if (!out.empty()) out += "\n\n";
        out += UNDECIDED_HEADING;
        if (omitted_unsettled > 0)
            out += "\n- (より前の論点 " + std::to_string(omitted_unsettled) + " 件は長さの上限で省略)";
        for (const auto& e : undecided_lines) out += "\n" + e;
    }
    return out;
}

} // namespace di::flow::dialectic
