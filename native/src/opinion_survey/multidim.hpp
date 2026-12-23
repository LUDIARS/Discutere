#pragma once
// Di 2.0 v2.1 多次元ベクトル分析 (DESIGN.md §5.2):
//   1. PLS 回帰 (NIPALS) + VIP スコア — 多重共線性に強い潜在対立軸と変数重要度
//   2. 回答者軸 × 施策軸 の交互作用マトリクス (Bilinear 交互作用)
//   3. 球面 k-means (Cosine 距離 + シルエット係数で最適 K 選定) + SVD 上位 2 主成分射影
// 外部線形代数ライブラリを使わず純粋 C++20 のみで実装する。
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "opinion_survey/regression.hpp"
#include "opinion_survey/types.hpp"

namespace di::opinion_survey {

struct PlsResult {
    int components = 0;
    /** 各潜在軸が説明した X の分散比 / Y の分散比。 */
    std::vector<double> xVariance;
    std::vector<double> yVariance;
    /** 説明変数ごとの VIP スコア (平均二乗 = 1.0。1.0 以上が主要因)。 */
    std::vector<double> vip;
    /** 標準化 X に対する回帰係数。 */
    std::vector<double> beta;
};

struct InteractionEntry {
    std::size_t respondentAxis = 0;
    std::size_t policyAxis = 0;
    std::string respondentAxisId;
    std::string policyAxisId;
    /** person_t * moved_a の交互作用効果 (正 = その特性が高いほど軸の +1 側を好む)。 */
    double effect = 0;
    /** クラスタ頑健標準誤差。 */
    double se = 0;
    /** t 値 = effect / se。 */
    double tValue = 0;
    /** 多重比較補正後の閾値 (|t| >= z_crit かつ |effect| >= 0.08) を満たすか。 */
    bool significant = false;
};

struct OpinionCluster {
    int id = 0;
    /** 事後重み付きの構成比 (0..1)。 */
    double share = 0;
    /** このクラスタに属する擬似回答者数。 */
    int count = 0;
    /** SVD 上位 2 主成分への重心射影 (pc1, pc2)。 */
    std::array<double, 2> projection{};
    /** このクラスタでの各施策の平均賛否 (賛成 - 反対)。 */
    std::vector<double> policyNet;
    /** 最も多く含まれる事前セグメントの index。 */
    std::size_t dominantSegment = 0;
};

struct MultidimResult {
    /** PLS (NIPALS) の結果。列は [施策軸..., 答える人の軸...]。 */
    std::vector<std::string> plsColumns;
    PlsResult pls;
    /** 回答者軸 × 施策軸 の交互作用 (有意なもの優先、|tValue| 降順)。 */
    std::vector<InteractionEntry> interactions;
    /** 信号部分空間上の k-means で発見した派閥クラスタ (K = 1 のときは単一集団 1 件 = 派閥を分けられなかった)。 */
    double silhouette = 0;
    /** やり直しの中で派閥あり (K >= 2) になった割合 / 本番と同じ K になった割合。 */
    double factionSplitShare = 0;
    double clusterKShare = 0;
    /** やり直しで派閥ありと派閥数の両方が過半 (50% 以上) 再現されたか。 */
    bool clusterStable = false;
    std::vector<OpinionCluster> clusters;
    /** PCA 上位 2 主成分の寄与率 (explained variance ratio)。 */
    std::array<double, 2> svdVariance{};
    /** PC1 / PC2 を構成する上位次元名 (各最大 3 件)。 */
    std::array<std::vector<std::string>, 2> svdTopAxes;
};

/** 加重 NIPALS PLS 回帰。x は切片なしの説明変数行列、y は目的変数。 */
PlsResult fit_pls(const Matrix& x, const std::vector<double>& y, const std::vector<double>& sample_weight = {},
                  int max_components = 3);

/** 回答者軸 × 施策軸 の交互作用マトリクスを推定する。 */
std::vector<InteractionEntry> compute_interaction_matrix(const Plan& plan, const std::vector<Respondent>& panel);

/** 多次元意見ベクトルに対して無標準化 PCA 信号部分空間上の加重 k-means (K=1..5、単峰正規ヌル Gap 比較付き) を実行する。 */
MultidimResult analyze_multidim(const Plan& plan, const std::vector<Respondent>& panel, std::uint64_t seed);

/** リプリケーション安定度チェック用: パネルに対して K = 1..5 の派閥数だけを軽量判定する。 */
int detect_faction_count(const Plan& plan, const std::vector<Respondent>& panel, std::uint64_t seed);

} // namespace di::opinion_survey
