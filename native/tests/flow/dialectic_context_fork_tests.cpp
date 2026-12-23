// 親セッション + 枝分かれ (spec/feature/claude-context-fork.md) の受入: 共有文脈の切り出し・親の使い回し・枝の引数・失敗時の全文送信。
#include "flow/w2g_support.hpp"

#include <atomic>
#include <chrono>
#include <thread>
#include <vector>

#include "base/fsutil.hpp"
#include "flow/dialectic/exchange_prompt.hpp"
#include "flow/dialectic/issue_context.hpp"
#include "flow/dialectic/position.hpp"
#include "flow/dialectic/premise_rules.hpp"
#include "persona_engine/llm/claude_cli.hpp"
#include "persona_engine/llm/claude_parent_sessions.hpp"
#ifndef _WIN32
#include <sys/stat.h>
#include <unistd.h>
#endif

using namespace di;
using namespace di::flow;
using namespace di::flow::dialectic;
using namespace di::persona_engine;

namespace {
IssueRecord issue() {
    IssueRecord i;
    i.ordinal = 2;
    i.title = "ガチャは必要か";
    return i;
}
bool starts_with(const std::string& s, const std::string& p) { return s.size() > p.size() && s.compare(0, p.size(), p) == 0; }
} // namespace

TEST_CASE("共有文脈: 前提ルール → 論点 → 声 の順で、声が無ければ声の節を持たない") {
    const std::string with = issue_context_prefix(issue(), std::string("# プレイヤーの声\n- 声1"));
    CHECK(with.rfind(premise_rules_text(), 0) == 0);
    CHECK(with.find("# 論点 2\nガチャは必要か\n\n# プレイヤーの声\n- 声1\n\n") != std::string::npos);
    const std::string without = issue_context_prefix(issue(), std::nullopt);
    CHECK(without.find("プレイヤーの声") == std::string::npos);
    CHECK(without.size() > 2 && without.compare(without.size() - 2, 2, "\n\n") == 0);
}

TEST_CASE("共有文脈: 定立と応酬の指示文は同じ共有文脈で始まる (親セッションを共用できる)") {
    const std::optional<std::string> voices = std::string("# プレイヤーの声\n- 声1");
    const std::string prefix = issue_context_prefix(issue(), voices);

    BuildPositionPromptArgs pp;
    pp.persona.id = "p-pro";
    pp.persona.name = "朝倉";
    pp.stance = "pro";
    pp.issue = issue();
    pp.voicesBlock = voices;
    const std::string position = build_position_prompt(pp);
    CHECK(starts_with(position, prefix));
    CHECK(position.find("# あなた", prefix.size()) == prefix.size());

    ExchangePromptArgs pa;
    pa.persona.id = "p-con";
    pa.persona.name = "高瀬";
    pa.stance = "con";
    pa.issue = issue();
    pa.voicesBlock = voices;
    const std::string exchange = build_exchange_prompt(pa);
    CHECK(starts_with(exchange, prefix));
    CHECK(exchange.find("# 両陣営", prefix.size()) == prefix.size());
}

TEST_CASE("親セッション: 同じ key は 1 回だけ作り、失敗は覚えず、忘れたら作り直す") {
    ClaudeParentSessions parents(8);
    int made = 0;
    auto create = [&]() -> std::optional<std::string> { return "sid-" + std::to_string(++made); };
    CHECK_EQ(*parents.get_or_create("k", create), std::string("sid-1"));
    CHECK_EQ(*parents.get_or_create("k", create), std::string("sid-1"));
    CHECK_EQ(made, 1);
    CHECK(!parents.get_or_create("bad", [] { return std::optional<std::string>(); }));
    CHECK_EQ(*parents.get_or_create("bad", create), std::string("sid-2"));
    parents.evict("k");
    CHECK_EQ(*parents.get_or_create("k", create), std::string("sid-3"));
}

