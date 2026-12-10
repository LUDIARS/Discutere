#pragma once

#include "playtest/contracts/runtime.hpp"

namespace di::flow::dialectic::checks {
inline const auto exchange_affirmation = augur::post_only([](const auto& result, bool enabled, bool acknowledged, bool pressured) {
    if (!enabled || (!acknowledged && !pressured)) return result.empty();
    return result.find("双方") != result.npos && result.find("価値") != result.npos;
});
}
