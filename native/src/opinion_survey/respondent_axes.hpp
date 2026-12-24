#pragma once
// 答える人の軸 (どの議題でも同じ)。足す・外す・入れ替えるときはこの表を直す。
// 軸が答えにどう効くかも表の係数で持ち、回答モデル (answers.cpp) は軸の名前を知らない。
#include <array>
#include <string_view>

namespace di::opinion_survey {

struct RespondentAxis {
    std::string_view id;
    std::string_view label;
    std::string_view low;
    std::string_view high;
    /** 何のために要るか。 */
    std::string_view why;
    /** 使い始める壁への効き (負 = 壁が下がる)。 */
    double onHurdle;
    /** 周りの影響への効き。 */
    double onSocial;
    /** 変化への抵抗への効き。 */
    double onChange;
    /** 好みの強さ (言い切り方) への効き。 */
    double onIntensity;
};

inline constexpr std::array<RespondentAxis, 6> RESPONDENT_AXES{{
    {"novelty", "新しさ志向", "実績が出てから使う", "誰も使っていなくても試す", "先に動く層を見分ける", -1.0, 0.0, -0.3, 0.0},
    {"social", "周囲の影響", "自分だけで決める", "周りが使うほど使いたくなる", "普及が途切れるかを決める", 0.0, 1.0, 0.0, 0.0},
    {"attachment", "現状への愛着", "変わっても平気", "今のままを守りたい", "反対と強い不満の元を見る", 0.0, 0.0, 1.0, 0.0},
    {"involvement", "熱量", "たまに遊ぶ", "生活の中心", "声の大きい少数と多数派を分ける", 0.0, 0.0, 0.0, 0.4},
    {"goal", "求めるもの", "気楽さ・体験", "達成・上達", "同じ施策で賛否が割れる理由を見る", 0.0, 0.0, 0.0, 0.0},
    {"experience", "直近の体験", "不満", "満足", "実際の感想とそのばらつきを入れる", 0.0, 0.0, 0.2, 0.0},
}};

/** 感想の気分を入れる軸。 */
inline constexpr std::size_t EXPERIENCE_AXIS = 5;
/** 誰が先に動きやすいか (施策に依らない) を並べる軸。 */
inline constexpr std::size_t NOVELTY_AXIS = 0;
/** 周囲の影響 (社会的比較・同調) の軸。 */
inline constexpr std::size_t SOCIAL_AXIS = 1;
/** 現状への愛着 (損失回避・保有効果・リアクタンス) の軸。 */
inline constexpr std::size_t ATTACHMENT_AXIS = 2;
/** 声の大きい人を見分ける軸。 */
inline constexpr std::size_t INVOLVEMENT_AXIS = 3;
/** 求めるもの (気楽さ・体験 ↔ 達成・上達) の軸。 */
inline constexpr std::size_t GOAL_AXIS = 4;

static_assert(RESPONDENT_AXES[EXPERIENCE_AXIS].id == "experience");
static_assert(RESPONDENT_AXES[NOVELTY_AXIS].id == "novelty");
static_assert(RESPONDENT_AXES[SOCIAL_AXIS].id == "social");
static_assert(RESPONDENT_AXES[ATTACHMENT_AXIS].id == "attachment");
static_assert(RESPONDENT_AXES[INVOLVEMENT_AXIS].id == "involvement");
static_assert(RESPONDENT_AXES[GOAL_AXIS].id == "goal");

} // namespace di::opinion_survey
