#include "worker_home/callback.hpp"

#include <fstream>
#include <optional>

#include "base/fsutil.hpp"
#include "base/json.hpp"
#include "base/strings.hpp"
#include "worker_home/usage.hpp"

namespace di::worker_home {

namespace {

constexpr std::size_t kMaxReplyBytes = 4u << 20;

std::string env_value(const Context& context, const char* key) {
    const auto it = context.env.find(key);
    return it == context.env.end() ? std::string{} : it->second;
}

std::string base_url(const Context& context) {
    std::string base = env_value(context, "DI_CALLBACK_URL");
    while (!base.empty() && base.back() == '/') base.pop_back();
    return base;
}

std::string or_empty_mark(const std::string& value) { return value.empty() ? "(empty)" : value; }

/** 失敗したら、その内容。 */
std::optional<Outcome> post(const Context& context, const std::string& path, std::string body, const std::string& tag) {
    http::ClientRequest request;
    request.method = "POST";
    request.url = base_url(context) + path;
    request.headers.set("content-type", "application/json");
    request.body = std::move(body);
    request.allow_private_network = true;  // 同じ PC の Discutere へ送る
    const auto response = context.fetch(request);
    if (!response.transport_ok) return Outcome{1, tag + " fetch failed: " + response.error};
    if (!response.ok()) return Outcome{1, tag + " HTTP " + std::to_string(response.status) + ": " + str::js_slice(response.body, 0, 200)};
    return std::nullopt;
}

struct Cursor {
    std::string path;
    std::size_t count = 0;
};

/** 使用量を足した本文に書き換え、送った後に進めるカーソルを返す。足すものが無ければ本文はそのまま。 */
std::optional<Cursor> attach_usage(const std::string& transcript, std::string& body) {
    std::ifstream in(fs::to_path(transcript), std::ios::binary);
    if (!in) return std::nullopt;
    Cursor cursor{transcript + ".di-usage-cursor"};
    const auto delta = usage_delta(in, read_cursor(cursor.path));
    if (!delta.usage) return std::nullopt;
    auto reply = parse_json(body, {kMaxReplyBytes, 100'000, 32});
    if (!reply || !reply->is_object()) return std::nullopt;
    (*reply)["usage"] = *delta.usage;
    body = json_stringify(*reply);
    cursor.count = delta.count;
    return cursor;
}

} // namespace

Outcome register_worker(const Context& context) {
    const std::string tag = "[register]";
    const std::string base = base_url(context);
    const std::string worker = env_value(context, "DI_WORKER_ID");
    const std::string port_text = env_value(context, "LICTOR_PORT");
    const auto port = str::parse_int(port_text);
    if (base.empty() || worker.empty() || !port)
        return {1, tag + " missing env: DI_CALLBACK_URL=" + or_empty_mark(base) + " DI_WORKER_ID=" + or_empty_mark(worker) +
                       " LICTOR_PORT=" + or_empty_mark(port_text)};
    Json body = {{"workerId", worker}, {"lictorPort", *port}};
    const auto pid = str::parse_int(env_value(context, "LICTOR_PID")).value_or(0);
    if (pid > 0) body["lictorPid"] = pid;
    if (auto failed = post(context, "/internal/worker/register", json_stringify(body), tag)) return *failed;
    return {0, tag + " ok worker=" + worker + " port=" + std::to_string(*port) +
                   " lictorPid=" + (pid > 0 ? std::to_string(pid) : "(unknown)")};
}

Outcome send_reply(const Context& context, const std::string& file) {
    const std::string tag = "[send]";
    if (base_url(context).empty()) return {1, tag + " DI_CALLBACK_URL is required"};
    auto body = fs::read_file(file, kMaxReplyBytes);
    if (!body) return {1, tag + " cannot read " + file};
    const std::string transcript = env_value(context, "LICTOR_TRANSCRIPT_FILE");
    const auto cursor = transcript.empty() ? std::nullopt : attach_usage(transcript, *body);
    if (auto failed = post(context, "/internal/worker/utterance", std::move(*body), tag)) return *failed;
    // 送れてから進める。送れなかった分は、次の送信でもう一度数える。
    if (cursor) write_cursor(cursor->path, cursor->count);
    return {0, tag + " ok " + file};
}

} // namespace di::worker_home
