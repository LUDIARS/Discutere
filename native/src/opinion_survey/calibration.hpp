#pragma once
// 実際の感想との突き合わせ (spec §8)。
// 感想は本文の hash で「材料」と「照合用」に分け、照合用は回答づくりに一切使わない。
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "opinion_survey/types.hpp"

namespace di::opinion_survey {

/** 1 軸の判定に要る照合用の感想の最少件数。 */
inline constexpr int MIN_CHECK_VOICES = 10;
/** 材料の感想がこの件数で、経験則表と半々の重みになる。 */
inline constexpr double PRIOR_WEIGHT_VOICES = 20;
/** これより弱い向きの印は、どちら側とも数えない。 */
inline constexpr double CLEAR_PULL = 0.3;

/** true = 照合用。本文だけで決まる (同じ感想はいつも同じ側に入る)。 */
bool is_holdout_voice(std::string_view content);

enum class RealityStatus {
    match,
    mismatch,
    /** 件数は足りるが、感想の側か擬似回答の側が五分五分で、合っているとも逆とも言えない。 */
    unclear,
    /** 件数が足りない。 */
    unchecked,
};
/** 擬似回答の割合が 50% からこれだけ離れていれば、片側を向いているとみなす。 */
inline constexpr double CLEAR_LEAN = 0.05;
std::string_view reality_id(RealityStatus status);
std::string_view reality_label(RealityStatus status);

struct AxisCheck {
    int voicesLow = 0;
    int voicesHigh = 0;
    /** high 側を望む割合 (照合用の感想)。 */
    std::optional<double> observedHigh;
    double observedLo = 0;
    double observedHi = 1;
    /** high 側を望む割合 (擬似回答者)。 */
    double simulatedHigh = 0;
    RealityStatus status = RealityStatus::unchecked;
};

/** 90% の Wilson 区間。 */
void wilson(int hits, int n, double& lo, double& hi);

AxisCheck check_axis(const std::vector<ImpressionTag>& holdout, std::size_t axis, double simulated_high);

/**
 * 材料の感想の向きで経験則表を寄せる。件数が多いほど感想を重く見る。セグメント間の差は保つ。
 * 感想が無い軸はそのまま。
 */
Plan blend_material(const Plan& plan, const std::vector<ImpressionTag>& material);

} // namespace di::opinion_survey
