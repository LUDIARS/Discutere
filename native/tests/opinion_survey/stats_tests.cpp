// 回帰・普及・トレンドの部品が、答えの分かっているデータで正しい値を返すか。
#include <cmath>
#include <optional>
#include <vector>

#include "check.hpp"
#include "opinion_survey/calibration.hpp"
#include "opinion_survey/diffusion.hpp"
#include "opinion_survey/lean.hpp"
#include "opinion_survey/multidim.hpp"
#include "opinion_survey/regression.hpp"
#include "opinion_survey/rng.hpp"
#include "opinion_survey/trend.hpp"

using namespace di::opinion_survey;

namespace {

bool near(double a, double b, double tolerance) { return std::abs(a - b) <= tolerance; }

/** 真の係数 (-0.5, 1.2, -0.8, 0) のロジスティックモデルから作る。Di の回答モデルは使わない。 */
struct Sample {
    Matrix x;
    std::vector<double> y;
    std::vector<int> cluster;
};
Sample logistic_sample(int people, int per_person, std::uint64_t seed) {
    const std::vector<double> truth{-0.5, 1.2, -0.8, 0.0};
    SurveyRng rng(seed);
    Sample s;
    s.x = Matrix(static_cast<std::size_t>(people * per_person), truth.size());
    std::size_t row = 0;
    for (int i = 0; i < people; ++i)
        for (int k = 0; k < per_person; ++k, ++row) {
            s.x.at(row, 0) = 1;
            double z = truth[0];
            for (std::size_t c = 1; c < truth.size(); ++c) {
                s.x.at(row, c) = rng.uniform(-1, 1);
                z += truth[c] * s.x.at(row, c);
            }
            s.y.push_back(rng.unit() < 1 / (1 + std::exp(-z)) ? 1 : 0);
            s.cluster.push_back(i);
        }
    return s;
}

std::vector<std::optional<double>> repeat(std::initializer_list<std::pair<std::optional<double>, int>> parts) {
    std::vector<std::optional<double>> out;
    for (const auto& [value, count] : parts) out.insert(out.end(), static_cast<std::size_t>(count), value);
    return out;
}

} // namespace

TEST_CASE("logistic regression recovers the coefficients that made the data") {
    const auto s = logistic_sample(4000, 2, 11);
    const auto fit = fit_logistic(s.x, s.y, s.cluster);
    CHECK(fit.converged);
    const std::vector<double> truth{-0.5, 1.2, -0.8, 0.0};
    for (std::size_t c = 0; c < truth.size(); ++c) CHECK(near(fit.beta[c], truth[c], 3.5 * fit.se[c]));
    CHECK(fit.se[1] > 0.02 && fit.se[1] < 0.08);
    CHECK(fit.ame[1] > 0 && fit.ame[2] < 0);
}

TEST_CASE("95% intervals of the logistic fit cover the truth about 95% of the time") {
    int covered = 0;
    constexpr int kRuns = 200;
    for (int i = 0; i < kRuns; ++i) {
        const auto s = logistic_sample(300, 2, 1000 + static_cast<std::uint64_t>(i));
        const auto fit = fit_logistic(s.x, s.y, s.cluster);
        if (fit.converged && near(fit.beta[1], 1.2, 1.96 * fit.se[1])) ++covered;
    }
    CHECK(covered >= 180 && covered <= 199);
}

TEST_CASE("asking the same person the same thing again does not narrow the error") {
    const auto once = logistic_sample(500, 1, 3);
    Sample many;
    many.x = Matrix(once.x.rows * 10, once.x.cols);
    for (std::size_t r = 0; r < many.x.rows; ++r) {
        const auto from = r % once.x.rows;
        for (std::size_t c = 0; c < once.x.cols; ++c) many.x.at(r, c) = once.x.at(from, c);
        many.y.push_back(once.y[from]);
        many.cluster.push_back(once.cluster[from]);
    }
    const auto a = fit_logistic(once.x, once.y, once.cluster, 0.0);
    const auto b = fit_logistic(many.x, many.y, many.cluster, 0.0);
    CHECK(near(a.beta[1], b.beta[1], 1e-6));
    CHECK(near(a.se[1], b.se[1], 1e-6));
}

