#pragma once
// LLM に JSON を 1 つ書かせる呼び出し。意見調査 (elicit) と二段階の評価 (engagement_elicit) が使う。
// 形が合わない応答は、理由を添えて 1 回だけ聞き直す。それでも合わなければ std::runtime_error。
#include <functional>
#include <optional>
#include <string>

#include "base/json.hpp"
#include "persona_engine/llm/client.hpp"

namespace di::opinion_survey {

struct CallStats {
    int calls = 0;
    double costUsd = 0;
    bool costKnown = true;
    /** 指定したモデル (設定が空なら空 = LLM クライアントの既定)。 */
    std::string requestedModel;
    /** 応答が名乗ったモデル (名乗らないクライアントでは空)。途中で変われば最後のもの。 */
    std::string reportedModel;
};

class JsonAsker {
public:
    JsonAsker(persona_engine::LLMClient& llm, std::optional<std::string> model, int max_calls)
        : llm_(llm), model_(std::move(model)), max_calls_(max_calls) {
        stats_.requestedModel = model_.value_or("");
    }

    /** accept が投げたら、その理由を添えて聞き直す。 */
    Json ask(const std::string& label, const std::string& system, const std::string& prompt,
             const std::function<void(const Json&)>& accept);
    const CallStats& stats() const { return stats_; }

private:
    persona_engine::LLMClient& llm_;
    std::optional<std::string> model_;
    int max_calls_;
    CallStats stats_;
};

} // namespace di::opinion_survey
