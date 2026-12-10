#include "flow/dialectic/exchange_affirmation.hpp"
#include "playtest/contracts/runtime.hpp" /* augur-inject:import:de574e60 */
#include "contracts/exchange_affirmation.hpp" /* augur-inject:contract-predicate:3585c575 */

namespace di::flow::dialectic {

std::string_view render_exchange_affirmation(bool enabled, bool acknowledged, bool pressured) { return ::augur::invoke_observed(::augur::ContractSpec{"C-18", "172e4667", "src/flow/dialectic/exchange_affirmation.cpp:5"}, di::flow::dialectic::checks::exchange_affirmation, [&]() -> std::string_view { /* augur-inject:contract-wrap:172e4667 */
    if (!enabled || (!acknowledged && !pressured)) return {};
    return "根拠を出したことにも、根拠を問い直したことにも価値があります。双方の貢献を踏まえて、残った論点を確かめましょう。";
}, enabled, acknowledged, pressured); /* augur-inject:contract-end:172e4667 */ }

} // namespace di::flow::dialectic
