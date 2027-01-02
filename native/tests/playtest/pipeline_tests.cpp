#include "check.hpp"

#include <limits>

#include "api/impression_bridge_routes.hpp"
#include "core/test_util.hpp"
#include "flow/db/migrations.hpp"
#include "persona_engine/db/migrations.hpp"
#include "playtest/proposal_outbox.hpp"
#include "playtest/seed.hpp"
#include "playtest/voice_store.hpp"

using namespace di;
using namespace di::playtest;

namespace {

Json review(std::string id = "run:1", std::string game = "bestia", std::string title = "Bestia") {
    const Json point{{"aspect", "control"}, {"text", "入力が分かりやすい"},
                     {"evidence", {{"ticks", Json::array({0, 42})}, {"shots", Json::array()}}}};
    return Json{{"origin", "ai"}, {"source", "ai-autoplayer"}, {"run_id", std::move(id)}, {"game_id", std::move(game)},
                {"game_title", std::move(title)}, {"summary", "試遊のまとめ"}, {"good", Json::array({point})}, {"bad", Json::array({point})},
                {"confusions", Json::array()}, {"reflection", Json::array({"振り返り"})}, {"played_at", "2026-11-21T00:00:00.000Z"}};
}

struct Voices {
    sql::DatabasePtr db = sql::Database::open(":memory:");
    Voices() { flow::db::apply_flow_migrations(*db); }
    bool save(const std::string& id, const std::string& game = "bestia", const std::string& title = "Bestia") {
        return save_ai_review(*db, parse_ai_review(review(id, game, title), id).value());
    }
};

} // namespace

TEST_CASE("Voluptas AI review wire contract and strict nested validation") {
    const auto good = review();
    CHECK(parse_ai_review(good, "run:1").has_value());
    CHECK(!parse_ai_review(good, "other"));
    for (const auto& [key, value] : std::vector<std::pair<std::string, Json>>{
             {"origin", "human"}, {"source", "unknown"}, {"persona", "unexpected"}, {"good", Json::array()},
             {"played_at", "2026-02-30T00:00:00.000Z"}, {"game_id", 42}}) {
        auto bad = good;
        bad[key] = value;
        CHECK(!parse_ai_review(bad, "run:1"));
    }
    auto bad = good;
    bad["good"][0]["evidence"]["user_id"] = "x";
    CHECK(!parse_ai_review(bad, "run:1"));
    bad = good;
    bad["bad"][0]["evidence"]["ticks"][0] = std::numeric_limits<std::uint64_t>::max();
    CHECK(!parse_ai_review(bad, "run:1"));
}

TEST_CASE("AI review route authenticates, returns an idempotent receipt, and isolates paper evidence") {
    Voices voices;
    bool fail = false;
    const std::string token(40, 't');
    api::ImpressionBridgeRoutesOptions options;
    options.token = [token] { return token; };
    options.saveAiReview = [&](const AiReview& value) {
        if (fail) throw std::runtime_error("store failed");
        return save_ai_review(*voices.db, value);
    };
    http::Router api;
    api.mount("/api", api::create_impression_bridge_routes(options));
    auto post = [&](const Json& value, const std::string& key, bool authorized = true) {
        http::Request req;
        req.method = "POST";
        req.target = req.path = "/api/persona-bridge/ai-playtest-reviews";
        req.headers.set("content-type", "application/json");
        if (authorized) req.headers.set("authorization", "Bearer " + token);
        if (!key.empty()) req.headers.set("idempotency-key", key);
        req.body = json_stringify(value);
        return api.handle(req);
    };
    CHECK_EQ(post(review(), "run:1", false).status, 401);
    CHECK_EQ(post(review(), "").status, 400);
    CHECK_EQ(post(review(), "wrong").status, 400);
    const auto result = post(review(), "run:1");
    CHECK_EQ(result.status, 201);
    CHECK((parse_json_or_throw(result.body) == Json{{"ok", true}, {"run_id", "run:1"}}));
    auto retry = review();
    retry["summary"] = "changed on retry";
    CHECK_EQ(post(retry, "run:1").status, 200);
    fail = true;
    CHECK_EQ(post(review("run:2"), "run:2").status, 500);
    CHECK_EQ(voices.db->get("SELECT COUNT(*) AS n FROM human_playtest_voice")->i64("n"), 0);
    const auto section = ai_review_section_for_game(*voices.db, "Bestia");
    CHECK(section.find(ai_review_heading) != std::string::npos);
    CHECK(section.find("試遊のまとめ") != std::string::npos);
    CHECK(section.find("changed on retry") == std::string::npos);
    CHECK(ai_review_section_for_game(*voices.db, "Other").empty());
    std::string paper = "# 議論ペーパー";
    replace_ai_review_section(paper, section);
    const auto first = paper;
    replace_ai_review_section(paper, section);
    CHECK_EQ(paper, first);
    replace_ai_review_section(paper, {});
    CHECK_EQ(paper, "# 議論ペーパー");
}

