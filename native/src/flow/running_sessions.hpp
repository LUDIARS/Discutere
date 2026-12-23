#pragma once
// このプロセスで進行中の議論/改善 (session_id)。入口 (Web / Slack など) に関係なく run_flow が印を付ける。
// 途中で止まった議論のやり直しで、まだ動いている議論を二重に始めないために使う。
#include <string>

namespace di::flow {

/** 生きている間だけ「進行中」とする。同じ session_id が重なっても数で管理する。 */
class RunningSession {
public:
    explicit RunningSession(std::string session_id);
    ~RunningSession();
    RunningSession(const RunningSession&) = delete;
    RunningSession& operator=(const RunningSession&) = delete;

private:
    std::string session_id_;
};

bool is_session_running(const std::string& session_id);

} // namespace di::flow
