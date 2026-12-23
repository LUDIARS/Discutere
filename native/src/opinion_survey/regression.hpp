#pragma once
// 賛否行列の回帰 (spec §5)。同じ人が何度も答えるので、標準誤差は回答者ごとにまとめて出す (クラスタ頑健)。
#include <cstddef>
#include <vector>

namespace di::opinion_survey {

/** 行優先の行列。1 列目に切片を入れるのは呼び出し側。 */
struct Matrix {
    std::size_t rows = 0;
    std::size_t cols = 0;
    std::vector<double> data;
    Matrix() = default;
    Matrix(std::size_t r, std::size_t c) : rows(r), cols(c), data(r * c, 0.0) {}
    double& at(std::size_t r, std::size_t c) { return data[r * cols + c]; }
    double at(std::size_t r, std::size_t c) const { return data[r * cols + c]; }
};

struct Fit {
    bool converged = false;
    std::vector<double> beta;
    /** クラスタ頑健な標準誤差。 */
    std::vector<double> se;
    /** ロジスティック回帰だけ: x が 1 増えたときの賛成確率の平均変化 (平均限界効果)。 */
    std::vector<double> ame;
    /** 線形: 決定係数 / ロジスティック: McFadden の擬似決定係数。 */
    double r2 = 0;
};

/** ロジスティック回帰 (IRLS、切片以外に弱いリッジ)。y は 0/1。cluster は行ごとの回答者番号。sample_weight は空なら全行 1.0。 */
Fit fit_logistic(const Matrix& x, const std::vector<double>& y, const std::vector<int>& cluster, double ridge = 1.0,
                 const std::vector<double>& sample_weight = {});

/** 最小二乗 (同じリッジ)。sample_weight は空なら全行 1.0。 */
Fit fit_linear(const Matrix& x, const std::vector<double>& y, const std::vector<int>& cluster, double ridge = 1.0,
               const std::vector<double>& sample_weight = {});

} // namespace di::opinion_survey
