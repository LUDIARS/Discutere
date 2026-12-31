#include <filesystem>
#include <sstream>

#include "../check.hpp"
#include "base/crypto.hpp"
#include "base/fsutil.hpp"
#include "base/strings.hpp"
#include "worker_home/callback.hpp"
#include "worker_home/usage.hpp"

using namespace di;
using namespace di::worker_home;

namespace {

std::string assistant(int input, int output, const std::string& model = "") {
    Json message = {{"role", "assistant"}, {"usage", {{"input_tokens", input}, {"output_tokens", output}}}};
    if (!model.empty()) message["model"] = model;
    return json_stringify({{"type", "assistant"}, {"message", message}}) + "\n";
}

UsageDelta delta_of(const std::string& transcript, std::size_t counted) {
    std::istringstream in(transcript);
    return usage_delta(in, counted);
}

struct TempDir {
    TempDir() : path(fs::from_path(std::filesystem::temp_directory_path() / ("di-worker-test-" + crypto::uuid_v4()))) { fs::ensure_dir(path); }
    ~TempDir() {
        std::error_code ec;
        std::filesystem::remove_all(fs::to_path(path), ec);
    }
    std::string path;
};

/** 要求を覚えて、決めた応答を返す。 */
struct Recorder {
    int status = 200;
    bool transport_ok = true;
    std::vector<http::ClientRequest> requests;
    Context context(std::map<std::string, std::string> env) {
        return {std::move(env), [this](const http::ClientRequest& r) {
                    requests.push_back(r);
                    http::ClientResponse response;
                    response.transport_ok = transport_ok;
                    response.error = transport_ok ? "" : "refused";
                    response.status = transport_ok ? status : 0;
                    response.body = "理由";
                    return response;
                }};
    }
};

} // namespace

TEST_CASE("使用量: assistant の行だけを数え、数えた分は飛ばす") {
    CHECK(!delta_of("", 0).usage);
    const std::string text = "{\"type\":\"user\"}\nnot json\n\n" + assistant(10, 4) + assistant(20, 5, "m1") + assistant(30, 6, "m2");
    const auto all = delta_of(text, 0);
    CHECK_EQ(all.count, std::size_t{3});
    CHECK_EQ(json_int(*all.usage, "input_tokens"), 60);
    const auto fresh = delta_of(text, 1);
    CHECK_EQ(json_stringify(*fresh.usage), std::string("{\"input_tokens\":50,\"output_tokens\":11,\"cache_read_input_tokens\":0,"
                                                       "\"cache_creation_input_tokens\":0,\"model\":\"m2\"}"));
    const auto none = delta_of(text, 3);
    CHECK(!none.usage);
    CHECK_EQ(none.count, std::size_t{3});
    CHECK(!delta_of(text, 99).usage);
    CHECK(!delta_of(assistant(5, 2), 0).usage->contains("model"));
}

TEST_CASE("register: 環境変数から組み立てて送る") {
    Recorder server;
    const auto ok = register_worker(server.context({{"DI_CALLBACK_URL", "http://127.0.0.1:3110//"}, {"DI_WORKER_ID", "pro"}, {"LICTOR_PORT", "4100"}, {"LICTOR_PID", "77"}}));
    CHECK_EQ(ok.exit_code, 0);
    CHECK_EQ(server.requests.at(0).url, std::string("http://127.0.0.1:3110/internal/worker/register"));
    CHECK_EQ(server.requests.at(0).body, std::string("{\"workerId\":\"pro\",\"lictorPort\":4100,\"lictorPid\":77}"));
    CHECK(server.requests.at(0).allow_private_network);

    const auto missing = register_worker(server.context({{"DI_CALLBACK_URL", "http://127.0.0.1:3110"}}));
    CHECK_EQ(missing.exit_code, 1);
    CHECK(str::contains(missing.message, "DI_WORKER_ID=(empty)"));
    CHECK_EQ(server.requests.size(), std::size_t{1});
    server.status = 403;
    CHECK(str::contains(register_worker(server.context({{"DI_CALLBACK_URL", "http://a"}, {"DI_WORKER_ID", "p"}, {"LICTOR_PORT", "1"}})).message, "HTTP 403: 理由"));
}

TEST_CASE("send: 記録が無ければファイルのバイト列のまま送る") {
    const TempDir dir;
    const std::string file = fs::join(dir.path, "r.json");
    const std::string raw = "{ \"text\" : \"日本語\" }\n";
    CHECK(fs::write_file_atomic(file, raw));
    Recorder server;
    CHECK_EQ(send_reply(server.context({{"DI_CALLBACK_URL", "http://a"}}), file).exit_code, 0);
    CHECK_EQ(server.requests.at(0).url, std::string("http://a/internal/worker/utterance"));
    CHECK_EQ(server.requests.at(0).body, raw);
    CHECK_EQ(send_reply(server.context({{"DI_CALLBACK_URL", "http://a"}}), file + ".none").exit_code, 1);
    CHECK_EQ(send_reply(server.context({}), file).exit_code, 1);
}

TEST_CASE("send: 使用量を足し、送れたときだけカーソルを進める") {
    const TempDir dir;
    const std::string file = fs::join(dir.path, "r.json"), transcript = fs::join(dir.path, "t.jsonl");
    CHECK(fs::write_file_atomic(file, "{\"text\":\"発言\"}"));
    CHECK(fs::write_file_atomic(transcript, assistant(10, 4)));
    Recorder server;
    const std::map<std::string, std::string> env{{"DI_CALLBACK_URL", "http://a"}, {"LICTOR_TRANSCRIPT_FILE", transcript}};
    server.transport_ok = false;
    CHECK_EQ(send_reply(server.context(env), file).exit_code, 1);
    server.transport_ok = true;
    CHECK_EQ(send_reply(server.context(env), file).exit_code, 0);
    for (const auto& request : server.requests) {
        const auto body = parse_json_or_throw(request.body);
        CHECK_EQ(json_string(body, "text"), std::string("発言"));
        CHECK_EQ(json_int(body["usage"], "input_tokens"), 10);
    }
    CHECK_EQ(send_reply(server.context(env), file).exit_code, 0);
    CHECK(!str::contains(server.requests.back().body, "usage"));
}

DI_TEST_MAIN()
