// decide_stance の検証: 司会は neutral、それ以外は乱数 0.5 を境に pro / con。
#include "check.hpp"

#include "discussion/composition.hpp"

using namespace di;
using namespace di::discussion;

namespace {
PartyMember member(const std::string& tier) { return {tier + "-1", tier, "opus", "凛", "自然な口語", {}}; }
} // namespace

TEST_CASE("decideStance") {
    CHECK_EQ(decide_stance(member("facilitator"), [] { return 0.1; }), std::string("neutral"));
    CHECK_EQ(decide_stance(member("keyman"), [] { return 0.1; }), std::string("pro"));
    CHECK_EQ(decide_stance(member("opinion"), [] { return 0.5; }), std::string("con"));
    CHECK_EQ(decide_stance(member("opinion"), [] { return 0.9; }), std::string("con"));
}

DI_TEST_MAIN()
