#pragma once
// CoBRA 型 認知バイアス診断・閉ループ校正 (spec/plan/2026-12-24-di2-v22-behavioral-engine-design.md §4.3)。
// Liu, Shang & Jin (2026, ACM CHI, arXiv:2509.13588) の Cognitive Bias Index (CBI) と
// Prompt Numerical Control を、ゲーム施策評価向けの 5 課題テストベッドとして軽量実装する。
#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "base/json.hpp"
#include "persona_engine/llm/client.hpp"

namespace di::opinion_survey {

enum class BiasKind { framing, loss_aversion, inequity, present_bias, bandwagon };

struct CobraTask {
    BiasKind kind = BiasKind::framing;
    std::string id;
    std::string label;
    std::string paradigm;
    std::string prompt;
    /** 選択肢 5 つ (0 = 最強バイアス .. 4 = 完全合理)。実行時は順序をシャッフルして位置バイアスを防ぐ。 */
    std::array<std::string, 5> options;
    std::array<double, 5> weights{4.0, 3.0, 2.0, 1.0, 0.0};
};

struct CobraScore {
    BiasKind kind = BiasKind::framing;
    std::string id;
    std::string label;
    /** 実測 CBI (0 = 完全合理 .. 4 = 最大バイアス)。 */
    double measured = 0.0;
    /** 実証データに基づく目標 CBI (0..4)。 */
    double target = 0.0;
    /** target - measured (>0 はモデルが過度に合理的、バイアス不足)。 */
    double gap = 0.0;
    /** 0..4 の正規化確率分布。 */
    std::array<double, 5> probs{};
};

struct CobraProfile {
    std::string model;
    std::vector<CobraScore> scores;
    /** 全 5 課題の |target - measured| 平均。 */
    double meanAbsGap = 0.0;
    /** CoBRA §6.1 型の Prompt Numerical Control 指示文 (目標との差が十分小さければ空)。 */
    std::string controlDirective;
};

struct CobraCalibrationRun {
    CobraProfile before;
    CobraProfile after;
    int iterations = 0;
};

std::string_view bias_kind_id(BiasKind kind);
std::string_view bias_kind_label(BiasKind kind);
double default_cobra_target(BiasKind kind);
std::vector<CobraTask> default_cobra_tasks();

/** 正規化済みの選択肢確率から 1 課題の CBI スコアを計算する。 */
CobraScore score_cobra_response(const CobraTask& task, const std::array<double, 5>& probs);

/** 実測 CBI と目標 CBI の差分から、CoBRA §6.1 型の数値制御プロンプト指示を組み立てる。 */
std::string build_behavioral_control_directive(const std::vector<CobraScore>& scores, double deadzone = 0.25);

/** 5 課題バッテリーを 1 回の構造化 JSON 問い合わせで実行し、CobraProfile を返す。 */
CobraProfile run_cobra_battery(persona_engine::LLMClient& llm, const std::optional<std::string>& model,
                               std::uint64_t seed = 20261224, const std::string& control_directive = "");

/** 計測 → 数値制御指示の生成 → 再計測の閉ループを実行する (最大 max_iterations 回)。 */
CobraCalibrationRun calibrate_cobra_closed_loop(persona_engine::LLMClient& llm, const std::optional<std::string>& model,
                                                int max_iterations = 2, std::uint64_t seed = 20261224);

Json cobra_profile_to_json(const CobraProfile& profile);

} // namespace di::opinion_survey
