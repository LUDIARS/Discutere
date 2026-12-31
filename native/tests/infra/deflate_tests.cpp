#include <string>

#include "../check.hpp"
#include "base/crypto.hpp"
#include "infra/deflate.hpp"

using namespace di;

namespace {

std::string gzip(std::string_view data, std::size_t piece) {
    std::string out;
    deflate::GzipWriter writer([&](std::string_view bytes) {
        out += bytes;
        return true;
    });
    for (std::size_t i = 0; i < data.size(); i += piece) writer.write(data.substr(i, piece));
    writer.finish();
    return out;
}

/** gzip の見出し 10 バイトと末尾 8 バイトを除いた raw deflate。 */
std::string_view body_of(std::string_view gz) { return gz.substr(10, gz.size() - 18); }

std::uint32_t le32(std::string_view s) {
    std::uint32_t v = 0;
    for (std::size_t i = 4; i-- > 0;) v = (v << 8) | static_cast<unsigned char>(s[i]);
    return v;
}

} // namespace

TEST_CASE("gzip で書いたものは inflate_raw で元に戻る") {
    std::string repeated;
    for (int i = 0; i < 40'000; ++i) repeated += "議論 " + std::to_string(i % 97) + "\n";
    const std::string random = crypto::random_bytes(300'000);  // 縮まない入力
    for (const std::string& data : {std::string{}, std::string("a"), repeated, random}) {
        for (const std::size_t piece : {std::size_t{1000}, std::size_t{1} << 20}) {
            const std::string gz = gzip(data, piece);
            CHECK(deflate::inflate_raw(body_of(gz), data.size()) == data);
            CHECK_EQ(le32(std::string_view(gz).substr(gz.size() - 4)), static_cast<std::uint32_t>(data.size()));
        }
    }
    // RFC 1952 の CRC32 ("123456789" の既知の値)
    const std::string gz = gzip("123456789", 4);
    CHECK_EQ(le32(std::string_view(gz).substr(gz.size() - 8)), std::uint32_t{0xCBF43926});
}

TEST_CASE("inflate_raw は上限・途中切れ・壊れた入力で失敗する") {
    const std::string gz = gzip(std::string(5'000'000, 'x'), 1u << 20);
    const auto body = body_of(gz);
    CHECK_THROWS(deflate::inflate_raw(body, 4'999'999));
    CHECK_THROWS(deflate::inflate_raw(body.substr(0, body.size() / 2), 5'000'000));
    CHECK_THROWS(deflate::inflate_raw("", 10));
    CHECK_THROWS(deflate::inflate_raw("\xff\xff\xff\xff", 10));
}

TEST_CASE("書き先が失敗したら GzipWriter も失敗する") {
    deflate::GzipWriter writer([](std::string_view) { return false; });
    CHECK_THROWS((writer.write("a"), 0));
}

DI_TEST_MAIN()
