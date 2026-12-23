#include "opinion_survey/trend.hpp"

#include <algorithm>
#include <cmath>

namespace di::opinion_survey {

double quantile(std::vector<double> values, double q) {
    if (values.empty()) return 0;
    std::ranges::sort(values);
    const double at = std::clamp(q, 0.0, 1.0) * static_cast<double>(values.size() - 1);
    const auto lo = static_cast<std::size_t>(at);
    const auto hi = std::min(lo + 1, values.size() - 1);
    return values[lo] + (values[hi] - values[lo]) * (at - static_cast<double>(lo));
}

double median(std::vector<double> values) { return quantile(std::move(values), 0.5); }

double theil_sen(const std::vector<double>& values) {
    std::vector<double> slopes;
    for (std::size_t i = 0; i < values.size(); ++i)
        for (std::size_t j = i + 1; j < values.size(); ++j) slopes.push_back((values[j] - values[i]) / static_cast<double>(j - i));
    return median(std::move(slopes));
}

double kendall_trend(const std::vector<double>& values) {
    double s = 0, pairs = 0;
    for (std::size_t i = 0; i < values.size(); ++i)
        for (std::size_t j = i + 1; j < values.size(); ++j) {
            s += values[j] > values[i] ? 1 : values[j] < values[i] ? -1 : 0;
            pairs += 1;
        }
    return pairs > 0 ? s / pairs : 0;
}

std::string_view pattern_id(SupportPattern pattern) {
    switch (pattern) {
    case SupportPattern::tailwind: return "tailwind";
    case SupportPattern::costly: return "costly";
    case SupportPattern::niche: return "niche";
    case SupportPattern::front_only: return "front_only";
    case SupportPattern::majority_led: return "majority_led";
    case SupportPattern::polarized: return "polarized";
    case SupportPattern::headwind: return "headwind";
    case SupportPattern::mild: return "mild";
    case SupportPattern::undecided: return "undecided";
    }
    return "undecided";
}

std::string_view pattern_label(SupportPattern pattern) {
    switch (pattern) {
    case SupportPattern::tailwind: return "全体に追い風";
    case SupportPattern::costly: return "賛成が多いが、嫌う層がはっきりいる";
    case SupportPattern::niche: return "反対が多いが、望む層がはっきりいる";
    case SupportPattern::front_only: return "先に動く層だけが支持";
    case SupportPattern::majority_led: return "後から動く層が支持";
    case SupportPattern::polarized: return "賛否が割れる";
    case SupportPattern::headwind: return "全体に逆風";
    case SupportPattern::mild: return "はっきりした型なし";
    case SupportPattern::undecided: return "判定不能";
    }
    return "";
}

SupportPattern classify_support(const SupportShape& shape) {
    constexpr double kClear = 0.10;
    constexpr double kSlope = 0.05;
    if (shape.support >= 0.35 && shape.against >= 0.35) return SupportPattern::polarized;
    if (shape.signShare < SURE) return SupportPattern::undecided;
    if (shape.support > shape.against && shape.segmentAgainst) return SupportPattern::costly;
    if (shape.support < shape.against && shape.segmentFor) return SupportPattern::niche;
    const auto& net = shape.netByBand;
    if (std::ranges::all_of(net, [](double v) { return v >= kClear; })) return SupportPattern::tailwind;
    if (std::ranges::all_of(net, [](double v) { return v <= -kClear; })) return SupportPattern::headwind;
    const double slope = theil_sen({net.begin(), net.end()});
    if (net.front() >= kClear && net.back() <= 0 && slope <= -kSlope) return SupportPattern::front_only;
    if (net.back() >= kClear && net.front() <= 0 && slope >= kSlope) return SupportPattern::majority_led;
    return SupportPattern::mild;
}

} // namespace di::opinion_survey
