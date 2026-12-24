#pragma once
// 直接聞いた割れ方から、報告に出す「向き」と「幅」を決める (spec §7.1)。割合の数字はここから外へ出さない。
#include <string_view>

namespace di::opinion_survey {

enum class Lean { against = -1, unclear = 0, support = 1 };

/** 賛成 - 反対 がこれ以上なら寄っていると言う (0..1)。 */
inline constexpr double LEAN_AT = 0.20;
/** 幅の片側。日本語の投票・調査 86 件で、見積もりと実際の 賛成 - 反対 の差の 90% が入った大きさ。 */
inline constexpr double LEAN_HALF_WIDTH = 0.60;

struct LeanRange {
    Lean lean = Lean::unclear;
    /** 幅が逆の向きまで届くか。はっきりしないときは両側に届くので true。 */
    bool oppositePossible = true;
};

/** 0..1 の賛成と反対の割合から決める。 */
LeanRange read_lean(double support, double against);

std::string_view lean_id(Lean lean);
std::string_view lean_label(Lean lean);
/** 幅を言葉にしたもの。寄っているときも「はっきりしない」は必ず幅に入れる。 */
std::string_view lean_range_label(const LeanRange& range);

} // namespace di::opinion_survey
