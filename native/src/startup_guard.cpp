#include "startup_guard.hpp"

#include "base/log.hpp"

namespace di {

void assert_startup_health(const config::DiscutereConfig& config, const StartupWarn& warn_fn) {
    if (config.nodeEnv != "production") return;
    const auto warn = [&](const std::string& m) {
        if (warn_fn) warn_fn(m);
        else log::warn(m);
    };

    if (config.llm.backend == "mock") warn("[startup-guard] production で llm.backend=mock です。実 LLM 応答は返りません");
}

} // namespace di
