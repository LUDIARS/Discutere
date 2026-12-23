// 議論の書き出し (まとめ + チャット風 HTML) のうち、DB から組み立てる部分の確認。
#include "check.hpp"
#include "w2h_support.hpp"

#include "base/strings.hpp"
#include "flow/db/connection.hpp"
#include "flow/transcript/html.hpp"
#include "flow/transcript/snapshot.hpp"

using namespace di;
using namespace di::flow::transcript;

namespace {

void seed(const std::string& sid) {
    auto db = flow::db::get_flow_db();
    const char* ins =
        "INSERT INTO flow_utterance (id, session_id, paper_id, round, turn, persona_id, persona_name, role, stance, text, is_error, created_at)"
        " VALUES (?, ?, 'p', ?, ?, 'pid', ?, ?, ?, ?, 0, ?)";
    db->run(ins, {"u1", sid, 1, 1, "アリス", "persona", "pro", "賛成です <b>", 100});
    db->run(ins, {"u2", sid, 1, 2, "ボブ", "persona", "con", "反対です", 200});
    db->run(ins, {"u3", sid, 2, 1, "人間さん", "user", "neutral", "質問", 300});
    db->run("INSERT INTO vote (session_id, round, voter_index, chosen_utterance_id, created_at) VALUES (?, 1, 0, 'u2', 1)", {sid});
    db->run("INSERT INTO vote (session_id, round, voter_index, chosen_utterance_id, created_at) VALUES (?, 1, 1, 'u2', 1)", {sid});
    db->run("INSERT INTO flow_conclusion (session_id, paper_id, summary, concluded, created_at) VALUES (?, 'p', '結論です', 1, 1)", {sid});
}

} // namespace

TEST_CASE("snapshot: 発話・投票・採択・結論を status と同じ形で返す") {
    w2h::TempFlowDb tmp;
    seed("s1");
    const auto snap = load_transcript_snapshot("s1");
    CHECK_EQ(snap.utterances.size(), std::size_t(3));
    const auto& u2 = snap.utterances[1];
    std::vector<std::string> keys;
    for (auto it = u2.begin(); it != u2.end(); ++it) keys.push_back(it.key());
    // status の utterances と同じキー順
    CHECK(keys == std::vector<std::string>({"id", "round", "turn", "personaName", "displayName", "role", "stance", "possessionName", "text",
                                            "isError", "votes", "isWinner", "roundAufhebung", "createdAt"}));
    CHECK_EQ(u2["votes"].get<int>(), 2);
    CHECK(u2["isWinner"].get<bool>());
    CHECK(!snap.utterances[0]["isWinner"].get<bool>());
    CHECK_EQ(snap.marks.size(), std::size_t(1));
    CHECK_EQ(snap.marks[0]["id"].get<std::string>(), std::string("u2"));
    CHECK_EQ(snap.conclusion.get<std::string>(), std::string("結論です"));
    CHECK(snap.concluded);
    CHECK(snap.hasConclusionRow);
    CHECK(!snap.paperMd.has_value());
    // since で絞る (marks は全期間)
    const auto later = load_transcript_snapshot("s1", 150);
    CHECK_EQ(later.utterances.size(), std::size_t(2));
    CHECK_EQ(later.marks.size(), std::size_t(1));
    // 無い議論は空
    const auto none = load_transcript_snapshot("none");
    CHECK(none.utterances.empty());
    CHECK(none.conclusion.is_null());
    CHECK(!none.hasConclusionRow);
}

TEST_CASE("書き出しのファイル名は安全な文字だけにする") {
    CHECK_EQ(transcript_file_stem("a/../b c"), std::string("discussion-a____b_c"));
    CHECK_EQ(transcript_file_stem(""), std::string("discussion-session"));
    CHECK_EQ(transcript_file_stem(std::string(100, 'x')), "discussion-" + std::string(64, 'x'));
}

DI_TEST_MAIN()
