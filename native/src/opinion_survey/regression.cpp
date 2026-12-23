#include "opinion_survey/regression.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <optional>
#include <stdexcept>

namespace di::opinion_survey {
namespace {

/** 対称正定値行列の逆行列 (コレスキー)。正定値でなければ nullopt。 */
std::optional<Matrix> invert_spd(const Matrix& a) {
    const std::size_t n = a.rows;
    Matrix l(n, n);
    for (std::size_t i = 0; i < n; ++i) {
        for (std::size_t j = 0; j <= i; ++j) {
            double sum = a.at(i, j);
            for (std::size_t k = 0; k < j; ++k) sum -= l.at(i, k) * l.at(j, k);
            if (i == j) {
                if (!(sum > 1e-12)) return std::nullopt;
                l.at(i, i) = std::sqrt(sum);
            } else {
                l.at(i, j) = sum / l.at(j, j);
            }
        }
    }
    Matrix inv(n, n);
    std::vector<double> column(n);
    for (std::size_t c = 0; c < n; ++c) {
        for (std::size_t i = 0; i < n; ++i) {
            double sum = i == c ? 1.0 : 0.0;
            for (std::size_t k = 0; k < i; ++k) sum -= l.at(i, k) * column[k];
            column[i] = sum / l.at(i, i);
        }
        for (std::size_t i = n; i-- > 0;) {
            double sum = column[i];
            for (std::size_t k = i + 1; k < n; ++k) sum -= l.at(k, i) * column[k];
            column[i] = sum / l.at(i, i);
        }
        for (std::size_t i = 0; i < n; ++i) inv.at(i, c) = column[i];
    }
    return inv;
}

std::vector<double> multiply(const Matrix& a, const std::vector<double>& v) {
    std::vector<double> out(a.rows, 0.0);
    for (std::size_t i = 0; i < a.rows; ++i)
        for (std::size_t j = 0; j < a.cols; ++j) out[i] += a.at(i, j) * v[j];
    return out;
}

double linear_predictor(const Matrix& x, std::size_t row, const std::vector<double>& beta) {
    double sum = 0;
    for (std::size_t c = 0; c < x.cols; ++c) sum += x.at(row, c) * beta[c];
    return sum;
}

double sigmoid(double z) { return 1.0 / (1.0 + std::exp(-std::clamp(z, -30.0, 30.0))); }

void check_shape(const Matrix& x, const std::vector<double>& y, const std::vector<int>& cluster) {
    if (x.rows == 0 || x.cols == 0 || y.size() != x.rows || cluster.size() != x.rows)
        throw std::invalid_argument("回帰の行数が合いません");
}

/** X'WX + リッジ (1 列目の切片には掛けない)。 */
Matrix information(const Matrix& x, const std::vector<double>& weight, double ridge) {
    Matrix h(x.cols, x.cols);
    for (std::size_t r = 0; r < x.rows; ++r)
        for (std::size_t i = 0; i < x.cols; ++i) {
            const double wx = weight[r] * x.at(r, i);
            for (std::size_t j = 0; j <= i; ++j) h.at(i, j) += wx * x.at(r, j);
        }
    for (std::size_t i = 0; i < x.cols; ++i) {
        for (std::size_t j = 0; j < i; ++j) h.at(j, i) = h.at(i, j);
        h.at(i, i) += i == 0 ? 1e-9 : ridge;
    }
    return h;
}

/** サンドイッチ推定 (残差を回答者ごとに足してから外積を取る)。 */
std::vector<double> clustered_se(const Matrix& x, const Matrix& bread, const std::vector<double>& residual,
                                 const std::vector<int>& cluster) {
    std::map<int, std::vector<double>> scores;
    for (std::size_t r = 0; r < x.rows; ++r) {
        auto& s = scores.try_emplace(cluster[r], x.cols, 0.0).first->second;
        for (std::size_t c = 0; c < x.cols; ++c) s[c] += x.at(r, c) * residual[r];
    }
    std::vector<double> se(x.cols, 0.0);
    const auto groups = static_cast<double>(scores.size());
    if (groups < 2) return se;
    for (const auto& [id, s] : scores) {
        const auto influence = multiply(bread, s);
        for (std::size_t c = 0; c < x.cols; ++c) se[c] += influence[c] * influence[c];
    }
    for (auto& v : se) v = std::sqrt(v * groups / (groups - 1));
    return se;
}

} // namespace

Fit fit_logistic(const Matrix& x, const std::vector<double>& y, const std::vector<int>& cluster, double ridge) {
    check_shape(x, y, cluster);
    Fit fit;
    fit.beta.assign(x.cols, 0.0);
    std::vector<double> p(x.rows), weight(x.rows), residual(x.rows);
    std::optional<Matrix> inverse;
    for (int iteration = 0; iteration < 60; ++iteration) {
        std::vector<double> gradient(x.cols, 0.0);
        for (std::size_t r = 0; r < x.rows; ++r) {
            p[r] = sigmoid(linear_predictor(x, r, fit.beta));
            weight[r] = std::max(1e-9, p[r] * (1 - p[r]));
            residual[r] = y[r] - p[r];
            for (std::size_t c = 0; c < x.cols; ++c) gradient[c] += x.at(r, c) * residual[r];
        }
        for (std::size_t c = 1; c < x.cols; ++c) gradient[c] -= ridge * fit.beta[c];
        inverse = invert_spd(information(x, weight, ridge));
        if (!inverse) return fit;
        auto step = multiply(*inverse, gradient);
        double largest = 0;
        for (const double s : step) largest = std::max(largest, std::abs(s));
        if (largest < 1e-8) {
            fit.converged = true;
            break;
        }
        const double damp = largest > 4 ? 4 / largest : 1.0;
        for (std::size_t c = 0; c < x.cols; ++c) fit.beta[c] += damp * step[c];
    }
    if (!fit.converged) return fit;
    fit.se = clustered_se(x, *inverse, residual, cluster);
    double slope = 0, mean = 0, ll = 0;
    for (std::size_t r = 0; r < x.rows; ++r) {
        slope += p[r] * (1 - p[r]);
        mean += y[r];
        ll += std::log(std::max(1e-12, y[r] > 0.5 ? p[r] : 1 - p[r]));
    }
    const auto n = static_cast<double>(x.rows);
    for (const double b : fit.beta) fit.ame.push_back(b * slope / n);
    mean /= n;
    if (mean > 0 && mean < 1) fit.r2 = 1 - ll / (n * (mean * std::log(mean) + (1 - mean) * std::log(1 - mean)));
    return fit;
}

Fit fit_linear(const Matrix& x, const std::vector<double>& y, const std::vector<int>& cluster, double ridge) {
    check_shape(x, y, cluster);
    Fit fit;
    const auto inverse = invert_spd(information(x, std::vector<double>(x.rows, 1.0), ridge));
    if (!inverse) return fit;
    std::vector<double> xy(x.cols, 0.0);
    double mean = 0;
    for (std::size_t r = 0; r < x.rows; ++r) {
        mean += y[r];
        for (std::size_t c = 0; c < x.cols; ++c) xy[c] += x.at(r, c) * y[r];
    }
    mean /= static_cast<double>(x.rows);
    fit.beta = multiply(*inverse, xy);
    std::vector<double> residual(x.rows);
    double rss = 0, tss = 0;
    for (std::size_t r = 0; r < x.rows; ++r) {
        residual[r] = y[r] - linear_predictor(x, r, fit.beta);
        rss += residual[r] * residual[r];
        tss += (y[r] - mean) * (y[r] - mean);
    }
    fit.se = clustered_se(x, *inverse, residual, cluster);
    fit.r2 = tss > 0 ? 1 - rss / tss : 0;
    fit.converged = true;
    return fit;
}

} // namespace di::opinion_survey
