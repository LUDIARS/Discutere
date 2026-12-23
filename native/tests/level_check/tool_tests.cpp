// level_check::check_level_consistency の検証: Node と同じ結果 (golden)・検証失敗・LLM の失敗・期限。
#include "check.hpp"
#include "w1d_support.hpp"

#include <atomic>
#include <chrono>
#include <thread>

#include <nlohmann/json.hpp>

#include "base/strings.hpp"
#include "level_check/tool.hpp"
#include "persona_engine/llm/mock.hpp"

using namespace di;
using Variant = std::variant<std::string, persona_engine::LLMResult>;

namespace {

/** キー順を無視して比べる。 */
bool same(const Json& a, const Json& b) { return nlohmann::json::parse(a.dump()) == nlohmann::json::parse(b.dump()); }

Json fixture_case(const std::string& file, const std::string& name) {
    for (const auto& c : w1d::load_fixture(file))
        if (c["name"] == name) return c;
    throw test::Failure("fixture case missing: " + name);
}

persona_engine::LLMClientPtr llm_text(const std::string& text, std::atomic<int>* calls = nullptr) {
    return std::make_shared<persona_engine::MockLLMClient>(std::vector<persona_engine::MockResponder>{
        [text, calls](const persona_engine::LLMInvokeArgs&) -> Variant {
            if (calls) ++*calls;
            return text;
        }});
}

} // namespace

// 偽 LLM は局所変数に置き、所有しない shared_ptr で渡す (make_shared を繰り返すと clang の解析器が解放漏れと誤検知する)。
static void check_golden_case(const Json& c) {
    std::atomic<int> calls{0};
    const auto text = c["response"].get<std::string>();
    persona_engine::MockLLMClient llm{std::vector<persona_engine::MockResponder>{
        [&text, &calls](const persona_engine::LLMInvokeArgs&) -> Variant {
            ++calls;
            return text;
        }}};
    const design_diagnostic::DiagnosticDependencies deps{persona_engine::LLMClientPtr(persona_engine::LLMClientPtr(), &llm), std::nullopt};
    const auto result = level_check::to_json(level_check::check_level_consistency(c["input"], deps));
    CHECK_EQ(calls.load(), 1);
    CHECK(same(result, parse_json_or_throw(c["result"].get<std::string>())));
}

TEST_CASE("check_level_consistency が Node と同じ結果 (golden、キー順は無視)") {
    for (const auto& c : w1d::load_fixture("w2j/level_tool.json")) check_golden_case(c);
}

TEST_CASE("tool: 検証失敗は LLM を呼ばない・LLM 失敗は秘密を出さない・壊れた応答は invalid_response・期限") {
    const auto lreq = fixture_case("w2j/level_requests.json", "base")["input"];
    const auto lres = fixture_case("w2j/level_responses.json", "valid")["text"].get<std::string>();
    std::atomic<int> calls{0};
    design_diagnostic::DiagnosticDependencies deps{llm_text(lres, &calls), std::nullopt};
    try {
        level_check::check_level_consistency(Json{{"levelText", ""}}, deps);
        CHECK(false);
    } catch (const design_diagnostic::DiagnosticError& e) {
        CHECK(str::contains(e.what(), "levelText"));
    }
    CHECK_EQ(calls.load(), 0);
    auto failing = std::make_shared<persona_engine::MockLLMClient>(std::vector<persona_engine::MockResponder>{
        [](const persona_engine::LLMInvokeArgs&) -> Variant { return persona_engine::LLMResult::failure("secret-backend-error"); }});
    try {
        level_check::check_level_consistency(lreq, {failing, std::nullopt});
        CHECK(false);
    } catch (const design_diagnostic::DiagnosticError& e) {
        CHECK_EQ(e.code(), std::string("llm_failed"));
        CHECK(!str::contains(e.what(), "secret"));
    }
    try {
        level_check::check_level_consistency(lreq, {llm_text("{}"), std::nullopt});
        CHECK(false);
    } catch (const design_diagnostic::DiagnosticError& e) {
        CHECK_EQ(e.code(), std::string("invalid_response"));
    }
    auto slow = std::make_shared<persona_engine::MockLLMClient>(std::vector<persona_engine::MockResponder>{
        [](const persona_engine::LLMInvokeArgs&) -> Variant {
            std::this_thread::sleep_for(std::chrono::milliseconds(300));
            return std::string("late");
        }});
    try {
        level_check::check_level_consistency(lreq, {slow, std::nullopt}, std::chrono::milliseconds(20));
        CHECK(false);
    } catch (const design_diagnostic::DiagnosticError& e) {
        CHECK_EQ(e.code(), std::string("llm_timeout"));
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(350));  // 打ち切った呼び出しの終わりを待つ
}

DI_TEST_MAIN()