TEST_CASE("親セッション: 上限を超えたら古いものから忘れる・同時の作成は 1 回") {
    ClaudeParentSessions parents(2);
    auto id = [](const char* s) { return [s]() -> std::optional<std::string> { return std::string(s); }; };
    (void)parents.get_or_create("a", id("A"));
    (void)parents.get_or_create("b", id("B"));
    (void)parents.get_or_create("a", id("A2"));  // a を最近使ったことにする
    (void)parents.get_or_create("c", id("C"));   // b が押し出される
    CHECK_EQ(parents.size(), std::size_t(2));
    CHECK_EQ(*parents.get_or_create("a", id("X")), std::string("A"));
    CHECK_EQ(*parents.get_or_create("b", id("B2")), std::string("B2"));

    ClaudeParentSessions shared(4);
    std::atomic<int> calls{0};
    std::vector<std::thread> ts;
    for (int i = 0; i < 8; ++i)
        ts.emplace_back([&] {
            (void)shared.get_or_create("same", [&]() -> std::optional<std::string> {
                ++calls;
                std::this_thread::sleep_for(std::chrono::milliseconds(20));
                return std::string("one");
            });
        });
    for (auto& t : ts) t.join();
    CHECK_EQ(calls.load(), 1);
}

TEST_CASE("親セッション: key はモデル・system・共有文脈・会話専用のどれかが違えば別") {
    const auto base = claude_parent_key(std::string("sonnet"), std::string("sys"), "ctx", false);
    CHECK(base == claude_parent_key(std::string("sonnet"), std::string("sys"), "ctx", false));
    CHECK(base != claude_parent_key(std::string("opus"), std::string("sys"), "ctx", false));
    CHECK(base != claude_parent_key(std::string("sonnet"), std::string("sys2"), "ctx", false));
    CHECK(base != claude_parent_key(std::string("sonnet"), std::string("sys"), "ctx2", false));
    CHECK(base != claude_parent_key(std::string("sonnet"), std::string("sys"), "ctx", true));
    // system と共有文脈の境界がずれても同じ key にならない。
    CHECK(claude_parent_key(std::nullopt, std::string("ab"), "c", false) != claude_parent_key(std::nullopt, std::string("a"), "bc", false));
}

TEST_CASE("枝分かれ: 引数は親の id で再開し、別 id に分け、記録を残さない。親の本文は「了解」で締める") {
    const auto args = claude_fork_args({"-p", "--output-format", "json"}, "sid-9");
    const std::vector<std::string> want = {"-p", "--output-format", "json", "--resume", "sid-9", "--fork-session", "--no-session-persistence"};
    CHECK(args == want);
    const std::string parent = claude_parent_prompt(std::string("PAPER"), "CTX");
    CHECK(parent.rfind("[system]\nPAPER\n\n[user]\nCTX\n---\n", 0) == 0);
    CHECK(parent.find("「了解」とだけ返して") != std::string::npos);
    CHECK_EQ(*parse_claude_cli_session_id(R"({"type":"result","result":"了解","session_id":"abc"})"), std::string("abc"));
    CHECK(!parse_claude_cli_session_id(R"({"type":"result","result":"x"})"));
    CHECK(!parse_claude_cli_session_id("broken"));
}

#ifndef _WIN32
namespace {
// 偽の claude: --resume があれば「fork:<親id>:<標準入力>」、無ければ親として session_id を返す。呼び出しを 1 行ずつ記録する。
std::string make_fake(const std::string& dir, bool fork_fails) {
    di::fs::ensure_dir(dir);
    const std::string fake = dir + "/claude";
    std::string script =
        "#!/bin/sh\ninput=$(cat | tr -d '\\n\\\"')\nresume=''\nprev=''\nfor a in \"$@\"; do\n"
        "  if [ \"$prev\" = '--resume' ]; then resume=$a; fi\n  prev=$a\ndone\n"
        "echo \"$resume|$input\" >> " + dir + "/calls.log\n"
        "if [ -n \"$resume\" ]; then\n";
    script += fork_fails ? "  echo 'No conversation found' >&2; exit 1\n"
                         : "  printf '{\"type\":\"result\",\"subtype\":\"success\",\"result\":\"fork:%s:%s\",\"session_id\":\"f\"}' \"$resume\" \"$input\"; exit 0\n";
    script += "fi\nprintf '{\"type\":\"result\",\"subtype\":\"success\",\"result\":\"%s\",\"session_id\":\"parent-1\"}' \"$input\"\n";
    di::fs::write_file_atomic(fake, script);
    ::chmod(fake.c_str(), 0755);
    return fake;
}
int line_count(const std::string& path) {
    const auto text = di::fs::read_file(path).value_or("");
    int n = 0;
    for (char c : text) n += c == '\n';
    return n;
}
ClaudeCliClient fake_client(const std::string& dir, bool fork_fails) {
    ClaudeCliClientOptions o;
    o.cliPath = make_fake(dir, fork_fails);
    o.isolate = true;
    o.isolatedHome = dir + "/home";
    o.defaultTimeoutMs = 10'000;
    return ClaudeCliClient(o);
}
} // namespace

