#pragma once
// DOCX の本文の文字だけを取り出す。段落の終わりに空行を 1 つ置く。
// 取り出す範囲は、移植前に使っていた mammoth の extractRawText と同じ: 挿入は読み、削除 (変更履歴) は読まない。
// 脚注・コメント・ヘッダー・数式は入らない。文字以外の改行記号 (w:br) は何も足さない。
#include <string>

#include "spec_extract/zip_archive.hpp"

namespace di::spec_extract {

/** 本文が無い・壊れているときは std::runtime_error。 */
std::string docx_text(ZipArchive& zip);

} // namespace di::spec_extract
