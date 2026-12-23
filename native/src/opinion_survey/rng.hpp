#pragma once
// 再現できる乱数。std の分布は処理系で結果が変わるので使わない。
#include <cmath>
#include <cstdint>
#include <numbers>
#include <vector>

namespace di::opinion_survey {

class SurveyRng {
public:
    explicit SurveyRng(std::uint64_t seed) {
        for (auto& word : state_) {
            seed += 0x9E3779B97F4A7C15ull;
            std::uint64_t z = seed;
            z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
            z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
            word = z ^ (z >> 31);
        }
    }

    /** xoshiro256** */
    std::uint64_t next() {
        const std::uint64_t result = rotl(state_[1] * 5, 7) * 9;
        const std::uint64_t t = state_[1] << 17;
        state_[2] ^= state_[0];
        state_[3] ^= state_[1];
        state_[1] ^= state_[2];
        state_[0] ^= state_[3];
        state_[2] ^= t;
        state_[3] = rotl(state_[3], 45);
        return result;
    }

    /** [0, 1) */
    double unit() { return static_cast<double>(next() >> 11) * 0x1.0p-53; }
    double uniform(double lo, double hi) { return lo + (hi - lo) * unit(); }

    double normal(double mean = 0, double sd = 1) {
        const double u = 1.0 - unit();
        const double v = unit();
        return mean + sd * std::sqrt(-2.0 * std::log(u)) * std::cos(2.0 * std::numbers::pi * v);
    }

    /** 0..n-1。n は 1 以上。 */
    std::size_t index(std::size_t n) { return static_cast<std::size_t>(unit() * static_cast<double>(n)); }

    /** 重みに比例して 1 つ選ぶ。重みがすべて 0 なら 0。 */
    std::size_t weighted(const std::vector<double>& weights) {
        double total = 0;
        for (const double w : weights) total += w;
        double at = unit() * total;
        for (std::size_t i = 0; i < weights.size(); ++i) {
            if (at < weights[i]) return i;
            at -= weights[i];
        }
        return weights.empty() ? 0 : weights.size() - 1;
    }

private:
    static std::uint64_t rotl(std::uint64_t x, int k) { return (x << k) | (x >> (64 - k)); }
    std::uint64_t state_[4]{};
};

} // namespace di::opinion_survey
