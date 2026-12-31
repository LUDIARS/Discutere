#pragma once
// 二段階の評価 (spec/feature/opinion-survey/TWO-STAGE.md)。
//   Stage 1  全員に、グラフィックとコンセプトから読んだ「初見のカード」だけを渡し、初見 Affinity を出す
//   Stage 2  同じ人に仕様の体験イベント列を渡し、感情曲線と深層 Engagement を出す。既定は全員
//   選抜     two_stage を選んだときだけ、強く好む人・不確かで見逃しが大きい人と、残りの無作為の標本に絞る (抽出率を残す)
//   集計     候補どうしは、同じ人に両方を評価させて比べる。抜いていない人を 0 点や平均で埋めない
// JSON・DB・LLM・通信に依存しない。同じ入力と seed からは同じ結果が出る。
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "opinion_survey/analysis.hpp"
#include "opinion_survey/experience.hpp"
#include "opinion_survey/lean.hpp"
#include "opinion_survey/types.hpp"

namespace di::opinion_survey {

/** 結果に残す計算の版。式・既定値を変えたら上げる。 */
inline constexpr const char* ENGAGEMENT_VERSION = "di2-two-stage-2026-12-31.2";

inline constexpr std::size_t ENGAGEMENT_MAX_CANDIDATES = 3;

// ─── LLM が読んだ材料 (人格に依らない。1 候補につき 1 回だけ作り、全員が同じものを見る) ───

/** 見た目の好みの軸。Histrio の関心は絵柄の好みを持たないので、ここだけで足す。 */
struct LookAxis {
    std::string_view id;
    std::string_view label;
    std::string_view low;
    std::string_view high;
};
inline constexpr std::array<LookAxis, 4> LOOK_AXES{{
    {"light", "明るさ", "暗い・重い", "明るい・軽い"},
    {"form", "絵柄", "写実", "デフォルメ"},
    {"density", "画面の密度", "すっきり", "にぎやか"},
    {"tone", "雰囲気", "かわいい・やさしい", "硬派・かっこいい"},
}};

/** 初見で目に入ること 1 つ。 */
struct Observation {
    std::string text;
    /** "visual" (画面の説明) | "concept" (コンセプト)。 */
    std::string source;
    /** 渡した文からの書き抜き。推測では空。 */
    std::string quote;
    /** 書かれていることではなく、そこから推測したこと。 */
    bool inferred = false;
};

struct GroundedClaim {
    Claim claim;
    /** FirstLookCard::observations の位置。 */
    std::size_t observation = 0;
};

/** 初見のカード。仕様・価格・他人の結果は入れない。 */
struct FirstLookCard {
    std::vector<Observation> observations;
    std::vector<GroundedClaim> claims;
    /** LOOK_AXES と同じ順 (-1..1)。読み取れなければ nullopt (0 と区別する)。 */
    std::array<std::optional<double>, LOOK_AXES.size()> look;
    /** 見慣れない度合い (-1 = よくある .. +1 = 見たことがない)。 */
    double novelty = 0;
};

/** 体験の局面。この順に並べて感情曲線にする。 */
enum class Phase { onboarding, core, progress, challenge, failure, retry, reward, economy, social, revisit };
inline constexpr std::array<Phase, 10> PHASES{Phase::onboarding, Phase::core,   Phase::progress, Phase::challenge, Phase::failure,
                                              Phase::retry,      Phase::reward, Phase::economy,  Phase::social,    Phase::revisit};
std::string_view phase_id(Phase phase);
std::string_view phase_label(Phase phase);
std::optional<Phase> phase_from(std::string_view id);

/** 仕様に書かれている体験の 1 場面。 */
struct GameEvent {
    Phase phase = Phase::core;
    std::string title;
    /** 仕様からの書き抜き。これが仕様に無い場面は受け取らない (engagement_elicit)。 */
    std::string quote;
    /** 遊ぶたびに繰り返す場面か (飽きがたまる)。 */
    bool repeats = false;
    std::vector<Claim> claims;
};

struct SpecReading {
    /** Phase の順。 */
    std::vector<GameEvent> events;
};
/** 仕様に書かれていなかった局面。点を付けず、結果に「書かれていない」と出す。 */
std::vector<Phase> missing_phases(const SpecReading& reading);

struct Candidate {
    std::string id;
    std::string label;
    std::string specVersion;
    FirstLookCard card;
    SpecReading reading;
};

// ─── 仮想人格のパネル ───

/** 仮想人格 1 体。ID・経験・嗜好は Stage 1 と Stage 2 で同じものを使う。 */
struct PanelPerson {
    std::string id;
    /** Panel::experiences の位置。 */
    std::size_t experience = 0;
    /** Panel::scripts の位置。 */
    std::size_t script = 0;
    /** 人口の中での重み。構成が分からないので既定は全員同じ。 */
    double weight = 1;
    /** LOOK_AXES の好み (-1..1)。ID と seed だけから決まる。 */
    std::array<double, LOOK_AXES.size()> taste{};
    double novelty = 0;
    double attachment = 0;
    double involvement = 0;
    /** 材料で説明できない個人差。 */
    double residual = 0;
};

struct Panel {
    std::vector<PersonaTrait> experiences;
    std::vector<PersonaTrait> scripts;
    std::vector<PanelPerson> people;
};

/** 経験エンジンの型 × 人生脚本の型 の全部の組を 1 体ずつ作る。どちらかが無ければ std::invalid_argument。 */
Panel build_panel(const std::vector<PersonaTrait>& personas, std::uint64_t seed);

// ─── 係数 (すべて作業値。実測に合わせていない) ───

struct EngagementParams {
    /** 初見: 経験の関心 / 見た目の好み / 見慣れなさへの構え の重み。 */
    double firstConcern = 0.6;
    double firstLook = 0.3;
    double firstNovelty = 0.1;
    /** 初見の材料で説明できない個人差 (標準偏差)。 */
    double residual = 0.08;
    /** 合わせた値 (-1..1) を 0〜100 に開く強さ。 */
    double firstGain = 1.5;
    double deepGain = 1.5;
    /** 感情が 1 場面で動く割合。 */
    double moodRate = 0.5;
    /** 期待が 1 場面で追いつく割合。 */
    double expectationRate = 0.3;
    /** 期待を上回ったとき・下回ったときの効き。下回るほうを重くする。 */
    double surpriseUp = 0.25;
    double surpriseDown = 0.45;
    /** 繰り返す場面 1 つごとにたまる飽き。 */
    double fatigueStep = 0.08;
    /** 深層 Engagement に使う、感情の 平均 / 山 / 終わり の重み。 */
    double deepMean = 0.5;
    double deepPeak = 0.3;
    double deepEnd = 0.2;
    /** これ以上を「強く好む」と読む (初見と深層で別々に当てる)。計画書の仮の値。 */
    double strongAt = 70;
    /** 候補どうしの点の差がこれ以下なら「同じくらい」。 */
    double tieMargin = 3;
};

struct SelectionRule {
    /** 初見がこれ以上なら深く分析する。計画書の仮の値。 */
    double threshold = 70;
    /** 不確かで見逃しが大きい人を足す上限 (全員に対する割合)。 */
    double uncertainCap = 0.10;
    /** 選ばれなかった層から抜く割合と、層ごとの最少人数。0 と 0 なら抜かない。 */
    double auditRate = 0.10;
    std::size_t auditMin = 12;
};

// ─── Stage 1 ───

enum class FactorKind { concern, look, novelty };
/** 初見の好き嫌いを動かしたもの 1 つ。 */
struct Factor {
    FactorKind kind = FactorKind::concern;
    /** 関心の id か LOOK_AXES の id。 */
    std::string id;
    /** + = 魅力, - = 阻害。 */
    double amount = 0;
};

struct FirstLook {
    /** 初見 Affinity 0..100。その人格がどれだけ好むかの類推値で、割合や確率ではない。 */
    double affinity = 50;
    /** 不確かさ (± 点)。 */
    double halfWidth = 0;
    /** カードの論点だけを聞いたときの賛否 (-1..1)。深く知ったあとと同じ問いで比べるために残す。 */
    double liking = 0;
    /** 効いた順。 */
    std::vector<Factor> factors;
};

/** verdict はその人の経験の型がカードの論点に出した賛否。 */
FirstLook first_look(const PanelPerson& person, const FirstLookCard& card, const PersonaOpinion& verdict, const EngagementParams& params);

// ─── 選抜 ───

/** everyone は、選ばずに全員を深く分析するとき。 */
enum class Route { strong, uncertain, audit, skipped, everyone };

struct Pick {
    Route route = Route::skipped;
    /** 深く分析される確率 (strong / uncertain / everyone は 1、audit は 抜いた人数 ÷ 層の人数、skipped は 0)。 */
    double probability = 0;
    /** 抜き取りの層 (0 = 中くらい, 1 = 低い)。audit と skipped だけが使う。 */
    int stratum = 0;
};

struct StratumCount {
    std::size_t people = 0;
    std::size_t sampled = 0;
};

struct Selection {
    /** パネルと同じ順。候補のどれかで選ばれた人は、全部の候補を深く評価する (和集合)。 */
    std::vector<Pick> picks;
    std::size_t strong = 0;
    std::size_t uncertain = 0;
    std::size_t audited = 0;
    /** 選ばずに全員を深く分析したときの人数 (上の 3 つは 0)。 */
    std::size_t everyone = 0;
    std::array<StratumCount, 2> strata{};
    /** 選ばれなかった層が、全部 抜き取りで代表されているか。false なら全体の推定を出さない。 */
    bool coversPanel = false;
    std::size_t deep() const { return strong + uncertain + audited + everyone; }
};

/** firsts[候補][人]。決まりは結果を見る前に固定し、同じ seed からは同じ人を選ぶ。 */
Selection select_people(const std::vector<std::vector<FirstLook>>& firsts, const SelectionRule& rule, std::uint64_t seed);
/** 選ばずに全員を深く分析する。 */
Selection select_everyone(std::size_t people);

// ─── Stage 2 ───

enum class Emotion { hope, fun, tension, achievement, frustration, boredom, recovery, flat };
std::string_view emotion_id(Emotion emotion);
std::string_view emotion_label(Emotion emotion);

struct CurvePoint {
    /** SpecReading::events の位置。 */
    std::size_t event = 0;
    /** その場面だけの良し悪し (-1..1)。飽きを引いたあと。 */
    double value = 0;
    /** 期待との差。 */
    double surprise = 0;
    /** その場面を終えたときの気分 (-1..1)。 */
    double mood = 0;
    Emotion emotion = Emotion::flat;
    /** ほかの良い点では埋め合わせられない損に触れたか。 */
    bool refused = false;
    /** 場面の賛否をいちばん動かした関心。 */
    std::optional<OpinionReason> reason;
};

struct DeepLook {
    /** 深層 Engagement 0..100。場面が足りなければ nullopt (0 点にしない)。 */
    std::optional<double> engagement;
    std::vector<CurvePoint> curve;
    /** いちばん楽しい場面、離れそうな場面、持ち直した場面 (curve の位置)。無ければ nullopt。 */
    std::optional<std::size_t> peak;
    std::optional<std::size_t> leave;
    std::optional<std::size_t> recover;
    /** また遊びに戻りそうか (-1..1)。 */
    double revisit = 0;
    /** 「この作品をどれくらい好きか」を、カードだけ / カードと仕様の両方 で聞いた賛否。同じ問いなので差を取ってよい。 */
    double likingBefore = 0;
    double likingAfter = 0;
};

/** 深層の点を出すのに要る場面の数。中核ループも 1 つ以上要る。 */
inline constexpr std::size_t MIN_DEEP_EVENTS = 3;

/** verdicts は reading.events と同じ順。after はカードと仕様の論点を全部聞いたときの賛否。 */
DeepLook deep_look(const PanelPerson& person, const FirstLook& first, const SpecReading& reading, const std::vector<PersonaOpinion>& verdicts,
                   const PersonaOpinion& after, const EngagementParams& params);

// ─── 集計 ───

/** 同じ人が 2 つの候補に付けた点。 */
struct PairScore {
    double a = 0;
    double b = 0;
    /** 人口の重み ÷ 深く分析される確率。 */
    double weight = 1;
    /** 経験の型。型の一覧は人口の標本ではないので、幅はこの単位で入れ替えて出す。 */
    std::size_t cluster = 0;
};

struct PairResult {
    std::size_t a = 0;
    std::size_t b = 0;
    /** 点を比べた人数 (重みを掛ける前)。 */
    std::size_t people = 0;
    /** 重みを掛けた、A を好む / 同じくらい / B を好む 割合 (合計 1)。 */
    double preferA = 0;
    double tie = 0;
    double preferB = 0;
    double meanA = 0;
    double meanB = 0;
    /** B を好む − A を好む。幅は経験の型を入れ替えた 5〜95%。 */
    Interval net;
    /** support = B, against = A。±20 ポイントに届かないか、幅が 0 をまたげば unclear。 */
    Lean lean = Lean::unclear;
    /** 全員の推定か (false なら「どれかの候補に興味を持った人」だけ)。 */
    bool wholePanel = true;
};

/** 人ごとに両方の点を比べて数える。候補ごとの平均を比べて勝ち負けを決めない。scores が空なら nullopt。 */
std::optional<PairResult> compare_pair(const std::vector<PairScore>& scores, double tie_margin, std::uint64_t seed);

/** 深く分析した人の点を、抽出率の逆数で元の構成へ戻す。覆えていないときは、抜き取りの人を外した「興味を持った人」だけにする。 */
std::vector<PairScore> weighted_scores(const Panel& panel, const Selection& selection, const std::vector<std::optional<double>>& a,
                                       const std::vector<std::optional<double>>& b);

/** 1 候補の点のまとめ。 */
struct ScoreSummary {
    std::size_t people = 0;
    double mean = 0;
    /** strongAt 以上の割合。 */
    double strongShare = 0;
    /** 0〜20, 20〜40, 40〜60, 60〜80, 80〜100 の割合。 */
    std::array<double, 5> bands{};
};

/** 場面ごとの、強く好んだ人の平均の気分。 */
struct CurveMean {
    std::size_t event = 0;
    double mood = 0;
    double value = 0;
    /** いちばん多かった感情と、その割合。 */
    Emotion emotion = Emotion::flat;
    double emotionShare = 0;
    double leaveShare = 0;
};

/** 初見の好き嫌いで、いちばん効いたものが同じだった人の割合。 */
struct FactorShare {
    FactorKind kind = FactorKind::concern;
    std::string id;
    /** +1 = 魅力, -1 = 阻害。 */
    int side = 1;
    double share = 0;
};

struct CandidateResult {
    /** 全員の初見。 */
    ScoreSummary first;
    double firstHalfWidth = 0;
    /** 魅力と阻害のそれぞれを、割合の多い順に。 */
    std::vector<FactorShare> factors;
    /** この候補を初見で強く好んだ人だけの深層。全体の値として読まない。 */
    std::optional<ScoreSummary> deepOfKeen;
    /** 抽出率で戻した全員の深層。覆えていなければ nullopt。 */
    std::optional<ScoreSummary> deepOfAll;
    /** 初見で強く好んだ人の感情曲線。 */
    std::vector<CurveMean> curve;
    /** 同じ問いでの変化 (初見で強く好んだ人の平均)。 */
    double likingBefore = 0;
    double likingAfter = 0;
    /** 初見では強く好まないのに、仕様で強く好んだ人の割合。全員を深く分析したときは数えた値、二段階では抜き取りからの推定。覆えていなければ nullopt。 */
    std::optional<double> hiddenKeen;
    std::vector<Phase> missing;
};

struct EngagementCost {
    std::size_t people = 0;
    std::size_t deepPeople = 0;
    /** 経験エンジンに聞いた 人格 × 項目 の組。 */
    std::size_t firstPairs = 0;
    std::size_t deepPairs = 0;
    std::size_t pairs() const { return firstPairs + deepPairs; }
};

/** 誰を深く分析するか。first_only は 3 条件の比較だけが使う。 */
enum class EngagementMode { first_only, all_deep, two_stage };
/** 選抜は、仕様で強く好む人の 3 割台を落とすのに計算をほとんど減らさない (TWO-STAGE.md §7)。だから既定は全員。 */
inline constexpr EngagementMode DEFAULT_ENGAGEMENT_MODE = EngagementMode::all_deep;
std::string_view mode_id(EngagementMode mode);
std::optional<EngagementMode> mode_from(std::string_view id);

struct EngagementOptions {
    std::uint64_t seed = 20261231;
    SelectionRule rule;
    EngagementParams params;
};

struct EngagementResult {
    EngagementMode mode = DEFAULT_ENGAGEMENT_MODE;
    std::vector<CandidateResult> candidates;
    Selection selection;
    /** 初見の点どうし・深層の点どうしの比較。初見と深層は引き算しない。 */
    std::vector<PairResult> firstPairs;
    std::vector<PairResult> deepPairs;
    EngagementCost cost;
    /** firsts[候補][人]、deeps[候補][人] (深く分析していない人は nullopt)。 */
    std::vector<std::vector<FirstLook>> firsts;
    std::vector<std::vector<std::optional<DeepLook>>> deeps;
};

EngagementResult analyze_engagement(const Panel& panel, const std::vector<Candidate>& candidates, const EvaluateFn& evaluate,
                                    const EngagementOptions& options, EngagementMode mode = DEFAULT_ENGAGEMENT_MODE);

// ─── 3 条件の比較 ───

/** 計画書が測る前に決めた、許す悪化の幅。 */
inline constexpr double MAX_DIRECTION_LOSS = 0.05;
inline constexpr double MAX_MISSED_KEEN = 0.10;

/** 全員を深く分析した場合と比べた 1 条件。比べる相手もこの計算の中のもので、実際の遊び手の答えではない。 */
struct ConditionRow {
    EngagementMode mode = DEFAULT_ENGAGEMENT_MODE;
    /** 候補の組ごとの B を好む − A を好む。出せなければ nullopt。 */
    std::vector<std::optional<double>> net;
    std::vector<std::optional<Lean>> lean;
    EngagementCost cost;
    /** 全員を深く分析したときに強く好んだ人 (どれかの候補) と、そのうち、その条件では拾えない人。 */
    std::size_t keen = 0;
    std::size_t missedKeen = 0;
};
/** first_only, all_deep, two_stage の順。 */
std::vector<ConditionRow> compare_conditions(const Panel& panel, const std::vector<Candidate>& candidates, const EvaluateFn& evaluate,
                                             const EngagementOptions& options);

} // namespace di::opinion_survey
