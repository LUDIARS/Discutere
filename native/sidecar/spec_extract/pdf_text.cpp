// PDF の文字の取り出し。PDF の解釈は PDFium (Chromium の PDF 部品、版は cmake/DiDependencies.cmake で固定) に任せる。
#include <fpdf_text.h>
#include <fpdfview.h>

#include <cstdint>
#include <memory>
#include <stdexcept>
#include <type_traits>
#include <vector>

#include "base/strings.hpp"
#include "spec_extract/extract.hpp"

namespace di::spec_extract {

namespace {

struct Library {
    Library() {
        FPDF_LIBRARY_CONFIG config{};
        config.version = 2;
        FPDF_InitLibraryWithConfig(&config);
    }
    ~Library() { FPDF_DestroyLibrary(); }
    Library(const Library&) = delete;
    Library& operator=(const Library&) = delete;
};

template <auto Close>
struct Closer {
    template <class T>
    void operator()(T* handle) const {
        Close(handle);
    }
};
using Document = std::unique_ptr<std::remove_pointer_t<FPDF_DOCUMENT>, Closer<FPDF_CloseDocument>>;
using Page = std::unique_ptr<std::remove_pointer_t<FPDF_PAGE>, Closer<FPDF_ClosePage>>;
using TextPage = std::unique_ptr<std::remove_pointer_t<FPDF_TEXTPAGE>, Closer<FPDFText_ClosePage>>;

const char* load_error() {
    switch (FPDF_GetLastError()) {
        case FPDF_ERR_PASSWORD: return "PDF にパスワードがかかっています";
        case FPDF_ERR_SECURITY: return "対応していない保護のかかった PDF です";
        default: return "PDF を読めません (壊れているか PDF ではありません)";
    }
}

/** UTF-16 を UTF-8 に。改行は \n に揃え、PDFium が行末の分割ハイフンに使う U+0002 / U+FFFE は '-' に戻す。 */
std::string to_utf8(const std::vector<unsigned short>& units, std::size_t count) {
    std::string out;
    for (std::size_t i = 0; i < count; ++i) {
        std::uint32_t cp = units[i];
        if (cp >= 0xD800 && cp <= 0xDBFF && i + 1 < count && units[i + 1] >= 0xDC00 && units[i + 1] <= 0xDFFF)
            cp = 0x10000 + ((cp - 0xD800) << 10) + (units[++i] - 0xDC00u);
        else if (cp >= 0xD800 && cp <= 0xDFFF)
            cp = 0xFFFD;
        if (cp == 0 || cp == '\r') continue;
        if (cp == 0x0002 || cp == 0xFFFE) cp = '-';
        str::append_utf8(out, cp);
    }
    return out;
}

std::string page_text(FPDF_DOCUMENT document, int index) {
    const Page page(FPDF_LoadPage(document, index));
    if (!page) return {};
    const TextPage text(FPDFText_LoadPage(page.get()));
    const int chars = text ? FPDFText_CountChars(text.get()) : 0;
    if (chars <= 0) return {};
    // 1 文字が UTF-16 の 2 単位になることがある。戻り値は終端の NUL を含む単位の数。
    std::vector<unsigned short> units(static_cast<std::size_t>(chars) * 2 + 1);
    const int written = FPDFText_GetText(text.get(), 0, chars * 2, units.data());
    return written > 1 ? str::trim(to_utf8(units, static_cast<std::size_t>(written) - 1)) : std::string{};
}

} // namespace

std::string pdf_text(std::string_view bytes) {
    const Library library;
    const Document document(FPDF_LoadMemDocument64(bytes.data(), bytes.size(), nullptr));
    if (!document) throw std::runtime_error(load_error());
    const int pages = FPDF_GetPageCount(document.get());
    std::string out;
    bool any = false;
    for (int i = 0; i < pages; ++i) {
        const std::string text = page_text(document.get(), i);
        any = any || !text.empty();
        out += text + "\n\n-- " + std::to_string(i + 1) + " of " + std::to_string(pages) + " --\n\n";
    }
    return any ? out : std::string{};
}

} // namespace di::spec_extract
