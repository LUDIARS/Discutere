// 使い方ガイド (GET /guide): 画面を返し、撤去済みの Discord の案内を出さない。
#include "check.hpp"

#include "api/guide_routes.hpp"

using namespace di;

TEST_CASE("guide: 画面を返す") {
    const auto router = api::guide_routes();
    http::Request q;
    q.method = "GET";
    q.path = "/guide";
    const auto res = router.handle(q);
    CHECK_EQ(res.status, 200);
    CHECK_EQ(res.headers.get("Content-Type").value_or(""), std::string("text/html; charset=UTF-8"));
    CHECK(res.body.find("href=\"/flow\"") != std::string::npos);
    CHECK(res.body.find("{{") == std::string::npos);
    CHECK(res.body.find("Discord") == std::string::npos);
}

DI_TEST_MAIN()
