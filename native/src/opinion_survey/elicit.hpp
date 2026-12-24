#pragma once
// LLM に聞くところ (spec §3.3, §9)。呼び出しは 1 調査あたり既定で 5〜7 回に収まる。
//
//   1. 設計      施策の軸・施策・副作用・セグメント
//   2. 経験則    セグメント × 軸 の表 (実際の感想は見せない。後で混ぜる・照合するため)
//   3. 印つけ    感想を軸に当てはめる (40 件ごとに 1 回。どちらの用途の感想かは伝えない)
//   4. 割れ方    施策ごとの賛否の割れ方を、集団のまま直接見積もらせる (計算の結果は見せない)
//   5. 文章      代表の意見と提案 (数値は計算の結果だけを使う)
//
// 形が合わない応答は、理由を添えて 1 回だけ聞き直す。それでも合わなければ std::runtime_error。
#include <array>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "base/json.hpp"
#include "opinion_survey/analysis.hpp"
#include "opinion_survey/lean.hpp"
#include "opinion_survey/types.hpp"
#include "persona_engine/llm/client.hpp"

namespace di::opinion_survey {

struct SurveyRequest {
    std::string topic;
    std::string gameTitle;
    /** 今の状態の説明 (任意)。 */
    std::string statusQuo;
    /** 比べたい施策 (任意。無ければ LLM が出す)。 */
    std::vector<std::string> policies;
    /** 使いたい軸 (任意)。 */
    std::vector<std::string> axes;
};

struct CallStats {
    int calls = 0;
    double costUsd = 0;
    bool costKnown = true;
    /** 実際に指定したモデル名 (結果 JSON と限界欄へ記録するため)。 */
    std::string model;
};

/** 経験ベイズ収縮の既定係数 (構造化カード見積もりを 0 方向へ縮めて過信を抑える)。 */
inline constexpr double DIRECT_SHRINKAGE = 0.70;

/** LLM に集団の割れ方を直接聞いた答え。割合は保存だけして、報告と画面には向きと幅を出す。 */
struct DirectAnswer {
    struct PolicySplit {
        /** 強く反対, 反対, どちらでもない, 賛成, 強く賛成 (合計 1)。 */
        std::array<double, 5> shares{};
        LeanRange range;
        double net() const { return shares[3] + shares[4] - shares[0] - shares[1]; }
        /** 経験ベイズ収縮後の net (DIRECT_SHRINKAGE × net)。 */
        double shrunkNet() const { return DIRECT_SHRINKAGE * net(); }
    };
    /** Plan::policies と同じ順。 */
    std::vector<PolicySplit> policies;
    /** 計算で作った回答の 賛成 - 反対 との、施策の順位相関 (Spearman)。施策が 3 件未満なら nullopt。 */
    std::optional<double> rankCorrelation;
    /** 構造化設問カード（仕様・defaultMode・副作用・対象層）を渡した見積もりか。 */
    bool structuredCard = true;
};

/** 同一施策に対する利得／損失フレームおよび opt-in / opt-out のズレ計測結果。 */
struct FramingContrast {
    std::string policyId;
    double gainNet = 0.0;
    double lossNet = 0.0;
    /** lossNet - gainNet (負ほど損失強調での反発が大きい)。 */
    double framingShift = 0.0;
    std::optional<double> optInNet;
    std::optional<double> optOutNet;
    std::optional<double> defaultShift;
};

struct WrittenOpinion {
    int respondent = 0;
    std::size_t policy = 0;
    int side = 0;
    std::string text;
};
struct Proposal {
    std::string title;
    std::string body;
};
struct Writing {
    std::vector<WrittenOpinion> opinions;
    std::vector<Proposal> proposals;
};

class Elicitor {
public:
    Elicitor(persona_engine::LLMClient& llm, std::optional<std::string> model, int max_calls = 16)
        : llm_(llm), model_(std::move(model)), max_calls_(max_calls) {
        stats_.model = model_.value_or("default");
    }

    /** CoBRA 校正で得た数値制御プロンプト指示をセットする (空なら未適用)。 */
    void set_control_directive(std::string directive) { control_directive_ = std::move(directive); }

    /** 1. 経験則表は空のまま返す。軸の stakes には concerns にある関心だけを書かせる。 */
    Plan design(const SurveyRequest& request, const std::vector<ConcernInfo>& concerns);
    /** 2. plan.rules を埋めて返す。 */
    Plan fill_rules(Plan plan);
    /** 3. */
    std::vector<ImpressionTag> tag_voices(const Plan& plan, const std::vector<std::string>& voices);
    /** 4. 構造化設問カード (仕様・defaultMode・副作用・対象層・実感想要約) で施策ごとの割れ方を聞く。 */
    DirectAnswer ask_split(const SurveyRequest& request, const SurveyResult& result);
    /** 4b. 施策 1 件について利得フレーム vs 損失フレーム (+ 任意施策なら opt-in vs opt-out) のズレを計測する。 */
    FramingContrast ask_framing_contrast(const SurveyRequest& request, const Plan& plan, std::size_t policy_index);
    /** 5. direct が無ければ、賛否の向きは「出せていない」と伝える。 */
    Writing write(const SurveyResult& result, const std::optional<DirectAnswer>& direct);

    const CallStats& stats() const { return stats_; }

private:
    Json ask(const std::string& label, const std::string& system, const std::string& prompt,
             const std::function<void(const Json&)>& accept);
    persona_engine::LLMClient& llm_;
    std::optional<std::string> model_;
    int max_calls_;
    CallStats stats_;
    std::string control_directive_;
};

/** Spearman の順位相関 (同順位は平均順位)。どちらかが全部同じ値なら nullopt。 */
std::optional<double> spearman(const std::vector<double>& a, const std::vector<double>& b);

} // namespace di::opinion_survey
