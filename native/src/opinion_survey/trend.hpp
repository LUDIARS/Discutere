#pragma once
// トレンド分析の部品 (spec §7)。並び (先に動く層 → 最後に動く層、または月の順) に対する傾きを見る。
#include <array>
#include <string_view>
#include <vector>

namespace di::opinion_survey {

/** Theil-Sen の傾き: すべての 2 点の傾きの中央値。外れ値に引っ張られない。2 点未満は 0。 */
double theil_sen(const std::vector<double>& values);

/** Mann-Kendall の S を -1..1 に揃えた値 (1 = 単調に上がる)。2 点未満は 0。 */
double kendall_trend(const std::vector<double>& values);

double median(std::vector<double> values);
/** q は 0..1。線形補間。空なら 0。 */
double quantile(std::vector<double> values, double q);

inline constexpr std::size_t BANDS = 5;

enum class SupportPattern { tailwind, costly, niche, front_only, majority_led, polarized, headwind, mild, undecided };
std::string_view pattern_id(SupportPattern pattern);
std::string_view pattern_label(SupportPattern pattern);

struct SupportShape {
    /** 先に動く層 → 最後に動く層の、賛成 - 反対 (-1..1)。 */
    std::array<double, BANDS> netByBand{};
    double support = 0;
    double against = 0;
    /** はっきり賛成 / 反対に傾いた層があるか。 */
    bool segmentFor = false;
    bool segmentAgainst = false;
    /** 前提を揺らしたとき、賛成 - 反対 の符号が中央値と同じだった割合。 */
    double signShare = 0;
};

/** これ以上そろっていれば結論とみなす割合。 */
inline constexpr double SURE = 0.9;

SupportPattern classify_support(const SupportShape& shape);

} // namespace di::opinion_survey
