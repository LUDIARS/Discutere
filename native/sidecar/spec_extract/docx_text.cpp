#include "spec_extract/docx_text.hpp"

#include <algorithm>
#include <array>
#include <stdexcept>
#include <utility>

#include "base/strings.hpp"
#include "spec_extract/xml_scanner.hpp"

namespace di::spec_extract {

namespace {

using Kind = XmlEvent::Kind;

/** 本文と、いまの段落の後ろへ回す文字 (古い形式の図の中のテキスト枠)。 */
struct Sink {
    std::string text;
    std::string after_paragraph;
};

// 中身をそのまま読む要素。ここにも handle にも無い要素は、中身ごと読み飛ばす。
constexpr std::array<std::string_view, 16> kTransparent{
    "w:document", "w:body",   "w:r",         "w:hyperlink", "w:tbl",    "w:tc",      "w:ins",           "w:object",
    "w:smartTag", "w:drawing", "v:roundrect", "v:shape",     "v:textbox", "v:group", "w:txbxContent", "v:rect"};

class BodyReader {
public:
    explicit BodyReader(std::string_view xml) : xml_(xml) {}

    std::string read() {
        Sink sink;
        while (auto event = xml_.next())
            if (event->kind == Kind::start) handle(*event, sink);
        return std::move(sink.text);
    }

private:
    XmlEvent expect() {
        auto event = xml_.next();
        if (!event) throw std::runtime_error("invalid XML");
        return std::move(*event);
    }

    void skip() {
        for (std::size_t depth = 1; depth > 0;) {
            const auto kind = expect().kind;
            if (kind == Kind::start) ++depth;
            if (kind == Kind::end) --depth;
        }
    }

    /** 開いている要素の直下の要素ごとに visit を呼ぶ。visit はその要素を終わりまで読む。 */
    template <class Visit>
    void children(Visit&& visit) {
        while (true) {
            const auto event = expect();
            if (event.kind == Kind::end) return;
            if (event.kind == Kind::start) visit(event);
        }
    }

    void read_children(Sink& sink) {
        children([&](const XmlEvent& child) { handle(child, sink); });
    }

    /** 直下に name があるか (要素は終わりまで読む)。 */
    bool has_child(std::string_view name) {
        bool found = false;
        children([&](const XmlEvent& child) {
            found = found || child.name == name;
            skip();
        });
        return found;
    }

    void handle(const XmlEvent& event, Sink& sink) {
        const std::string& name = event.name;
        if (name == "w:p") return paragraph(sink);
        if (name == "w:t") return text(sink);
        if (name == "w:tr") return row(sink);
        if (name == "w:sdt") return content_control(sink);
        if (name == "w:pict") return picture(sink);
        if (name == "mc:AlternateContent") {
            return children([&](const XmlEvent& child) { child.name == "mc:Fallback" ? read_children(sink) : skip(); });
        }
        if (name == "w:tab") sink.text += "\t";
        if (name == "w:noBreakHyphen") sink.text += "\xE2\x80\x91";
        if (name == "w:softHyphen") sink.text += "\xC2\xAD";
        if (std::find(kTransparent.begin(), kTransparent.end(), name) != kTransparent.end()) return read_children(sink);
        skip();
    }

    void text(Sink& sink) {
        while (true) {
            const auto event = expect();
            if (event.kind == Kind::end) return;
            if (event.kind == Kind::text) sink.text += event.text;
            if (event.kind == Kind::start) skip();
        }
    }

    void paragraph(Sink& sink) {
        Sink own;
        own.text = std::exchange(joined_, {});
        bool deleted = false;
        children([&](const XmlEvent& child) {
            if (child.name != "w:pPr") return handle(child, own);
            children([&](const XmlEvent& property) {
                if (property.name == "w:rPr") deleted = has_child("w:del") || deleted;
                else skip();
            });
        });
        if (deleted) {
            // 段落の区切りが削除されている: 中身は次の段落につながる
            joined_ = std::move(own.text);
            return;
        }
        sink.text += own.text + "\n\n" + own.after_paragraph;
    }

    void row(Sink& sink) {
        Sink own;
        bool deleted = false;
        children([&](const XmlEvent& child) {
            if (child.name == "w:trPr") deleted = has_child("w:del") || deleted;
            else handle(child, own);
        });
        if (deleted) return;
        sink.text += own.text;
        sink.after_paragraph += own.after_paragraph;
    }

    void content_control(Sink& sink) {
        Sink own;
        bool checkbox = false;
        children([&](const XmlEvent& child) {
            if (child.name == "w:sdtPr") checkbox = has_child("w14:checkbox") || checkbox;
            else if (child.name == "w:sdtContent") read_children(own);
            else skip();
        });
        if (checkbox && !own.text.empty()) {
            // チェックボックスの記号 (先頭の 1 文字) は本文ではない
            std::size_t first = 0;
            str::next_codepoint(own.text, first);
            own.text.erase(0, first);
        }
        sink.text += own.text;
        sink.after_paragraph += own.after_paragraph;
    }

    void picture(Sink& sink) {
        Sink own;
        read_children(own);
        sink.after_paragraph += own.text + own.after_paragraph;
    }

    XmlScanner xml_;
    std::string joined_;
};

/** 本文の部品の名前。関係の表 (_rels/.rels) に従い、無ければ word/document.xml。 */
std::string main_part(ZipArchive& zip) {
    if (const auto* rels = zip.find("_rels/.rels")) {
        const std::string xml = zip.read(*rels);
        XmlScanner scanner(xml);
        while (auto event = scanner.next()) {
            if (event->kind != Kind::start || event->name != "rel:Relationship") continue;
            if (!str::ends_with(event->attribute("Type").value_or(""), "/officeDocument")) continue;
            std::string target = event->attribute("Target").value_or("");
            if (str::starts_with(target, "/")) target.erase(0, 1);
            if (zip.find(target)) return target;
        }
    }
    return "word/document.xml";
}

} // namespace

std::string docx_text(ZipArchive& zip) {
    const auto* entry = zip.find(main_part(zip));
    if (!entry) throw std::runtime_error("Could not find main document part. Are you sure this is a valid .docx file?");
    const std::string xml = zip.read(*entry);
    return BodyReader(xml).read();
}

} // namespace di::spec_extract