namespace {

// AI 試遊感想の口を、モードとトークンを変えながら叩く (SPEC-DI-AI-PLAYTEST-REVIEWS のソロ / 組織モード)。
struct ModeBridge {
    std::string mode;
    std::string token;  // 既定は未設定
    int saved = 0;
    int modeReads = 0;
    http::Router api;
    explicit ModeBridge(std::string m) : mode(std::move(m)) {
        api::ImpressionBridgeRoutesOptions options;
        options.token = [this] { return token; };
        options.mode = [this] {
            ++modeReads;
            return mode;
        };
        options.loadServiceTokenKeys = [] { return std::vector<cernere_service_token::Ed25519PublicKey>{}; };
        options.saveAiReview = [this](const AiReview&) { return ++saved == 1; };
        options.withIngest = [](const std::function<void(const persona_bridge::IngestDeps&)>&) {};
        api.mount("/api", api::create_impression_bridge_routes(options));
    }
    struct Req {
        std::string remote = "127.0.0.1";
        std::string host = "127.0.0.1:3110";
        std::optional<std::string> auth;
        std::optional<std::string> origin;
        std::string path = "/api/persona-bridge/ai-playtest-reviews";
    };
    http::Response send(const Req& r) {
        http::Request req;
        req.method = "POST";
        req.target = req.path = r.path;
        req.remote_address = r.remote;
        if (!r.host.empty()) req.headers.set("host", r.host);
        req.headers.set("content-type", "application/json");
        if (r.auth) req.headers.set("authorization", *r.auth);
        if (r.origin) req.headers.set("origin", *r.origin);
        req.headers.set("idempotency-key", "run:1");
        req.body = r.path.find("impressions") != std::string::npos ? std::string(R"({"impressions":[]})") : json_stringify(review());
        return api.handle(req);
    }
};

} // namespace

