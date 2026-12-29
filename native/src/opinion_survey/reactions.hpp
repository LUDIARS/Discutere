#pragma once
// 施策が告知されたあとに出そうな反応を、LLM に自由に書かせたもの (spec §7.4)。
//
// 計算で作った回答 (sampling.cpp) とは別の読み方。軸・経験則・副作用・偏りの型は LLM に渡さず、
// 「誰が・何に反応して・どう言い・実際にどうするか」を出そうな順に書かせる。
// ここは書かれた反応をまとめるだけで、JSON・DB・LLM に依存しない。割合の数字はここから外の文章へ出さない。
#include <array>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "opinion_survey/lean.hpp"
#include "opinion_survey/types.hpp"

namespace di::opinion_survey {

/** 自分からは言わない / 聞かれれば言う / 自分から書き込む・人に言う。 */
enum class Loudness { silent, asked, loud };
/** 使う・買う・続ける理由になる / 今までどおり / 遊ぶ量を減らす・やめる。 */
enum class ReactionAct { use, same, leave };

struct Reaction {
    /** その人の一言。 */
    std::string text;
    /** どんな遊び手か (自由記述)。 */
    std::string who;
    /** 何に反応しているか (自由記述。施策の中身でなくてよい)。 */
    std::string about;
    /** -2 = 強く反対 .. 0 = どちらでもない・関心がない .. +2 = 強く賛成。 */
    int stance = 0;
    /** この反応に近い人の割合 (施策の中で合計 1)。 */
    double share = 0;
    Loudness loud = Loudness::asked;
    ReactionAct act = ReactionAct::same;
    /** 施策の中身をどこまで読んだ人か。 */
    ViewLevel read = ViewLevel::glance;
};

struct ReactionSummary {
    /** 強く反対, 反対, どちらでもない, 賛成, 強く賛成 (合計 1)。 */
    std::array<double, 5> shares{};
    /** 人数で見た向き。 */
    Lean lean = Lean::unclear;
    /** 自分から言う人だけで見た向き。そういう人がほとんどいなければ nullopt。 */
    std::optional<Lean> loudLean;
    double silentShare = 0;
    double loudShare = 0;
    /** 反対だが使う / 賛成だが使わない (今までどおり・減らす)。 */
    double againstButUse = 0;
    double supportButIdle = 0;
    /** 読んでいない, 1 点だけ, 全部読んだ (合計 1)。 */
    std::array<double, 3> readShares{};
    /** 全部読んだ人だけで見た向き。そういう人がほとんどいなければ nullopt。 */
    std::optional<Lean> fullLean;
};

struct PolicyReactions {
    /** 人数の多い順。 */
    std::vector<Reaction> items;
    ReactionSummary summary;
};

std::string_view view_id(ViewLevel level);
std::string_view view_label(ViewLevel level);
std::optional<ViewLevel> view_from(std::string_view id);

/** 自分から言う人 (全部読んだ人) がこれ未満なら、その人たちだけの向きは出さない。 */
inline constexpr double LOUD_LEAN_MIN_SHARE = 0.03;

/** items を人数の多い順に並べ替えて、まとめを作る。share は合計 1 に直す (合計が 0 なら std::invalid_argument)。 */
PolicyReactions summarize_reactions(std::vector<Reaction> items);

/** 割合を言葉にする (半数以上 / 多い / ある程度 / 少ない)。 */
std::string_view share_word(double share);
std::string_view loudness_id(Loudness loud);
std::string_view loudness_label(Loudness loud);
std::string_view act_id(ReactionAct act);
std::string_view act_label(ReactionAct act);
std::string_view stance_label(int stance);
std::optional<Loudness> loudness_from(std::string_view id);
std::optional<ReactionAct> act_from(std::string_view id);

} // namespace di::opinion_survey
