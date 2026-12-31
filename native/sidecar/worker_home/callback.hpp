#pragma once
// 常駐ワーカーから Discutere への知らせ。ワーカー (worker-home で動く claude / codex) が Bash で呼ぶ。
#include <functional>
#include <map>
#include <string>

#include "infra/http_client.hpp"

namespace di::worker_home {

struct Context {
    std::map<std::string, std::string> env;
    std::function<http::ClientResponse(const http::ClientRequest&)> fetch;
};

struct Outcome {
    int exit_code = 0;
    /** 成功なら標準出力、失敗なら標準エラーに 1 行で出す。 */
    std::string message;
};

/**
 * 起動の直後に 1 回: 自分の id と Lictor の port を知らせる。
 * 使う環境変数: DI_CALLBACK_URL / DI_WORKER_ID / LICTOR_PORT (必須)、LICTOR_PID (任意、止めるときに使う)。
 */
Outcome register_worker(const Context& context);

/**
 * 1 ターンの発話を送る。返信の JSON ファイルを、書かれたバイト列のまま送る (日本語を化けさせない)。
 * LICTOR_TRANSCRIPT_FILE があれば、前回から増えた使用量を usage に足す (このときだけ JSON を書き直す)。
 */
Outcome send_reply(const Context& context, const std::string& file);

} // namespace di::worker_home
