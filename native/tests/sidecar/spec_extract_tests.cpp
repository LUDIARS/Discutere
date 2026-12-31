#include <string>
#include <utility>
#include <vector>

#include "../check.hpp"
#include "base/fsutil.hpp"
#include "base/strings.hpp"
#include "infra/deflate.hpp"
#include "spec_extract/extract.hpp"
#include "spec_extract/zip_archive.hpp"

using namespace di;
using spec_extract::Format;

namespace {

std::string le(std::uint32_t v, int bytes) {
    std::string out;
    for (int i = 0; i < bytes; ++i) out.push_back(static_cast<char>((v >> (8 * i)) & 0xff));
    return out;
}

struct Part {
    std::string name;
    std::string data;
    int method = 0;
    /** 見出しに書く圧縮後の大きさ (壊れた ZIP を作るとき)。 */
    std::optional<std::uint32_t> declared_size = std::nullopt;
};

std::string make_zip(const std::vector<Part>& parts) {
    std::string body, directory;
    for (const auto& p : parts) {
        const auto size = p.declared_size.value_or(static_cast<std::uint32_t>(p.data.size()));
        const std::string common = le(static_cast<std::uint32_t>(p.method), 2) + le(0, 4) + le(0, 4) + le(size, 4) + le(0, 4) +
                                   le(static_cast<std::uint32_t>(p.name.size()), 2) + le(0, 2);
        directory += "PK\x01\x02" + le(20, 2) + le(20, 2) + le(0, 2) + common + le(0, 2) + le(0, 2) + le(0, 2) + le(0, 4) +
                     le(static_cast<std::uint32_t>(body.size()), 4) + p.name;
        body += "PK\x03\x04" + le(20, 2) + le(0, 2) + common + p.name + p.data;
    }
    const auto count = static_cast<std::uint32_t>(parts.size());
    return body + directory + "PK\x05\x06" + le(0, 4) + le(count, 2) + le(count, 2) + le(static_cast<std::uint32_t>(directory.size()), 4) +
           le(static_cast<std::uint32_t>(body.size()), 4) + le(0, 2);
}

std::string deflated(std::string_view data) {
    std::string gz;
    deflate::GzipWriter writer([&](std::string_view b) {
        gz += b;
        return true;
    });
    writer.write(data);
    writer.finish();
    return gz.substr(10, gz.size() - 18);
}

std::string docx(const std::string& body) {
    return make_zip({{"word/document.xml",
                      "<?xml version=\"1.0\"?><x:document xmlns:x=\"http://schemas.openxmlformats.org/wordprocessingml/2006/main\" "
                      "xmlns:mc=\"http://schemas.openxmlformats.org/markup-compatibility/2006\" xmlns:v=\"urn:schemas-microsoft-com:vml\" "
                      "xmlns:c=\"http://schemas.microsoft.com/office/word/2010/wordml\"><x:body>" +
                          body + "</x:body></x:document>"}});
}

std::string fixture(const std::string& name) { return fs::read_file(fs::join(test::fixtures_dir(), "spec_extract/" + name)).value(); }

std::string message_of(Format format, const std::string& bytes) {
    try {
        spec_extract::extract(format, bytes);
    } catch (const std::exception& e) {
        return e.what();
    }
    return "(no error)";
}

const std::string kP = "<x:p><x:r><x:t>", kEndP = "</x:t></x:r></x:p>";

} // namespace

TEST_CASE("DOCX: LibreOffice が書いたファイルの本文") {
    CHECK_EQ(spec_extract::extract(Format::docx, fixture("spec.docx")),
             std::string("連鎖パズルの仕様書\n\n同じ色のブロックを 3 つ以上つなげると消える。Combo & Fever で得点が伸びる。\n\n"
                         "項目\n\n値\n\n制限時間\n\n90 秒\n\n2 ページ目: 難易度は 3 段階。"));
}

