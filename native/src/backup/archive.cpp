#include "backup/archive.hpp"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <system_error>

#include "backup/tar_format.hpp"
#include "base/env.hpp"
#include "base/fsutil.hpp"
#include "base/strings.hpp"
#include "infra/deflate.hpp"

namespace di::backup {

namespace {

namespace stdfs = std::filesystem;

constexpr std::size_t kReadChunk = 256u << 10;

std::int64_t unix_seconds(stdfs::file_time_type t) {
    // file_clock から system_clock への変換は標準ライブラリごとに名前が違うので、今との差で求める
    const auto delta = t - stdfs::file_time_type::clock::now();
    const auto sys = std::chrono::system_clock::now() + std::chrono::duration_cast<std::chrono::system_clock::duration>(delta);
    return std::chrono::duration_cast<std::chrono::seconds>(sys.time_since_epoch()).count();
}

/** cwd からの相対パス ('/' 区切り)。cwd と違うドライブにあるときはドライブ名と先頭の '/' を落とす。 */
std::string stored_path(const stdfs::path& target, const stdfs::path& cwd) {
    auto rel = target.lexically_relative(cwd);
    if (rel.empty()) rel = target.relative_path();
    return str::replace_all(fs::from_path(rel), "\\", "/");
}

class Writer {
public:
    explicit Writer(const stdfs::path& out_file)
        : out_file_(out_file), out_(out_file, std::ios::binary | std::ios::trunc), gzip_([this](std::string_view bytes) {
              out_.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
              return static_cast<bool>(out_);
          }) {
        if (!out_) throw std::runtime_error("createArchive: 出力を開けません: " + fs::from_path(out_file));
    }

    void add(const stdfs::path& path, const std::string& name) {
        std::error_code ec;
        const auto status = stdfs::symlink_status(path, ec);
        if (ec) fail(path, ec.message());
        tar::Entry entry;
        entry.path = name;
        if (stdfs::is_symlink(status)) {
            entry.type = tar::EntryType::symlink;
            entry.link = str::replace_all(fs::from_path(stdfs::read_symlink(path, ec)), "\\", "/");
            if (ec) fail(path, ec.message());
            gzip_.write(tar::header(entry));
            return;
        }
        if (stdfs::is_directory(status)) {
            entry.type = tar::EntryType::directory;
            entry.mtime = mtime(path);
            gzip_.write(tar::header(entry));
            for (const auto& child : fs::list_dir(fs::from_path(path))) add(path / fs::to_path(child), name + "/" + child);
            return;
        }
        if (!stdfs::is_regular_file(status)) return;  // ソケットなどは入れない (tar パッケージと同じ)
        if (stdfs::equivalent(path, out_file_, ec)) return;
        entry.mtime = mtime(path);
        entry.executable = (status.permissions() & stdfs::perms::owner_exec) != stdfs::perms::none;
        add_file(path, std::move(entry));
    }

    void finish() {
        gzip_.write(tar::trailer());
        gzip_.finish();
        out_.close();
        if (!out_) throw std::runtime_error("createArchive: 書き込みに失敗しました: " + fs::from_path(out_file_));
    }

private:
    [[noreturn]] static void fail(const stdfs::path& path, const std::string& why) {
        throw std::runtime_error("createArchive: 読めません: " + fs::from_path(path) + " (" + why + ")");
    }

    static std::int64_t mtime(const stdfs::path& path) {
        std::error_code ec;
        const auto t = stdfs::last_write_time(path, ec);
        return ec ? 0 : unix_seconds(t);
    }

    void add_file(const stdfs::path& path, tar::Entry entry) {
        std::ifstream in(path, std::ios::binary);
        std::error_code ec;
        entry.size = stdfs::file_size(path, ec);
        if (!in || ec) fail(path, ec ? ec.message() : "open");
        gzip_.write(tar::header(entry));
        // 見出しに書いた大きさだけを読む。読んでいる間に伸びた分は入れず、縮んでいたら失敗にする。
        std::uint64_t left = entry.size;
        while (left > 0) {
            const auto want = static_cast<std::streamsize>(std::min<std::uint64_t>(left, buffer_.size()));
            in.read(buffer_.data(), want);
            if (in.gcount() != want) fail(path, "読んでいる間に短くなりました");
            gzip_.write({buffer_.data(), static_cast<std::size_t>(want)});
            left -= static_cast<std::uint64_t>(want);
        }
        gzip_.write(std::string(tar::padding(entry.size), '\0'));
    }

    stdfs::path out_file_;
    std::ofstream out_;
    deflate::GzipWriter gzip_;
    std::string buffer_ = std::string(kReadChunk, '\0');
};

} // namespace

Json to_json(const CreateArchiveResult& r) {
    Json o = Json::object();
    o["outFile"] = r.outFile;
    o["included"] = r.included;
    o["skipped"] = r.skipped;
    return o;
}

CreateArchiveResult create_archive(const CreateArchiveArgs& args) {
    const auto cwd = stdfs::absolute(fs::to_path(args.cwd.value_or(env::cwd()))).lexically_normal();
    CreateArchiveResult out;
    out.outFile = args.outFile;
    std::vector<stdfs::path> paths;
    for (const auto& target : args.targets) {
        const auto absolute = (cwd / fs::to_path(target)).lexically_normal();
        std::error_code ec;
        if (stdfs::exists(absolute, ec)) {
            out.included.push_back(stored_path(absolute, cwd));
            paths.push_back(absolute);
        } else {
            out.skipped.push_back(target);
        }
    }
    if (paths.empty())
        throw std::runtime_error("createArchive: アーカイブ対象が 1 件も存在しません (targets=" + str::join(args.targets, ", ") + ")");

    const auto out_file = stdfs::absolute(fs::to_path(args.outFile));
    try {
        Writer writer(out_file);
        for (std::size_t i = 0; i < paths.size(); ++i) writer.add(paths[i], out.included[i]);
        writer.finish();
    } catch (...) {
        std::error_code ec;
        stdfs::remove(out_file, ec);
        throw;
    }
    return out;
}

} // namespace di::backup
