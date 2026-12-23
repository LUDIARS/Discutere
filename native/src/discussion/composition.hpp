#pragma once
// 議論の話者 1 人の形と、ターン時の賛否決定 (pure)。
// 賛否は話者に固定せず、ターン時に decide_stance() で振る。RNG は注入式 ([0,1) を返す)。
#include <functional>
#include <string>
#include <vector>

namespace di::discussion {

/** "facilitator" | "keyman" | "opinion" */
using Tier = std::string;
/** "pro" | "con" | "neutral" */
using Stance = std::string;
using Rng = std::function<double()>;

struct PartyMember {
    /** スロット id。例 "external-opinion" */
    std::string slotId;
    Tier tier;
    std::string model;
    std::string personaName;
    std::string speechStyle;
    std::vector<std::string> traits;
};

/** ターン時の賛否決定。司会は neutral、それ以外は pro/con を 50:50。 */
Stance decide_stance(const PartyMember& member, const Rng& rng);

} // namespace di::discussion
