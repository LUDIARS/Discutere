// 回帰・普及・トレンドの部品が、答えの分かっているデータで正しい値を返すか。
#include <cmath>
#include <optional>
#include <vector>

#include "check.hpp"
#include "opinion_survey/calibration.hpp"
#include "opinion_survey/diffusion.hpp"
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

DI_TEST_MAIN()
