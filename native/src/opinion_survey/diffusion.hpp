#pragma once
// 「周りの何割が使っていれば使うか」の分布から、集団比・普及曲線・キャズムを読む (spec §6)。
//
// 教科書の比率 (2.5 / 13.5 / 34 / 34 / 16%) は当てはめない。Rogers の累積の境目 (2.5 / 16 / 50 / 84%) を
// 「その割合まで周りが使っていれば使う人」の区切りにだけ使い、各区切りの人数は回答から数える。
#include <array>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace di::opinion_survey {

inline constexpr std::size_t ADOPTER_GROUPS = 6;
inline constexpr std::array<std::string_view, ADOPTER_GROUPS> ADOPTER_GROUP_IDS{
    "innovators", "early_adopters", "early_majority", "late_majority", "laggards", "non_adopters"};
inline constexpr std::array<std::string_view, ADOPTER_GROUPS> ADOPTER_GROUP_LABELS{
    "革新者", "初期採用者", "前期多数派", "後期多数派", "遅滞者", "使わない人"};
/** 使う人だけを 100% としたときの教科書の比率 (比べるための参考。計算には使わない)。 */
inline constexpr std::array<double, 5> TEXTBOOK_SHARES{0.025, 0.135, 0.34, 0.34, 0.16};

/** これより小さい途切れは標本の揺れとみなす。 */
inline constexpr double MIN_STALL = 0.08;
/** 途切れの始まりがここより手前 (前期多数派の半ばまで) ならキャズムと呼ぶ。 */
inline constexpr double CHASM_LIMIT = 0.33;

enum class DiffusionShape {
    /** 途切れずに広がる。 */
    smooth,
    /** 先に動く層で止まり、多数派へは後押しが要る。 */
    chasm,
    /** 多数派に入ってから止まる。 */
    late_stall,
    /** 誰も最初に使い始めない。 */
    no_start,
    /** 広がる余地そのものが小さい (後押ししても増えない)。 */
    limited,
};
std::string_view shape_id(DiffusionShape shape);
std::string_view shape_label(DiffusionShape shape);

struct Diffusion {
    std::array<double, ADOPTER_GROUPS> groups{};
    /** 波ごとの普及率。先頭は誰も使っていないときに使う人の割合。 */
    std::vector<double> curve;
    /** 自然に広がって止まるところ。 */
    double reach = 0;
    /** 全員が使っている状態から始めたときに残る割合 (後押しで届き得る上限)。 */
    double ceiling = 0;
    /** 途切れを越えるのに要る普及率。途切れが無ければ nullopt。 */
    std::optional<double> tipping;
    DiffusionShape shape = DiffusionShape::smooth;
    /** 使う人の中の比率と教科書の比率の隔たり (0 = 同じ, 1 = 重ならない)。使う人がいなければ nullopt。 */
    std::optional<double> textbookGap;
};

/** thresholds: 1 人 1 件。nullopt は「使わない」。空なら std::invalid_argument。sample_weight は空なら均等重み。 */
Diffusion analyze_diffusion(const std::vector<std::optional<double>>& thresholds,
                            const std::vector<double>& sample_weight = {});

} // namespace di::opinion_survey