TEST_CASE("ソロモード: トークン未設定なら loopback のトークン無し要求だけ AI 試遊感想を受ける") {
    ModeBridge b("solo");
    using R = ModeBridge::Req;
    // 受ける: IPv4 / IPv6 / IPv4-mapped の loopback、Host は 127.0.0.1 / localhost / [::1]、同一 origin。
    CHECK_EQ(b.send(R{}).status, 201);
    CHECK_EQ(b.send(R{"::1", "[::1]:3110"}).status, 200);
    CHECK_EQ(b.send(R{"::ffff:127.0.0.1", "localhost:3110"}).status, 200);
    CHECK_EQ(b.send(R{.origin = "http://127.0.0.1:3110"}).status, 200);
    CHECK_EQ(b.saved, 4);
    // 外へは開かない: loopback 以外・接続元不明・トンネル越し (Host が公開名)・Host 無し・別サイトの Origin。
    CHECK_EQ(b.send(R{"203.0.113.5"}).status, 503);
    CHECK_EQ(b.send(R{""}).status, 503);
    CHECK_EQ(b.send(R{.host = "discutere.example.com"}).status, 503);
    CHECK_EQ(b.send(R{.host = ""}).status, 503);
    CHECK_EQ(b.send(R{.origin = "https://evil.example"}).status, 503);
    // Authorization を付けてきたら今までどおり検証する (トークン未設定なら 503)。
    CHECK_EQ(b.send(R{.auth = "Bearer wrong"}).status, 503);
    CHECK_EQ(b.send(R{.auth = ""}).status, 503);
    CHECK_EQ(b.saved, 4);
    // 人の感想の口はソロモードでも変えない: loopback・トークン無しでも 503。
    CHECK_EQ(b.send(R{.path = "/api/persona-bridge/impressions"}).status, 503);
    // トークンを設定したら loopback でもトークン必須、違えば 401、合えば通る。
    b.token = std::string(40, 't');
    CHECK_EQ(b.send(R{}).status, 401);
    CHECK_EQ(b.send(R{.auth = "Bearer wrong"}).status, 401);
    CHECK_EQ(b.send(R{.auth = "Bearer " + b.token}).status, 200);
    // 短いトークン (設定済みだが 32 文字未満) はソロモードの例外に当たらない (今までどおり 503)。
    b.token = "short";
    CHECK_EQ(b.send(R{}).status, 503);
    CHECK_EQ(b.saved, 5);
}

TEST_CASE("組織モード: loopback・トークン無しでも 503、トークンが合えば通る (前の挙動のまま)") {
    for (const char* mode : {"org", ""}) {  // "" = 不明なモード値。solo 以外は組織モードとして扱う
        ModeBridge b(mode);
        using R = ModeBridge::Req;
        CHECK_EQ(b.send(R{}).status, 503);
        CHECK_EQ(b.send(R{"::1", "[::1]:3110"}).status, 503);
        CHECK_EQ(b.send(R{"203.0.113.5"}).status, 503);
        CHECK_EQ(b.send(R{.auth = "Bearer wrong"}).status, 503);
        CHECK_EQ(b.send(R{.path = "/api/persona-bridge/impressions"}).status, 503);
        CHECK_EQ(b.saved, 0);
        b.token = std::string(40, 't');
        CHECK_EQ(b.send(R{}).status, 401);
        CHECK_EQ(b.send(R{.auth = "Bearer wrong"}).status, 401);
        CHECK_EQ(b.send(R{.auth = "Bearer " + b.token}).status, 201);
        CHECK_EQ(b.saved, 1);
    }
    // トークンを設定している・loopback でないときは mode を読まずに済ませる。
    ModeBridge b("org");
    b.token = std::string(40, 't');
    b.send(ModeBridge::Req{.auth = "Bearer " + b.token});
    b.send(ModeBridge::Req{"203.0.113.5"});
    CHECK_EQ(b.modeReads, 0);
}

