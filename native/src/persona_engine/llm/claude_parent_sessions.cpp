#include "persona_engine/llm/claude_parent_sessions.hpp"

#include <algorithm>

namespace di::persona_engine {

ClaudeParentSessions::ClaudeParentSessions(std::size_t capacity) : capacity_(std::max<std::size_t>(1, capacity)) {}

std::shared_ptr<ClaudeParentSessions::Entry> ClaudeParentSessions::entry_for(const std::string& key) {
    std::lock_guard<std::mutex> lock(mu_);
    order_.remove(key);
    order_.push_front(key);
    auto it = entries_.find(key);
    if (it != entries_.end()) return it->second;
    auto entry = std::make_shared<Entry>();
    entries_.emplace(key, entry);
    while (entries_.size() > capacity_ && !order_.empty()) {
        entries_.erase(order_.back());
        order_.pop_back();
    }
    return entry;
}

std::optional<std::string> ClaudeParentSessions::get_or_create(const std::string& key, const Create& create) {
    auto entry = entry_for(key);
    // 同じ前置きの作成は 1 回だけ (ほかの前置きの呼び出しは待たせない)。
    std::lock_guard<std::mutex> creating(entry->creating);
    if (entry->id) return entry->id;
    auto id = create ? create() : std::nullopt;
    if (id && !id->empty()) entry->id = id;
    return entry->id;
}

void ClaudeParentSessions::evict(const std::string& key) {
    std::lock_guard<std::mutex> lock(mu_);
    entries_.erase(key);
    order_.remove(key);
}

std::size_t ClaudeParentSessions::size() const {
    std::lock_guard<std::mutex> lock(mu_);
    return entries_.size();
}

std::string claude_parent_key(const std::optional<std::string>& model, const std::optional<std::string>& system,
                              const std::string& shared_context, bool conversation_only) {
    // 区切りは本文に出てこない制御文字。長さも入れて境界のずれで別の前置きが同じ key にならないようにする。
    const std::string sys = system.value_or("");
    return model.value_or("") + '\x1f' + (conversation_only ? "c" : "a") + '\x1f' + std::to_string(sys.size()) + '\x1f' +
           sys + '\x1f' + shared_context;
}

} // namespace di::persona_engine
