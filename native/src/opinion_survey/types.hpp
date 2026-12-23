#pragma once
// Di 2.0 アンケート型の意見分析の型 (spec/feature/opinion-survey/DESIGN.md)。
// この階層の計算部 (sampling / answers / regression / diffusion / trend / analysis / calibration) は
// JSON・DB・LLM に依存しない純粋な C++ にする。同じ Plan と seed からは同じ結果が出る。
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace di::opinion_survey {

/** 結果に残す計算の版。式・既定値を変えたら上げる。 */
inline constexpr const char* ENGINE_VERSION = "di2-2026-12-22.5";

/** 軸を high 側へ動かすと、Histrio の関心 1 つがどうなるか (+1 = 良くなる, -1 = 損なわれる)。 */
struct AxisStake {
    std::string concern;
    double effect = 0;
};

/** 施策の軸 (議題ごと)。値は low = -1 .. high = +1。 */
struct PolicyAxis {
    std::string id;
    std::string label;
    std::string low;
    std::string high;
    /** 今の状態の位置。 */
    double statusQuo = 0;
    /** この軸を選んだ理由 (画面に出す)。 */
    std::string why;
    std::vector<AxisStake> stakes;
};

/** 施策が裏側で削るもの (構造評価指針 1「副作用ペアの原則」)。 */
struct SideEffect {
    std::string label;
    /** 影響を受けるセグメント。空なら全員。 */
    std::string segmentId;
    /** 0..2 (効用から引く大きさ)。 */
    double strength = 0;
};

struct Policy {
    std::string id;
    std::string label;
    /** Plan::axes と同じ順。 */
    std::vector<double> levels;
    std::vector<SideEffect> sideEffects;
    /** 使わない人が今のまま遊べる度合い (0 = 全員が変わる, 1 = 選んだ人だけが変わる)。 */
    double optional = 0;
};

struct Segment {
    std::string id;
    std::string label;
    /** 母集団に占める割合 (合計は使うときに 1 へ揃える)。 */
    double share = 0;
    /** 答える人の軸の平均 (RESPONDENT_AXES の順、-1..1)。 */
    std::vector<double> profile;
};

/** 経験則表の 1 マス: セグメントが軸のどちら側をどれだけ望むか。 */
struct RuleCell {
    /** -2 (low を強く望む) .. +2 (high を強く望む)。 */
    double pull = 0;
    /** 同じセグメント内のばらつき (標準偏差)。 */
    double spread = 0.6;
    /** "play" (実プレイの記録) | "learned" (学習した知識) | "guess" (推測)。 */
    std::string basis = "guess";
};

struct Plan {
    std::string topic;
    std::vector<PolicyAxis> axes;
    std::vector<Policy> policies;
    std::vector<Segment> segments;
    /** rules[segment][axis]。 */
    std::vector<std::vector<RuleCell>> rules;
};

/** Histrio の経験エンジンが持つ関心 1 つの強さ (0..1)。 */
struct PersonaConcern {
    std::string id;
    /** 良くなる話を求める強さ。 */
    double seek = 0;
    /** 悪くなる話への警戒。 */
    double guard = 0;
};

/** 擬似人格 1 体の癖。shift は RESPONDENT_AXES の順 (-1..1)。 */
struct PersonaTrait {
    std::string id;
    std::string label;
    /** "histrio" | "bundled"。 */
    std::string source;
    std::string version;
    std::vector<double> shift;
    /** 人生脚本の人格には無い (空)。 */
    std::vector<PersonaConcern> concerns;
};

/** 感想 1 件を軸に当てはめた印。本文は持たない。 */
struct ImpressionTag {
    std::size_t voiceIndex = 0;
    /** Plan::axes の位置。軸に触れていなければ nullopt。 */
    std::optional<std::size_t> axis;
    /** 書き手が望む向き (-1 = low 側, +1 = high 側)。 */
    double pull = 0;
    /** 体験全体の気分 (-1 不満 .. +1 満足)。 */
    double mood = 0;
};

/** 回答モデルの係数。既定値の理由は DESIGN.md §4。 */
struct ModelParams {
    /** 今の状態への基本の満足。 */
    double baseSatisfaction = 0.3;
    /** 直近の体験が今の状態の評価を動かす強さ。 */
    double moodWeight = 0.8;
    /** 変化そのものへの抵抗。どちらでもない人が全軸を総入れ替えされたとき、反対の手前まで下がる大きさ。 */
    double changeCost = 0.3;
    /** 案を見る前の「どちらでもない」の重み (Anderson の平均モデル)。軸 1 本を半幅動かす案と同じ重さ。 */
    double neutralWeight = 1.0;
    /** 使い始めるまでの壁 (新しさ志向が低い人ほど高い)。 */
    double hurdle = 0.5;
    /** 周りが全員使っているときに加わる効用。 */
    double social = 0.8;
    /** 割り当てた感想が軸の好みを動かす強さ。 */
    double impressionWeight = 0.8;
    /** 1 人に割り当てる感想の数。 */
    int impressionsPerPerson = 3;
    /** 同じ人が同じ案に答えるときの揺れ。 */
    double responseNoise = 0.5;
    /** 答える人の軸の個人差。 */
    double traitNoise = 0.35;
    /** 人格の癖を効かせる強さ。 */
    double personaWeight = 0.6;
    /** 層の中の散らばりのうち、人格の関心で決まる割合 (残りは人ごとの偶然)。散らばりの大きさ自体は変えない。 */
    double concernShare = 0.5;
    /** 副作用の倍率。 */
    double sideEffectScale = 1.0;
};

struct Population {
    std::vector<PersonaTrait> personas;
    std::vector<ImpressionTag> impressions;
};

struct SurveyOptions {
    std::uint64_t seed = 20261222;
    /** 本番 1 回ぶんの回答者数 (行列の書き出しと意見の束に使う)。 */
    int respondents = 600;
    /** 前提を揺らしてやり直す回数。区間はここから出す。 */
    int replications = 60;
    /** 揺らし 1 回あたりの回答者数。 */
    int replicationRespondents = 400;
    /** 1 人に見せる、軸をばらばらに組んだ仮の案の数。 */
    int randomProfiles = 6;
    /** 前提を揺らす幅 (±35%)。 */
    double perturbation = 0.35;
    ModelParams model;
};

/** 効用の内訳 (意見の理由はここから決める)。 */
enum class ReasonKind { axis, side_effect, change, mood };
struct Reason {
    ReasonKind kind = ReasonKind::axis;
    /** axis なら Plan::axes、side_effect なら Policy::sideEffects の位置。 */
    std::size_t index = 0;
    double amount = 0;
};

struct Answer {
    /** Plan::policies の位置。仮の案は nullopt。 */
    std::optional<std::size_t> policy;
    std::vector<double> levels;
    /** 案への賛否の元。 */
    double utility = 0;
    /** 1 (強く反対) .. 5 (強く賛成)。 */
    int likert = 3;
    /** 周りの何割が使っていれば使うか。nullopt = 使わない。 */
    std::optional<double> threshold;
    Reason top;
};

struct Respondent {
    int id = 0;
    std::size_t segment = 0;
    std::size_t persona = 0;
    /** 答える人の軸の値。 */
    std::vector<double> traits;
    /** 施策の軸ごとの好み。 */
    std::vector<double> preference;
    std::vector<std::size_t> impressions;
    /** 今のままへの評価 (1..5)。 */
    int statusQuoLikert = 3;
    std::vector<Answer> answers;
};

} // namespace di::opinion_survey