TEST_CASE("DOCX: 変更履歴・タブ・チェックボックス・テキスト枠") {
    const auto text = [](const std::string& body) { return spec_extract::extract(Format::docx, docx(body)); };
    CHECK_EQ(text("<x:p><x:r><x:t>a</x:t><x:tab/><x:t xml:space=\"preserve\"> b&lt;</x:t><x:br/><x:noBreakHyphen/></x:r></x:p>"),
             std::string("a\t b<\xE2\x80\x91"));
    // 挿入は読み、削除した文字と削除した行は読まない
    CHECK_EQ(text("<x:p><x:ins><x:r><x:t>残る</x:t></x:r></x:ins><x:del><x:r><x:delText>消えた</x:delText></x:r></x:del></x:p>"
                  "<x:tbl><x:tr><x:trPr><x:del/></x:trPr><x:tc>" + kP + "行" + kEndP + "</x:tc></x:tr></x:tbl>"),
             std::string("残る"));
    // 区切りを削除した段落は次の段落につながる
    CHECK_EQ(text("<x:p><x:pPr><x:rPr><x:del/></x:rPr></x:pPr><x:r><x:t>前</x:t></x:r></x:p>" + kP + "後" + kEndP), std::string("前後"));
    CHECK_EQ(text("<x:sdt><x:sdtPr><c:checkbox/></x:sdtPr><x:sdtContent>" + kP + "☐済み" + kEndP + "</x:sdtContent></x:sdt>"), std::string("済み"));
    // 図の中のテキスト枠は Fallback だけを読み、段落の後ろへ回す
    CHECK_EQ(text("<x:p><x:r><mc:AlternateContent><mc:Choice>" + kP + "二重" + kEndP + "</mc:Choice><mc:Fallback><x:pict><v:shape><v:textbox>"
                  "<x:txbxContent>" + kP + "枠" + kEndP + "</x:txbxContent></v:textbox></v:shape></x:pict></mc:Fallback></mc:AlternateContent>"
                  "<x:t>本文</x:t></x:r></x:p>"),
             std::string("本文\n\n枠"));
}

TEST_CASE("DOCX: 本文の場所は関係の表に従う") {
    const std::string body = "<w:document xmlns:w=\"http://purl.oclc.org/ooxml/wordprocessingml/main\"><w:body><w:p><w:r><w:t>別の名前</w:t>"
                             "</w:r></w:p></w:body></w:document>";
    const std::string rels = "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\"><Relationship Id=\"r1\" "
                             "Type=\"http://purl.oclc.org/ooxml/officeDocument/relationships/officeDocument\" Target=\"/word/document2.xml\"/>"
                             "</Relationships>";
    CHECK_EQ(spec_extract::extract(Format::docx, make_zip({{"_rels/.rels", rels}, {"word/document2.xml", deflated(body), 8}})),
             std::string("別の名前"));
}

TEST_CASE("DOCX: 壊れた文書は理由つきで失敗する") {
    CHECK(str::contains(message_of(Format::docx, make_zip({{"a.txt", "x"}})), "Could not find main document part"));
    CHECK(str::contains(message_of(Format::docx, docx("<x:p></x:r>")), "invalid XML"));
    CHECK(str::contains(message_of(Format::docx, docx("<x:p>")), "invalid XML"));
    std::string deep;
    for (int i = 0; i < 400; ++i) deep += "<x:r>";
    CHECK(str::contains(message_of(Format::docx, docx(deep)), "invalid XML"));
    CHECK(str::contains(message_of(Format::docx, make_zip({{"word/document.xml", "<!DOCTYPE a [<!ENTITY b \"c\">]><a/>"}})), "DOCTYPE"));
    CHECK(str::contains(message_of(Format::docx, docx("")), "本文が空"));
}

