#include "opinion_survey/json_asker.hpp"

#include <stdexcept>

#include "base/strings.hpp"
#include "opinion_survey/plan_json.hpp"

namespace di::opinion_survey {

Json JsonAsker::ask(const std::string& label, const std::string& system, const std::string& prompt,
                   const std::function<void(const Json&)>& accept) {
    std::string problem;
    for (int attempt = 0; attempt < 2; ++attempt) {
        if (stats_.calls >= max_calls_) throw std::runtime_error("LLM の呼び出し上限に達しました");
        persona_engine::LLMInvokeArgs args;
        args.conversationOnly = true;
        args.promptCache = false;  // 一度きりの長い prompt なので、割高なキャッシュ書き込みをしない。
        args.privatePrompt = true;     // 感想と議題の本文を呼び出しログに残さない。
        args.system = system;
        args.model = model_;
        args.prompt = problem.empty() ? prompt : prompt + "\n\n前の応答は使えなかった (" + problem + ")。直して JSON だけを返す。";
        ++stats_.calls;
        const auto reply = llm_.invoke(args);
        if (reply.usage && reply.usage->cost_usd) stats_.costUsd += *reply.usage->cost_usd;
        else stats_.costKnown = false;
        if (reply.usage && reply.usage->model && !reply.usage->model->empty()) stats_.reportedModel = *reply.usage->model;
        if (!reply.ok) {
            problem = "LLM の応答なし: " + str::js_slice(reply.error, 0, 200);
            continue;
        }
        const auto start = reply.text.find('{'), end = reply.text.rfind('}');
        if (start == std::string::npos || end == std::string::npos || end < start) {
            problem = "JSON オブジェクトがない";
            continue;
        }
        const auto parsed = parse_json(std::string_view(reply.text).substr(start, end - start + 1), kPlanJsonLimits);
        if (!parsed || !parsed->is_object()) {
            problem = "JSON として読めない";
            continue;
        }
        try {
            accept(*parsed);
            return *parsed;
        } catch (const std::exception& e) {
            problem = e.what();
        }
    }
    throw std::runtime_error(label + "に失敗しました: " + problem);
}

} // namespace di::opinion_survey
