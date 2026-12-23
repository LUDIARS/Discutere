#pragma once
// production 起動時の health guard (src/startup-guard.ts)。
//
// NODE_ENV=production のとき、運用ミスを起動時に警告する。dev/test では no-op。
//   警告 (起動は続行): llm.backend=mock。
#include <functional>
#include <string>

#include "config.hpp"

namespace di {

using StartupWarn = std::function<void(const std::string&)>;

/** production の起動前提を確かめ、推奨外は warn する (既定 log::warn)。 */
void assert_startup_health(const config::DiscutereConfig& config, const StartupWarn& warn = {});

} // namespace di
