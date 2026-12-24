#include "opinion_survey/lean.hpp"

#include <cmath>

namespace di::opinion_survey {

LeanRange read_lean(double support, double against) {
    // 0.1 ポイントに丸めてから比べる (0.6 - 0.4 が 0.2 より小さくなるような端数を避ける)。
    const double net = std::round((support - against) * 1000) / 1000;
    LeanRange out;
    out.lean = net >= LEAN_AT ? Lean::support : net <= -LEAN_AT ? Lean::against : Lean::unclear;
    out.oppositePossible = std::abs(net) < LEAN_HALF_WIDTH - LEAN_AT - 1e-9;
    return out;
}

std::string_view lean_id(Lean lean) {
    return lean == Lean::support ? "support" : lean == Lean::against ? "against" : "unclear";
}

std::string_view lean_label(Lean lean) {
    return lean == Lean::support ? "賛成寄り" : lean == Lean::against ? "反対寄り" : "はっきりしない";
}

std::string_view lean_range_label(const LeanRange& range) {
    if (range.lean == Lean::unclear) return "反対寄り〜賛成寄り";
    if (range.oppositePossible) return "反対寄り〜賛成寄り (逆もありうる)";
    return range.lean == Lean::support ? "はっきりしない〜賛成寄り" : "反対寄り〜はっきりしない";
}

} // namespace di::opinion_survey
