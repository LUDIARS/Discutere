#include "spec_extract/extract.hpp"

#include <algorithm>
#include <stdexcept>
#include <vector>

#include "base/strings.hpp"
#include "spec_extract/docx_text.hpp"
#include "spec_extract/zip_archive.hpp"

namespace di::spec_extract {

namespace {

/** name が <prefix><数字>.xml か (大文字小文字は区別しない)。 */
bool is_numbered_part(std::string_view name, std::string_view prefix) {
    const std::string lower = str::to_lower_ascii(name);
    if (!str::starts_with(lower, prefix) || !str::ends_with(lower, ".xml")) return false;
    const std::string_view digits = std::string_view(lower).substr(prefix.size(), lower.size() - prefix.size() - 4);
    return !digits.empty() && std::all_of(digits.begin(), digits.end(), [](char c) { return c >= '0' && c <= '9'; });
}

bool is_pptx_text_part(std::string_view name) {
    return is_numbered_part(name, "ppt/slides/slide") || is_numbered_part(name, "ppt/notesslides/notesslide");
}

bool is_xlsx_text_part(std::string_view name) {
    return str::iequals_ascii(name, "xl/sharedStrings.xml") || is_numbered_part(name, "xl/worksheets/sheet");
}

/** 選んだ部品のタグを落とした文字を、名前の順に並べる。 */
std::string parts_text(std::string_view bytes, bool (*wanted)(std::string_view)) {
    ZipArchive zip(bytes);
    std::vector<std::string> names;
    for (const auto& entry : zip.entries())
        if (wanted(entry.name)) names.push_back(entry.name);
    std::sort(names.begin(), names.end());
    names.erase(std::unique(names.begin(), names.end()), names.end());
    std::vector<std::string> parts;
    for (const auto& name : names) {
        auto text = str::strip_html(str::sanitize_utf8(zip.read(*zip.find(name))));
        if (!text.empty()) parts.push_back(std::move(text));
    }
    return str::join(parts, "\n\n");
}

std::string require_text(std::string text, const char* message) {
    text = str::trim(str::sanitize_utf8(text));
    if (text.empty()) throw std::runtime_error(message);
    return text;
}

} // namespace

std::optional<Format> parse_format(std::string_view name) {
    if (name == "pdf") return Format::pdf;
    if (name == "docx") return Format::docx;
    if (name == "pptx") return Format::pptx;
    if (name == "xlsx") return Format::xlsx;
    if (name == "doc") return Format::doc;
    return std::nullopt;
}

std::string extract(Format format, std::string_view bytes) {
    switch (format) {
        case Format::pdf:
            return require_text(pdf_text(bytes), "PDF からテキストを抽出できませんでした (本文が空)");
        case Format::docx: {
            ZipArchive zip(bytes);
            return require_text(docx_text(zip), "DOCX からテキストを抽出できませんでした (本文が空)");
        }
        case Format::pptx:
            return require_text(parts_text(bytes, is_pptx_text_part), "PPTX text was not found");
        case Format::xlsx:
            return require_text(parts_text(bytes, is_xlsx_text_part), "XLSX text was not found");
        case Format::doc:
            return legacy_doc_text(bytes);
    }
    throw std::runtime_error("unknown format");
}

} // namespace di::spec_extract
