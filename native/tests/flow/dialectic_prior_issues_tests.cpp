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

TEST_CASE("これまでの論点: 結論なし・未決の論点は「決着した前提」に混ぜず別見出しに分ける (P3)") {
    RoundSummary settled = round_of(1, "論点「A」【止揚】 — 賛成 / 反対 ⇒ 止揚: 両立", {"両立"});
    settled.outcome = "aufheben";
    RoundSummary undecided = round_of(2, "論点「B」【結論なし】 — 賛成 / 反対 ⇒ 結論なし: 未決");
    undecided.outcome = "none";

    // 未決だけのとき: 「決着した内容。前提として扱い」の見出しを出さない。
    const auto only_undecided = render_prior_issues_block({undecided}, 3);
    CHECK(only_undecided.has_value());
    if (only_undecided) {
        CHECK(only_undecided->find("前提として扱い") == std::string::npos);
        CHECK(only_undecided->find("# これまでの論点 (未決・結論なし)") != std::string::npos);
        CHECK(only_undecided->find("結論の前提には使わない") != std::string::npos);
        CHECK(only_undecided->find("論点「B」【結論なし】") != std::string::npos);
    }

    // 決着済みと未決が混在するとき: 2 つの節に分けて並べる。
    const auto mixed = render_prior_issues_block({settled, undecided}, 3);
    CHECK(mixed.has_value());
    if (mixed) {
        const auto pos_settled_head = mixed->find("# これまでの論点の結論");
        const auto pos_a = mixed->find("論点「A」【止揚】");
        const auto pos_undecided_head = mixed->find("# これまでの論点 (未決・結論なし)");
        const auto pos_b = mixed->find("論点「B」【結論なし】");
        CHECK(pos_settled_head != std::string::npos);
        CHECK(pos_a != std::string::npos);
        CHECK(pos_undecided_head != std::string::npos);
        CHECK(pos_b != std::string::npos);
        CHECK(pos_settled_head < pos_a);
        CHECK(pos_a < pos_undecided_head);
        CHECK(pos_undecided_head < pos_b);
    }

    // outcome 未設定でも summary のラベル「【結論なし】」から未決として分離できる。
    const auto by_label = render_prior_issues_block({round_of(1, "論点「X」【結論なし】")}, 2);
    CHECK(by_label.has_value());
    if (by_label) CHECK(by_label->find("結論の前提には使わない") != std::string::npos);

    // outcome が aufheben/refuted なら、要約文中に「【未決】」が含まれていても決着済みとして扱う。
    RoundSummary settled_with_word = round_of(1, "論点「Y」【止揚】 — 残課題【未決】を別枠化");
    settled_with_word.outcome = "aufheben";
    const auto by_outcome = render_prior_issues_block({settled_with_word}, 2);
    CHECK(by_outcome.has_value());
    if (by_outcome) {
        CHECK(by_outcome->find("# これまでの論点の結論") != std::string::npos);
        CHECK(by_outcome->find("# これまでの論点 (未決・結論なし)") == std::string::npos);
    }
}

DI_TEST_MAIN()
