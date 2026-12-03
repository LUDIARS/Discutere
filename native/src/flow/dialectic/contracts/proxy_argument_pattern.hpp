#pragma once

#include "flow/dialectic/argument_pattern.hpp"
#include "playtest/contracts/runtime.hpp"

namespace di::flow::dialectic::checks {
inline const auto proxy_argument_pattern = augur::post_only([](const auto& lines, const auto& persona, ArgumentPhase phase,
                                                              bool pressed, const auto&) {
    if (persona.role == "facilitator") return lines.empty();
    if (!persona.proxy) return true;
    if (!persona.lifeScript) return lines.empty();
    const auto& script = *persona.lifeScript;
    const auto& reaction = phase == ArgumentPhase::position ? script.position : pressed ? script.stress : script.exchange;
    return !lines.empty() && lines.front().starts_with("会話での反応傾向 (推測): ") &&
           lines.front().find(reaction) != lines.front().npos;
});
}
