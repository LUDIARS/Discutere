#pragma once

#include <string_view>

namespace di::flow::dialectic {

std::string_view render_exchange_affirmation(bool enabled, bool acknowledged, bool pressured);

} // namespace di::flow::dialectic
