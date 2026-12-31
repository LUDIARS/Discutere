#pragma once
// Office 文書 (DOCX / PPTX / XLSX) の器になっている ZIP を読む。中央ディレクトリから名前を引き、要る項目だけを展開する。
// 上限: 1 項目 64MiB、合計 128MiB (展開後)。壊れた位置・長さは読む前に範囲を確かめる。
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace di::spec_extract {

inline constexpr std::size_t kMaxZipEntryBytes = 64u << 20;
inline constexpr std::size_t kMaxZipTotalBytes = 128u << 20;

class ZipArchive {
public:
    /** bytes は ZipArchive より長く生きること。中央ディレクトリが読めなければ std::runtime_error。 */
    explicit ZipArchive(std::string_view bytes);

    struct Entry {
        std::string name;
        std::uint16_t method = 0;
        std::uint32_t compressed_size = 0;
        std::uint32_t local_offset = 0;
    };

    const std::vector<Entry>& entries() const { return entries_; }
    /** 名前が同じ項目が複数あれば最後のもの。無ければ nullptr。 */
    const Entry* find(std::string_view name) const;
    /** 展開した中身。展開量は合計の上限に積む。失敗は std::runtime_error ("ZIP extraction failed ...")。 */
    std::string read(const Entry& entry);

private:
    std::string_view bytes_;
    std::vector<Entry> entries_;
    std::size_t total_ = 0;
};

} // namespace di::spec_extract