TEST_CASE("playtest seed uses fresh human and AI voices once, respects cooldown, and leaves other games separate") {
    Voices voices;
    test::TempDir tmp;
    const auto core = core::create_core(tmp.file("kg.kuzu"), tmp.file("events.jsonl"));
    const auto pe = sql::Database::open(":memory:");
    persona_engine::db::apply_persona_engine_migrations(*pe);
    persona_engine::db::PersonasRepo personas(pe);
    discussion_seed::SeedHeadlessDiscussionArgs args;
    args.core = core.get();
    args.personas = &personas;
    args.workspaceId = "knowledge";
    VoiceSeedPolicy policy{2, 10'000};
    index_human_playtest_voices(*voices.db, {{"h1", "Bestia", "人の声"}, {"h1", "Bestia", "再送"}});
    CHECK(voices.save("other-1", "other", "Other"));
    CHECK(!seed_from_playtest_voices(*voices.db, args, policy, 10'000));
    CHECK(voices.save("run:1"));
    const auto seeded = seed_from_playtest_voices(*voices.db, args, policy, 10'000);
    CHECK(seeded);
    const auto gap = core->raw().get("SELECT description, game_id FROM design_gaps WHERE id = ?", {seeded->gapId});
    CHECK_EQ(gap->str("game_id"), "bestia");
    CHECK(gap->str("description").find(ai_review_heading) != std::string::npos);
    CHECK(gap->str("description").find("人の声") != std::string::npos);
    CHECK(!voices.save("run:1"));
    CHECK(voices.save("run:2"));
    CHECK(voices.save("run:3"));
    CHECK(!seed_from_playtest_voices(*voices.db, args, policy, 20'000));
    core->raw().run("UPDATE design_gaps SET status = 'closed' WHERE id = ?", {seeded->gapId});
    CHECK(!seed_from_playtest_voices(*voices.db, args, policy, 19'999));
    CHECK(seed_from_playtest_voices(*voices.db, args, policy, 20'000));
    CHECK(!seed_from_playtest_voices(*voices.db, args, policy, 40'000));
}

TEST_CASE("proposal outbox waits for convergence and retries timeout or missing configuration with the original event") {
    const auto db = sql::Database::open(":memory:");
    db->exec("CREATE TABLE design_gaps (id TEXT PRIMARY KEY, game_id TEXT, evidence_json TEXT, status TEXT)");
    db->run("INSERT INTO design_gaps VALUES (?, ?, ?, ?)", {"gap-1", "bestia", R"({"source":"auto:playtest-voices"})", "open"});
    ensure_proposal_outbox(*db);
    enqueue_playtest_proposal(*db, "gap-1", "改善する", 500);
    enqueue_playtest_proposal(*db, "gap-1", "別の結論", 501);
    std::vector<std::string> recorded;
    const ProposalFetch wire = [&](const http::ClientRequest& req) {
        CHECK_EQ(req.method, "POST");
        CHECK_EQ(req.url, "http://127.0.0.1:11111/v1/management/events");
        CHECK_EQ(req.max_redirects, 0);
        CHECK(!req.headers.get("authorization"));
        recorded.push_back(req.body);
        http::ClientResponse r;
        if (recorded.size() == 1) {
            r.error_kind = http::FetchErrorKind::timeout;
        } else {
            r.transport_ok = true;
            r.status = 200;
            r.body = R"({"event":{"event_key":"di:proposal:gap-1"},"created":false})";
        }
        return r;
    };
    const ProposalDestination configured{"http://127.0.0.1:11111", "Bt"};
    deliver_next_proposal(*db, configured, 500, wire);
    CHECK(recorded.empty());
    db->run("UPDATE design_gaps SET status = 'closed'");
    deliver_next_proposal(*db, {}, 500, wire);
    CHECK_EQ(db->get("SELECT last_error FROM playtest_proposal_outbox")->str("last_error"), "management_url_not_configured");
    deliver_next_proposal(*db, configured, 60'500, wire);
    CHECK_EQ(db->get("SELECT last_error FROM playtest_proposal_outbox")->str("last_error"), "timeout");
    deliver_next_proposal(*db, {configured.baseUrl, "Changed"}, 120'500, wire);
    CHECK_EQ(recorded.size(), 2u);
    CHECK_EQ(recorded[0], recorded[1]);
    const auto payload = parse_json_or_throw(recorded[0]);
    CHECK((payload == Json{{"event_key", "di:proposal:gap-1"}, {"source", "di"}, {"kind", "improvement_proposal"},
                           {"project_code", "Bt"}, {"target_key", "bestia"}, {"origin", "ai"}, {"summary", "改善する"}, {"observed_at", 500}}));
    CHECK_EQ(db->get("SELECT delivered_at FROM playtest_proposal_outbox")->i64("delivered_at"), 120'500);
}

TEST_CASE("proposal outbox routes each game to its own Concordia project and falls back to the default") {
    const ProposalDestination destination{"http://127.0.0.1:11111", "Fallback", {{"ice", "ICE"}, {"september", "Amicii"}}};
    CHECK_EQ(proposal_project_for(destination, "ice"), std::string("ICE"));
    CHECK_EQ(proposal_project_for(destination, "september"), std::string("Amicii"));
    CHECK_EQ(proposal_project_for(destination, "bestia"), std::string("Fallback"));
    CHECK_EQ(proposal_project_for({destination.baseUrl, ""}, "ice"), std::string(""));

    const auto db = sql::Database::open(":memory:");
    db->exec("CREATE TABLE design_gaps (id TEXT PRIMARY KEY, game_id TEXT, evidence_json TEXT, status TEXT)");
    db->run("INSERT INTO design_gaps VALUES (?, ?, ?, ?)", {"gap-a", "september", R"({"source":"auto:playtest-voices"})", "closed"});
    db->run("INSERT INTO design_gaps VALUES (?, ?, ?, ?)", {"gap-b", "ice", R"({"source":"auto:playtest-voices"})", "closed"});
    ensure_proposal_outbox(*db);
    enqueue_playtest_proposal(*db, "gap-a", "ロビーを短くする", 500);
    enqueue_playtest_proposal(*db, "gap-b", "話者名を出す", 501);
    std::vector<std::string> projects;
    const ProposalFetch wire = [&](const http::ClientRequest& req) {
        projects.push_back(parse_json_or_throw(req.body).at("project_code").get<std::string>());
        http::ClientResponse r;
        r.transport_ok = true;
        r.status = 201;
        r.body = R"({"event":{},"created":true})";
        return r;
    };
    deliver_next_proposal(*db, destination, 1'000, wire);
    deliver_next_proposal(*db, destination, 1'000, wire);
    CHECK_EQ(projects.size(), 2u);
    CHECK_EQ(projects[0], std::string("Amicii"));
    CHECK_EQ(projects[1], std::string("ICE"));
    // 送った先は凍結される (表を変えても再送は同じプロジェクト)。
    CHECK_EQ(db->get("SELECT project_code FROM playtest_proposal_outbox WHERE gap_id = 'gap-a'")->str("project_code"), "Amicii");
}

TEST_CASE("discussion-concluded outbox covers non-playtest gaps and does not double-report playtest gaps") {
    const auto db = sql::Database::open(":memory:");
    db->exec("CREATE TABLE design_gaps (id TEXT PRIMARY KEY, game_id TEXT, evidence_json TEXT, status TEXT)");
    db->run("INSERT INTO design_gaps VALUES (?, ?, ?, ?)", {"gap-gen", "", R"({"source":"genre"})", "closed"});
    db->run("INSERT INTO design_gaps VALUES (?, ?, ?, ?)", {"gap-pt", "bestia", R"({"source":"auto:playtest-voices"})", "closed"});
    ensure_proposal_outbox(*db);
    enqueue_discussion_concluded(*db, "gap-gen", "結論です", 700);
    enqueue_discussion_concluded(*db, "gap-gen", "別の結論", 701);
    enqueue_discussion_concluded(*db, "gap-pt", "試遊の結論", 702);
    CHECK_EQ(db->get("SELECT COUNT(*) AS n FROM playtest_proposal_outbox")->i64("n"), 1);
    std::string body;
    const ProposalFetch wire = [&](const http::ClientRequest& req) {
        body = req.body;
        http::ClientResponse r;
        r.transport_ok = true;
        r.status = 201;
        r.body = R"({"event":{"event_key":"di:discussion-concluded:gap-gen:700"},"created":true})";
        return r;
    };
    deliver_next_proposal(*db, {"http://127.0.0.1:11111", "General"}, 700, wire);
    const auto payload = parse_json_or_throw(body);
    CHECK((payload == Json{{"event_key", "di:discussion-concluded:gap-gen:700"}, {"source", "di"},
                           {"kind", "discussion-concluded"}, {"project_code", "General"},
                           {"target_key", "discussion/gap-gen"}, {"origin", "ai"}, {"summary", "結論です"},
                           {"observed_at", 700}}));
    CHECK_EQ(db->get("SELECT delivered_at FROM playtest_proposal_outbox")->i64("delivered_at"), 700);
}

int main() { return di::test::run_all(); }
