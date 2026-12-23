#pragma once
// LLMClient — persona-engine / flow が LLM を呼ぶ唯一の境界 (src/persona-engine/llm/client.ts)。
// Promise の代わりに同期 API。呼んだスレッドで応答を待つ (claude -p は 1 回 8〜11 秒かかる)。
#include <memory>
#include <optional>
#include <string>

namespace di::persona_engine {

/** src/persona-engine/types.ts の TokenUsage。 */
struct TokenUsage {
    std::optional<double> input_tokens;
    std::optional<double> output_tokens;
    std::optional<double> cache_read_input_tokens;
    std::optional<double> cache_creation_input_tokens;
    std::optional<double> cost_usd;
    std::optional<std::string> model;
};

struct LLMInvokeArgs {
    /** 外部の会話にエージェントの道具や常駐ワーカーの権限を与えない。 */
    bool conversationOnly = false;
    std::string prompt;
    /**
     * prompt の先頭のうち、同じ議論・論点の呼び出しで毎回同じ部分 (前提ルール・論点・声)。prompt はこれを含む全文のまま。
     * claude -p はこれを親セッションに一度読ませ、発言は親から枝分かれして残りだけ送る (spec/feature/claude-context-fork.md)。
     * ほかのクライアントは使わない (prompt の全文を送る)。prompt の先頭と一致しなければ無視される。
     */
    std::optional<std::string> sharedContext;
    /**
     * プロンプトキャッシュを使うか (既定 true)。一度きりの短い判定は false にする: claude -p のキャッシュ書き込みは
     * 1 時間保持で入力の 2 倍の料金になり、使い回さない呼び出しでは割高 (spec/feature/claude-context-fork.md §6)。
     * claude -p だけが見る (env DISABLE_PROMPT_CACHING=1)。ほかのクライアントは無視する。
     */
    bool promptCache = true;
    std::optional<std::string> system;
    std::optional<std::string> model;
    std::optional<int> maxTokens;
    /** タイムアウト ms (未指定は各クライアントの既定)。 */
    std::optional<long long> timeoutMs;
    /** 発話するペルソナ id (worker-pool のルーティング用)。 */
    std::optional<std::string> personaId;
    /** 人の感想などを含むので、prompt の本文を呼び出しログと費用の記録に残さない (長さだけ残す)。 */
    bool privatePrompt = false;
};

/** ログと費用の記録に書いてよい prompt。 */
inline std::string loggable_prompt(const LLMInvokeArgs& args, const std::string& prompt) {
    return args.privatePrompt ? "(本文は残さない: " + std::to_string(prompt.size()) + " バイト)" : prompt;
}

/** { ok: true, text, usage } | { ok: false, error } */
struct LLMResult {
    bool ok = false;
    std::string text;
    std::optional<TokenUsage> usage;
    std::string error;

    static LLMResult success(std::string text, std::optional<TokenUsage> usage = std::nullopt) {
        LLMResult r;
        r.ok = true;
        r.text = std::move(text);
        r.usage = std::move(usage);
        return r;
    }
    static LLMResult failure(std::string error) {
        LLMResult r;
        r.error = std::move(error);
        return r;
    }
};

class LLMClient {
public:
    virtual ~LLMClient() = default;
    virtual LLMResult invoke(const LLMInvokeArgs& args) = 0;
};

using LLMClientPtr = std::shared_ptr<LLMClient>;

} // namespace di::persona_engine
