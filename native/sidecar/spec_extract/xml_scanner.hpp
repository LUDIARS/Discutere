#pragma once
// OOXML の本文を前から順に読む、検証しない XML の字句読み。木は作らない。
// 名前空間は URI で解決し、よく使う接頭辞 ("w:" など) に揃えて返す (文書ごとに接頭辞が違ってもよい)。
// DTD・外部実体は扱わない (読み飛ばす)。実体参照は文字参照と XML の 5 つだけ。
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace di::spec_extract {

inline constexpr std::size_t kMaxXmlDepth = 256;

struct XmlEvent {
    enum class Kind { start, end, text };
    Kind kind = Kind::text;
    /** 揃えた接頭辞つきの名前 (start / end)。 */
    std::string name;
    std::vector<std::pair<std::string, std::string>> attributes;
    /** 文字列 (text)。実体参照は戻してある。 */
    std::string text;

    std::optional<std::string> attribute(std::string_view key) const;
};

class XmlScanner {
public:
    /** xml は XmlScanner より長く生きること。 */
    explicit XmlScanner(std::string_view xml);
    /** 次の出来事。終わりなら nullopt。"<a/>" は start と end の 2 つになる。開始と終了が合わない・深すぎるときは std::runtime_error。 */
    std::optional<XmlEvent> next();

private:
    struct Scope {
        std::string raw_name;
        std::string name;
        std::size_t bindings = 0;
    };
    XmlEvent open_tag(std::string_view inside);
    XmlEvent close_tag();
    std::string canonical(std::string_view raw, bool attribute) const;

    std::string_view xml_;
    std::size_t pos_ = 0;
    std::vector<Scope> scopes_;
    std::vector<std::pair<std::string, std::string>> bindings_;  // 接頭辞 → 揃えた接頭辞
    bool pending_close_ = false;
};

} // namespace di::spec_extract
