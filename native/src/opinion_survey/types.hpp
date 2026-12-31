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
inline constexpr const char* ENGINE_VERSION = "di2-2026-12-25.2";

/** モンテカルロ標本誤差が飽和する固定母集団サイズ (確かさの区間は人数ではなく前提を揺らしたやり直しから出す)。 */
inline constexpr int SINGLE_MARKET_RESPONDENTS = 600;       // 単一試行の標本誤差上限 ±4.0%、最小層 5% で 30 人確保
inline constexpr int SINGLE_MARKET_REPL_RESPONDENTS = 400;  // 60 回リプリケーション用 (同 ±4.9%)
inline constexpr int PER_MARKET_RESPONDENTS = 400;          // 国・地域別: 1 市場あたり固定 400 人 (同 ±4.9%)
inline constexpr int PER_MARKET_REPL_RESPONDENTS = 250;     // 国・地域別のリプリケーション用
inline constexpr int MAX_MARKETS = 6;                       // JP / NA / EU / CN / KR / OTHER の最大 6 市場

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
    /** 求めるもの (goal: -1 気楽さ .. +1 達成) がこの軸の好みに効く強さ (-1..+1)。 */
    double goalEffect = 0;
};

/** 施策が裏側で削るもの (構造評価指針 1「副作用ペアの原則」)。 */
struct SideEffect {
    std::string label;
    /** 影響を受けるセグメント。空なら全員。 */
    std::string segmentId;
    /** 0..2 (効用から引く大きさ)。 */
    double strength = 0;
    /** "personal" (使わなければ回避でき optional で軽減) | "external" (使わなくても全体へ波及。既定)。 */
    std::string scope = "external";
};

/**
 * 施策が発火させる行動経済学トリガー (v2.2 の実験用)。すべて省略時は中立値 (0 / "auto")。
 * ModelParams::behavioralModel が true のときだけ計算に効く。既定は false なので、設計の指示文でも聞かない。
 */
struct BehavioralProfile {
    /** 初期値の出し方: "auto" (初期値の効果を入れない) | "mandatory" | "opt_in" | "opt_out"。 */
    std::string defaultMode = "auto";
    /** 既存の投資・周回・課金・習得の価値を毀損する度合い (0..1)。サンクコスト／保有効果の元。 */
    double sunkCostThreat = 0.0;
    /** 特定層だけ優遇・後発優遇などで不公平感を生む度合い (0..1)。Fehr-Schmidt 不公平回避の元。 */
    double inequityTrigger = 0.0;
    /** 便益が将来に遅れて届く度合い (0 = 即時 .. 1 = 長期)。現在バイアス (β-δ) で割り引かれる。 */
    double delayedBenefit = 0.0;
    /** 負担が即時ではなく将来に出る度合い (0 = 即時 .. 1 = 長期)。 */
    double delayedCost = 0.0;
    /** 確率加重・確実性効果 (-1 = 確実性喪失 .. +1 = 夢のある低確率向上)。 */
    double probabilitySalience = 0.0;
};

struct Policy {
    std::string id;
    std::string label;
    /** Plan::axes と同じ順。 */
    std::vector<double> levels;
    std::vector<SideEffect> sideEffects;
    /** 使わない人が今のまま遊べる度合い (0 = 全員が変わる, 1 = 選んだ人だけが変わる)。 */
    double optional = 0;
    /** 行動経済学トリガー (v2.2)。 */
    BehavioralProfile behavioral;
};

struct Segment {
    std::string id;
    std::string label;
    /** 母集団に占める割合 (合計は使うときに 1 へ揃える)。 */
    double share = 0;
    /** 答える人の軸の平均 (RESPONDENT_AXES の順、-1..1)。 */
    std::vector<double> profile;
};