TEST_CASE("perfectly separated answers stay finite") {
    Matrix x(40, 2);
    std::vector<double> y;
    std::vector<int> cluster;
    for (std::size_t r = 0; r < 40; ++r) {
        x.at(r, 0) = 1;
        x.at(r, 1) = r < 20 ? -1 : 1;
        y.push_back(r < 20 ? 0 : 1);
        cluster.push_back(static_cast<int>(r));
    }
    const auto fit = fit_logistic(x, y, cluster);
    CHECK(fit.converged);
    CHECK(std::isfinite(fit.beta[1]) && fit.beta[1] > 0 && fit.beta[1] < 10);
}

TEST_CASE("a column that never moves does not break the fit") {
    auto s = logistic_sample(200, 2, 5);
    for (std::size_t r = 0; r < s.x.rows; ++r) s.x.at(r, 3) = 0;
    const auto fit = fit_logistic(s.x, s.y, s.cluster);
    CHECK(fit.converged);
    CHECK(near(fit.beta[3], 0, 1e-9));
}

TEST_CASE("least squares reproduces an exact line") {
    Matrix x(10, 2);
    std::vector<double> y;
    std::vector<int> cluster;
    for (std::size_t r = 0; r < 10; ++r) {
        x.at(r, 0) = 1;
        x.at(r, 1) = static_cast<double>(r);
        y.push_back(2 + 3 * static_cast<double>(r));
        cluster.push_back(static_cast<int>(r));
    }
    const auto fit = fit_linear(x, y, cluster, 0.0);
    CHECK(near(fit.beta[0], 2, 1e-6) && near(fit.beta[1], 3, 1e-6) && near(fit.r2, 1, 1e-9));
    CHECK_THROWS(fit_linear(x, {1.0}, cluster));
}

TEST_CASE("textbook thresholds give the textbook proportions and no chasm") {
    std::vector<std::optional<double>> thresholds;
    for (int i = 0; i < 1000; ++i) thresholds.push_back(i * 0.001 * 0.98);
    const auto d = analyze_diffusion(thresholds);
    CHECK(d.textbookGap && *d.textbookGap < 0.03);
    CHECK(d.shape == DiffusionShape::smooth);
    CHECK(near(d.reach, 1, 1e-9));
    CHECK(!d.tipping);
}

TEST_CASE("an empty middle makes a chasm and gives the push it needs") {
    // 12% は先に使い、残りの 78% は 3 割が使うまで動かない。10% は使わない。
    const auto d = analyze_diffusion(repeat({{0.0, 5}, {0.05, 7}, {0.30, 40}, {0.45, 38}, {std::nullopt, 10}}));
    CHECK(d.shape == DiffusionShape::chasm);
    CHECK(near(d.reach, 0.12, 1e-9));
    CHECK(near(d.ceiling, 0.90, 1e-9));
    CHECK(d.tipping && near(*d.tipping, 0.30, 1e-9));
    CHECK(near(d.groups[5], 0.10, 1e-9));
}

TEST_CASE("the same averages without the gap spread all the way") {
    const auto d = analyze_diffusion(repeat({{0.0, 12}, {0.10, 20}, {0.25, 28}, {0.45, 30}, {std::nullopt, 10}}));
    CHECK(d.shape == DiffusionShape::smooth);
    CHECK(near(d.reach, 0.90, 1e-9));
}

TEST_CASE("diffusion names the other shapes and rejects no answers") {
    CHECK(analyze_diffusion(repeat({{0.2, 60}, {std::nullopt, 40}})).shape == DiffusionShape::no_start);
    CHECK(analyze_diffusion(repeat({{0.0, 45}, {0.6, 45}, {std::nullopt, 10}})).shape == DiffusionShape::smooth ||
          analyze_diffusion(repeat({{0.0, 45}, {0.6, 45}, {std::nullopt, 10}})).shape == DiffusionShape::late_stall);
    CHECK(analyze_diffusion(repeat({{0.0, 45}, {0.6, 45}, {std::nullopt, 10}})).shape == DiffusionShape::late_stall);
    CHECK(analyze_diffusion(repeat({{0.0, 5}, {std::nullopt, 95}})).shape == DiffusionShape::limited);
    const auto nobody = analyze_diffusion(repeat({{std::nullopt, 10}}));
    CHECK(nobody.shape == DiffusionShape::limited);
    CHECK(!nobody.textbookGap);
    CHECK_THROWS(analyze_diffusion({}));
}

