#include "opinion_survey/reactions.hpp"

#include <algorithm>
#include <stdexcept>

namespace di::opinion_survey {

PolicyReactions summarize_reactions(std::vector<Reaction> items) {
    double total = 0;
    for (const auto& item : items) total += std::max(0.0, item.share);
    if (total <= 0) throw std::invalid_argument("反応の割合の合計が 0 です");
    PolicyReactions out;
    double loud_support = 0, loud_against = 0, full_support = 0, full_against = 0;
    for (auto& item : items) {
        item.share = std::max(0.0, item.share) / total;
        item.stance = std::clamp(item.stance, -2, 2);
        auto& s = out.summary;
        s.shares[static_cast<std::size_t>(item.stance + 2)] += item.share;
        if (item.loud == Loudness::silent) s.silentShare += item.share;
        if (item.loud == Loudness::loud) {
            s.loudShare += item.share;
            if (item.stance > 0) loud_support += item.share;
            if (item.stance < 0) loud_against += item.share;
        }
        s.readShares[static_cast<std::size_t>(item.read)] += item.share;
        if (item.read == ViewLevel::full) {
            if (item.stance > 0) full_support += item.share;
            if (item.stance < 0) full_against += item.share;
        }
        if (item.stance < 0 && item.act == ReactionAct::use) s.againstButUse += item.share;
        if (item.stance > 0 && item.act != ReactionAct::use) s.supportButIdle += item.share;
    }
    auto& s = out.summary;
    s.lean = read_lean(s.shares[3] + s.shares[4], s.shares[0] + s.shares[1]).lean;
    if (s.loudShare >= LOUD_LEAN_MIN_SHARE) s.loudLean = read_lean(loud_support / s.loudShare, loud_against / s.loudShare).lean;
    if (const double full = s.readShares[2]; full >= LOUD_LEAN_MIN_SHARE) s.fullLean = read_lean(full_support / full, full_against / full).lean;
    std::ranges::stable_sort(items, [](const Reaction& a, const Reaction& b) { return a.share > b.share; });
    out.items = std::move(items);
    return out;
}

std::string_view view_id(ViewLevel level) { return level == ViewLevel::none ? "none" : level == ViewLevel::full ? "full" : "glance"; }
std::string_view view_label(ViewLevel level) {
    return level == ViewLevel::none ? "読んでいない" : level == ViewLevel::full ? "全部読んだ" : "1 点だけ";
}
std::optional<ViewLevel> view_from(std::string_view id) {
    if (id == "none") return ViewLevel::none;
    if (id == "glance") return ViewLevel::glance;
    if (id == "full") return ViewLevel::full;
    return std::nullopt;
}

std::string_view share_word(double share) {
    return share >= 0.5 ? "半数以上" : share >= 0.25 ? "多い" : share >= 0.1 ? "ある程度" : "少ない";
}

std::string_view loudness_id(Loudness loud) {
    return loud == Loudness::silent ? "silent" : loud == Loudness::loud ? "loud" : "asked";
}
std::string_view loudness_label(Loudness loud) {
    return loud == Loudness::silent ? "自分からは言わない" : loud == Loudness::loud ? "自分から言う" : "聞かれれば言う";
}
std::string_view act_id(ReactionAct act) { return act == ReactionAct::use ? "use" : act == ReactionAct::leave ? "leave" : "same"; }
std::string_view act_label(ReactionAct act) {
    return act == ReactionAct::use ? "使う" : act == ReactionAct::leave ? "減らす・やめる" : "今までどおり";
}
std::string_view stance_label(int stance) {
    return stance >= 2 ? "強く賛成" : stance == 1 ? "賛成" : stance == 0 ? "どちらでもない" : stance == -1 ? "反対" : "強く反対";
}
std::optional<Loudness> loudness_from(std::string_view id) {
    if (id == "silent") return Loudness::silent;
    if (id == "asked") return Loudness::asked;
    if (id == "loud") return Loudness::loud;
    return std::nullopt;
}
std::optional<ReactionAct> act_from(std::string_view id) {
    if (id == "use") return ReactionAct::use;
    if (id == "same") return ReactionAct::same;
    if (id == "leave") return ReactionAct::leave;
    return std::nullopt;
}

} // namespace di::opinion_survey
