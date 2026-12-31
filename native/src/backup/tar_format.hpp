#pragma once
// tar (POSIX ustar + pax) の見出しを作る純粋関数。書き出しと走査は backup/archive.cpp。
// 所有者・グループは入れない (別の PC で展開しても同じになる。移植前の tar パッケージの portable と同じ)。
#include <cstdint>
#include <string>
#include <string_view>

namespace di::backup::tar {

inline constexpr std::size_t kBlockBytes = 512;

enum class EntryType : char { file = '0', symlink = '2', directory = '5' };

struct Entry {
    /** 区切りは '/'。ディレクトリも末尾に '/' を付けずに渡す (見出しでは付く)。 */
    std::string path;
    EntryType type = EntryType::file;
    std::uint64_t size = 0;
    /** UNIX 時刻 (秒)。負の値は 0 にする。 */
    std::int64_t mtime = 0;
    bool executable = false;
    /** symlink の指す先。 */
    std::string link;
};

/**
 * 1 件分の見出し (512 バイトの倍数)。ustar の欄に入らない値 (100 バイトを超えるか ASCII でないパス、8GiB 以上の大きさ) は、
 * 手前に pax の拡張見出しを置いて表す。
 */
std::string header(const Entry& entry);

/** size バイトの本文の後ろに置く詰め物の長さ。 */
std::size_t padding(std::uint64_t size);

/** 末尾 (ゼロの 2 ブロック)。 */
std::string trailer();

} // namespace di::backup::tar
