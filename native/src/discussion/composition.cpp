#include "discussion/composition.hpp"

namespace di::discussion {

Stance decide_stance(const PartyMember& member, const Rng& rng) {
    if (member.tier == "facilitator") return "neutral";
    return rng() < 0.5 ? "pro" : "con";
}

} // namespace di::discussion
