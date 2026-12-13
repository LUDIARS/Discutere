// 第 2 段 (spec/feature/claude-context-fork.md §4) の受入: 終わった論点の結論を後の論点の共有文脈に入れる。
#include "flow/w2g_support.hpp"

#include "base/strings.hpp"
#include "flow/dialectic/exchange_prompt.hpp"
#include "flow/dialectic/issue_context.hpp"
#include "flow/dialectic/position.hpp"
#include "flow/dialectic/premise_rules.hpp"
#include "flow/dialectic/prior_issues.hpp"

using namespace di;
using namespace di::flow;
using namespace di::flow::dialectic;

namespace {
RoundSummary round_of(int n, const std::string& summary, std::vector<std::string> aufhebung = {}) {
    RoundSummary r;
    r.round = n;
    r.summary = summary;
    r.aufhebung = std::move(aufhebung);
    return r;
}
IssueRecord issue_at(int ordinal) {
    IssueRecord i;
    i.ordinal = ordinal;
    i.title = "課金は遊びを壊すか";
    return i;
}
} // namespace

TEST_CASE("これまでの論点: 最初の論点・前の論点が無いときは節を作らない") {
    CHECK(!render_prior_issues_block({}, 1).has_value());
    CHECK(!render_prior_issues_block({round_of(1, "論点「A」【賛成】")}, 1).has_value());
    CHECK(!render_prior_issues_block({round_of(1, "")}, 2).has_value());
}

TEST_CASE("これまでの論点: 今より前の論点だけを論点の順に並べ、止揚を添える") {
    const std::vector<RoundSummary> rounds = {round_of(2, "論点「B」【反対】"), round_of(1, "論点「A」【賛成】", {"両立させる"}),
                                              round_of(3, "論点「C」【未決】")};
    const auto block = render_prior_issues_block(rounds, 3);
    CHECK(block.has_value());
    if (!block) return;
    CHECK(block->rfind("# これまでの論点の結論\n", 0) == 0);
    const auto a = block->find("- 論点「A」【賛成】\n  止揚: 両立させる");
    const auto b = block->find("- 論点「B」【反対】");
    CHECK(a != std::string::npos);
    CHECK(b != std::string::npos);
    CHECK(a < b);
    CHECK(block->find("論点「C」") == std::string::npos);
}

TEST_CASE("これまでの論点: 上限を超えたら古い論点から省き、件数を書く") {
    std::vector<RoundSummary> rounds;
    for (int n = 1; n <= 5; ++n) rounds.push_back(round_of(n, "論点「" + std::to_string(n) + "」" + std::string(60, 'x')));
    const auto block = render_prior_issues_block(rounds, 6, 200);
    CHECK(block.has_value());
    if (!block) return;
    CHECK(str::js_length(*block) <= 260);  // 見出し + 残した論点 + 省略の 1 行
    CHECK(block->find("より前の論点") != std::string::npos);
    CHECK(block->find("論点「5」") != std::string::npos);  // 直前の論点は残る
    CHECK(block->find("論点「1」") == std::string::npos);
}

TEST_CASE("共有文脈: 前提ルール → これまでの論点 → 論点 → 声 の順") {
    const std::optional<std::string> prior = std::string("# これまでの論点の結論\n- 論点「A」【賛成】");
    const std::optional<std::string> voices = std::string("# プレイヤーの声\n- 声1");
    const std::string prefix = issue_context_prefix(issue_at(2), voices, prior);
    CHECK(prefix.rfind(premise_rules_text() + "\n\n# これまでの論点の結論\n", 0) == 0);
    CHECK(prefix.find("- 論点「A」【賛成】\n\n# 論点 2\n課金は遊びを壊すか\n\n# プレイヤーの声\n- 声1\n\n") != std::string::npos);
    // 無ければ第 1 段と同じ文字列 (親セッションの key も変わらない)。
    CHECK(issue_context_prefix(issue_at(2), voices, std::nullopt) == issue_context_prefix(issue_at(2), voices));
}

TEST_CASE("共有文脈: これまでの論点を入れても定立と応酬の指示文は同じ共有文脈で始まる") {
    const std::optional<std::string> prior = std::string("# これまでの論点の結論\n- 論点「A」【賛成】");
    const std::string prefix = issue_context_prefix(issue_at(2), std::nullopt, prior);

    BuildPositionPromptArgs pp;
    pp.persona.id = "p-pro";
    pp.persona.name = "朝倉";
    pp.stance = "pro";
    pp.issue = issue_at(2);
    pp.priorIssuesBlock = prior;
    const std::string position = build_position_prompt(pp);
    CHECK(position.rfind(prefix, 0) == 0);
    CHECK(position.find("# あなた", prefix.size()) == prefix.size());

    ExchangePromptArgs pa;
    pa.persona.id = "p-con";
    pa.persona.name = "白石";
    pa.stance = "con";
    pa.issue = issue_at(2);
    pa.priorIssuesBlock = prior;
    const std::string exchange = build_exchange_prompt(pa);
    CHECK(exchange.rfind(prefix, 0) == 0);
}

DI_TEST_MAIN()
