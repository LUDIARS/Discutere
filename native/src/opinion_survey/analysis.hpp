#pragma once
// 分析の本体 (spec §5〜§9): 回答 → 行列 → 回帰 → 集団比とキャズム → 方向の強さと型。
//
// 区間は「回答者の数」ではなく「前提を揺らしたやり直し」から出す。回答者は計算で増やせるので、
// 人数から出した区間は狭く見えるだけで、確かさを表さない。
#include <array>
#include <string>
#include <vector>

#include "opinion_survey/calibration.hpp"
#include "opinion_survey/diffusion.hpp"
#include "opinion_survey/multidim.hpp"
#include "opinion_survey/regression.hpp"
#include "opinion_survey/trend.hpp"
#include "opinion_survey/types.hpp"

namespace di::opinion_survey {

/** 揺らしたやり直しの中央値と 5〜95% の幅。 */
struct Interval {
    double mid = 0;
    double lo = 0;
    double hi = 0;
};

/** 今の状態がここより端に寄っていれば、その側へはもう動かせないとみなす。 */
inline constexpr double AT_END = 0.95;

enum class Verdict {
    strong,
    medium,
    weak,
    /** 全体では打ち消し合うが、逆を望む層がそれぞれ安定している。 */
    split,
    /** 望まれる側の端に今すでにいるので、それ以上は寄せられない。 */
    kept,
    /** 前提を揺らすと向きが変わる。 */
    undecided,
    /** 向きは安定しているが、実際の感想と逆。 */
    contradicted,
};
/** 向きがやり直しでそろい、大きさも 5 ポイント以上あるか。層の向きを言ってよいかの判定に使う。 */
bool clear_side(const Interval& value, double sign_share);
std::string_view verdict_id(Verdict verdict);
std::string_view verdict_label(Verdict verdict);

struct DirectionResult {
    std::size_t axis = 0;
    /** 軸を high 側へ 1 目盛り (幅の半分) 動かしたときの賛成率の変化 (-1..1)。 */
    Interval effect;
    double signShare = 0;
    /** 5 段階の点数を使った線形回帰でも同じ向きだったか。 */
    bool linearAgrees = false;
    /** セグメントごとの同じ変化と、その向きがやり直しでそろった割合。 */
    std::vector<Interval> bySegment;
    std::vector<double> segmentSignShare;
    AxisCheck check;
    /** 望まれる側の端に今すでにいるか。 */
    bool atEnd = false;
    Verdict verdict = Verdict::undecided;
};

struct ReasonCount {
    /** 1 = 賛成, -1 = 反対, 0 = どちらでもない。 */
    int side = 0;
    ReasonKind kind = ReasonKind::axis;
    std::size_t index = 0;
    int count = 0;
    /** この理由でいちばん効用がはっきりしていた回答者 (代表の意見に使う)。 */
    int respondent = 0;
};

struct PolicyResult {
    std::size_t policy = 0;
    Interval support;
    Interval neutral;
    Interval against;
    /** 強く反対した人の割合 (平均に埋もれる少数の痛みを見る)。 */
    Interval strongAgainst;
    /** 熱量の高い人だけで見た強い反対。 */
    double loudStrongAgainst = 0;
    double signShare = 0;
    /** 揺らしたやり直しで、賛成 - 反対 が最も高い施策だった割合。 */
    double bestShare = 0;
    /** セグメントごとの 賛成 - 反対 と、その向きがやり直しでそろった割合。 */
    std::vector<Interval> netBySegment;
    std::vector<double> segmentSignShare;
    /** セグメントの 賛成 - 反対 から全体の 賛成 - 反対 を引いたもの (平均よりどちらへ寄るか) と、その向きがそろった割合。 */
    std::vector<Interval> leanBySegment;
    std::vector<double> segmentLeanShare;
    std::array<double, BANDS> netByBand{};
    double bandSlope = 0;
    SupportPattern pattern = SupportPattern::undecided;
    /** 副作用と壁を 1.5 倍 / 0.5 倍にしたときの 賛成 - 反対。 */
    double strictNet = 0;
    double optimisticNet = 0;
    /** v2.2: 対称な合理的ベースラインの 賛成 - 反対、行動経済学によるズレ (net - rationalNet)、長期定着 (β=1)。 */
    Interval rationalNet;
    Interval behavioralGap;
    Interval longTermNet;
    /** 本番パネル加重平均の効用ズレ 6 成分内訳。 */
    BiasBreakdown biasBreakdown;
    Diffusion diffusion;
    std::array<Interval, ADOPTER_GROUPS> groups{};
    Interval reach;
    /** やり直しでいちばん多く出た広がり方と、その割合。 */
    DiffusionShape shape = DiffusionShape::smooth;
    double shapeShare = 0;
    double chasmShare = 0;
    /** あり / なし / 判定不能。 */
    std::string chasm;
    std::vector<ReasonCount> reasons;
};

/** 国・地域別の施策ごとの集計 (国別モード時のみ)。 */
struct MarketPolicyResult {
    std::size_t policy = 0;
    Interval support;
    Interval neutral;
    Interval against;
    Interval net;
    /** 市場の 賛成 - 反対 から全市場の 賛成 - 反対 を引いたものと、その向きがそろった割合。 */
    Interval lean;
    double leanShare = 0;
};

struct MarketResult {
    std::string id;
    std::string label;
    double marketShare = 0;
    int respondents = 0;
    std::vector<MarketPolicyResult> policies;
};

/** 材料を 1 つ抜いたときの動き (結果を何が決めているかを見せる)。 */
struct Ablation {
    std::string id;
    std::string label;
    /** 施策ごとの 賛成 - 反対 の変化。 */
    std::vector<double> netChange;
    /** 軸ごとの効果の変化。 */
    std::vector<double> effectChange;
    /** 賛成・中立・反対 のどれかが変わった答えの割合 (同じ人どうしで比べる)。人ごとの違いを作る材料はここに出る。 */
    double answersChanged = 0;
};

struct FitSummary {
    std::size_t rows = 0;
    double pseudoR2 = 0;
    double linearR2 = 0;
    std::vector<std::string> columns;
    std::vector<double> beta;
    std::vector<double> se;
    int convergedReplications = 0;
    int totalReplications = 0;
};

/**
 * 「全員が全部読むわけではない」としたときの試算 (spec §4.1)。
 * 本番の計算は変えず、同じ人たちの読む深さだけを限って比べる。割合は作業値なので、読む人を少なく / 多く置いた場合も回す。
 */
/** 読む人を多く置いた場合の、中身を読む人の割合。 */
inline constexpr double LIMITED_VIEW_MOST_READERS = 0.41;

struct LimitedViewPolicy {
    /** 賛成 - 反対 の変化。mid = 既定の割合、lo..hi = 読む人を少なく / 多く置いた場合まで含めた範囲。 */
    Interval netChange;
    /** 「どちらでもない」の割合の変化 (既定の割合)。 */
    double neutralChange = 0;
    /** 賛成 - 反対 の高い順の順位 (1 から、1 ポイントに丸めて同じなら同順位)。全員が全部読む場合と、限った場合。 */
    int rank = 1;
    int rankLimited = 1;
    /** 1 点だけ読んだ人がいちばん多く見た点 (軸か副作用) と、その人たちの中での割合。いなければ nullopt。 */
    std::optional<Reason> focus;
    double focusShare = 0;
};
struct LimitedViewResult {
    /** 置いた割合 (読んでいない / 全部読んだ)。 */
    LimitedView assumed;
    /** できた回答者の中での割合。 */
    double noneShare = 0;
    double glanceShare = 0;
    double fullShare = 0;
    /** 賛成・中立・反対 のどれかが変わった答えの割合 (同じ人どうしで比べる)。 */
    double answersChanged = 0;
    std::vector<LimitedViewPolicy> policies;
    /** 読む人の割合を 3 通りに置いたどれかで、施策の順位が変わったか。 */
    bool rankChanged = false;
};

struct SurveyResult {
    /** 今のままで満足と答えた割合。 */
    Interval satisfied;
    std::vector<PolicyResult> policies;
    std::vector<DirectionResult> directions;
    std::vector<Ablation> ablations;
    /** 本番が「全員が全部読む」計算のときだけ出す。 */
    std::optional<LimitedViewResult> limitedView;
    FitSummary fit;
    /** 多次元ベクトル分析 (PLS + 回答者軸×施策軸交互作用 + 球面 k-means + SVD 2D 射影)。 */
    MultidimResult multidim;
    /** 国・地域別モード時の市場別集計 (単一市場モードでは空)。 */
    std::vector<MarketResult> byMarket;
    int materialVoices = 0;
    int holdoutVoices = 0;
    /** 本番の回答 (行列の書き出し・代表の意見に使う。結果の JSON には入れない)。 */
    std::vector<Respondent> panel;
    /** 感想を混ぜたあとの経験則表を持つ Plan。 */
    Plan blended;
    /** 計算に使った切り替え (結果に残す。行動の層を切った結果には、ズレの欄を出さない)。 */
    bool symmetricSideEffects = true;
    bool behavioralModel = false;
};

struct SurveyInput {
    Plan plan;
    std::vector<PersonaTrait> personas;
    /** 回答づくりに使う感想。 */
    std::vector<ImpressionTag> material;
    /** 照合にだけ使う感想。 */
    std::vector<ImpressionTag> holdout;
    SurveyOptions options;
};

/** 仮の案への回答を回帰の行列にする (列: 切片, 施策の軸の変化, 変化量, 答える人の軸)。 */
struct Regressors {
    Matrix x;
    std::vector<double> approve;
    std::vector<double> score;
    std::vector<int> cluster;
    std::vector<double> sampleWeight;
};
Regressors build_regressors(const Plan& plan, const std::vector<Respondent>& panel,
                            std::optional<std::size_t> segment = std::nullopt);
std::vector<std::string> regressor_names(const Plan& plan);

/** Plan が使えなければ std::invalid_argument。 */
SurveyResult analyze_survey(const SurveyInput& input);

} // namespace di::opinion_survey
