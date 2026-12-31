#pragma once
// 仕様書 (PDF / DOCX / PPTX / XLSX / 旧 DOC) のバイト列から本文の文字を取り出す。
// 外から来た複雑な形式を読むので、常駐サーバとは別のプロセス (discutere-spec-extract) で動かす。
#include <optional>
#include <string>
#include <string_view>

namespace di::spec_extract {

enum class Format { pdf, docx, pptx, xlsx, doc };

/** "pdf" / "docx" / "pptx" / "xlsx" / "doc"。それ以外は nullopt。 */
std::optional<Format> parse_format(std::string_view name);

/** 本文 (前後の空白は落とす)。本文が無い・壊れているときは std::runtime_error。 */
std::string extract(Format format, std::string_view bytes);

/** 旧 DOC から読める文字の並びを拾う (形式は解釈しない)。 */
std::string legacy_doc_text(std::string_view bytes);

/** PDF の全ページ。ページの後ろに "-- 1 of 3 --" の行を置く。文字が 1 つも無ければ空。 */
std::string pdf_text(std::string_view bytes);

} // namespace di::spec_extract
