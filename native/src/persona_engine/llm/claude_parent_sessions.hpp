#pragma once
// @spec spec/feature/claude-context-fork.md — claude -p の親セッション (毎回同じ前置きを読み込ませた会話) の置き場。
// 同じ前置き (モデル・system・共有文脈) には同じ親を使い回し、発言は親から枝分かれさせる。親の作成は前置きごとに 1 回だけ
// 走らせ、同時に来た呼び出しは作成を待つ。件数の上限を超えたら古い親から忘れる (ディスク上の親の記録は消さない)。
#include <cstddef>
#include <functional>
#include <list>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>

namespace di::persona_engine {

class ClaudeParentSessions {
public:
    using Create = std::function<std::optional<std::string>()>;

    explicit ClaudeParentSessions(std::size_t capacity = 64);

    /** key の親セッション id。無ければ create で作る (失敗なら nullopt を返し、覚えない)。 */
    std::optional<std::string> get_or_create(const std::string& key, const Create& create);
    /** key の親を忘れる (枝分かれに失敗したとき。次の呼び出しで作り直す)。 */
    void evict(const std::string& key);
    [[nodiscard]] std::size_t size() const;

private:
    struct Entry {
        std::mutex creating;
        std::optional<std::string> id;
    };
    std::shared_ptr<Entry> entry_for(const std::string& key);

    std::size_t capacity_;
    mutable std::mutex mu_;
    std::map<std::string, std::shared_ptr<Entry>> entries_;
    std::list<std::string> order_;  // 先頭が最近使ったもの
};

/** 親セッションの key: モデル指定・system・共有文脈が同じなら同じ親。 */
std::string claude_parent_key(const std::optional<std::string>& model, const std::optional<std::string>& system,
                              const std::string& shared_context, bool conversation_only);

} // namespace di::persona_engine