/** 国・地域別の市場設定 (空なら単一市場モード)。 */
struct Market {
    std::string id;
    std::string label;
    /** 全体合算時のターゲット市場シェア (合計は使うときに 1 へ揃える)。 */
    double marketShare = 1.0;
    /** セグメント構成比の上書き (Plan::segments と同順。空なら Plan::segments の share を使う)。 */
    std::vector<double> segmentShares;
    /** 回答者軸 6 本の文化シフト (RESPONDENT_AXES と同順。空なら 0)。 */
    std::vector<double> traitShift;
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
    /** 国・地域別モードの市場一覧 (空 = 単一市場)。最大 MAX_MARKETS。 */
    std::vector<Market> markets;
};

/** 人格が持ちうる関心 1 つの名前と意味 (Histrio の遊び手の関心カタログの写し)。 */
struct ConcernInfo {
    std::string id;
    std::string label;
    std::string meaning;
};

/** Histrio の経験エンジンが持つ関心 1 つの強さ (0..1)。 */
struct PersonaConcern {
    std::string id;
    /** 良くなる話を求める強さ。 */
    double seek = 0;
    /** 悪くなる話への警戒。 */
    double guard = 0;
    /** 一度で取り返しがつかなかった痛い目が残した不信。無ければ 0。二段階の評価だけが使う。 */
    double scar = 0;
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
    /** 考えの固さ (0..1)。人生脚本の人格には無い (0)。二段階の評価だけが使う。 */
    double rigidity = 0;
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

/** 施策の中身をどこまで読んだか。 */
enum class ViewLevel { none, glance, full };

/**
 * 限られた見え方 (DESIGN.md §4.1)。偏りの項を足すのではなく、同じ回答の式に「その人に見えた分」だけを渡す。
 * enabled が false なら全員が全部読む。割合と強さは作業値で、実際の数字と照合していない。
 */
struct LimitedView {
    bool enabled = false;
    /** 読んでいない人の割合。賛否は気分だけで決まる。作業値。 */
    double noneShare = 0.30;
    /**
     * 中身を読んだ人の割合。残りは、目についた 1 点だけで答える。
     * ニュースの共有の約 75% は記事を開かずに行われていた (Sundar ら 2025, Nature Human Behaviour 9:156-168) ので、読む人は多くて 25% と置く。
     */
    double fullShare = 0.25;
    /**
     * 中身を読んだ人が、一度に頭に置ける点の数の下限と上限。作業記憶の容量は平均約 4 チャンク、3〜5 の範囲
     * (Cowan 2001, Behavioral and Brain Sciences 24:87-114; Cowan 2010, Current Directions in Psychological Science 19:51-57)。
     * 人ごとに 下限・中央・上限 を 1:2:1 で割り当てる (この配分は作業値)。点がこれより多い施策では、自分に効く順に残す。
     */
    int capacityMin = 3;
    int capacityMax = 5;
    /** 1 点だけ読んだ人が、その軸の向きを逆に読む率。 */
    double misread = 0.05;
    /** 見えていない部分を、そのときの気分 (直近の体験) で埋める強さ。全部読んだ人には効かない。 */
    double stateFill = 0.4;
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

    // --- v2.2 対称化＋行動経済学バイアスレイヤー ---
    /** 副作用を軸便益と同じ blend 尺度 (下限 0.30) で対称評価するか (false で旧 v2.1 の非対称生減算)。 */
    bool symmetricSideEffects = true;
    /**
     * 行動経済学レイヤーを有効にするか (false で対称な合理的ベースラインのみ)。
     * 既定は false。採点では入れると外れが増え (symmetric-scoring-2026-12-25.md)、副作用との二重計上も整理できていないため、実験のときだけ true にする
     * (spec/plan/2026-12-24-di2-v22-behavioral-engine-design.md §8)。
     */
    bool behavioralModel = false;
    /** CPT 価値関数のべき指数 α (Tversky & Kahneman 1992: 0.88)。 */
    double cptAlpha = 0.88;
    /** CPT 損失回避係数の母集団平均 λ (Brown et al. 2024 JEL メタ分析 1.955 [1.82, 2.11] 準拠)。 */
    double lossAversion = 1.85;
    /** サンクコスト・保有効果の重み (既存投資毀損 × 愛着・熱量)。 */
    double sunkCostWeight = 0.45;
    /** Fehr-Schmidt 不公平回避の不利側係数 α (有利側 β = 0.25 α)。 */
    double inequityAlpha = 0.45;
    /** 現在バイアス (Laibson 1997 β-δ モデルの β: 将来価値の即時割引係数)。 */
    double presentBiasBeta = 0.65;
    /** デフォルト効果 (Johnson & Goldstein 2003): opt-in 摩擦 / opt-out リアクタンス。 */
    double defaultFriction = 0.35;
    /** 確率加重・確実性効果の重み。 */
    double probabilitySalienceWeight = 0.25;

