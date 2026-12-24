#pragma once
// LLM に聞くところ (spec §3.3, §9)。呼び出しは 1 調査あたり既定で 6〜8 回に収まる。
//
//   1. 設計      施策の軸・施策・副作用・セグメント
//   2. 経験則    セグメント × 軸 の表 (実際の感想は見せない。後で混ぜる・照合するため)
//   3. 印つけ    感想を軸に当てはめる (40 件ごとに 1 回。どちらの用途の感想かは伝えない)
//   4. 割れ方    施策ごとの賛否の割れ方を、集団のまま直接見積もらせる (計算の結果は見せない)
//   5. 文章      代表の意見と提案 (数値は計算の結果だけを使う)
//   6. 反応      施策が告知されたあとに出そうな反応を、型を与えずに自由に書かせる (軸・副作用・計算の結果は見せない)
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
#include "opinion_survey/reactions.hpp"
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
    /** 指定したモデル (設定が空なら空 = LLM クライアントの既定)。 */
    std::string requestedModel;
    /** 応答が名乗ったモデル (名乗らないクライアントでは空)。途中で変われば最後のもの。 */
    std::string reportedModel;
};

/** LLM に集団の割れ方を直接聞いた答え。割合は保存だけして、報告と画面には向きと幅を出す。 */
struct DirectAnswer {
    struct PolicySplit {
        /** 強く反対, 反対, どちらでもない, 賛成, 強く賛成 (合計 1)。 */
        std::array<double, 5> shares{};
        LeanRange range;
        double net() const { return shares[3] + shares[4] - shares[0] - shares[1]; }
    };
    /** Plan::policies と同じ順。 */
    std::vector<PolicySplit> policies;
    /** 計算で作った回答の 賛成 - 反対 との、施策の順位相関 (Spearman)。施策が 3 件未満なら nullopt。 */
    std::optional<double> rankCorrelation;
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
        stats_.requestedModel = model_.value_or("");
    }

    /** 1. 経験則表は空のまま返す。軸の stakes には concerns にある関心だけを書かせる。 */
    Plan design(const SurveyRequest& request, const std::vector<ConcernInfo>& concerns);
    /** 2. plan.rules を埋めて返す。 */
    Plan fill_rules(Plan plan);
    /** 3. */
    std::vector<ImpressionTag> tag_voices(const Plan& plan, const std::vector<std::string>& voices);
    /** 4. 施策は result の案 (人が直したあと) から取り、副作用と計算の結果は渡さない。 */
    DirectAnswer ask_split(const SurveyRequest& request, const SurveyResult& result);
    /** 5. direct が無ければ、賛否の向きは「出せていない」と伝える。 */
    Writing write(const SurveyResult& result, const std::optional<DirectAnswer>& direct);
    /**
     * 6. Plan::policies と同じ順。samples は言い方の手本にする実際の感想 (照合用の半分は渡さない。無くてよい)。
     * 施策の名前・変わるところ・選べるかだけを渡し、副作用・経験則・計算の結果は渡さない。
     */
    std::vector<PolicyReactions> ask_reactions(const SurveyRequest& request, const Plan& plan, const std::vector<std::string>& samples);

    const CallStats& stats() const { return stats_; }

private:
    Json ask(const std::string& label, const std::string& system, const std::string& prompt,
             const std::function<void(const Json&)>& accept);
    persona_engine::LLMClient& llm_;
    std::optional<std::string> model_;
    int max_calls_;
    CallStats stats_;
};

/** Spearman の順位相関 (同順位は平均順位)。どちらかが全部同じ値なら nullopt。 */
std::optional<double> spearman(const std::vector<double>& a, const std::vector<double>& b);

} // namespace di::opinion_survey
