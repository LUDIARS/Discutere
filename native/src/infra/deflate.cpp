#include "infra/deflate.hpp"

#include <boost/beast/zlib/deflate_stream.hpp>
#include <boost/beast/zlib/inflate_stream.hpp>
#include <boost/crc.hpp>

#include <algorithm>
#include <array>
#include <stdexcept>
#include <vector>

namespace di::deflate {

namespace {

namespace zlib = boost::beast::zlib;

constexpr std::size_t kChunk = 64u << 10;

} // namespace

std::string inflate_raw(std::string_view data, std::size_t max_output) {
    zlib::inflate_stream stream;
    zlib::z_params params;
    params.next_in = data.data();
    params.avail_in = data.size();
    std::string out;
    std::vector<char> buffer(kChunk);
    while (true) {
        params.next_out = buffer.data();
        params.avail_out = buffer.size();
        const std::size_t in_before = params.avail_in;
        boost::beast::error_code ec;
        stream.write(params, zlib::Flush::sync, ec);
        const std::size_t produced = buffer.size() - params.avail_out;
        if (produced > max_output - out.size()) throw std::runtime_error("expanded size limit exceeded");
        out.append(buffer.data(), produced);
        if (ec == zlib::error::end_of_stream) return out;
        if (ec && ec != zlib::error::need_buffers) throw std::runtime_error(ec.message());
        // 入力も出力も進まない = 入力が途中で切れている
        if (produced == 0 && params.avail_in == in_before) throw std::runtime_error("unexpected end of data");
    }
}

struct GzipWriter::Impl {
    explicit Impl(Sink s) : sink(std::move(s)), buffer(kChunk) {}

    void emit(std::string_view bytes) {
        if (!sink(bytes)) throw std::runtime_error("gzip: write failed");
    }

    void pump(std::string_view data, zlib::Flush flush) {
        zlib::z_params params;
        params.next_in = data.data();
        params.avail_in = data.size();
        while (true) {
            params.next_out = buffer.data();
            params.avail_out = buffer.size();
            boost::beast::error_code ec;
            stream.write(params, flush, ec);
            const std::size_t produced = buffer.size() - params.avail_out;
            if (produced > 0) emit({buffer.data(), produced});
            if (ec == zlib::error::end_of_stream) return;
            if (ec && ec != zlib::error::need_buffers) throw std::runtime_error("gzip: " + ec.message());
            // finish は end_of_stream まで回す。通常の書き込みは、入力を飲み切り出力に余りが出たら終わり。
            if (flush != zlib::Flush::finish && params.avail_in == 0 && params.avail_out > 0) return;
            if (ec == zlib::error::need_buffers && produced == 0) throw std::runtime_error("gzip: no progress");
        }
    }

    Sink sink;
    std::vector<char> buffer;
    zlib::deflate_stream stream;
    boost::crc_32_type crc;
    std::uint32_t length = 0;
    bool started = false;
    bool finished = false;
};

GzipWriter::GzipWriter(Sink sink) : impl_(std::make_unique<Impl>(std::move(sink))) {}
GzipWriter::~GzipWriter() = default;

void GzipWriter::write(std::string_view data) {
    if (impl_->finished) throw std::runtime_error("gzip: already finished");
    if (!impl_->started) {
        impl_->started = true;
        // 時刻は 0、OS は 255 (不明): 同じ内容から同じバイト列を作る
        constexpr std::array<char, 10> header{'\x1f', '\x8b', 8, 0, 0, 0, 0, 0, 0, '\xff'};
        impl_->emit({header.data(), header.size()});
    }
    if (data.empty()) return;
    impl_->crc.process_bytes(data.data(), data.size());
    impl_->length += static_cast<std::uint32_t>(data.size());
    impl_->pump(data, zlib::Flush::none);
}

void GzipWriter::finish() {
    write({});
    impl_->finished = true;
    impl_->pump({}, zlib::Flush::finish);
    std::string tail;
    for (std::uint32_t v : {static_cast<std::uint32_t>(impl_->crc.checksum()), impl_->length})
        for (int i = 0; i < 4; ++i) tail.push_back(static_cast<char>((v >> (8 * i)) & 0xff));
    impl_->emit(tail);
}

} // namespace di::deflate