TEST_CASE("trend slope ignores one outlier") {
    CHECK(near(theil_sen({1, 2, 3, 100, 5}), 1, 1e-9));
    CHECK(near(kendall_trend({1, 2, 3, 4}), 1, 1e-9));
    CHECK(near(kendall_trend({4, 3, 2, 1}), -1, 1e-9));
    CHECK(near(theil_sen({5}), 0, 1e-9));
    CHECK(near(quantile({1, 2, 3, 4}, 0.5), 2.5, 1e-9));
}

TEST_CASE("support patterns") {
    CHECK(classify_support({{0.4, 0.4, 0.3, 0.3, 0.2}, 0.6, 0.2, false, false, 1}) == SupportPattern::tailwind);
    CHECK(classify_support({{0.4, 0.2, 0.0, -0.1, -0.2}, 0.45, 0.3, false, false, 1}) == SupportPattern::front_only);
    CHECK(classify_support({{-0.2, 0.0, 0.1, 0.2, 0.3}, 0.45, 0.3, false, false, 1}) == SupportPattern::majority_led);
    CHECK(classify_support({{0.1, 0, 0, 0, -0.1}, 0.45, 0.42, false, false, 0.5}) == SupportPattern::polarized);
    CHECK(classify_support({{-0.4, -0.4, -0.3, -0.3, -0.2}, 0.2, 0.6, false, false, 1}) == SupportPattern::headwind);
    CHECK(classify_support({{0.4, 0.4, 0.3, 0.3, 0.2}, 0.5, 0.2, false, false, 0.8}) == SupportPattern::undecided);
    CHECK(classify_support({{-0.4, -0.4, -0.3, -0.3, -0.2}, 0.2, 0.6, true, true, 1}) == SupportPattern::niche);
    CHECK(classify_support({{0.4, 0.4, 0.3, 0.3, 0.2}, 0.6, 0.2, true, true, 1}) == SupportPattern::costly);
}

TEST_CASE("holdout split is stable and close to half") {
    int holdout = 0;
    for (int i = 0; i < 2000; ++i) {
        const auto text = "感想 " + std::to_string(i);
        CHECK_EQ(is_holdout_voice(text), is_holdout_voice(text));
        holdout += is_holdout_voice(text) ? 1 : 0;
    }
    CHECK(holdout > 900 && holdout < 1100);
}

TEST_CASE("reality check needs enough voices and a clear side") {
    const auto tags = [](int low, int high) {
        std::vector<ImpressionTag> out;
        for (int i = 0; i < low; ++i) out.push_back({0, 0, -1, 0});
        for (int i = 0; i < high; ++i) out.push_back({0, 0, 1, 0});
        return out;
    };
    CHECK(check_axis(tags(1, 8), 0, 0.9).status == RealityStatus::unchecked);
    CHECK(check_axis(tags(2, 18), 0, 0.9).status == RealityStatus::match);
    CHECK(check_axis(tags(2, 18), 0, 0.2).status == RealityStatus::mismatch);
    // 感想が割れている、または擬似回答が五分五分なら「合っている」とは言わない。
    CHECK(check_axis(tags(10, 10), 0, 0.95).status == RealityStatus::unclear);
    CHECK(check_axis(tags(0, 10), 0, 0.52).status == RealityStatus::unclear);
    CHECK(check_axis(tags(10, 6), 0, 0.55).status == RealityStatus::unclear);
    CHECK(check_axis(tags(2, 18), 1, 0.9).status == RealityStatus::unchecked);
}