TEST_CASE("PPTX / XLSX: 部品を名前の順に並べ、タグを落とす") {
    const std::string pptx = make_zip({{"ppt/slides/slide2.xml", deflated("<a:t>二枚目 &amp; 続き</a:t>"), 8},
                                       {"ppt/slides/slide1.xml", "<a:t>一枚目</a:t>"},
                                       {"ppt/slides/_rels/slide1.xml.rels", "<x>関係</x>"},
                                       {"ppt/notesSlides/notesSlide1.xml", "<a:t>注記</a:t>"}});
    CHECK_EQ(spec_extract::extract(Format::pptx, pptx), std::string("注記\n\n一枚目\n\n二枚目 & 続き"));
    const std::string xlsx = make_zip({{"xl/worksheets/sheet1.xml", "<c><v>42</v></c>"}, {"xl/sharedStrings.xml", "<t>項目 &lt;A&gt;</t>"}});
    CHECK_EQ(spec_extract::extract(Format::xlsx, xlsx), std::string("項目 <A>\n\n42"));
    CHECK_EQ(message_of(Format::pptx, xlsx), std::string("PPTX text was not found"));
}

TEST_CASE("ZIP: 上限と壊れた位置") {
    const std::string bomb = deflated(std::string(spec_extract::kMaxZipEntryBytes + 1, ' '));
    CHECK(str::contains(message_of(Format::xlsx, make_zip({{"xl/worksheets/sheet1.xml", bomb, 8}})), "expanded size limit"));
    // 合計の上限: 1 項目ずつは収まるが 3 つ目で超える
    const std::string part = deflated("<v>1</v>" + std::string(50u << 20, ' '));
    std::vector<Part> parts;
    for (int i = 1; i <= 3; ++i) parts.push_back({"xl/worksheets/sheet" + std::to_string(i) + ".xml", part, 8});
    CHECK(str::contains(message_of(Format::xlsx, make_zip(parts)), "expanded size limit"));
    // 使わない部品は展開しない
    CHECK_EQ(spec_extract::extract(Format::xlsx, make_zip({{"xl/media/a.bin", bomb, 8}, {"xl/worksheets/sheet1.xml", "<v>7</v>"}})), std::string("7"));
    CHECK(str::contains(message_of(Format::xlsx, make_zip({{"xl/worksheets/sheet1.xml", "x", 0, 0xfffffff0u}})), "outside the file"));
    CHECK(str::contains(message_of(Format::xlsx, make_zip({{"xl/worksheets/sheet1.xml", "x", 12}})), "unsupported compression method 12"));
    const std::string good = make_zip({{"xl/worksheets/sheet1.xml", "<v>7</v>"}});
    CHECK_EQ(message_of(Format::xlsx, "PK\x03\x04" "broken"), std::string("ZIP central directory was not found"));
    // どこで切れても、範囲の外を読まずに失敗する
    for (std::size_t n = 0; n < good.size(); ++n) CHECK(message_of(Format::xlsx, good.substr(0, n)) != "(no error)");
}

TEST_CASE("旧 DOC: 読める文字の並びを拾う") {
    CHECK(str::contains(spec_extract::extract(Format::doc, fixture("spec.doc")), "同じ色のブロックを 3 つ以上つなげると消える"));
    CHECK(str::contains(message_of(Format::doc, std::string("\x01\x02\x03", 3)), "legacy DOC"));
}

TEST_CASE("PDF: 日本語の本文と、ページの区切り") {
    const std::string text = spec_extract::extract(Format::pdf, fixture("spec.pdf"));
    CHECK(str::contains(text, "連鎖パズルの仕様書"));
    CHECK(str::contains(text, "同じ色のブロックを 3 つ以上つなげると消える。Combo & Fever で得点が伸びる。"));
    CHECK(str::contains(text, "-- 1 of 2 --\n\n2 ページ目: 難易度は 3 段階。\n\n-- 2 of 2 --"));
    CHECK(!str::contains(text, "\r"));
}

TEST_CASE("PDF: 壊れた入力は失敗する") {
    CHECK(str::contains(message_of(Format::pdf, "not a pdf"), "PDF を読めません"));
    CHECK(str::contains(message_of(Format::pdf, ""), "PDF を読めません"));
    CHECK(str::contains(message_of(Format::pdf, fixture("spec.pdf").substr(0, 300)), "PDF を読めません"));
}

DI_TEST_MAIN()
