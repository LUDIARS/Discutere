#include "opinion_survey/multidim.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>

#include "opinion_survey/respondent_axes.hpp"
#include "opinion_survey/rng.hpp"

namespace di::opinion_survey {
namespace {

double dot(const std::vector<double>& a, const std::vector<double>& b) {
    double s = 0;
    for (std::size_t i = 0; i < a.size(); ++i) s += a[i] * b[i];
    return s;
}

double norm(const std::vector<double>& a) { return std::sqrt(std::max(0.0, dot(a, a))); }

void normalize_unit(std::vector<double>& v) {
    const double n = norm(v);
    if (n > 1e-12)
        for (double& x : v) x /= n;
}

double sq_dist(const std::vector<double>& a, const std::vector<double>& b) {
    double s = 0;
    for (std::size_t i = 0; i < a.size(); ++i) {
        const double d = a[i] - b[i];
        s += d * d;
    }
    return s;
}

int side_of_likert(int likert) { return likert >= 4 ? 1 : likert <= 2 ? -1 : 0; }

/** 小さい H×H 線形方程式 A x = b を部分ピボット付きガウス消去で解く (PLS beta 用)。 */
std::vector<double> solve_small(std::vector<std::vector<double>> a, std::vector<double> b) {
    const std::size_t n = b.size();
    for (std::size_t i = 0; i < n; ++i) {
        std::size_t pivot = i;
        for (std::size_t r = i + 1; r < n; ++r)
            if (std::abs(a[r][i]) > std::abs(a[pivot][i])) pivot = r;
        if (std::abs(a[pivot][i]) <= 1e-12) return std::vector<double>(n, 0.0);
        std::swap(a[i], a[pivot]);
        std::swap(b[i], b[pivot]);
        const double diag = a[i][i];
        for (std::size_t r = i + 1; r < n; ++r) {
            const double factor = a[r][i] / diag;
            for (std::size_t c = i; c < n; ++c) a[r][c] -= factor * a[i][c];
            b[r] -= factor * b[i];
        }
    }
    std::vector<double> x(n, 0.0);
    for (std::size_t i = n; i-- > 0;) {
        double sum = b[i];
        for (std::size_t c = i + 1; c < n; ++c) sum -= a[i][c] * x[c];
        x[i] = sum / a[i][i];
    }
    return x;
}

/** 対称行列 (dim <= 20) のヤコビ固有値分解。固有値降順に整列し、固有ベクトルの符号を決定的に固定する。 */
struct EigenDecomp {
    std::vector<double> values;
    std::vector<std::vector<double>> vectors;  // vectors[comp][j]
};

EigenDecomp jacobi_eigen(std::vector<std::vector<double>> a) {
    const std::size_t d = a.size();
    std::vector<std::vector<double>> v(d, std::vector<double>(d, 0.0));
    for (std::size_t i = 0; i < d; ++i) v[i][i] = 1.0;

    for (int sweep = 0; sweep < 60; ++sweep) {
        double max_off = 0;
        std::size_t p = 0, q = 1;
        for (std::size_t i = 0; i < d; ++i)
            for (std::size_t j = i + 1; j < d; ++j)
                if (std::abs(a[i][j]) > max_off) {
                    max_off = std::abs(a[i][j]);
                    p = i;
                    q = j;
                }
        if (max_off <= 1e-12) break;
        const double app = a[p][p], aqq = a[q][q], apq = a[p][q];
        const double tau = (aqq - app) / (2.0 * apq);
        const double t = (tau >= 0 ? 1.0 : -1.0) / (std::abs(tau) + std::sqrt(1.0 + tau * tau));
        const double c = 1.0 / std::sqrt(1.0 + t * t);
        const double s = t * c;

        a[p][p] = app - t * apq;
        a[q][q] = aqq + t * apq;
        a[p][q] = a[q][p] = 0.0;
        for (std::size_t k = 0; k < d; ++k) {
            if (k == p || k == q) continue;
            const double akp = a[k][p], akq = a[k][q];
            a[k][p] = a[p][k] = c * akp - s * akq;
            a[k][q] = a[q][k] = s * akp + c * akq;
        }
        for (std::size_t k = 0; k < d; ++k) {
            const double vkp = v[k][p], vkq = v[k][q];
            v[k][p] = c * vkp - s * vkq;
            v[k][q] = s * vkp + c * vkq;
        }
    }

    std::vector<std::size_t> order(d);
    std::iota(order.begin(), order.end(), std::size_t{0});
    std::ranges::stable_sort(order, [&](std::size_t i, std::size_t j) { return a[i][i] > a[j][j]; });

    EigenDecomp out;
    out.values.reserve(d);
    out.vectors.reserve(d);
    for (const std::size_t col : order) {
        out.values.push_back(std::max(0.0, a[col][col]));
        std::vector<double> vec(d, 0.0);
        std::size_t pivot = 0;
        for (std::size_t j = 0; j < d; ++j) {
            vec[j] = v[j][col];
            if (std::abs(vec[j]) > std::abs(vec[pivot])) pivot = j;
        }
        if (vec[pivot] < 0)
            for (double& x : vec) x = -x;
        out.vectors.push_back(std::move(vec));
    }
    return out;
}

struct KMeansFit {
    std::vector<int> labels;
    double sse = std::numeric_limits<double>::infinity();
    double minShare = 0;
};

/** 加重ユークリッド k-means++ の 1 試行。 */
KMeansFit run_kmeans_once(const std::vector<std::vector<double>>& vecs, const std::vector<double>& weights, int k,
                          SurveyRng& rng) {
    const std::size_t n = vecs.size();
    const std::size_t d = vecs.front().size();
    std::vector<std::vector<double>> centroids;
    centroids.reserve(static_cast<std::size_t>(k));
    centroids.push_back(vecs[rng.index(n)]);
    std::vector<double> dist(n, 0.0);
    for (int c = 1; c < k; ++c) {
        double sum = 0;
        for (std::size_t i = 0; i < n; ++i) {
            double best = std::numeric_limits<double>::infinity();
            for (const auto& mu : centroids) best = std::min(best, sq_dist(vecs[i], mu));
            dist[i] = weights[i] * best;
            sum += dist[i];
        }
        if (sum <= 1e-12) {
            centroids.push_back(vecs[rng.index(n)]);
        } else {
            double pick = rng.unit() * sum;
            std::size_t chosen = n - 1;
            for (std::size_t i = 0; i < n; ++i) {
                pick -= dist[i];
                if (pick <= 0) {
                    chosen = i;
                    break;
                }
            }
            centroids.push_back(vecs[chosen]);
        }
    }

    std::vector<int> labels(n, 0);
    for (int iter = 0; iter < 30; ++iter) {
        bool changed = false;
        for (std::size_t i = 0; i < n; ++i) {
            int best = 0;
            double best_d = std::numeric_limits<double>::infinity();
            for (int c = 0; c < k; ++c) {
                const double dd = sq_dist(vecs[i], centroids[static_cast<std::size_t>(c)]);
                if (dd < best_d) {
                    best_d = dd;
                    best = c;
                }
            }
            if (labels[i] != best) {
                labels[i] = best;
                changed = true;
            }
        }
        std::vector<std::vector<double>> next(static_cast<std::size_t>(k), std::vector<double>(d, 0.0));
        std::vector<double> wsum(static_cast<std::size_t>(k), 0.0);
        for (std::size_t i = 0; i < n; ++i) {
            const auto c = static_cast<std::size_t>(labels[i]);
            wsum[c] += weights[i];
            for (std::size_t j = 0; j < d; ++j) next[c][j] += weights[i] * vecs[i][j];
        }
        for (int c = 0; c < k; ++c) {
            const auto cu = static_cast<std::size_t>(c);
            if (wsum[cu] <= 1e-12) next[cu] = vecs[rng.index(n)];
            else
                for (double& x : next[cu]) x /= wsum[cu];
        }
        centroids = std::move(next);
        if (!changed) break;
    }

    KMeansFit fit;
    fit.labels = std::move(labels);
    fit.sse = 0;
    std::vector<double> cw(static_cast<std::size_t>(k), 0.0);
    double total_w = 0;
    for (std::size_t i = 0; i < n; ++i) {
        const auto c = static_cast<std::size_t>(fit.labels[i]);
        fit.sse += weights[i] * sq_dist(vecs[i], centroids[c]);
        cw[c] += weights[i];
        total_w += weights[i];
    }
    fit.minShare = total_w > 0 ? (*std::ranges::min_element(cw) / total_w) : 0.0;
    return fit;
}

KMeansFit run_kmeans(const std::vector<std::vector<double>>& vecs, const std::vector<double>& weights, int k, int restarts,
                     SurveyRng& rng) {
    KMeansFit best;
    for (int r = 0; r < restarts; ++r) {
        auto cand = run_kmeans_once(vecs, weights, k, rng);
        if (cand.sse < best.sse) best = std::move(cand);
    }
    return best;
}

/** 加重ユークリッド・シルエット係数 (最大 max_sample 件の等間隔サンプルで評価)。 */
double weighted_silhouette(const std::vector<std::vector<double>>& vecs, const std::vector<double>& weights,
                           const std::vector<int>& labels, int k, std::size_t max_sample = 200) {
    const std::size_t n = vecs.size();
    if (n < 4 || k < 2) return -1.0;
    const std::size_t step = std::max<std::size_t>(1, n / max_sample);
    std::vector<std::size_t> sample;
    sample.reserve(std::min(n, max_sample + 2));
    for (std::size_t i = 0; i < n; i += step) sample.push_back(i);

    double total = 0, total_w = 0;
    for (const std::size_t i : sample) {
        const int ci = labels[i];
        const auto ciu = static_cast<std::size_t>(ci);
        std::vector<double> sum(static_cast<std::size_t>(k), 0.0);
        std::vector<double> wcnt(static_cast<std::size_t>(k), 0.0);
        for (const std::size_t j : sample) {
            if (i == j) continue;
            const auto cj = static_cast<std::size_t>(labels[j]);
            const double d = std::sqrt(sq_dist(vecs[i], vecs[j]));
            sum[cj] += weights[j] * d;
            wcnt[cj] += weights[j];
        }
        if (wcnt[ciu] <= 1e-12) continue;
        const double a = sum[ciu] / wcnt[ciu];
        double b = std::numeric_limits<double>::infinity();
        for (int c = 0; c < k; ++c) {
            const auto cu = static_cast<std::size_t>(c);
            if (c == ci || wcnt[cu] <= 1e-12) continue;
            b = std::min(b, sum[cu] / wcnt[cu]);
        }
        if (!std::isfinite(b)) continue;
        const double denom = std::max(a, b);
        total += weights[i] * (denom > 1e-12 ? (b - a) / denom : 0.0);
        total_w += weights[i];
    }
    return total_w > 1e-12 ? total / total_w : -1.0;
}

/** 元の効用・好み空間で、全クラスタ対の間に実質的な立場の差 (最大軸/施策差 >= 0.8) があるか。 */
bool clusters_substantively_distinct(const std::vector<std::vector<double>>& raw, const std::vector<double>& weights,
                                     const std::vector<int>& labels, int k) {
    const std::size_t dim = raw.front().size();
    std::vector<std::vector<double>> mean(static_cast<std::size_t>(k), std::vector<double>(dim, 0.0));
    std::vector<double> wsum(static_cast<std::size_t>(k), 0.0);
    for (std::size_t i = 0; i < raw.size(); ++i) {
        const auto c = static_cast<std::size_t>(labels[i]);
        wsum[c] += weights[i];
        for (std::size_t j = 0; j < dim; ++j) mean[c][j] += weights[i] * raw[i][j];
    }
    for (int c = 0; c < k; ++c) {
        const auto cu = static_cast<std::size_t>(c);
        if (wsum[cu] <= 1e-12) return false;
        for (double& x : mean[cu]) x /= wsum[cu];
    }
    for (int a = 0; a < k; ++a) {
        for (int b = a + 1; b < k; ++b) {
            double max_diff = 0;
            for (std::size_t j = 0; j < dim; ++j)
                max_diff = std::max(max_diff, std::abs(mean[static_cast<std::size_t>(a)][j] - mean[static_cast<std::size_t>(b)][j]));
            if (max_diff < 0.8) return false;
        }
    }
    return true;
}

struct OpinionSpace {
    std::vector<std::vector<double>> raw;        // 無標準化の効用・好みベクトル (ノイズ軸を拡大しない)
    std::vector<double> wmean;
    std::vector<double> weights;
    std::vector<std::string> dimNames;
    EigenDecomp pca;
    double totalVariance = 0;
    /** 信号部分空間の次元数 (1..3) と各回答者の射影座標。 */
    std::size_t signalDims = 0;
    std::vector<std::vector<double>> proj;
};

OpinionSpace build_opinion_space(const Plan& plan, const std::vector<Respondent>& panel) {
    OpinionSpace out;
    const std::size_t n = panel.size();
    const std::size_t p_count = plan.policies.size();
    const std::size_t axes = plan.axes.size();
    const std::size_t dim = p_count + axes;
    if (n == 0 || dim == 0) return out;

    for (const auto& pol : plan.policies) out.dimNames.push_back("policy:" + pol.id);
    for (const auto& ax : plan.axes) out.dimNames.push_back("pref:" + ax.id);

    out.raw.assign(n, std::vector<double>(dim, 0.0));
    out.weights.assign(n, 1.0);
    double total_w = 0;
    for (std::size_t i = 0; i < n; ++i) {
        out.weights[i] = std::max(0.0, panel[i].sampleWeight);
        total_w += out.weights[i];
        for (std::size_t p = 0; p < p_count; ++p) out.raw[i][p] = panel[i].answers[p].utility;
        for (std::size_t a = 0; a < axes; ++a) out.raw[i][p_count + a] = panel[i].preference[a];
    }
    if (total_w <= 1e-12) return {};

    out.wmean.assign(dim, 0.0);
    for (std::size_t i = 0; i < n; ++i) {
        const double w = out.weights[i] / total_w;
        for (std::size_t j = 0; j < dim; ++j) out.wmean[j] += w * out.raw[i][j];
    }

    // 無標準化データの加重共分散行列を固有分解することで、割れている軸の分散をノイズ軸で希釈させない。
    std::vector<std::vector<double>> cov(dim, std::vector<double>(dim, 0.0));
    for (std::size_t i = 0; i < n; ++i) {
        const double w = out.weights[i] / total_w;
        for (std::size_t a = 0; a < dim; ++a) {
            const double da = out.raw[i][a] - out.wmean[a];
            for (std::size_t b = 0; b <= a; ++b) cov[a][b] += w * da * (out.raw[i][b] - out.wmean[b]);
        }
    }
    for (std::size_t a = 0; a < dim; ++a)
        for (std::size_t b = a + 1; b < dim; ++b) cov[a][b] = cov[b][a];

    out.pca = jacobi_eigen(std::move(cov));
    for (double v : out.pca.values) out.totalVariance += v;
    if (out.totalVariance <= 1e-12) return out;

    // 信号部分空間の次元数 r (1..3) を自動選択: 残余平均の 2.2 倍超かつ第 1 主成分の 12% 以上の固有値のみ残す。
    const std::size_t max_r = std::min<std::size_t>(3, dim);
    std::size_t r = 1;
    const double lam0 = out.pca.values[0];
    for (std::size_t c = 1; c < max_r; ++c) {
        const double lam = out.pca.values[c];
        if (lam < 0.12 * lam0) break;
        if (c + 1 >= dim) break;
        double tail_sum = 0;
        for (std::size_t j = c + 1; j < dim; ++j) tail_sum += out.pca.values[j];
        const double tail_avg = tail_sum / static_cast<double>(dim - (c + 1));
        if (tail_avg > 1e-12 && lam > 2.2 * tail_avg) r = c + 1;
        else break;
    }
    out.signalDims = r;
    out.proj.assign(n, std::vector<double>(r, 0.0));
    for (std::size_t i = 0; i < n; ++i) {
        for (std::size_t c = 0; c < r; ++c) {
            double s = 0;
            for (std::size_t j = 0; j < dim; ++j) s += (out.raw[i][j] - out.wmean[j]) * out.pca.vectors[c][j];
            out.proj[i][c] = s;
        }
    }
    return out;
}

struct FactionSelection {
    int k = 1;
    double silhouette = 0;
    std::vector<int> labels;
};

/**
 * 信号部分空間 (r = 1..3) 上の加重 k-means++ (K = 2..5) と、同じ固有値 diag(lambda_0..r-1) を持つ
 * 単峰性多変量正規ヌル N(0, Lambda_r) のシルエット最大値との Gap を比べ、K = 1..5 を次元に依存せず判定する。
 */
FactionSelection select_factions(const OpinionSpace& space, std::uint64_t seed, int restarts, int null_trials,
                                 std::size_t max_eval_sample) {
    const std::size_t n = space.proj.size();
    const std::size_t r = space.signalDims;
    FactionSelection none{1, 0.0, std::vector<int>(n, 0)};
    const int k_max = std::min(5, static_cast<int>(n / 20));
    if (n < 20 || r == 0 || k_max < 2) return none;

    SurveyRng rng(seed ^ 0xC1A57E21ull);
    const std::size_t null_n = std::min<std::size_t>(n, max_eval_sample);
    const std::vector<double> null_w(null_n, 1.0);
    std::vector<double> sds(r, 0.0);
    for (std::size_t c = 0; c < r; ++c) sds[c] = std::sqrt(std::max(0.0, space.pca.values[c]));

    int best_k = 1;
    double best_gap = -2.0;
    double best_sil = 0.0;
    std::vector<int> best_labels;
    for (int k = 2; k <= k_max; ++k) {
        const auto fit = run_kmeans(space.proj, space.weights, k, restarts, rng);
        // 最小構成比 5% 未満の外れ値切り出し、または元空間で立場の差が小さい分割は除外する。
        if (fit.minShare < 0.05) continue;
        if (!clusters_substantively_distinct(space.raw, space.weights, fit.labels, k)) continue;
        const double sil = weighted_silhouette(space.proj, space.weights, fit.labels, k, max_eval_sample);

        double null_max = -1.0;
        for (int t = 0; t < null_trials; ++t) {
            std::vector<std::vector<double>> null_proj(null_n, std::vector<double>(r, 0.0));
            for (std::size_t i = 0; i < null_n; ++i)
                for (std::size_t c = 0; c < r; ++c) null_proj[i][c] = sds[c] * rng.normal();
            const auto null_fit = run_kmeans(null_proj, null_w, k, 2, rng);
            const double null_sil = weighted_silhouette(null_proj, null_w, null_fit.labels, k, max_eval_sample);
            null_max = std::max(null_max, null_sil);
        }

        const double gap = sil - null_max;
        if (gap > best_gap) {
            best_gap = gap;
            best_sil = sil;
            best_k = k;
            best_labels = fit.labels;
        }
    }

    // 単峰性多変量正規ヌルの最大シルエットを +0.06 以上上回るときのみ派閥ありとする。
    if (best_k < 2 || best_gap < 0.06) return none;
    return {best_k, best_sil, std::move(best_labels)};
}

} // namespace

PlsResult fit_pls(const Matrix& x, const std::vector<double>& y, const std::vector<double>& sample_weight, int max_components) {
    PlsResult out;
    const std::size_t n = x.rows;
    const std::size_t p = x.cols;
    if (n < 3 || p == 0 || y.size() != n) return out;
    std::vector<double> sw(n, 1.0);
    if (!sample_weight.empty() && sample_weight.size() == n)
        for (std::size_t r = 0; r < n; ++r) sw[r] = std::max(0.0, sample_weight[r]);
    double wsum = 0;
    for (double w : sw) wsum += w;
    if (wsum <= 1e-12) return out;

    // 加重平均・標準偏差で標準化し、sqrt(w_r) を掛けて通常の NIPALS へ帰着させる。
    std::vector<double> xmean(p, 0.0), xsd(p, 0.0);
    double ymean = 0, ysd = 0;
    for (std::size_t r = 0; r < n; ++r) {
        ymean += sw[r] * y[r];
        for (std::size_t c = 0; c < p; ++c) xmean[c] += sw[r] * x.at(r, c);
    }
    ymean /= wsum;
    for (std::size_t c = 0; c < p; ++c) xmean[c] /= wsum;
    for (std::size_t r = 0; r < n; ++r) {
        const double dy = y[r] - ymean;
        ysd += sw[r] * dy * dy;
        for (std::size_t c = 0; c < p; ++c) {
            const double dx = x.at(r, c) - xmean[c];
            xsd[c] += sw[r] * dx * dx;
        }
    }
    ysd = std::sqrt(std::max(0.0, ysd / wsum));
    if (ysd <= 1e-12) {
        out.vip.assign(p, 0.0);
        out.beta.assign(p, 0.0);
        return out;
    }
    for (std::size_t c = 0; c < p; ++c) xsd[c] = std::sqrt(std::max(0.0, xsd[c] / wsum));

    Matrix ex(n, p);
    std::vector<double> ey(n, 0.0);
    double total_x_ss = 0, total_y_ss = 0;
    for (std::size_t r = 0; r < n; ++r) {
        const double rw = std::sqrt(sw[r]);
        ey[r] = rw * (y[r] - ymean) / ysd;
        total_y_ss += ey[r] * ey[r];
        for (std::size_t c = 0; c < p; ++c) {
            const double v = xsd[c] > 1e-12 ? rw * (x.at(r, c) - xmean[c]) / xsd[c] : 0.0;
            ex.at(r, c) = v;
            total_x_ss += v * v;
        }
    }
    if (total_x_ss <= 1e-12 || total_y_ss <= 1e-12) {
        out.vip.assign(p, 0.0);
        out.beta.assign(p, 0.0);
        return out;
    }

    const int h_max = std::min<int>(std::max(1, max_components), static_cast<int>(p));
    std::vector<std::vector<double>> W, P_load;
    std::vector<double> Q_load, ssy;
    for (int h = 0; h < h_max; ++h) {
        // 1 変量 Y の NIPALS: w = X^T y / ||X^T y||
        std::vector<double> w(p, 0.0);
        for (std::size_t r = 0; r < n; ++r)
            for (std::size_t c = 0; c < p; ++c) w[c] += ex.at(r, c) * ey[r];
        if (norm(w) <= 1e-12) break;
        normalize_unit(w);
        std::vector<double> t(n, 0.0);
        for (std::size_t r = 0; r < n; ++r) {
            double s = 0;
            for (std::size_t c = 0; c < p; ++c) s += ex.at(r, c) * w[c];
            t[r] = s;
        }
        const double tt = dot(t, t);
        if (tt <= 1e-12) break;
        std::vector<double> pload(p, 0.0);
        for (std::size_t r = 0; r < n; ++r)
            for (std::size_t c = 0; c < p; ++c) pload[c] += ex.at(r, c) * t[r];
        for (double& v : pload) v /= tt;
        const double q = dot(ey, t) / tt;
        const double explained_y = q * q * tt;
        const double explained_x = dot(pload, pload) * tt;

        // デフレーション
        for (std::size_t r = 0; r < n; ++r) {
            ey[r] -= q * t[r];
            for (std::size_t c = 0; c < p; ++c) ex.at(r, c) -= t[r] * pload[c];
        }
        W.push_back(std::move(w));
        P_load.push_back(std::move(pload));
        Q_load.push_back(q);
        ssy.push_back(explained_y);
        out.xVariance.push_back(explained_x / total_x_ss);
        out.yVariance.push_back(explained_y / total_y_ss);
        ++out.components;
    }

    // VIP スコア計算: VIP_j = sqrt(p * sum_h(ssy_h * w_{jh}^2) / sum_h(ssy_h))
    out.vip.assign(p, 0.0);
    const double sum_ssy = std::accumulate(ssy.begin(), ssy.end(), 0.0);
    if (sum_ssy > 1e-12) {
        for (std::size_t j = 0; j < p; ++j) {
            double num = 0;
            for (std::size_t h = 0; h < ssy.size(); ++h) num += ssy[h] * W[h][j] * W[h][j];
            out.vip[j] = std::sqrt(static_cast<double>(p) * num / sum_ssy);
        }
    }

    // 標準化 X に対する正確な NIPALS 回帰係数: beta = W (P^T W)^{-1} q
    out.beta.assign(p, 0.0);
    const std::size_t H = W.size();
    if (H > 0) {
        std::vector<std::vector<double>> ptw(H, std::vector<double>(H, 0.0));
        for (std::size_t i = 0; i < H; ++i)
            for (std::size_t j = 0; j < H; ++j) ptw[i][j] = dot(P_load[i], W[j]);
        const auto coeff = solve_small(std::move(ptw), Q_load);
        for (std::size_t h = 0; h < H; ++h)
            for (std::size_t j = 0; j < p; ++j) out.beta[j] += W[h][j] * coeff[h];
    }
    return out;
}

std::vector<InteractionEntry> compute_interaction_matrix(const Plan& plan, const std::vector<Respondent>& panel) {
    const std::size_t axes = plan.axes.size();
    const std::size_t traits = RESPONDENT_AXES.size();
    std::size_t rows = 0;
    for (const auto& r : panel)
        rows += static_cast<std::size_t>(std::ranges::count_if(r.answers, [](const Answer& a) { return !a.policy; }));
    if (rows < 20 || axes == 0) return {};

    // 列: [1, moved_a (axes), person_t (traits), person_t * moved_a (traits * axes)]
    const std::size_t cols = 1 + axes + traits + traits * axes;
    Matrix x(rows, cols);
    std::vector<double> y, sw;
    std::vector<int> cluster;
    y.reserve(rows);
    sw.reserve(rows);
    cluster.reserve(rows);

    std::size_t row = 0;
    for (const auto& r : panel) {
        for (const auto& answer : r.answers) {
            if (answer.policy) continue;
            x.at(row, 0) = 1.0;
            for (std::size_t a = 0; a < axes; ++a) x.at(row, 1 + a) = answer.levels[a] - plan.axes[a].statusQuo;
            for (std::size_t t = 0; t < traits; ++t) x.at(row, 1 + axes + t) = r.traits[t];
            for (std::size_t t = 0; t < traits; ++t)
                for (std::size_t a = 0; a < axes; ++a)
                    x.at(row, 1 + axes + traits + t * axes + a) = r.traits[t] * (answer.levels[a] - plan.axes[a].statusQuo);
            y.push_back(answer.likert >= 4 ? 1.0 : 0.0);
            sw.push_back(r.sampleWeight);
            cluster.push_back(r.id);
            ++row;
        }
    }

    // 弱いリッジ (1.0) で多重共線性を抑えつつ縮小バイアスを最小化し、クラスタ頑健 SE で多重比較補正を行う。
    const auto fit = fit_linear(x, y, cluster, 1.0, sw);
    if (!fit.converged) return {};
    const std::size_t tests = traits * axes;
    // 多重検定 (6 × q 通り) の偽陽性を抑える臨界値 (最低 3.0、Bonferroni 近似)。
    const double z_crit = std::max(3.0, std::sqrt(2.0 * std::log(std::max<double>(2.0, static_cast<double>(tests)) / 0.05)));

    std::vector<InteractionEntry> out;
    out.reserve(tests);
    for (std::size_t t = 0; t < traits; ++t) {
        for (std::size_t a = 0; a < axes; ++a) {
            const std::size_t col = 1 + axes + traits + t * axes + a;
            const double effect = fit.beta[col];
            const double se = col < fit.se.size() ? fit.se[col] : 0.0;
            const double t_val = se > 1e-12 ? effect / se : 0.0;
            const bool sig = std::abs(effect) >= 0.08 && std::abs(t_val) >= z_crit;
            out.push_back({t, a, std::string(RESPONDENT_AXES[t].id), plan.axes[a].id, effect, se, t_val, sig});
        }
    }
    std::ranges::stable_sort(out, [](const InteractionEntry& a, const InteractionEntry& b) {
        if (a.significant != b.significant) return a.significant > b.significant;
        return std::abs(a.tValue) > std::abs(b.tValue);
    });
    return out;
}

int detect_faction_count(const Plan& plan, const std::vector<Respondent>& panel, std::uint64_t seed) {
    const auto space = build_opinion_space(plan, panel);
    if (space.proj.size() < 20 || space.signalDims == 0) return 1;
    return select_factions(space, seed, 2, 3, 150).k;
}

MultidimResult analyze_multidim(const Plan& plan, const std::vector<Respondent>& panel, std::uint64_t seed) {
    MultidimResult out;
    if (panel.empty() || plan.axes.empty()) return out;

    // 1. PLS (NIPALS) — 仮の案に対する [施策軸..., 答える人の軸...] → 賛成 (0/1)
    const std::size_t axes = plan.axes.size();
    const std::size_t traits = RESPONDENT_AXES.size();
    for (const auto& a : plan.axes) out.plsColumns.push_back("axis:" + a.id);
    for (const auto& t : RESPONDENT_AXES) out.plsColumns.push_back("person:" + std::string(t.id));
    std::size_t rows = 0;
    for (const auto& r : panel)
        rows += static_cast<std::size_t>(std::ranges::count_if(r.answers, [](const Answer& a) { return !a.policy; }));
    if (rows >= 10) {
        Matrix x(rows, axes + traits);
        std::vector<double> y, sw;
        y.reserve(rows);
        sw.reserve(rows);
        std::size_t row = 0;
        for (const auto& r : panel) {
            for (const auto& answer : r.answers) {
                if (answer.policy) continue;
                for (std::size_t a = 0; a < axes; ++a) x.at(row, a) = answer.levels[a] - plan.axes[a].statusQuo;
                for (std::size_t t = 0; t < traits; ++t) x.at(row, axes + t) = r.traits[t];
                y.push_back(answer.likert >= 4 ? 1.0 : 0.0);
                sw.push_back(r.sampleWeight);
                ++row;
            }
        }
        out.pls = fit_pls(x, y, sw, 3);
    }

    // 2. 2 軸交互作用マトリクス (回答者軸 × 施策軸)
    out.interactions = compute_interaction_matrix(plan, panel);

    // 3. 無標準化意見ベクトル → 加重 PCA 2D 射影 + 信号部分空間上の加重 k-means (K = 1..5、単峰正規ヌル Gap 比較付き)
    const auto space = build_opinion_space(plan, panel);
    const std::size_t n = space.raw.size();
    const std::size_t p_count = plan.policies.size();
    const std::size_t dim = space.dimNames.size();
    if (n < 10 || dim < 2 || space.totalVariance <= 1e-12) return out;

    for (std::size_t comp = 0; comp < 2 && comp < space.pca.values.size(); ++comp) {
        out.svdVariance[comp] = space.pca.values[comp] / space.totalVariance;
        std::vector<std::size_t> idx(dim);
        std::iota(idx.begin(), idx.end(), std::size_t{0});
        std::ranges::stable_sort(idx, [&](std::size_t a, std::size_t b) {
            return std::abs(space.pca.vectors[comp][a]) > std::abs(space.pca.vectors[comp][b]);
        });
        for (std::size_t m = 0; m < std::min<std::size_t>(3, dim); ++m) out.svdTopAxes[comp].push_back(space.dimNames[idx[m]]);
    }

    const auto sel = select_factions(space, seed, 5, 7, 200);
    const int best_k = sel.k;
    out.silhouette = sel.silhouette;

    double total_weight = 0;
    for (double w : space.weights) total_weight += w;
    out.clusters.resize(static_cast<std::size_t>(best_k));
    std::vector<double> cluster_weight(static_cast<std::size_t>(best_k), 0.0);
    std::vector<std::vector<double>> seg_weight(static_cast<std::size_t>(best_k), std::vector<double>(plan.segments.size(), 0.0));
    for (int c = 0; c < best_k; ++c) {
        out.clusters[static_cast<std::size_t>(c)].id = c;
        out.clusters[static_cast<std::size_t>(c)].policyNet.assign(p_count, 0.0);
    }
    for (std::size_t i = 0; i < n; ++i) {
        const auto c = static_cast<std::size_t>(sel.labels[i]);
        const double w = space.weights[i];
        auto& cl = out.clusters[c];
        cl.count += 1;
        cluster_weight[c] += w;
        seg_weight[c][panel[i].segment] += w;
        for (std::size_t comp = 0; comp < 2 && comp < space.pca.vectors.size(); ++comp) {
            double coord = 0;
            for (std::size_t j = 0; j < dim; ++j) coord += (space.raw[i][j] - space.wmean[j]) * space.pca.vectors[comp][j];
            cl.projection[comp] += w * coord;
        }
        for (std::size_t p = 0; p < p_count; ++p) cl.policyNet[p] += w * side_of_likert(panel[i].answers[p].likert);
    }
    for (int c = 0; c < best_k; ++c) {
        const auto cu = static_cast<std::size_t>(c);
        auto& cl = out.clusters[cu];
        cl.share = total_weight > 0 ? cluster_weight[cu] / total_weight : 0.0;
        if (cluster_weight[cu] > 0) {
            cl.projection[0] /= cluster_weight[cu];
            cl.projection[1] /= cluster_weight[cu];
            for (double& v : cl.policyNet) v /= cluster_weight[cu];
        }
        cl.dominantSegment = static_cast<std::size_t>(
            std::ranges::max_element(seg_weight[cu]) - seg_weight[cu].begin());
    }
    std::ranges::stable_sort(out.clusters, [](const OpinionCluster& a, const OpinionCluster& b) { return a.share > b.share; });
    for (std::size_t i = 0; i < out.clusters.size(); ++i) out.clusters[i].id = static_cast<int>(i);
    return out;
}

} // namespace di::opinion_survey
