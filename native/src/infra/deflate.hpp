#pragma once
// raw deflate の展開と gzip の書き出し。実体は Boost.Beast が持つ zlib の移植 (依存を増やさない)。
// Beast のヘッダを他のモジュールへ広げないため、使う側にはこの薄い口だけを見せる。
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>

namespace di::deflate {

/**
 * raw deflate (ZIP の圧縮方式 8) を展開する。max_output を超えたら、そこで止めて失敗にする
 * (膨らむ入力でも max_output + 64KiB より多くは確保しない)。
 * 壊れた入力・途中で切れた入力・上限超過は std::runtime_error。
 */
std::string inflate_raw(std::string_view data, std::size_t max_output);

/** gzip (RFC 1952) を少しずつ書き出す。sink が false を返したら std::runtime_error。 */
class GzipWriter {
public:
    using Sink = std::function<bool(std::string_view)>;
    explicit GzipWriter(Sink sink);
    ~GzipWriter();
    GzipWriter(const GzipWriter&) = delete;
    GzipWriter& operator=(const GzipWriter&) = delete;

    void write(std::string_view data);
    /** 残りを吐き出し、末尾 (CRC32・元の長さ) を書く。1 回だけ呼ぶ。 */
    void finish();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace di::deflate