TEST_CASE("枝分かれ: 親は 1 回だけ作り、発言は残りだけを枝で送る") {
    const std::string dir = "/tmp/di-fake-claude-fork-" + std::to_string(::getpid());
    auto client = fake_client(dir, false);
    LLMInvokeArgs a;
    a.system = "S";
    a.sharedContext = std::string("CTX");
    a.prompt = "CTXrest1";
    auto r1 = client.invoke(a);
    a.prompt = "CTXrest2";
    auto r2 = client.invoke(a);
    CHECK(r1.ok && r2.ok);
    CHECK_EQ(r1.text, std::string("fork:parent-1:rest1"));
    CHECK_EQ(r2.text, std::string("fork:parent-1:rest2"));
    CHECK_EQ(line_count(dir + "/calls.log"), 3);  // 親 1 + 枝 2
}

TEST_CASE("枝分かれ: 共有文脈が prompt の先頭でなければ、親を作らず全文で送る") {
    const std::string dir = "/tmp/di-fake-claude-nofork-" + std::to_string(::getpid());
    auto client = fake_client(dir, false);
    LLMInvokeArgs a;
    a.sharedContext = std::string("OTHER");
    a.prompt = "CTXrest";
    auto r = client.invoke(a);
    CHECK(r.ok);
    CHECK_EQ(r.text, std::string("CTXrest"));
    CHECK_EQ(line_count(dir + "/calls.log"), 1);
}

TEST_CASE("枝分かれ: 枝が失敗したら親を忘れて全文で送り直す") {
    const std::string dir = "/tmp/di-fake-claude-forkfail-" + std::to_string(::getpid());
    auto client = fake_client(dir, true);
    LLMInvokeArgs a;
    a.sharedContext = std::string("CTX");
    a.prompt = "CTXrest";
    auto r = client.invoke(a);
    CHECK(r.ok);
    CHECK_EQ(r.text, std::string("CTXrest"));
    CHECK_EQ(line_count(dir + "/calls.log"), 3);  // 親 → 枝 (失敗) → 全文
}

TEST_CASE("キャッシュなし: promptCache=false のときだけ DISABLE_PROMPT_CACHING=1 で claude を起動する") {
    const std::string dir = "/tmp/di-fake-claude-nocache-" + std::to_string(::getpid());
    di::fs::ensure_dir(dir);
    const std::string fake = dir + "/claude";
    di::fs::write_file_atomic(fake, "#!/bin/sh\ncat > /dev/null\n"
                                    "printf '{\"type\":\"result\",\"subtype\":\"success\",\"result\":\"[%s]\",\"session_id\":\"s\"}' \"$DISABLE_PROMPT_CACHING\"\n");
    ::chmod(fake.c_str(), 0755);
    ::unsetenv("DISABLE_PROMPT_CACHING");
    ClaudeCliClientOptions o;
    o.cliPath = fake;
    o.isolate = true;
    o.isolatedHome = dir + "/home";
    o.defaultTimeoutMs = 10'000;
    ClaudeCliClient client(o);
    LLMInvokeArgs a;
    a.prompt = "judge";
    a.promptCache = false;
    const auto off = client.invoke(a);
    CHECK(off.ok);
    CHECK_EQ(off.text, std::string("[1]"));
    a.promptCache = true;
    const auto on = client.invoke(a);
    CHECK(on.ok);
    CHECK_EQ(on.text, std::string("[]"));
}
#endif

DI_TEST_MAIN()
