#include "middleware/requester_policy.hpp"

#include <algorithm>

#include "base/strings.hpp"

namespace di::middleware {

namespace {
std::vector<std::string> normalized(const std::vector<std::string>& ids) {
    std::vector<std::string> out;
    for (const auto& id : ids) {
        std::string t = str::trim(id);
        if (!t.empty() && std::find(out.begin(), out.end(), t) == out.end()) out.push_back(std::move(t));
    }
    return out;
}
} // namespace

RequesterPolicy::RequesterPolicy(const std::vector<std::string>& ids) : ids_(normalized(ids)) {}

bool RequesterPolicy::allows(const std::optional<std::string>& user_id) const {
    if (!user_id || user_id->empty()) return false;
    return std::find(ids_.begin(), ids_.end(), *user_id) != ids_.end();
}

RequesterPolicy resolve_requester_policy(const std::vector<std::string>& requester_ids, const std::vector<std::string>& admin_ids) {
    RequesterPolicy requesters(requester_ids);
    if (!requesters.empty()) return requesters;
    return RequesterPolicy(admin_ids);
}

} // namespace di::middleware
