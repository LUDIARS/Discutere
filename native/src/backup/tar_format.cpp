#include "backup/tar_format.hpp"

#include <algorithm>
#include <stdexcept>

namespace di::backup::tar {

namespace {

constexpr std::size_t kNameBytes = 100;
constexpr std::uint64_t kMaxOctalSize = 077777777777ULL;  // 11 桁の 8 進

void put(std::string& block, std::size_t offset, std::size_t width, std::string_view value) {
    const std::size_t n = std::min(width, value.size());
    std::copy_n(value.begin(), n, block.begin() + static_cast<std::ptrdiff_t>(offset));
}

/** width - 1 桁の 8 進 + NUL。 */
void put_octal(std::string& block, std::size_t offset, std::size_t width, std::uint64_t value) {
    for (std::size_t i = width - 1; i-- > 0;) {
        block[offset + i] = static_cast<char>('0' + (value & 7));
        value >>= 3;
    }
}

std::string ustar_block(std::string_view name, char type, std::uint64_t size, std::uint64_t mtime, unsigned mode, std::string_view link) {
    std::string b(kBlockBytes, '\0');
    put(b, 0, kNameBytes, name);
    put_octal(b, 100, 8, mode);
    put_octal(b, 108, 8, 0);
    put_octal(b, 116, 8, 0);
    put_octal(b, 124, 12, size);
    put_octal(b, 136, 12, mtime);
    put(b, 148, 8, "        ");  // チェックサムの欄は空白として数える
    b[156] = type;
    put(b, 157, kNameBytes, link);
    put(b, 257, 6, std::string_view("ustar\0", 6));
    put(b, 263, 2, "00");
    std::uint64_t sum = 0;
    for (const char c : b) sum += static_cast<unsigned char>(c);
    put_octal(b, 148, 7, sum);
    b[155] = ' ';
    return b;
}

/** pax の 1 行 "<全体の長さ> <key>=<value>\n"。長さは自分の桁数も含む。 */
std::string pax_record(std::string_view key, std::string_view value) {
    const std::size_t body = key.size() + value.size() + 3;  // ' ' '=' '\n'
    std::size_t total = body + std::to_string(body).size();
    if (body + std::to_string(total).size() != total) total = body + std::to_string(total).size();
    return std::to_string(total) + " " + std::string(key) + "=" + std::string(value) + "\n";
}

bool fits_name(std::string_view s) {
    return s.size() <= kNameBytes && std::all_of(s.begin(), s.end(), [](char c) { return static_cast<unsigned char>(c) < 0x80; });
}

} // namespace

std::size_t padding(std::uint64_t size) {
    return static_cast<std::size_t>((kBlockBytes - size % kBlockBytes) % kBlockBytes);
}

std::string trailer() { return std::string(2 * kBlockBytes, '\0'); }

std::string header(const Entry& entry) {
    if (entry.path.empty() || entry.path.find('\0') != std::string::npos) throw std::runtime_error("tar: invalid path");
    const bool dir = entry.type == EntryType::directory;
    const std::string path = dir ? entry.path + "/" : entry.path;
    const std::uint64_t size = entry.type == EntryType::file ? entry.size : 0;
    const auto mtime = static_cast<std::uint64_t>(std::clamp<std::int64_t>(entry.mtime, 0, static_cast<std::int64_t>(kMaxOctalSize)));

    std::string pax;
    if (!fits_name(path)) pax += pax_record("path", path);
    if (!fits_name(entry.link)) pax += pax_record("linkpath", entry.link);
    if (size > kMaxOctalSize) pax += pax_record("size", std::to_string(size));

    std::string out;
    if (!pax.empty()) {
        out += ustar_block("PaxHeader", 'x', pax.size(), mtime, 0644, {});
        out += pax;
        out.append(padding(pax.size()), '\0');
    }
    const unsigned mode = dir || entry.executable ? 0755 : 0644;
    out += ustar_block(path, static_cast<char>(entry.type), std::min(size, kMaxOctalSize), mtime, mode, entry.link);
    return out;
}

} // namespace di::backup::tar