TEST_CASE("finite-difference AME stays bounded in [-1, 1] even for strong slopes") {
    SurveyRng rng(77);
    Matrix x(600, 2);
    std::vector<double> y;
    std::vector<int> cluster;
    for (std::size_t r = 0; r < 600; ++r) {
        x.at(r, 0) = 1.0;
        const double v = rng.uniform(-1.0, 1.0);
        x.at(r, 1) = v;
        const double p = 1.0 / (1.0 + std::exp(-6.0 * v));
        y.push_back(rng.unit() < p ? 1.0 : 0.0);
        cluster.push_back(static_cast<int>(r));
    }
    const auto fit = fit_logistic(x, y, cluster);
    CHECK(fit.converged);
    CHECK(fit.beta[1] > 4.0);
    // 瞬時微分 (beta * 0.25) なら 1.0 を超えるが、有限差分 AME は必ず [-1, 1] に収まる。
    CHECK(fit.ame[1] > 0.3 && fit.ame[1] <= 1.0);
}

TEST_CASE("weighted regression matches duplicated rows and weighted diffusion reflects market shares") {
    const auto base = logistic_sample(100, 1, 19);
    std::vector<double> weights(100, 1.0);
    for (std::size_t i = 0; i < 50; ++i) weights[i] = 3.0;

    // 前半 50 行を 3 倍に複製した行列と比較する。
    Matrix dup_x(200, base.x.cols);
    std::vector<double> dup_y;
    std::vector<int> dup_cluster;
    std::size_t row = 0;
    for (std::size_t i = 0; i < 100; ++i) {
        const int copies = i < 50 ? 3 : 1;
        for (int k = 0; k < copies; ++k, ++row) {
            for (std::size_t c = 0; c < base.x.cols; ++c) dup_x.at(row, c) = base.x.at(i, c);
            dup_y.push_back(base.y[i]);
            dup_cluster.push_back(static_cast<int>(row));
        }
    }
    const auto w_log = fit_logistic(base.x, base.y, base.cluster, 0.0, weights);
    const auto d_log = fit_logistic(dup_x, dup_y, dup_cluster, 0.0);
    CHECK(w_log.converged && d_log.converged);
    for (std::size_t c = 0; c < base.x.cols; ++c) CHECK(near(w_log.beta[c], d_log.beta[c], 1e-4));

    const auto w_lin = fit_linear(base.x, base.y, base.cluster, 0.0, weights);
    const auto d_lin = fit_linear(dup_x, dup_y, dup_cluster, 0.0);
    CHECK(w_lin.converged && d_lin.converged);
    for (std::size_t c = 0; c < base.x.cols; ++c) CHECK(near(w_lin.beta[c], d_lin.beta[c], 1e-5));

    // 均等標本 (10 人 + 10 人) に 90% : 10% の市場重みを掛けた普及率。
    std::vector<std::optional<double>> th;
    std::vector<double> dw;
    for (int i = 0; i < 10; ++i) { th.push_back(0.0); dw.push_back(1.8); }
    for (int i = 0; i < 10; ++i) { th.push_back(std::nullopt); dw.push_back(0.2); }
    const auto diff = analyze_diffusion(th, dw);
    CHECK(near(diff.reach, 0.9, 1e-9));
    CHECK(near(diff.groups[5], 0.1, 1e-9));
}

TEST_CASE("PLS regression separates collinear signal columns from noise via VIP") {
    SurveyRng rng(123);
    Matrix x(240, 4);
    std::vector<double> y(240, 0.0);
    for (std::size_t r = 0; r < 240; ++r) {
        const double latent = rng.normal();
        x.at(r, 0) = latent + 0.15 * rng.normal();
        x.at(r, 1) = 0.9 * latent + 0.15 * rng.normal();  // 強い多重共線性
        x.at(r, 2) = rng.normal();                       // ノイズ
        x.at(r, 3) = rng.normal();                       // ノイズ
        y[r] = 2.0 * x.at(r, 0) + 1.5 * x.at(r, 1) + 0.3 * rng.normal();
    }
    const auto pls = fit_pls(x, y, {}, 3);
    CHECK(pls.components >= 1);
    CHECK(pls.yVariance[0] > 0.6);
    CHECK(pls.vip[0] > 1.0 && pls.vip[1] > 1.0);
    CHECK(pls.vip[2] < 0.7 && pls.vip[3] < 0.7);
}

