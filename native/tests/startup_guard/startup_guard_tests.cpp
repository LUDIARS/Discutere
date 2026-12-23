// production 起動時の警告。
#include "check.hpp"

#include "base/strings.hpp"
#include "startup_guard.hpp"

using namespace di;

TEST_CASE("startup guard: production の mock LLM だけを警告する") {
    std::vector<std::string> warns;
    const auto run = [&](const std::string& env, const std::string& backend) {
        config::DiscutereConfig c;
        c.nodeEnv = env;
        c.llm.backend = backend;
        warns.clear();
        assert_startup_health(c, [&](const std::string& m) { warns.push_back(m); });
    };
    run("development", "mock");
    CHECK(warns.empty());
    run("production", "claude-cli");
    CHECK(warns.empty());
    run("production", "mock");
    CHECK(warns.size() == 1 && str::contains(warns[0], "mock"));
    // "Production" (大文字) は production ではない (厳密一致)
    run("Production", "mock");
    CHECK(warns.empty());
}

DI_TEST_MAIN()