    /** 限られた見え方。既定では全員が全部読む。 */
    LimitedView view;
};

struct Population {
    std::vector<PersonaTrait> personas;
    std::vector<ImpressionTag> impressions;
};

struct SurveyOptions {
    std::uint64_t seed = 20261222;
    /** 本番 1 回ぶんの回答者数 (単一市場既定 600 固定。国別モード時は 400 × 市場数)。 */
    int respondents = SINGLE_MARKET_RESPONDENTS;
    /** 前提を揺らしてやり直す回数。区間はここから出す。 */
    int replications = 60;
    /** 揺らし 1 回あたりの回答者数 (単一市場既定 400 固定。国別モード時は 250 × 市場数)。 */
    int replicationRespondents = SINGLE_MARKET_REPL_RESPONDENTS;
    /** 1 人に見せる、軸をばらばらに組んだ仮の案の数。 */
    int randomProfiles = 6;
    /** 前提を揺らす幅 (±35%)。 */
    double perturbation = 0.35;
    ModelParams model;
};

/** 行動経済学バイアスによる効用ズレの内訳 (U_beh - U_rat の 6 成分分解)。 */
struct BiasBreakdown {
    double lossAversion = 0.0;
    double sunkCost = 0.0;
    double inequity = 0.0;
    double presentBias = 0.0;
    double defaultEffect = 0.0;
    double probabilitySalience = 0.0;
    double total() const {
        return lossAversion + sunkCost + inequity + presentBias + defaultEffect + probabilitySalience;
    }
};

/** 効用の内訳 (意見の理由はここから決める)。 */
enum class ReasonKind { axis, side_effect, change, mood, sunk_cost, inequity, default_reactance };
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
    /** 案への賛否の元 (v2.2 では行動経済学込み効用)。 */
    double utility = 0;
    /** 1 (強く反対) .. 5 (強く賛成)。 */
    int likert = 3;
    /** 対称な合理的ベースラインの効用・5 段階 (バイアス差分比較用)。 */
    double rationalUtility = 0;
    int rationalLikert = 3;
    /** 現在バイアスを除いた長期定着効用 (β = 1)・5 段階。 */
    double longTermUtility = 0;
    int longTermLikert = 3;
    /** 効用ズレの内訳 (U_beh - U_rat)。 */
    BiasBreakdown bias;
    /** 周りの何割が使っていれば使うか。nullopt = 使わない。 */
    std::optional<double> threshold;
    Reason top;
    /** 1 点だけ読んだ人が見た点 (軸か副作用)。全部読んだ人・読んでいない人は nullopt。 */
    std::optional<Reason> focus;
    /** 頭に置いた点の数。限られた見え方を入れないとき、点が容量に収まったときは nullopt (全部)。 */
    std::optional<std::size_t> held;
};

struct Respondent {
    int id = 0;
    std::size_t segment = 0;
    std::size_t persona = 0;
    /** 2 軸合成時の人生脚本人格の index (単独抽出時は nullopt)。 */
    std::optional<std::size_t> scriptPersona;
    /** 国・地域別モード時の市場 ID (単一市場では空)。 */
    std::string marketId;
    /** 事後重み付け (Post-stratification)。単一市場では 1.0。 */
    double sampleWeight = 1.0;
    /** 施策をどこまで読んだか (限られた見え方を入れないときは全員 full)。 */
    ViewLevel view = ViewLevel::full;
    /** 一度に頭に置ける点の数 (限られた見え方を入れないときは 0 = 限りなし)。 */
    int capacity = 0;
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
