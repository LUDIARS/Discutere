#pragma once
// 背景で進める調査の札。同じ調査を二重に走らせず、このプロセスで進行中のものを覚える。
// 札は再起動で消えるので、DB の planning / running と食い違えば中断とわかる。
#include <chrono>
#include <condition_variable>
#include <functional>
#include <mutex>
#include <set>
#include <string>

namespace di::opinion_survey {

class JobBoard {
public:
    /** 1 件を背景で進める。同じ調査が進行中か、混み合っていれば false。札は進行中の仕事より長生きすること (static に置く)。 */
    bool start(const std::string& id, std::function<void()> work);
    /** 保存された状態を、今も進んでいるかに合わせて読み替える。 */
    std::string status_of(const std::string& id, const std::string& stored) const;
    /** テスト用: 積んだ仕事が終わるまで待つ。 */
    bool wait_idle(std::chrono::milliseconds timeout);

private:
    void finish(const std::string& id);
    mutable std::mutex m_;
    std::set<std::string> active_;
    std::condition_variable idle_;
};

} // namespace di::opinion_survey
