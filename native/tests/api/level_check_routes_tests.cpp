// レベルチェックの Web 入口 (画面・正常系・エラーの対応づけ)。診断そのものの検証は design_diagnostic の各テスト。
#include "check.hpp"
#include "w4q_support.hpp"

#include <atomic>
#include <thread>

#include "api/level_check_routes.hpp"
#include "persona_engine/llm/mock.hpp"
#include "w1d_support.hpp"

using namespace di;
using w4q::body_json;
using Variant = std::variant<std::string, persona_engine::LLMResult>;

namespace {

using Responders = std::vector<persona_engine::MockResponder>;

/** 局所変数の偽 LLM を所有せずに渡す (make_shared で作ると clang の解析器が解放漏れと誤検知する)。 */
level_check::LevelCheckDependencies deps_of(persona_engine::MockLLMClient& llm) {
    return {persona_engine::LLMClientPtr(persona_engine::LLMClientPtr(), &llm), std::nullopt};
}

http::Response post(const http::Router& r, const std::string& body) {
    auto req = w4q::make_request("POST", "/api/level-check", Json{{"content-type", "application/json"}}, "127.0.0.1", body);
    return r.handle(req);
}

const std::string kValid = R"({"levelText":"敵を2体置く。"})";

} // namespace

TEST_CASE("画面を返し、診断を 1 回だけ呼んで結果を返す") {
    const Json valid = test::load_fixture("w2j/level_responses.json")[0];
    std::atomic<int> calls{0};
    persona_engine::MockLLMClient llm{Responders{[&valid, &calls](const persona_engine::LLMInvokeArgs&) -> Variant {
        ++calls;
        return valid["text"].get<std::string>();
    }}};
    const auto router = api::level_check_routes(deps_of(llm));
    auto page = w4q::make_request("GET", "/level-check");
    const auto html = router.handle(page);
    CHECK_EQ(html.status, 200);
    CHECK(html.body.find("/api/level-check") != std::string::npos);
    const auto res = post(router, json_stringify(valid["request"]));
    CHECK_EQ(res.status, 200);
    CHECK(body_json(res)["ok"].get<bool>());
    CHECK(!body_json(res)["result"]["logic_differences"].empty());
    CHECK_EQ(calls.load(), 1);
    CHECK_EQ(router.max_body_for("POST", "/api/level-check"), api::kLevelCheckMaxBody);
}

TEST_CASE("失敗は種類ごとの状態コードで返し、LLM のエラー内容は出さない") {
    persona_engine::MockLLMClient failing_llm{Responders{
        [](const persona_engine::LLMInvokeArgs&) -> Variant { return persona_engine::LLMResult::failure("secret-detail"); }}};
    const auto failing = api::level_check_routes(deps_of(failing_llm));
    for (const std::string& bad : {std::string("{"), std::string("null"), std::string("{}"), std::string(R"({"levelText":""})")})
        CHECK_EQ(post(failing, bad).status, 400);
    const auto failed = post(failing, kValid);
    CHECK_EQ(failed.status, 502);
    CHECK_EQ(body_json(failed)["code"].get<std::string>(), std::string("llm_failed"));
    CHECK(failed.body.find("secret-detail") == std::string::npos);

    CHECK_EQ(post(api::level_check_routes({nullptr, std::nullopt}), kValid).status, 503);

    persona_engine::MockLLMClient broken_llm{Responders{[](const persona_engine::LLMInvokeArgs&) -> Variant { return std::string("{}"); }}};
    CHECK_EQ(post(api::level_check_routes(deps_of(broken_llm)), kValid).status, 502);

    persona_engine::MockLLMClient slow_llm{Responders{[](const persona_engine::LLMInvokeArgs&) -> Variant {
        std::this_thread::sleep_for(std::chrono::milliseconds(300));
        return std::string("{}");
    }}};
    CHECK_EQ(post(api::level_check_routes(deps_of(slow_llm), std::chrono::milliseconds(20)), kValid).status, 504);
    std::this_thread::sleep_for(std::chrono::milliseconds(500));  // 打ち切った呼び出しの終わりを待つ
}

DI_TEST_MAIN()
