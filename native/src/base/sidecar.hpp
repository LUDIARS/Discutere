#pragma once
// 常駐サーバと別のプロセスで動かす部品 (native/sidecar) を呼ぶ。
//   サーバと同じディレクトリの実行ファイル (例 discutere-spec-extract) を引数配列で起動し (シェルを経由しない)、
//   標準入力に渡されたバイト列をそのまま流し、標準出力の JSON ({"ok":true,"result":...} / {"ok":false,"error":"..."}) を読む。
// 実行ファイルの場所は env DISCUTERE_SIDECAR_DIR (既定 動いている実行ファイルのディレクトリ)。
// リポのルートは env DISCUTERE_REPO_ROOT (既定 作業ディレクトリ)。
// 期限と出力上限を必ず課す。上限超過・期限切れ・壊れた出力は失敗として返す。
#include <chrono>
#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

#include "base/json.hpp"

namespace di::sidecar {

struct Options {
    std::chrono::milliseconds timeout{120'000};
    std::size_t max_output = 32u << 20;
    /** 出力 JSON の上限 (lorica で課金)。 */
    JsonLimits json_limits{32u << 20, 2'000'000, 64};
};

struct Result {
    bool ok = false;
    Json result;
    std::string error;
};

/** name は実行ファイルの名前 (拡張子なし。例 "discutere-spec-extract")。パスの区切りを含む名前は拒否する。 */
Result run(std::string_view name, const std::vector<std::string>& args, std::string stdin_data, const Options& options = {});

/** リポのルート (DISCUTERE_REPO_ROOT か作業ディレクトリ)。data/ の読み込みに使う。 */
std::string repo_root();

} // namespace di::sidecar
