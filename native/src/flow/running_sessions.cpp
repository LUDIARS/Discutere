#include "flow/running_sessions.hpp"

#include <mutex>
#include <set>
#include <utility>

namespace di::flow {

namespace {
struct Registry {
    std::mutex m;
    std::multiset<std::string> ids;
};
Registry& registry() {
    static Registry r;
    return r;
}
} // namespace

RunningSession::RunningSession(std::string session_id) : session_id_(std::move(session_id)) {
    std::lock_guard lock(registry().m);
    registry().ids.insert(session_id_);
}

RunningSession::~RunningSession() {
    std::lock_guard lock(registry().m);
    const auto it = registry().ids.find(session_id_);
    if (it != registry().ids.end()) registry().ids.erase(it);
}

bool is_session_running(const std::string& session_id) {
    std::lock_guard lock(registry().m);
    return registry().ids.contains(session_id);
}

} // namespace di::flow