TEST_CASE("PLS beta with multiple components matches exact W(P^T W)^-1 q prediction") {
    SurveyRng rng(456);
    const std::size_t n = 300;
    Matrix x(n, 3);
    std::vector<double> y(n, 0.0);
    for (std::size_t r = 0; r < n; ++r) {
        const double z1 = rng.normal();
        const double z2 = rng.normal();
        const double z3 = rng.normal();
        x.at(r, 0) = z1 + 0.5 * z2 + 0.1 * z3;
        x.at(r, 1) = 0.6 * z1 - 0.8 * z2 + 0.2 * z3;
        x.at(r, 2) = -0.3 * z1 + 0.9 * z2 + 0.5 * z3;
        y[r] = 1.5 * x.at(r, 0) - 2.0 * x.at(r, 1) + 0.8 * x.at(r, 2);
    }
    const auto pls = fit_pls(x, y, {}, 3);
    CHECK_EQ(pls.components, 3);
    // 標準化 X に対する beta で y の標準化値を高精度に再現できること。
    std::vector<double> xm(3, 0.0), xs(3, 0.0);
    double ym = 0, ys = 0;
    for (std::size_t r = 0; r < n; ++r) {
        ym += y[r];
        for (std::size_t c = 0; c < 3; ++c) xm[c] += x.at(r, c);
    }
    ym /= static_cast<double>(n);
    for (std::size_t c = 0; c < 3; ++c) xm[c] /= static_cast<double>(n);
    for (std::size_t r = 0; r < n; ++r) {
        ys += (y[r] - ym) * (y[r] - ym);
        for (std::size_t c = 0; c < 3; ++c) xs[c] += (x.at(r, c) - xm[c]) * (x.at(r, c) - xm[c]);
    }
    ys = std::sqrt(ys / static_cast<double>(n));
    for (std::size_t c = 0; c < 3; ++c) xs[c] = std::sqrt(xs[c] / static_cast<double>(n));
    double mse = 0;
    for (std::size_t r = 0; r < n; ++r) {
        double pred = 0;
        for (std::size_t c = 0; c < 3; ++c) pred += pls.beta[c] * (x.at(r, c) - xm[c]) / xs[c];
        const double actual = (y[r] - ym) / ys;
        mse += (pred - actual) * (pred - actual);
    }
    mse /= static_cast<double>(n);
    CHECK(mse < 1e-6);
}

TEST_CASE("classify_support requires consistent band slope for front_only and majority_led") {
    // 傾きがフラットまたは逆向きの帯は front_only / majority_led に誤分類しない。
    CHECK(classify_support({{0.25, 0.25, 0.25, 0.25, 0.25}, 0.55, 0.30, false, false, 1.0}) == SupportPattern::tailwind);
    CHECK(classify_support({{0.3, -0.2, 0.2, -0.2, 0.3}, 0.45, 0.30, false, false, 1.0}) != SupportPattern::front_only);
    CHECK(classify_support({{0.3, -0.2, 0.2, -0.2, 0.3}, 0.45, 0.30, false, false, 1.0}) != SupportPattern::majority_led);
}

TEST_CASE("a lean needs 20 points, and only 40 rules out the other side") {
    const auto is = [](double support, double against, Lean lean, bool opposite) {
        const auto r = read_lean(support, against);
        return r.lean == lean && r.oppositePossible == opposite;
    };
    CHECK(is(0.60, 0.20, Lean::support, false));
    CHECK(is(0.59, 0.20, Lean::support, true));
    CHECK(is(0.60, 0.40, Lean::support, true));  // 0.6 - 0.4 は 0.2 より僅かに小さい端数になる
    CHECK(is(0.49, 0.30, Lean::unclear, true));
    CHECK(is(0.33, 0.33, Lean::unclear, true));
    CHECK(is(0.40, 0.60, Lean::against, true));
    CHECK(is(0.20, 0.59, Lean::against, true));
    CHECK(is(0.20, 0.60, Lean::against, false));
    // どれだけ大きく見積もっても、幅に「はっきりしない」は残る。
    CHECK(lean_range_label(read_lean(1, 0)) == "はっきりしない〜賛成寄り");
    CHECK(lean_range_label(read_lean(0, 1)) == "反対寄り〜はっきりしない");
    CHECK(lean_range_label(read_lean(0.55, 0.25)) == "反対寄り〜賛成寄り (逆もありうる)");
}

DI_TEST_MAIN()
