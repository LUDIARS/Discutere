#include "spec_extract/xml_scanner.hpp"

#include <algorithm>
#include <array>
#include <stdexcept>

#include "base/strings.hpp"

namespace di::spec_extract {

namespace {

constexpr std::string_view kBroken = "invalid XML";

struct Namespace {
    std::string_view uri;
    std::string_view prefix;
};

// Transitional と Strict の両方。表に無い URI は文書の接頭辞のまま返す。
constexpr std::array kNamespaces{
    Namespace{"http://schemas.openxmlformats.org/wordprocessingml/2006/main", "w"},
    Namespace{"http://purl.oclc.org/ooxml/wordprocessingml/main", "w"},
    Namespace{"http://schemas.openxmlformats.org/markup-compatibility/2006", "mc"},
    Namespace{"http://schemas.openxmlformats.org/drawingml/2006/wordprocessingDrawing", "wp"},
    Namespace{"http://purl.oclc.org/ooxml/drawingml/wordprocessingDrawing", "wp"},
    Namespace{"urn:schemas-microsoft-com:vml", "v"},
    Namespace{"http://schemas.microsoft.com/office/word/2010/wordml", "w14"},
    Namespace{"http://schemas.openxmlformats.org/package/2006/relationships", "rel"},
};

bool is_space(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }

std::string_view trim_left(std::string_view s) {
    while (!s.empty() && is_space(s.front())) s.remove_prefix(1);
    return s;
}

/** 属性値の引用符の中にある '>' を飛ばして、タグの終わりを探す。 */
std::size_t tag_end(std::string_view xml, std::size_t from) {
    char quote = '\0';
    for (std::size_t i = from; i < xml.size(); ++i) {
        const char c = xml[i];
        if (quote != '\0') {
            if (c == quote) quote = '\0';
        } else if (c == '"' || c == '\'') {
            quote = c;
        } else if (c == '>') {
            return i;
        }
    }
    throw std::runtime_error(std::string(kBroken));
}

std::size_t find_after(std::string_view xml, std::string_view token, std::size_t from) {
    const auto at = xml.find(token, from);
    if (at == std::string_view::npos) throw std::runtime_error(std::string(kBroken));
    return at + token.size();
}

} // namespace

std::optional<std::string> XmlEvent::attribute(std::string_view key) const {
    for (const auto& [k, v] : attributes)
        if (k == key) return v;
    return std::nullopt;
}

XmlScanner::XmlScanner(std::string_view xml) : xml_(xml) {
    if (str::starts_with(xml_, "\xEF\xBB\xBF")) pos_ = 3;
}

std::string XmlScanner::canonical(std::string_view raw, bool attribute) const {
    const auto colon = raw.find(':');
    const std::string_view prefix = colon == std::string_view::npos ? std::string_view{} : raw.substr(0, colon);
    const std::string_view local = colon == std::string_view::npos ? raw : raw.substr(colon + 1);
    if (attribute && prefix.empty()) return std::string(local);  // 接頭辞の無い属性は名前空間に入らない
    const auto it = std::find_if(bindings_.rbegin(), bindings_.rend(), [&](const auto& b) { return b.first == prefix; });
    if (it == bindings_.rend()) return std::string(raw);
    return it->second.empty() ? std::string(local) : it->second + ":" + std::string(local);
}

XmlEvent XmlScanner::open_tag(std::string_view inside) {
    if (!inside.empty() && inside.back() == '/') {
        pending_close_ = true;
        inside.remove_suffix(1);
    }
    std::size_t n = 0;
    while (n < inside.size() && !is_space(inside[n])) ++n;
    Scope scope;
    scope.raw_name = std::string(inside.substr(0, n));
    if (scope.raw_name.empty() || scopes_.size() >= kMaxXmlDepth) throw std::runtime_error(std::string(kBroken));

    std::vector<std::pair<std::string_view, std::string>> raw;
    std::string_view rest = trim_left(inside.substr(n));
    while (!rest.empty()) {
        const auto eq = rest.find('=');
        if (eq == std::string_view::npos) throw std::runtime_error(std::string(kBroken));
        std::string_view key = rest.substr(0, eq);
        while (!key.empty() && is_space(key.back())) key.remove_suffix(1);
        rest = trim_left(rest.substr(eq + 1));
        if (rest.empty() || (rest.front() != '"' && rest.front() != '\'')) throw std::runtime_error(std::string(kBroken));
        const auto close = rest.find(rest.front(), 1);
        if (close == std::string_view::npos) throw std::runtime_error(std::string(kBroken));
        raw.emplace_back(key, str::decode_entities(rest.substr(1, close - 1)));
        rest = trim_left(rest.substr(close + 1));
    }
    for (const auto& [key, value] : raw) {
        const bool default_ns = key == "xmlns";
        if (!default_ns && !str::starts_with(key, "xmlns:")) continue;
        const std::string prefix = default_ns ? std::string{} : std::string(key.substr(6));
        const auto known = std::find_if(kNamespaces.begin(), kNamespaces.end(), [&](const Namespace& ns) { return ns.uri == value; });
        bindings_.emplace_back(prefix, known == kNamespaces.end() ? prefix : std::string(known->prefix));
        ++scope.bindings;
    }
    XmlEvent event;
    event.kind = XmlEvent::Kind::start;
    event.name = scope.name = canonical(scope.raw_name, false);
    for (auto& [key, value] : raw)
        if (key != "xmlns" && !str::starts_with(key, "xmlns:")) event.attributes.emplace_back(canonical(key, true), std::move(value));
    scopes_.push_back(std::move(scope));
    return event;
}

XmlEvent XmlScanner::close_tag() {
    XmlEvent event;
    event.kind = XmlEvent::Kind::end;
    event.name = std::move(scopes_.back().name);
    bindings_.resize(bindings_.size() - scopes_.back().bindings);
    scopes_.pop_back();
    return event;
}

std::optional<XmlEvent> XmlScanner::next() {
    if (pending_close_) {
        pending_close_ = false;
        return close_tag();
    }
    while (pos_ < xml_.size()) {
        if (xml_[pos_] != '<') {
            const auto lt = std::min(xml_.find('<', pos_), xml_.size());
            XmlEvent event;
            event.text = str::decode_entities(xml_.substr(pos_, lt - pos_));
            pos_ = lt;
            return event;
        }
        const std::string_view rest = xml_.substr(pos_);
        if (str::starts_with(rest, "<!--")) {
            pos_ = find_after(xml_, "-->", pos_ + 4);
        } else if (str::starts_with(rest, "<![CDATA[")) {
            const std::size_t begin = pos_ + 9;
            pos_ = find_after(xml_, "]]>", begin);
            XmlEvent event;
            event.text = std::string(xml_.substr(begin, pos_ - 3 - begin));
            return event;
        } else if (str::starts_with(rest, "<?")) {
            pos_ = find_after(xml_, "?>", pos_ + 2);
        } else if (str::starts_with(rest, "<!")) {
            // DOCTYPE。OOXML には無い。実体の宣言を読まずに、文書ごと断る。
            throw std::runtime_error(std::string(kBroken) + ": DOCTYPE is not supported");
        } else if (str::starts_with(rest, "</")) {
            const auto gt = tag_end(xml_, pos_ + 2);
            std::string_view name = xml_.substr(pos_ + 2, gt - pos_ - 2);
            while (!name.empty() && is_space(name.back())) name.remove_suffix(1);
            if (scopes_.empty() || scopes_.back().raw_name != name) throw std::runtime_error(std::string(kBroken));
            pos_ = gt + 1;
            return close_tag();
        } else {
            const auto gt = tag_end(xml_, pos_ + 1);
            const std::string_view inside = xml_.substr(pos_ + 1, gt - pos_ - 1);
            pos_ = gt + 1;
            return open_tag(inside);
        }
    }
    if (!scopes_.empty()) throw std::runtime_error(std::string(kBroken));
    return std::nullopt;
}

} // namespace di::spec_extract
