// discutere-spec-extract <pdf|docx|pptx|xlsx|doc>
// 標準入力に仕様書のバイト列を受け取り、標準出力に {"ok":true,"result":{"text":"..."}} か {"ok":false,"error":"..."} を 1 行書く。
// 呼び出し元は常駐サーバの flow/spec_source (base/sidecar)。期限と出力の上限は呼び出し元が課す。
#include <cstdio>
#include <exception>
#include <string>
#include <vector>

#include "base/json.hpp"
#include "spec_extract/extract.hpp"

#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif

namespace {

/** 呼び出し元の上限 (flow::kMaxSpecSidecarInputBytes) と同じ。 */
constexpr std::size_t kMaxInputBytes = 64u << 20;

std::string read_stdin() {
    std::string out;
    std::vector<char> chunk(64u << 10);
    while (const std::size_t n = std::fread(chunk.data(), 1, chunk.size(), stdin)) {
        if (n > kMaxInputBytes - out.size()) throw std::runtime_error("sidecar input too large");
        out.append(chunk.data(), n);
    }
    return out;
}

di::Json run(int argc, char** argv) {
    const auto format = argc == 2 ? di::spec_extract::parse_format(argv[1]) : std::nullopt;
    if (!format) return {{"ok", false}, {"error", "usage: discutere-spec-extract <pdf|docx|pptx|xlsx|doc>"}};
    return {{"ok", true}, {"result", {{"text", di::spec_extract::extract(*format, read_stdin())}}}};
}

} // namespace

int main(int argc, char** argv) {
#ifdef _WIN32
    _setmode(_fileno(stdin), _O_BINARY);
    _setmode(_fileno(stdout), _O_BINARY);
#endif
    di::Json reply;
    try {
        reply = run(argc, argv);
    } catch (const std::exception& e) {
        reply = {{"ok", false}, {"error", e.what()}};
    }
    const std::string line = di::json_stringify(reply) + "\n";
    const bool written = std::fwrite(line.data(), 1, line.size(), stdout) == line.size() && std::fflush(stdout) == 0;
    return written ? 0 : 1;
}
