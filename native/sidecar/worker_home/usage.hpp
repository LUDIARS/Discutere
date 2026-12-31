#pragma once
// 常駐ワーカーの LLM 使用量の回収 (#135)。
//
// 常駐ワーカー (Lictor がラップする Claude Code) は、発話を送るときに使用量を返さない。代わりに、Lictor が
// 固定した会話の記録 (JSONL、LICTOR_TRANSCRIPT_FILE) の assistant の行にある message.usage を読む。
// llm_call_log は呼び出しごとに 1 行で、集計は行を足し合わせる。そのため 1 回の送信で報告するのは、累積ではなく
// 「前回の送信の後に増えた分」にする。どこまで数えたかは、数えた行の数 (カーソル) で持ち越す。
//
// 分かっている制約: 金額は記録に無いのでトークンだけ。送信の時点でまだ書かれていない行は、次の送信で拾う。
#include <cstddef>
#include <istream>
#include <optional>
#include <string>

#include "base/json.hpp"

namespace di::worker_home {

struct UsageDelta {
    /** まだ数えていない行の合計。無ければ nullopt。model は最後に見たもの。 */
    std::optional<Json> usage;
    /** 使用量を持つ assistant の行の、今の総数 (次のカーソル)。 */
    std::size_t count = 0;
};

/** 壊れた行・assistant でない行は数えない。 */
UsageDelta usage_delta(std::istream& transcript, std::size_t already_counted);

/** カーソル (整数 1 行)。読めなければ 0。 */
std::size_t read_cursor(const std::string& path);
/** 失敗しても次の送信で数え直すだけなので、結果は見なくてよい。 */
bool write_cursor(const std::string& path, std::size_t count);

} // namespace di::worker_home
