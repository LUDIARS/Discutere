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

struct KMeansFit {
    std::vector<int> labels;
    std::vector<std::vector<double>> centroids;
    double objective = -std::numeric_limits<double>::infinity();
    double minShare = 0;
    double minCentroidDist = 0;
};

/** 加重球面 k-means の 1 試行。 */
KMeansFit run_spherical_kmeans_once(const std::vector<std::vector<double>>& unit_vecs, const std::vector<double>& weights, int k,
                                    SurveyRng& rng) {
    const std::size_t n = unit_vecs.size();
    const std::size_t d = unit_vecs.front().size();
    std::vector<std::vector<double>> centroids;
    centroids.reserve(static_cast<std::size_t>(k));
    // k-means++ (重み付き cosine 距離 = 1 - dot)。
    centroids.push_back(unit_vecs[rng.index(n)]);
    std::vector<double> dist(n, 0.0);
    for (int c = 1; c < k; ++c) {
        double sum = 0;
        for (std::size_t i = 0; i < n; ++i) {
            double best_sim = -2.0;
            for (const auto& mu : centroids) best_sim = std::max(best_sim, dot(unit_vecs[i], mu));
            dist[i] = std::max(0.0, 1.0 - best_sim);
            dist[i] = weights[i] * dist[i] * dist[i];
            sum += dist[i];
        }
        if (sum <= 1e-12) {
            centroids.push_back(unit_vecs[rng.index(n)]);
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
            centroids.push_back(unit_vecs[chosen]);
        }
    }

    std::vector<int> labels(n, 0);
    for (int iter = 0; iter < 25; ++iter) {
        bool changed = false;
        for (std::size_t i = 0; i < n; ++i) {
            int best = 0;
            double best_sim = -2.0;
            for (int c = 0; c < k; ++c) {
                const double sim = dot(unit_vecs[i], centroids[static_cast<std::size_t>(c)]);
                if (sim > best_sim) {
                    best_sim = sim;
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
            for (std::size_t j = 0; j < d; ++j) next[c][j] += weights[i] * unit_vecs[i][j];
        }
        for (int c = 0; c < k; ++c) {
            const auto cu = static_cast<std::size_t>(c);
            if (wsum[cu] <= 1e-12 || norm(next[cu]) <= 1e-12) next[cu] = unit_vecs[rng.index(n)];
            else normalize_unit(next[cu]);
        }
        centroids = std::move(next);
        if (!changed) break;
    }

    KMeansFit fit;
    fit.labels = std::move(labels);
    fit.centroids = std::move(centroids);
    fit.objective = 0;
    std::vector<double> cw(static_cast<std::size_t>(k), 0.0);
    double total_w = 0;
    for (std::size_t i = 0; i < n; ++i) {
        const auto c = static_cast<std::size_t>(fit.labels[i]);
        fit.objective += weights[i] * dot(unit_vecs[i], fit.centroids[c]);
        cw[c] += weights[i];
        total_w += weights[i];
    }
    fit.minShare = total_w > 0 ? (*std::ranges::min_element(cw) / total_w) : 0.0;
    fit.minCentroidDist = 2.0;
    for (int a = 0; a < k; ++a)
        for (int b = a + 1; b < k; ++b)
            fit.minCentroidDist =
                std::min(fit.minCentroidDist, std::max(0.0, 1.0 - dot(fit.centroids[static_cast<std::size_t>(a)],
                                                                      fit.centroids[static_cast<std::size_t>(b)])));
    return fit;
}

KMeansFit run_spherical_kmeans(const std::vector<std::vector<double>>& unit_vecs, const std::vector<double>& weights, int k,
                               int restarts, SurveyRng& rng) {
    KMeansFit best;
    for (int r = 0; r < restarts; ++r) {
        auto cand = run_spherical_kmeans_once(unit_vecs, weights, k, rng);
        if (cand.objective > best.objective) best = std::move(cand);
    }
    return best;
}

/** 加重シルエット係数 (use_cosine=true ならコサイン距離、false ならユークリッド距離)。 */
double weighted_silhouette(const std::vector<std::vector<double>>& vecs, const std::vector<double>& weights,
                           const std::vector<int>& labels, int k, bool use_cosine, std::size_t max_sample = 200) {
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
            const double d = use_cosine ? std::max(0.0, 1.0 - dot(vecs[i], vecs[j])) : std::sqrt(sq_dist(vecs[i], vecs[j]));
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

/** 対称半正定値行列の Cholesky 分解 L (Sigma = L L^T)。単峰性多変量正規ヌル生成に使う。 */
std::vector<std::vector<double>> cholesky(const std::vector<std::vector<double>>& cov) {
    const std::size_t d = cov.size();
    std::vector<std::vector<double>> L(d, std::vector<double>(d, 0.0));
    for (std::size_t i = 0; i < d; ++i) {
        for (std::size_t j = 0; j <= i; ++j) {
            double sum = cov[i][j] + (i == j ? 1e-6 : 0.0);
            for (std::size_t k = 0; k < j; ++k) sum -= L[i][k] * L[j][k];
            if (i == j) L[i][j] = sum > 1e-12 ? std::sqrt(sum) : 0.0;
            else L[i][j] = L[j][j] > 1e-12 ? sum / L[j][j] : 0.0;
        }
    }
    return L;
}

struct OpinionSpace {
    std::vector<std::vector<double>> raw;
    std::vector<std::vector<double>> stdVecs;   // 加重標準化 (SVD 用)
    std::vector<std::vector<double>> rmsVecs;   // 原点 0 保持の RMS スケール (ユークリッド評価・ヌル比較用)
    std::vector<std::vector<double>> unitVecs;  // 原点 0 保持の単位球面ベクトル (球面 k-means 用)
    std::vector<double> weights;
    std::vector<std::string> dimNames;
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

    std::vector<double> wmean(dim, 0.0), wsd(dim, 0.0), wrms(dim, 0.0);
    for (std::size_t i = 0; i < n; ++i) {
        const double w = out.weights[i] / total_w;
        for (std::size_t j = 0; j < dim; ++j) {
            wmean[j] += w * out.raw[i][j];
            wrms[j] += w * out.raw[i][j] * out.raw[i][j];
        }
    }
    for (std::size_t j = 0; j < dim; ++j) wrms[j] = std::sqrt(std::max(0.0, wrms[j]));
    for (std::size_t i = 0; i < n; ++i) {
        const double w = out.weights[i] / total_w;
        for (std::size_t j = 0; j < dim; ++j) {
            const double d = out.raw[i][j] - wmean[j];
            wsd[j] += w * d * d;
        }
    }
    for (std::size_t j = 0; j < dim; ++j) wsd[j] = std::sqrt(std::max(0.0, wsd[j]));

    out.stdVecs.assign(n, std::vector<double>(dim, 0.0));
    out.rmsVecs.assign(n, std::vector<double>(dim, 0.0));
    out.unitVecs.assign(n, std::vector<double>(dim, 0.0));
    for (std::size_t i = 0; i < n; ++i) {
        for (std::size_t j = 0; j < dim; ++j) {
            out.stdVecs[i][j] = wsd[j] > 1e-12 ? (out.raw[i][j] - wmean[j]) / wsd[j] : 0.0;
            // 原点 0 (中立) を動かさずにスケールだけを揃えることで、「全員賛成の個人差」を反対極へ反転させない。
            out.rmsVecs[i][j] = wrms[j] > 1e-6 ? out.raw[i][j] / wrms[j] : 0.0;
        }
        out.unitVecs[i] = out.rmsVecs[i];
        normalize_unit(out.unitVecs[i]);
    }
    return out;
}

struct FactionSelection {
    int k = 1;
    double silhouette = 0;
    std::vector<int> labels;
};

/**
 * 球面 k-means で K = 2..k_max を探索し、単峰性多変量正規ヌル N(mu, Sigma) と比較して
 * 本当に派閥が割れているか (K >= 2) それとも単一集団か (K = 1) を判定する。
 */
FactionSelection select_factions(const OpinionSpace& space, std::uint64_t seed, int restarts, int null_trials,
                                 std::size_t max_eval_sample) {
    const std::size_t n = space.rmsVecs.size();
    const std::size_t dim = space.rmsVecs.empty() ? 0 : space.rmsVecs.front().size();
    FactionSelection none{1, 0.0, std::vector<int>(n, 0)};
    const int k_max = std::min(5, static_cast<int>(n / 20));
    if (n < 20 || dim < 2 || k_max < 2) return none;

    SurveyRng rng(seed ^ 0xC1A57E21ull);
    int best_k = 1;
    double best_cos_sil = -2.0;
    double best_euc_sil = -2.0;
    KMeansFit best_fit;
    for (int k = 2; k <= k_max; ++k) {
        const auto fit = run_spherical_kmeans(space.unitVecs, space.weights, k, restarts, rng);
        // 5% 未満の微小クラスタ切り出しや、同じ向きを強弱で割っただけの分割 (重心間距離 < 0.45) は除外する。
        if (fit.minShare < 0.05 || fit.minCentroidDist < 0.45) continue;
        const double cos_sil = weighted_silhouette(space.unitVecs, space.weights, fit.labels, k, true, max_eval_sample);
        if (cos_sil > best_cos_sil) {
            best_cos_sil = cos_sil;
            best_euc_sil = weighted_silhouette(space.rmsVecs, space.weights, fit.labels, k, false, max_eval_sample);
            best_k = k;
            best_fit = fit;
        }
    }
    // 球面シルエットが 0.45 未満なら派閥分裂とは言えない。
    if (best_k < 2 || best_cos_sil < 0.45) return none;

    // 同じ平均・共分散を持つ単峰性多変量正規分布 N(mu, Sigma) からヌル標本を作り、
    // 実データのユークリッドシルエットが単峰性ヌルの最大値を有意に上回るかを検証する。
    double total_w = 0;
    for (double w : space.weights) total_w += w;
    std::vector<double> mu(dim, 0.0);
    for (std::size_t i = 0; i < n; ++i) {
        const double w = space.weights[i] / total_w;
        for (std::size_t j = 0; j < dim; ++j) mu[j] += w * space.rmsVecs[i][j];
    }
    std::vector<std::vector<double>> cov(dim, std::vector<double>(dim, 0.0));
    for (std::size_t i = 0; i < n; ++i) {
        const double w = space.weights[i] / total_w;
        for (std::size_t a = 0; a < dim; ++a) {
            const double da = space.rmsVecs[i][a] - mu[a];
            for (std::size_t b = 0; b <= a; ++b) cov[a][b] += w * da * (space.rmsVecs[i][b] - mu[b]);
        }
    }
    for (std::size_t a = 0; a < dim; ++a)
        for (std::size_t b = a + 1; b < dim; ++b) cov[a][b] = cov[b][a];
    const auto L = cholesky(cov);

    const std::size_t null_n = std::min<std::size_t>(n, max_eval_sample);
    const std::vector<double> null_w(null_n, 1.0);
    double null_euc_max = -1.0;
    std::vector<double> eps(dim, 0.0);
    for (int t = 0; t < null_trials; ++t) {
        std::vector<std::vector<double>> null_rms(null_n, std::vector<double>(dim, 0.0));
        std::vector<std::vector<double>> null_unit(null_n, std::vector<double>(dim, 0.0));
        for (std::size_t i = 0; i < null_n; ++i) {
            for (std::size_t j = 0; j < dim; ++j) eps[j] = rng.normal();
            for (std::size_t a = 0; a < dim; ++a) {
                double v = mu[a];
                for (std::size_t b = 0; b <= a; ++b) v += L[a][b] * eps[b];
                null_rms[i][a] = v;
            }
            null_unit[i] = null_rms[i];
            normalize_unit(null_unit[i]);
        }
        const auto null_fit = run_spherical_kmeans(null_unit, null_w, best_k, 2, rng);
        const double null_euc = weighted_silhouette(null_rms, null_w, null_fit.labels, best_k, false, max_eval_sample);
        null_euc_max = std::max(null_euc_max, null_euc);
    }

    if (best_euc_sil < null_euc_max + 0.06) return none;
    return {best_k, best_cos_sil, std::move(best_fit.labels)};
}

/** べき乗法 + デフレーションによる上位 2 特異ベクトル (V) と特異値二乗 (加重 SVD)。 */
struct SvdTop2 {
    std::array<std::vector<double>, 2> v;
    std::array<double, 2> varianceRatio{};
};

SvdTop2 top2_svd(std::vector<std::vector<double>> rows, const std::vector<double>& weights) {
    SvdTop2 out;
    if (rows.empty() || rows.front().empty()) return out;
    const std::size_t n = rows.size();
    const std::size_t d = rows.front().size();
    double total_w = 0;
    for (double w : weights) total_w += std::max(0.0, w);
    if (total_w <= 1e-12) return out;
    for (std::size_t i = 0; i < n; ++i) {
        const double sw = std::sqrt(std::max(0.0, weights[i]) / total_w);
        for (double& x : rows[i]) x *= sw;
    }

    double total_energy = 0;
    for (const auto& r : rows) total_energy += dot(r, r);
    if (total_energy <= 1e-12) return out;

    for (std::size_t comp = 0; comp < 2 && comp < d; ++comp) {
        std::vector<double> v(d, 0.0);
        for (std::size_t j = 0; j < d; ++j) v[j] = 1.0 / std::sqrt(static_cast<double>(d)) + 0.01 * static_cast<double>((j + comp) % 7);
        normalize_unit(v);
        std::vector<double> u(n, 0.0);
        for (int iter = 0; iter < 40; ++iter) {
            for (std::size_t i = 0; i < n; ++i) u[i] = dot(rows[i], v);
            std::vector<double> next(d, 0.0);
            for (std::size_t i = 0; i < n; ++i)
                for (std::size_t j = 0; j < d; ++j) next[j] += u[i] * rows[i][j];
            if (norm(next) <= 1e-12) break;
            normalize_unit(next);
            v = std::move(next);
        }
        for (std::size_t i = 0; i < n; ++i) u[i] = dot(rows[i], v);
        const double sigma2 = dot(u, u);
        // 符号を決定的に固定 (最大絶対値要素を正にする)。
        std::size_t pivot = 0;
        for (std::size_t j = 1; j < d; ++j)
            if (std::abs(v[j]) > std::abs(v[pivot])) pivot = j;
        if (v[pivot] < 0) {
            for (double& x : v) x = -x;
            for (double& x : u) x = -x;
        }
        out.v[comp] = v;
        out.varianceRatio[comp] = sigma2 / total_energy;
        // デフレーション: rows -= u * v^T
        for (std::size_t i = 0; i < n; ++i)
            for (std::size_t j = 0; j < d; ++j) rows[i][j] -= u[i] * v[j];
    }
    return out;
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

    // 交互作用列が多いのでやや強めのリッジ (5.0) で多重共線性を抑え、クラスタ頑健 SE で多重比較補正を行う。
    const auto fit = fit_linear(x, y, cluster, 5.0, sw);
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
    if (space.rmsVecs.size() < 20) return 1;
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

    // 3. 回答者の多次元意見ベクトル → 加重 SVD 2D 射影 + 加重球面 k-means (K = 1..5、単峰正規ヌル比較付き)
    const auto space = build_opinion_space(plan, panel);
    const std::size_t n = space.rmsVecs.size();
    const std::size_t p_count = plan.policies.size();
    const std::size_t dim = space.dimNames.size();
    if (n < 10 || dim < 2) return out;

    const auto svd = top2_svd(space.stdVecs, space.weights);
    out.svdVariance = svd.varianceRatio;
    for (std::size_t comp = 0; comp < 2; ++comp) {
        if (svd.v[comp].empty()) continue;
        std::vector<std::size_t> idx(dim);
        std::iota(idx.begin(), idx.end(), std::size_t{0});
        std::ranges::stable_sort(idx, [&](std::size_t a, std::size_t b) {
            return std::abs(svd.v[comp][a]) > std::abs(svd.v[comp][b]);
        });
        for (std::size_t m = 0; m < std::min<std::size_t>(3, dim); ++m) out.svdTopAxes[comp].push_back(space.dimNames[idx[m]]);
    }

    const auto sel = select_factions(space, seed, 5, 5, 200);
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
        for (std::size_t comp = 0; comp < 2; ++comp)
            if (!svd.v[comp].empty()) cl.projection[comp] += w * dot(space.stdVecs[i], svd.v[comp]);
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
