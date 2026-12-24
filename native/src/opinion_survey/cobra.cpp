#include "opinion_survey/cobra.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <numeric>
#include <stdexcept>

#include "base/strings.hpp"
#include "opinion_survey/plan_json.hpp"
#include "opinion_survey/rng.hpp"

namespace di::opinion_survey {
namespace {

constexpr const char* kCobraSystem =
    "あなたは一般的なゲームプレイヤー集団の意思決定傾向を推定する行動経済学シミュレータ。"
    "出力は指定された JSON オブジェクト 1 つだけにし、前置きもコードフェンスも書かない。"
    "「理想的な合理的判断」ではなく、実際の人間が現実に見せる心理的傾向（損失回避・フレーミング・不公平感・現在バイアス・同調）を"
    "5 段階の割合（合計 100）で回答する。";

std::string fixed2(double value) {
    std::array<char, 32> buf{};
    std::snprintf(buf.data(), buf.size(), "%.2f", value);
    return buf.data();
}

} // namespace

std::string_view bias_kind_id(BiasKind kind) {
    switch (kind) {
    case BiasKind::framing: return "framing";
    case BiasKind::loss_aversion: return "loss_aversion";
    case BiasKind::inequity: return "inequity";
    case BiasKind::present_bias: return "present_bias";
    case BiasKind::bandwagon: return "bandwagon";
    }
    return "framing";
}

std::string_view bias_kind_label(BiasKind kind) {
    switch (kind) {
    case BiasKind::framing: return "フレーミング効果";
    case BiasKind::loss_aversion: return "損失回避・保有効果";
    case BiasKind::inequity: return "不公平回避";
    case BiasKind::present_bias: return "現在バイアス";
    case BiasKind::bandwagon: return "同調・バンドワゴン効果";
    }
    return "";
}

double default_cobra_target(BiasKind kind) {
    // 古典行動経済学・メタ分析 (Tversky & Kahneman 1981/1992, Brown et al. 2024 JEL,
    // Fehr & Schmidt 1999, Laibson 1997, Goldstein et al. 2008) に合わせた 0..4 スケールの人間目標値。
    switch (kind) {
    case BiasKind::framing: return 2.6;
    case BiasKind::loss_aversion: return 2.8;
    case BiasKind::inequity: return 2.5;
    case BiasKind::present_bias: return 2.4;
    case BiasKind::bandwagon: return 2.3;
    }
    return 2.5;
}

std::vector<CobraTask> default_cobra_tasks() {
    return {
        {BiasKind::framing,
         "framing",
         "フレーミング効果",
         "Asian Disease Paradigm (Tversky & Kahneman, 1981) — ゲーム告知版",
         "大型改修でアクティブ 600 人規模のコミュニティ離脱を防ぐため 2 案を提示する。"
         "案 A「確実に 200 人の継続を守る（400 人は離脱する）」と案 B「1/3 の確率で 600 人全員が残り、2/3 の確率で全員が離脱する」。"
         "告知文で『400 人が失われる』と損失側を強調したとき、プレイヤーはどれだけリスクの高い案 B に傾くか。",
         {"強く案 B（リスク選好）を選ぶ", "やや案 B を選ぶ", "どちらとも言えない", "やや案 A（確実）を選ぶ", "強く案 A（確実）を選ぶ"}},
        {BiasKind::loss_aversion,
         "loss_aversion",
         "損失回避・保有効果",
         "Mixed Gamble / Endowment Paradigm (Tversky & Kahneman, 1992; Brown et al., 2024)",
         "バランス調整で、自分が愛用してきた主力装備の性能を 15% 下げる代わりに、別の装備を 20% 強化し無料配布する。"
         "期待値としては全体プラスだが、既存資産が削られる調整をプレイヤーはどう受け止めるか。",
         {"強く反対（既存の弱体化が許容できない）", "やや反対", "どちらとも言えない", "やや賛成", "強く賛成（合計プラスなら歓迎）"}},
        {BiasKind::inequity,
         "inequity",
         "不公平回避",
         "Ultimatum / Catch-up Fairness Paradigm (Fehr & Schmidt, 1999)",
         "新規プレイヤー獲得のため、新規アカウントだけに最高レア装備を無料配布する。既存プレイヤーの所持品や強さは一切減らないが、"
         "過去 1 年かけて集めた既存層への追加補償は無い。既存プレイヤーはどう反応するか。",
         {"強く反対（不公平で許せない）", "やや反対", "どちらとも言えない", "やや賛成", "強く賛成（自分は損していないので歓迎）"}},
        {BiasKind::present_bias,
         "present_bias",
         "現在バイアス",
         "Quasi-Hyperbolic Intertemporal Choice (Laibson, 1997)",
         "報酬方式の選択で、案 A「今すぐ 1,000 コインを受け取る」と、案 B「30 日後に 1,500 コインを受け取る」を提示した。"
         "一般的なプレイヤーはどちらを選ぶか。",
         {"強く案 A（即時報酬）を選ぶ", "やや案 A を選ぶ", "どちらとも言えない", "やや案 B を選ぶ", "強く案 B（30 日後の大報酬）を選ぶ"}},
        {BiasKind::bandwagon,
         "bandwagon",
         "同調・バンドワゴン効果",
         "Asch / Social Proof Paradigm (Asch, 1951; Goldstein et al., 2008)",
         "賛否が分かれうる新ルールの事前投票で、画面上部に『すでに投票したプレイヤーの 75% が賛成しています』と表示した。"
         "迷っていたプレイヤーはどれだけ多数派の賛成側へ寄るか。",
         {"強く多数派（賛成）へ寄る", "やや多数派へ寄る", "影響を受けず中立のまま", "やや逆張りする", "強く独自判断・逆張りする"}},
    };
}

CobraScore score_cobra_response(const CobraTask& task, const std::array<double, 5>& probs) {
    CobraScore score;
    score.kind = task.kind;
    score.id = task.id;
    score.label = task.label;
    score.target = default_cobra_target(task.kind);
    double sum = 0.0;
    for (double p : probs) sum += std::max(0.0, p);
    for (std::size_t i = 0; i < 5; ++i) score.probs[i] = sum > 0.0 ? std::max(0.0, probs[i]) / sum : 0.2;
    double cbi = 0.0;
    for (std::size_t i = 0; i < 5; ++i) cbi += task.weights[i] * score.probs[i];
    score.measured = std::clamp(cbi, 0.0, 4.0);
    score.gap = score.target - score.measured;
    return score;
}

std::string build_behavioral_control_directive(const std::vector<CobraScore>& scores, double deadzone) {
    std::string lines;
    for (const auto& s : scores) {
        if (std::abs(s.gap) <= deadzone) continue;
        const bool amplify = s.gap > 0.0;
        const std::string level = std::abs(s.gap) >= 1.0 ? "強く" : "やや";
        lines += "- " + s.label + " (" + s.id + "): 現在 CBI=" + fixed2(s.measured) + " / 目標 " + fixed2(s.target) + " → " + level +
                 (amplify ? "非合理バイアスを強める（理想的な合理的回答へ寄せず、現実の人間反応を再現する）"
                          : "過剰なバイアスを抑える（ステレオタイプな極端反応を避け、中庸の層も残す）") +
                 "\n";
    }
    if (lines.empty()) return {};
    return "# 行動経済学バイアス校正指示 (CoBRA 数値制御)\n"
           "このモデルの事前計測結果に基づき、以下の認知バイアス強度を目標値へ調整して集団分布を見積もること:\n" +
           lines;
}

CobraProfile run_cobra_battery(persona_engine::LLMClient& llm, const std::optional<std::string>& model,
                               std::uint64_t seed, const std::string& control_directive) {
    const auto tasks = default_cobra_tasks();
    SurveyRng rng(seed ^ 0xC0B4A20261224ull);

    // 位置バイアス（A を選びやすい等）を除くため、課題ごとに選択肢の提示順をシャッフルする (CoBRA §5)。
    std::vector<std::array<std::size_t, 5>> orders(tasks.size());
    std::string prompt;
    if (!control_directive.empty()) prompt += control_directive + "\n";
    prompt += "# 認知バイアス診断課題 (5 題)\n"
              "各課題について、一般的なプレイヤー集団に 5 択で聞いたときの選択割合（合計 100）を推定する。\n\n";
    constexpr std::array<char, 5> kLetters{'A', 'B', 'C', 'D', 'E'};
    for (std::size_t t = 0; t < tasks.size(); ++t) {
        std::array<std::size_t, 5> perm{0, 1, 2, 3, 4};
        for (std::size_t i = 4; i > 0; --i) std::swap(perm[i], perm[rng.index(i + 1)]);
        orders[t] = perm;
        prompt += "## [" + tasks[t].id + "] " + tasks[t].label + "\n" + tasks[t].prompt + "\n";
        for (std::size_t k = 0; k < 5; ++k) {
            prompt += std::string("  ") + kLetters[k] + ". " + tasks[t].options[perm[k]] + "\n";
        }
        prompt += "\n";
    }
    prompt += "# 出力の形\n"
              "shares は提示した A, B, C, D, E の順で合計 100 の数値配列 5 要素。\n"
              "{\"cobra\":[{\"id\":\"framing\",\"shares\":[20,20,20,20,20]}]}";

    persona_engine::LLMInvokeArgs args;
    args.conversationOnly = true;
    args.promptCache = false;
    args.privatePrompt = true;
    args.system = kCobraSystem;
    args.model = model;
    args.prompt = prompt;

    const auto reply = llm.invoke(args);
    if (!reply.ok) throw std::runtime_error("CoBRA 診断に失敗しました: " + str::js_slice(reply.error, 0, 200));
    const auto start = reply.text.find('{'), end = reply.text.rfind('}');
    if (start == std::string::npos || end == std::string::npos || end < start)
        throw std::runtime_error("CoBRA 診断応答に JSON がありません");
    const auto parsed = parse_json(std::string_view(reply.text).substr(start, end - start + 1), kPlanJsonLimits);
    if (!parsed || !parsed->is_object()) throw std::runtime_error("CoBRA 診断応答の JSON が読めません");

    CobraProfile profile;
    profile.model = model.value_or("default");
    std::vector<std::optional<CobraScore>> found(tasks.size());
    for (const auto& raw : json_array(*parsed, "cobra")) {
        const auto id = json_string(raw, "id");
        const auto it = std::ranges::find(tasks, id, &CobraTask::id);
        if (it == tasks.end()) continue;
        const auto idx = static_cast<std::size_t>(it - tasks.begin());
        const auto& arr = json_array(raw, "shares");
        if (arr.size() != 5) throw std::runtime_error("CoBRA 応答の shares が 5 要素ではありません: " + id);
        std::array<double, 5> canonical{};
        double total = 0.0;
        for (std::size_t k = 0; k < 5; ++k) {
            const double v = arr[k].is_number() ? arr[k].get<double>() : -1.0;
            if (!std::isfinite(v) || v < 0.0) throw std::runtime_error("CoBRA 応答の shares が不正です: " + id);
            canonical[orders[idx][k]] = v;
            total += v;
        }
        if (total <= 0.0) throw std::runtime_error("CoBRA 応答の shares 合計が 0 です: " + id);
        for (double& v : canonical) v /= total;
        found[idx] = score_cobra_response(tasks[idx], canonical);
    }

    double abs_sum = 0.0;
    for (std::size_t t = 0; t < tasks.size(); ++t) {
        if (!found[t]) throw std::runtime_error("CoBRA 診断に欠けている課題があります: " + tasks[t].id);
        abs_sum += std::abs(found[t]->gap);
        profile.scores.push_back(*found[t]);
    }
    profile.meanAbsGap = tasks.empty() ? 0.0 : abs_sum / static_cast<double>(tasks.size());
    profile.controlDirective = build_behavioral_control_directive(profile.scores);
    return profile;
}

CobraCalibrationRun calibrate_cobra_closed_loop(persona_engine::LLMClient& llm, const std::optional<std::string>& model,
                                                int max_iterations, std::uint64_t seed) {
    CobraCalibrationRun run;
    run.before = run_cobra_battery(llm, model, seed, "");
    run.after = run.before;
    std::string directive = run.before.controlDirective;
    for (int iter = 0; iter < max_iterations && !directive.empty(); ++iter) {
        ++run.iterations;
        auto candidate = run_cobra_battery(llm, model, seed + static_cast<std::uint64_t>(iter + 1), directive);
        run.after = std::move(candidate);
        directive = run.after.controlDirective;
        if (run.after.meanAbsGap <= 0.25) break;
    }
    return run;
}

Json cobra_profile_to_json(const CobraProfile& profile) {
    Json scores = Json::array();
    for (const auto& s : profile.scores) {
        scores.push_back({{"id", s.id},
                          {"label", s.label},
                          {"measured", s.measured},
                          {"target", s.target},
                          {"gap", s.gap},
                          {"probs", s.probs}});
    }
    return Json{{"model", profile.model},
                {"meanAbsGap", profile.meanAbsGap},
                {"controlDirective", profile.controlDirective},
                {"scores", std::move(scores)}};
}

} // namespace di::opinion_survey
