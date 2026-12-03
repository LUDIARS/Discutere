#pragma once

#include "playtest/contracts/runtime.hpp"

namespace di::flow::dialectic::checks {
inline const auto argument_pattern_log = augur::post_only([](const auto& line, const auto& cast, const auto& version,
                                                           const auto& session_id, bool proxy_mode) {
    bool has_pattern = false;
    for (const auto& persona : cast) {
        if (!persona.scriptPattern) continue;
        has_pattern = true;
        if (line.find(persona.name + "=" + *persona.scriptPattern + "/") == line.npos) return false;
        if (persona.debaterTemplateId && line.find("[template=" + *persona.debaterTemplateId + "]") == line.npos)
            return false;
        if (persona.lifeScript && persona.lifeScript->profileSource &&
            line.find(" profile_source=" + *persona.lifeScript->profileSource + "]") == line.npos)
            return false;
    }
    if (!has_pattern) return line.empty();
    return line.starts_with("論述パターン (" + version + "):") &&
           line.ends_with(" / session=" + session_id + (proxy_mode ? " mode=proxy" : " mode=normal"));
});
}
