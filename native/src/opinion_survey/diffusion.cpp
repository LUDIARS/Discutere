#include "opinion_survey/diffusion.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace di::opinion_survey {
namespace {

std::size_t group_of(const std::optional<double>& threshold) {
    if (!threshold) return 5;
    constexpr std::array<double, 4> kEdges{0.025, 0.16, 0.50, 0.84};
    for (std::size_t i = 0; i < kEdges.size(); ++i)
        if (*threshold <= kEdges[i]) return i;
    return 4;
}

} // namespace

std::string_view shape_id(DiffusionShape shape) {
    switch (shape) {
    case DiffusionShape::smooth: return "smooth";
    case DiffusionShape::chasm: return "chasm";
    case DiffusionShape::late_stall: return "late_stall";
    case DiffusionShape::no_start: return "no_start";
    case DiffusionShape::limited: return "limited";
    }
    return "smooth";
}

std::string_view shape_label(DiffusionShape shape) {
    switch (shape) {
    case DiffusionShape::smooth: return "途切れずに広がる";
    case DiffusionShape::chasm: return "キャズムあり";
    case DiffusionShape::late_stall: return "多数派の途中で止まる";
    case DiffusionShape::no_start: return "使い始める人がいない";
    case DiffusionShape::limited: return "広がる余地が小さい";
    }
    return "";
}

Diffusion analyze_diffusion(const std::vector<std::optional<double>>& thresholds,
                            const std::vector<double>& sample_weight) {
    if (thresholds.empty()) throw std::invalid_argument("回答がありません");
    if (!sample_weight.empty() && sample_weight.size() != thresholds.size())
        throw std::invalid_argument("重みの数が回答数と合いません");
    double total_w = 0;
    for (std::size_t i = 0; i < thresholds.size(); ++i)
        total_w += sample_weight.empty() ? 1.0 : std::max(0.0, sample_weight[i]);
    if (total_w <= 0) throw std::invalid_argument("重みの合計が 0 です");

    Diffusion out;
    struct Entry {
        double threshold;
        double weight;
    };
    std::vector<Entry> sorted;
    sorted.reserve(thresholds.size());
    for (std::size_t i = 0; i < thresholds.size(); ++i) {
        const double w = sample_weight.empty() ? 1.0 : std::max(0.0, sample_weight[i]);
        out.groups[group_of(thresholds[i])] += w / total_w;
        if (thresholds[i]) sorted.push_back({*thresholds[i], w});
    }
    std::ranges::sort(sorted, [](const Entry& a, const Entry& b) { return a.threshold < b.threshold; });
    std::vector<double> prefix_w;
    prefix_w.reserve(sorted.size());
    double acc = 0;
    for (const auto& e : sorted) {
        acc += e.weight;
        prefix_w.push_back(acc / total_w);
    }
    // F(r): 周りの r が使っているときに使う人の割合 (重み付き)。
    const auto willing = [&](double r) {
        const auto it = std::ranges::upper_bound(sorted, r + 1e-9, {}, &Entry::threshold);
        const auto idx = static_cast<std::size_t>(it - sorted.begin());
        return idx == 0 ? 0.0 : prefix_w[idx - 1];
    };
    const auto settle = [&](double from, std::vector<double>* path) {
        double r = from;
        for (int wave = 0; wave < 200; ++wave) {
            const double next = willing(r);
            if (path) path->push_back(next);
            if (std::abs(next - r) < 1e-9) break;
            r = next;
        }
        return r;
    };
    out.reach = settle(0.0, &out.curve);
    out.ceiling = settle(1.0, nullptr);

    if (out.ceiling - out.reach >= MIN_STALL) {
        // そこから先は放っておいても広がる、いちばん低い普及率を後押しの目標にする。
        for (const auto& e : sorted) {
            if (e.threshold > out.reach && settle(e.threshold, nullptr) >= out.reach + MIN_STALL) {
                out.tipping = e.threshold;
                break;
            }
        }
        out.shape = out.reach < 0.025         ? DiffusionShape::no_start
                    : out.reach < CHASM_LIMIT ? DiffusionShape::chasm
                                              : DiffusionShape::late_stall;
    } else {
        out.shape = out.ceiling < 0.16 ? DiffusionShape::limited : DiffusionShape::smooth;
    }

    const double adopters = 1 - out.groups[5];
    if (adopters > 1e-9) {
        double gap = 0;
        for (std::size_t i = 0; i < TEXTBOOK_SHARES.size(); ++i) gap += std::abs(out.groups[i] / adopters - TEXTBOOK_SHARES[i]);
        out.textbookGap = gap / 2;
    }
    return out;
}

} // namespace di::opinion_survey
