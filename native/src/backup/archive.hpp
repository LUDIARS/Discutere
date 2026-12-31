#pragma once
// 学習データの tar.gz アーカイブ生成。
// 見出しは backup/tar_format、圧縮は infra/deflate (Boost.Beast の zlib)。本文は 256KiB ずつ流し、全体をメモリに載せない。
// Discatier KG + persona-engine.db + discutere.db を 1 本の tar.gz にまとめる。
// 存在しないターゲットは skip し、最低 1 件あればアーカイブする。cwd 相対パスで格納する。
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include "base/json.hpp"

namespace di::backup {

struct CreateArchiveArgs {
    /** アーカイブ対象 (ファイル or ディレクトリのパス) */
    std::vector<std::string> targets;
    /** 出力 tar.gz パス */
    std::string outFile;
    /** 相対パス基準 (既定 作業ディレクトリ) */
    std::optional<std::string> cwd;
};

struct CreateArchiveResult {
    std::string outFile;
    /** 実際に含めた cwd 相対パス */
    std::vector<std::string> included;
    /** 存在せず skip したターゲット */
    std::vector<std::string> skipped;
};

Json to_json(const CreateArchiveResult& r);

/**
 * 失敗 (対象が 1 件も無い・読めない・書けない・読んでいる間に縮んだ) は std::runtime_error。失敗したら作りかけの
 * outFile は消す。outFile 自身が対象のディレクトリの中にあるときは入れない。
 */
CreateArchiveResult create_archive(const CreateArchiveArgs& args);

} // namespace di::backup
