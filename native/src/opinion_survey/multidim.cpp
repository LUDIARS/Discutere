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

int side_of_likert(int likert) { return likert >= 4 ? 1 : likert <= 2 ? -1 : 0; }

/** 球面 k-means の 1 試行。割り当てラベルを返す。 */
std::vector<int> run_spherical_kmeans(const std::vector<std::vector<double>>& unit_vecs, int k, SurveyRng& rng) {
    const std::size_t n = unit_vecs.size();
    const std::size_t d = unit_vecs.front().size();
    std::vector<std::vector<double>> centroids;
    centroids.reserve(static_cast<std::size_t>(k));
    // k-means++ (cosine 距離 = 1 - dot)。
    centroids.push_back(unit_vecs[rng.index(n)]);
    std::vector<double> dist(n, 0.0);
    for (int c = 1; c < k; ++c) {
        double sum = 0;
        for (std::size_t i = 0; i < n; ++i) {
            double best_sim = -2.0;
            for (const auto& mu : centroids) best_sim = std::max(best_sim, dot(unit_vecs[i], mu));
            dist[i] = std::max(0.0, 1.0 - best_sim);
            dist[i] *= dist[i];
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
        std::vector<int> counts(static_cast<std::size_t>(k), 0);
        for (std::size_t i = 0; i < n; ++i) {
            const auto c = static_cast<std::size_t>(labels[i]);
            counts[c] += 1;
            for (std::size_t j = 0; j < d; ++j) next[c][j] += unit_vecs[i][j];
        }
        for (int c = 0; c < k; ++c) {
            const auto cu = static_cast<std::size_t>(c);
            if (counts[cu] == 0) next[cu] = unit_vecs[rng.index(n)];
            else normalize_unit(next[cu]);
        }
        centroids = std::move(next);
        if (!changed) break;
    }
    return labels;
}

/** コサイン距離ベースの平均シルエット係数 (計算量抑制のため等間隔最大 240 件で評価)。 */
double cosine_silhouette(const std::vector<std::vector<double>>& unit_vecs, const std::vector<int>& labels, int k) {
    const std::size_t n = unit_vecs.size();
    if (n < 4 || k < 2) return -1.0;
    const std::size_t step = std::max<std::size_t>(1, n / 240);
    std::vector<std::size_t> sample;
    for (std::size_t i = 0; i < n; i += step) sample.push_back(i);
    double total = 0;
    std::size_t counted = 0;
    for (const std::size_t i : sample) {
        const int ci = labels[i];
        std::vector<double> sum(static_cast<std::size_t>(k), 0.0);
        std::vector<int> cnt(static_cast<std::size_t>(k), 0);
        for (const std::size_t j : sample) {
            if (i == j) continue;
            const auto cj = static_cast<std::size_t>(labels[j]);
            sum[cj] += std::max(0.0, 1.0 - dot(unit_vecs[i], unit_vecs[j]));
            cnt[cj] += 1;
        }
        const auto ciu = static_cast<std::size_t>(ci);
        if (cnt[ciu] == 0) continue;
        const double a = sum[ciu] / static_cast<double>(cnt[ciu]);
        double b = std::numeric_limits<double>::infinity();
        for (int c = 0; c < k; ++c) {
            const auto cu = static_cast<std::size_t>(c);
            if (c == ci || cnt[cu] == 0) continue;
            b = std::min(b, sum[cu] / static_cast<double>(cnt[cu]));
        }
        if (!std::isfinite(b)) continue;
        const double denom = std::max(a, b);
        total += denom > 1e-12 ? (b - a) / denom : 0.0;
        ++counted;
    }
    return counted > 0 ? total / static_cast<double>(counted) : -1.0;
}

/** べき乗法 + デフレーションによる上位 2 特異ベクトル (V) と特異値二乗。 */
struct SvdTop2 {
    std::array<std::vector<double>, 2> v;
    std::array<double, 2> varianceRatio{};
};

SvdTop2 top2_svd(std::vector<std::vector<double>> rows) {
    SvdTop2 out;
    if (rows.empty() || rows.front().empty()) return out;
    const std::size_t n = rows.size();
    const std::size_t d = rows.front().size();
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

    // 標準化 X に対する近似回帰係数 beta = sum_h q_h * w_h (直交潜在空間上の一次寄与)
    out.beta.assign(p, 0.0);
    for (std::size_t h = 0; h < Q_load.size(); ++h)
        for (std::size_t j = 0; j < p; ++j) out.beta[j] += Q_load[h] * W[h][j];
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

    // 交互作用列が多いのでやや強めのリッジ (5.0) で多重共線性を抑える。
    const auto fit = fit_linear(x, y, cluster, 5.0, sw);
    if (!fit.converged) return {};
    std::vector<InteractionEntry> out;
    out.reserve(traits * axes);
    for (std::size_t t = 0; t < traits; ++t) {
        for (std::size_t a = 0; a < axes; ++a) {
            const double effect = fit.beta[1 + axes + traits + t * axes + a];
            out.push_back({t, a, std::string(RESPONDENT_AXES[t].id), plan.axes[a].id, effect});
        }
    }
    std::ranges::stable_sort(out, [](const InteractionEntry& a, const InteractionEntry& b) {
        return std::abs(a.effect) > std::abs(b.effect);
    });
    return out;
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

    // 3. 回答者の多次元意見ベクトル (各施策の効用 + 各軸の好み) → 標準化 → 球面 k-means + SVD 2D 射影
    const std::size_t n = panel.size();
    const std::size_t p_count = plan.policies.size();
    const std::size_t dim = p_count + axes;
    if (n < 10 || dim < 2) return out;

    std::vector<std::string> dim_names;
    for (const auto& pol : plan.policies) dim_names.push_back("policy:" + pol.id);
    for (const auto& ax : plan.axes) dim_names.push_back("pref:" + ax.id);

    std::vector<std::vector<double>> raw(n, std::vector<double>(dim, 0.0));
    std::vector<double> mean(dim, 0.0), sd(dim, 0.0);
    for (std::size_t i = 0; i < n; ++i) {
        for (std::size_t p = 0; p < p_count; ++p) raw[i][p] = panel[i].answers[p].utility;
        for (std::size_t a = 0; a < axes; ++a) raw[i][p_count + a] = panel[i].preference[a];
        for (std::size_t j = 0; j < dim; ++j) mean[j] += raw[i][j];
    }
    for (std::size_t j = 0; j < dim; ++j) mean[j] /= static_cast<double>(n);
    for (std::size_t i = 0; i < n; ++i)
        for (std::size_t j = 0; j < dim; ++j) {
            const double d = raw[i][j] - mean[j];
            sd[j] += d * d;
        }
    for (std::size_t j = 0; j < dim; ++j) sd[j] = std::sqrt(std::max(0.0, sd[j] / static_cast<double>(n)));

    std::vector<std::vector<double>> std_vecs(n, std::vector<double>(dim, 0.0));
    std::vector<std::vector<double>> unit_vecs(n, std::vector<double>(dim, 0.0));
    for (std::size_t i = 0; i < n; ++i) {
        for (std::size_t j = 0; j < dim; ++j) std_vecs[i][j] = sd[j] > 1e-12 ? (raw[i][j] - mean[j]) / sd[j] : 0.0;
        unit_vecs[i] = std_vecs[i];
        normalize_unit(unit_vecs[i]);
    }

    // SVD 上位 2 主成分
    const auto svd = top2_svd(std_vecs);
    out.svdVariance = svd.varianceRatio;
    for (std::size_t comp = 0; comp < 2; ++comp) {
        if (svd.v[comp].empty()) continue;
        std::vector<std::size_t> idx(dim);
        std::iota(idx.begin(), idx.end(), std::size_t{0});
        std::ranges::stable_sort(idx, [&](std::size_t a, std::size_t b) {
            return std::abs(svd.v[comp][a]) > std::abs(svd.v[comp][b]);
        });
        for (std::size_t m = 0; m < std::min<std::size_t>(3, dim); ++m) out.svdTopAxes[comp].push_back(dim_names[idx[m]]);
    }

    // 球面 k-means で K = 2..5 からシルエット係数最大の K を選ぶ
    const int k_max = std::min(5, static_cast<int>(n / 20));
    if (k_max < 2) return out;
    SurveyRng rng(seed ^ 0xC1A57E21ull);
    int best_k = 2;
    double best_sil = -2.0;
    std::vector<int> best_labels;
    for (int k = 2; k <= k_max; ++k) {
        const auto labels = run_spherical_kmeans(unit_vecs, k, rng);
        const double sil = cosine_silhouette(unit_vecs, labels, k);
        if (sil > best_sil) {
            best_sil = sil;
            best_k = k;
            best_labels = labels;
        }
    }
    out.silhouette = best_sil;

    double total_weight = 0;
    for (const auto& r : panel) total_weight += r.sampleWeight;
    out.clusters.resize(static_cast<std::size_t>(best_k));
    std::vector<double> cluster_weight(static_cast<std::size_t>(best_k), 0.0);
    std::vector<std::vector<double>> seg_weight(static_cast<std::size_t>(best_k), std::vector<double>(plan.segments.size(), 0.0));
    for (int c = 0; c < best_k; ++c) {
        out.clusters[static_cast<std::size_t>(c)].id = c;
        out.clusters[static_cast<std::size_t>(c)].policyNet.assign(p_count, 0.0);
    }
    for (std::size_t i = 0; i < n; ++i) {
        const auto c = static_cast<std::size_t>(best_labels[i]);
        const double w = panel[i].sampleWeight;
        auto& cl = out.clusters[c];
        cl.count += 1;
        cluster_weight[c] += w;
        seg_weight[c][panel[i].segment] += w;
        for (std::size_t comp = 0; comp < 2; ++comp)
            if (!svd.v[comp].empty()) cl.projection[comp] += w * dot(std_vecs[i], svd.v[comp]);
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
