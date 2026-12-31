#include "opinion_survey/job_board.hpp"

#include <stdexcept>

#include "base/executor.hpp"
#include "base/log.hpp"

namespace di::opinion_survey {

void JobBoard::finish(const std::string& id) {
    std::lock_guard lock(m_);
    active_.erase(id);
    idle_.notify_all();
}

bool JobBoard::start(const std::string& id, std::function<void()> work) {
    {
        std::lock_guard lock(m_);
        if (!active_.insert(id).second) return false;
    }
    const bool queued = background_executor().submit([this, id, work = std::move(work)] {
        try {
            work();
        } catch (const std::exception& e) {
            log::warn("[opinion-survey] 背景の仕事が失敗: " + std::string(e.what()));
        }
        finish(id);
    });
    if (!queued) finish(id);
    return queued;
}

std::string JobBoard::status_of(const std::string& id, const std::string& stored) const {
    std::lock_guard lock(m_);
    // 受け付けてから書き込みが追いつくまでの間も、進行中と答える (画面が前の結果を新しい結果と取り違えないように)。
    if (active_.contains(id)) return stored == "planning" ? stored : "running";
    return stored == "planning" || stored == "running" ? "interrupted" : stored;
}

bool JobBoard::wait_idle(std::chrono::milliseconds timeout) {
    std::unique_lock lock(m_);
    return idle_.wait_for(lock, timeout, [&] { return active_.empty(); });
}

} // namespace di::opinion_survey
