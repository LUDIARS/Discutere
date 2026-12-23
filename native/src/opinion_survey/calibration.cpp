#include "opinion_survey/calibration.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace di::opinion_survey {

bool is_holdout_voice(std::string_view content) {
    std::uint64_t hash = 14695981039346656037ull;  // FNV-1a
    for (const char c : content) {
        hash ^= static_cast<unsigned char>(c);
        hash *= 1099511628211ull;
    }
    hash ^= hash >> 32;
    return (hash & 1) != 0;
}

std::string_view reality_id(RealityStatus status) {
    switch (status) {
    case RealityStatus::match: return "match";
    case RealityStatus::mismatch: return "mismatch";
    case RealityStatus::unclear: return "unclear";
    case RealityStatus::unchecked: return "unchecked";
    }
    return "unchecked";
}

std::string_view reality_label(RealityStatus status) {
    switch (status) {
    case RealityStatus::match: return "実際の感想と同じ向き";
    case RealityStatus::mismatch: return "実際の感想と逆";
    case RealityStatus::unclear: return "五分五分で決められない";
    case RealityStatus::unchecked: return "実際の感想で未確認";
    }
    return "";
}

void wilson(int hits, int n, double& lo, double& hi) {
    lo = 0;
    hi = 1;
    if (n <= 0) return;
    constexpr double z = 1.6448536269514722;
    const double count = n;
    const double p = hits / count;
    const double denominator = 1 + z * z / count;
    const double center = (p + z * z / (2 * count)) / denominator;
    const double half = z * std::sqrt(p * (1 - p) / count + z * z / (4 * count * count)) / denominator;
    lo = std::max(0.0, center - half);
    hi = std::min(1.0, center + half);
}

AxisCheck check_axis(const std::vector<ImpressionTag>& holdout, std::size_t axis, double simulated_high) {
    AxisCheck out;
    out.simulatedHigh = simulated_high;
    for (const auto& tag : holdout) {
        if (tag.axis != axis) continue;
        if (tag.pull >= CLEAR_PULL) ++out.voicesHigh;
        if (tag.pull <= -CLEAR_PULL) ++out.voicesLow;
    }
    const int n = out.voicesHigh + out.voicesLow;
    if (n > 0) out.observedHigh = static_cast<double>(out.voicesHigh) / n;
    wilson(out.voicesHigh, n, out.observedLo, out.observedHi);
    if (n < MIN_CHECK_VOICES) return out;
    const bool observed_clear = out.observedLo > 0.5 || out.observedHi < 0.5;
    const bool same_side = (*out.observedHigh > 0.5) == (simulated_high > 0.5);
    out.status = !observed_clear || std::abs(simulated_high - 0.5) < CLEAR_LEAN ? RealityStatus::unclear
                 : same_side                                                   ? RealityStatus::match
                                                                               : RealityStatus::mismatch;
    return out;
}

Plan blend_material(const Plan& plan, const std::vector<ImpressionTag>& material) {
    Plan out = plan;
    double total = 0;
    for (const auto& segment : plan.segments) total += segment.share;
    if (total <= 0) return out;
    for (std::size_t a = 0; a < plan.axes.size(); ++a) {
        double sum = 0;
        double n = 0;
        for (const auto& tag : material) {
            if (tag.axis != a) continue;
            sum += tag.pull;
            n += 1;
        }
        if (n == 0) continue;
        double mean = 0;
        for (std::size_t s = 0; s < plan.segments.size(); ++s) mean += plan.segments[s].share / total * plan.rules[s][a].pull;
        // 感想の向き (-1..1) を経験則表の目盛り (-2..2) に合わせる。
        const double shift = n / (n + PRIOR_WEIGHT_VOICES) * (2 * sum / n - mean);
        for (auto& row : out.rules) {
            row[a].pull = std::clamp(row[a].pull + shift, -2.0, 2.0);
            if (n >= PRIOR_WEIGHT_VOICES) row[a].basis = "play";
        }
    }
    return out;
}

} // namespace di::opinion_survey
