#include "spec_extract/zip_archive.hpp"

#include <algorithm>
#include <stdexcept>

#include "base/strings.hpp"
#include "flow/contracts/spec_zip_entry_contract.hpp"
#include "infra/deflate.hpp"

namespace di::spec_extract {

namespace {

constexpr std::uint32_t kEndSignature = 0x06054b50;
constexpr std::uint32_t kCentralSignature = 0x02014b50;
constexpr std::uint32_t kLocalSignature = 0x04034b50;
constexpr std::size_t kEndBytes = 22;
constexpr std::size_t kCentralBytes = 46;
constexpr std::size_t kLocalBytes = 30;
constexpr std::size_t kMaxCommentBytes = 0xffff;

/** 範囲を確かめてから little endian の n バイトを読む。 */
std::uint32_t read_le(std::string_view b, std::size_t offset, std::size_t n) {
    if (offset > b.size() || b.size() - offset < n) throw std::runtime_error("invalid ZIP central directory");
    std::uint32_t v = 0;
    for (std::size_t i = n; i-- > 0;) v = (v << 8) | static_cast<unsigned char>(b[offset + i]);
    return v;
}

std::size_t find_end_record(std::string_view b) {
    if (b.size() >= kEndBytes) {
        const std::size_t last = b.size() - kEndBytes;
        const std::size_t first = last > kMaxCommentBytes ? last - kMaxCommentBytes : 0;
        for (std::size_t i = last + 1; i-- > first;)
            if (read_le(b, i, 4) == kEndSignature) return i;
    }
    throw std::runtime_error("ZIP central directory was not found");
}

} // namespace

ZipArchive::ZipArchive(std::string_view bytes) : bytes_(bytes) {
    const std::size_t end = find_end_record(bytes);
    const std::uint32_t count = read_le(bytes, end + 10, 2);
    std::size_t off = read_le(bytes, end + 16, 4);
    for (std::uint32_t i = 0; i < count; ++i) {
        if (read_le(bytes, off, 4) != kCentralSignature) throw std::runtime_error("invalid ZIP central directory");
        const std::size_t name_len = read_le(bytes, off + 28, 2);
        const std::size_t skip = name_len + read_le(bytes, off + 30, 2) + read_le(bytes, off + 32, 2);
        Entry e;
        e.method = static_cast<std::uint16_t>(read_le(bytes, off + 10, 2));
        e.compressed_size = read_le(bytes, off + 20, 4);
        e.local_offset = read_le(bytes, off + 42, 4);
        if (bytes.size() - off < kCentralBytes + name_len) throw std::runtime_error("invalid ZIP central directory");
        e.name = str::sanitize_utf8(bytes.substr(off + kCentralBytes, name_len));
        entries_.push_back(std::move(e));
        off += kCentralBytes + skip;
    }
}

const ZipArchive::Entry* ZipArchive::find(std::string_view name) const {
    const auto it = std::find_if(entries_.rbegin(), entries_.rend(), [&](const Entry& e) { return e.name == name; });
    return it == entries_.rend() ? nullptr : &*it;
}

std::string ZipArchive::read(const Entry& entry) {
    const std::size_t limit = std::min(kMaxZipEntryBytes, kMaxZipTotalBytes - total_);
    std::string out;
    try {
        const std::size_t local = entry.local_offset;
        if (read_le(bytes_, local, 4) != kLocalSignature) throw std::runtime_error("invalid ZIP local header");
        const std::size_t start = local + kLocalBytes + read_le(bytes_, local + 26, 2) + read_le(bytes_, local + 28, 2);
        if (start > bytes_.size() || bytes_.size() - start < entry.compressed_size)
            throw std::runtime_error("entry is outside the file");
        const std::string_view data = bytes_.substr(start, entry.compressed_size);
        if (entry.method == 0) {
            if (data.size() > limit) throw std::runtime_error("expanded size limit exceeded");
            out = std::string(data);
        } else if (entry.method == 8) {
            out = deflate::inflate_raw(data, limit);
        } else {
            throw std::runtime_error("unsupported compression method " + std::to_string(entry.method));
        }
    } catch (const std::exception& e) {
        throw std::runtime_error("ZIP extraction failed (expanded size limit " + std::to_string(limit) + " bytes): " + e.what());
    }
    if (const auto broken = flow::contracts::spec_zip_entry_post(out.size(), limit)) throw std::runtime_error(*broken);
    total_ += out.size();
    return out;
}

} // namespace di::spec_extract
