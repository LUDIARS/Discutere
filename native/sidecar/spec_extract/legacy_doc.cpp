#include <cstdint>
#include <stdexcept>

#include "base/strings.hpp"
#include "spec_extract/extract.hpp"

namespace di::spec_extract {

namespace {

constexpr std::size_t kMinRun = 4;
constexpr std::size_t kMinText = 10;

bool is_blank(std::uint32_t c) { return c == '\t' || c == '\r' || c == '\n'; }

/** 1 バイト文字の、4 文字以上続く並び。 */
std::string ascii_runs(std::string_view bytes) {
    std::string out, run;
    const auto flush = [&] {
        if (run.size() >= kMinRun) out += (out.empty() ? "" : " ") + run;
        run.clear();
    };
    for (const char ch : bytes) {
        const auto c = static_cast<unsigned char>(ch);
        if ((c >= 0x20 && c <= 0x7e) || is_blank(c)) run.push_back(ch);
        else flush();
    }
    flush();
    return out;
}

/** UTF-16LE (偶数の位置から) の、4 文字以上続く並び。 */
std::string utf16_runs(std::string_view bytes) {
    std::string out, run;
    const auto flush = [&] {
        const std::string trimmed = str::trim(run);
        if (str::js_length(trimmed) >= kMinRun) out += (out.empty() ? "" : " ") + trimmed;
        run.clear();
    };
    for (std::size_t i = 0; i + 1 < bytes.size(); i += 2) {
        const std::uint32_t code = static_cast<unsigned char>(bytes[i]) | (static_cast<std::uint32_t>(static_cast<unsigned char>(bytes[i + 1])) << 8);
        if (is_blank(code) || (code >= 0x20 && code <= 0xd7ff)) str::append_utf8(run, code);
        else flush();
    }
    flush();
    return out;
}

} // namespace

std::string legacy_doc_text(std::string_view bytes) {
    const std::string ascii = ascii_runs(bytes);
    const std::string wide = utf16_runs(bytes);
    const std::string text = str::squish(str::js_length(wide) > ascii.size() ? wide : ascii);
    if (str::js_length(text) < kMinText)
        throw std::runtime_error("legacy DOC text could not be extracted. Convert to DOCX if possible.");
    return text;
}

} // namespace di::spec_extract
