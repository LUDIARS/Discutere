// @spec spec/feature/requester-owner-only.md — 議論の依頼主を本人に限る判定。
#include "check.hpp"

#include "middleware/requester_policy.hpp"

using namespace di::middleware;

TEST_CASE("依頼主: 一覧にある id だけ通し、無い id・空・不明は通さない") {
    const RequesterPolicy p({" 111 ", "222", "111", ""});
    CHECK(p.allows(std::string("111")));
    CHECK(p.allows(std::string("222")));
    CHECK(!p.allows(std::string("333")));
    CHECK(!p.allows(std::string("")));
    CHECK(!p.allows(std::nullopt));
    CHECK_EQ(p.ids().size(), std::size_t(2));  // 前後の空白を落とし、重複と空を除く
}

TEST_CASE("依頼主: requesterIds が空なら adminIds、どちらも空なら全員拒否") {
    CHECK(resolve_requester_policy({"9"}, {"1"}).allows(std::string("9")));
    CHECK(!resolve_requester_policy({"9"}, {"1"}).allows(std::string("1")));
    CHECK(resolve_requester_policy({}, {"1"}).allows(std::string("1")));
    CHECK(resolve_requester_policy({" "}, {"1"}).allows(std::string("1")));
    const auto none = resolve_requester_policy({}, {});
    CHECK(none.empty());
    CHECK(!none.allows(std::string("1")));
    CHECK(!RequesterPolicy().allows(std::string("1")));
}

DI_TEST_MAIN()
