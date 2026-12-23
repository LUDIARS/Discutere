#pragma once
// LLM に聞くところ (spec §3.3, §9)。呼び出しは 1 調査あたり既定で 6〜8 回に収まる。
//
//   1. 設計      施策の軸・施策・副作用・セグメント
//   2. 経験則    セグメント × 軸 の表 (実際の感想は見せない。後で混ぜる・照合するため)
//   3. 印つけ    感想を軸に当てはめる (40 件ごとに 1 回。どちらの用途の感想かは伝えない)
//   4. 直接回答  擬似人格になりきって答えさせ、計算で作った回答と見比べる
//   5. 文章      代表の意見と提案 (数値は計算の結果だけを使う)
//
// 形が合わない応答は、理由を添えて 1 回だけ聞き直す。それでも合わなければ std::runtime_error。
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "base/json.hpp"
#include "opinion_survey/analysis.hpp"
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
};

/** 擬似人格の直接回答と、計算で作った回答の見比べ。 */
struct CrossCheck {
    int respondents = 0;
    /** 同じ人・同じ案で、賛成 / 中立 / 反対 の側が同じだった割合。 */
    double sameSide = 0;
    /** 施策の平均点の順位相関 (Spearman)。施策が 3 件未満なら nullopt。 */
    std::optional<double> rankCorrelation;
    std::vector<double> directMean;
    std::vector<double> modelMean;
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
        : llm_(llm), model_(std::move(model)), max_calls_(max_calls) {}

    /** 1. 経験則表は空のまま返す。軸の stakes には concerns にある関心だけを書かせる。 */
    Plan design(const SurveyRequest& request, const std::vector<ConcernInfo>& concerns);
    /** 2. plan.rules を埋めて返す。 */
    Plan fill_rules(Plan plan);
    /** 3. */
    std::vector<ImpressionTag> tag_voices(const Plan& plan, const std::vector<std::string>& voices);
    /** 4. panel の先頭から count 人に答えさせる。 */
    CrossCheck cross_check(const SurveyResult& result, const std::vector<PersonaTrait>& personas, int count = 12);
    /** 5. */
    Writing write(const SurveyResult& result);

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
