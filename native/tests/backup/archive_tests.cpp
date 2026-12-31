// tar.gz の作成のテスト。書いたものを展開し、tar の見出しから読み直して確かめる。
#include <filesystem>
#include <map>

#include "../check.hpp"
#include "backup/archive.hpp"
#include "backup/tar_format.hpp"
#include "base/crypto.hpp"
#include "base/fsutil.hpp"
#include "base/strings.hpp"
#include "infra/deflate.hpp"

using namespace di;

namespace {

struct Item {
    char type = 0;
    std::string body;
};

std::string field(std::string_view block, std::size_t offset, std::size_t width) {
    const auto raw = block.substr(offset, width);
    return std::string(raw.substr(0, raw.find('\0')));
}

std::uint64_t octal(std::string_view block, std::size_t offset, std::size_t width) {
    std::uint64_t v = 0;
    for (const char c : field(block, offset, width))
        if (c >= '0' && c <= '7') v = v * 8 + static_cast<std::uint64_t>(c - '0');
    return v;
}

/** pax の path を反映した、名前 → 中身。チェックサムも確かめる。 */
std::map<std::string, Item> read_tar(std::string_view tar) {
    std::map<std::string, Item> out;
    std::string pax_path;
    std::size_t at = 0;
    while (tar.at(at) != '\0') {
        const auto block = tar.substr(at, 512);
        std::uint64_t sum = 0;
        for (std::size_t i = 0; i < 512; ++i) sum += i >= 148 && i < 156 ? ' ' : static_cast<unsigned char>(block[i]);
        CHECK_EQ(octal(block, 148, 8), sum);
        CHECK_EQ(field(block, 257, 6), std::string("ustar"));
        const auto size = static_cast<std::size_t>(octal(block, 124, 12));
        const std::string body(tar.substr(at + 512, size));
        at += 512 + size + backup::tar::padding(size);
        if (block[156] == 'x') {
            const auto key = body.find(" path=");
            CHECK_EQ(str::parse_int(body.substr(0, key)).value_or(0), static_cast<std::int64_t>(body.size()));
            pax_path = body.substr(key + 6, body.size() - key - 7);
            continue;
        }
        out[pax_path.empty() ? field(block, 0, 100) : pax_path] = {block[156], body};
        pax_path.clear();
    }
    CHECK_EQ(tar.size() - at, std::size_t{1024});
    return out;
}

struct TempDir {
    TempDir() {
        const auto p = std::filesystem::temp_directory_path() / ("di-archive-test-" + crypto::uuid_v4());
        std::filesystem::create_directories(p);
        path = fs::from_path(std::filesystem::canonical(p));
    }
    ~TempDir() {
        std::error_code ec;
        std::filesystem::remove_all(fs::to_path(path), ec);
    }
    std::string path;
};

} // namespace

TEST_CASE("create_archive: 存在するものだけ含め、無いものは skip する") {
    const TempDir dir;
    const std::string big = crypto::random_bytes(700'001);
    const std::string long_name = std::string(120, 'n') + ".md";
    CHECK(fs::write_file_atomic(fs::join(dir.path, "a.db"), "sqlite-ish"));
    CHECK(fs::write_file_atomic(fs::join(dir.path, "kg/b.db"), big));
    CHECK(fs::write_file_atomic(fs::join(dir.path, "kg/空.txt"), ""));
    CHECK(fs::write_file_atomic(fs::join(dir.path, "kg/" + long_name), "long"));
    backup::CreateArchiveArgs args;
    args.targets = {"a.db", fs::join(dir.path, "kg"), "missing.db"};
    args.outFile = fs::join(dir.path, "kg/out.tar.gz");  // 対象の中に書いても、自分自身は入れない
    args.cwd = dir.path;
    const auto r = backup::create_archive(args);
    CHECK_EQ(json_stringify(backup::to_json(r)),
             json_stringify(Json{{"outFile", args.outFile}, {"included", {"a.db", "kg"}}, {"skipped", {"missing.db"}}}));
    const auto gz = fs::read_file(args.outFile);
    CHECK(gz.has_value());
    const auto items = read_tar(deflate::inflate_raw(std::string_view(*gz).substr(10), 8u << 20));
    CHECK_EQ(items.size(), std::size_t{5});
    CHECK_EQ(items.at("a.db").body, std::string("sqlite-ish"));
    CHECK(items.at("kg/").type == '5');
    CHECK(items.at("kg/b.db").body == big);
    CHECK_EQ(items.at("kg/空.txt").body, std::string());
    CHECK_EQ(items.at("kg/" + long_name).body, std::string("long"));
}

TEST_CASE("create_archive: 失敗したら作りかけを残さない") {
    const TempDir dir;
    backup::CreateArchiveArgs args;
    args.targets = {"nothing"};
    args.outFile = fs::join(dir.path, "out.tar.gz");
    args.cwd = dir.path;
    try {
        backup::create_archive(args);
        CHECK(false);
    } catch (const std::runtime_error& e) {
        CHECK(str::contains(e.what(), "アーカイブ対象が 1 件も存在しません"));
    }
    CHECK(!fs::exists(args.outFile));
    CHECK(fs::write_file_atomic(fs::join(dir.path, "nothing"), "x"));
    args.outFile = fs::join(dir.path, "no-such-dir/out.tar.gz");
    CHECK_THROWS(backup::create_archive(args));
}

TEST_CASE("tar の見出し: 8GiB を超える大きさは pax に書く") {
    backup::tar::Entry entry;
    entry.path = "huge.db";
    entry.size = 9'000'000'000ULL;
    const std::string h = backup::tar::header(entry);
    CHECK_EQ(h.size(), std::size_t{1536});
    CHECK(str::contains(h, "19 size=9000000000\n"));
    entry.size = 5;
    CHECK_EQ(backup::tar::header(entry).size(), std::size_t{512});
}

DI_TEST_MAIN()
