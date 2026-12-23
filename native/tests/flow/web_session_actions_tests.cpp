// Web だけで続けられる操作の検証: やり直し / 再議論の下書き / 書き出し / ペーパーへの材料追加 / 類似ゲームの声の収集。
#include "check.hpp"
#include "w4q_support.hpp"
#include "w5r_support.hpp"

#include <atomic>
#include <chrono>

#include "base/strings.hpp"
#include "flow/db/connection.hpp"
#include "flow/discussion_paper.hpp"
#include "flow/running_sessions.hpp"
#include "flow/web/routes.hpp"

using namespace di;
using namespace di::flow;
using w4q::body_json;

namespace {

http::Response call(const http::Router& r, const std::string& method, const std::string& target, const Json& body = nullptr) {
    Json headers = Json::object();
    if (!body.is_null()) headers["content-type"] = "application/json";
    auto req = w4q::make_request(method, target, headers, "127.0.0.1", body.is_null() ? "" : json_stringify(body));
    return r.handle(req);
}

/** ペーパー編集の要求にだけ編集結果を返す。ほかは共通の偽 LLM に任せる。 */
class EditingLLM : public persona_engine::LLMClient {
public:
    persona_engine::LLMResult invoke(const persona_engine::LLMInvokeArgs& args) override {
        if (args.system.value_or("").find("ディスカッションペーパー) の編集者") == std::string::npos) return base_.invoke(args);
        ++edits;
        if (on_edit) on_edit();
        return persona_engine::LLMResult::success(R"({"supplement":"材料を足した補足","changeSummary":"材料を追加"})");
    }
    std::atomic<int> edits{0};
    std::function<void()> on_edit;

private:
    w5r::FakeLLM base_;
};

struct App {
    w4q::Env env;
    std::shared_ptr<EditingLLM> llm = std::make_shared<EditingLLM>();
    w5r::FakeVoices voices;
    std::mutex m;
    std::vector<user_voices::PrepareUserVoicesArgs> collected;
    http::Router router = web::flow_routes();
    App() {
        web::reset_flow_web_for_test();
        env::set_for_test("DISCUTERE_FLOW_ROUNDS", "1");
        env::set_for_test("DISCUTERE_FLOW_TURNS_PER_ROUND", "1");
        env::set_for_test("DISCUTERE_FLOW_PERSONA_COUNT", "4");
        env::set_for_test("DISCUTERE_FLOW_INFOGATE_ENABLED", "false");
        config::reset_config_for_test();
        web::FlowWebDeps d;
        d.workspaceId = "ws";
        d.llm = llm;
        d.gamesDir = env.dir.file("no-games");
        d.listExternalVoices = voices.fn();
        d.notionCrawler = [](const std::string&, int, int) -> NotionCrawlResult { throw std::runtime_error("no network"); };
        d.specFetch = [](const http::ClientRequest&) -> http::ClientResponse { throw std::runtime_error("no network"); };
        d.githubToken = [] { return std::optional<std::string>(); };
        d.prepareUserVoices = [this](const user_voices::PrepareUserVoicesArgs& args) {
            std::lock_guard lock(m);
            collected.push_back(args);
            user_voices::PreparedUserVoices out;
            for (const auto& name : args.similarGames) {
                user_voices::GameVoiceReport r;
                r.title = name;
                r.channel = "steam";
                r.collected = 3;
                out.reports.push_back(r);
            }
            out.lookup = [](const std::vector<std::string>&, int) {
                return std::vector<ContextVoice>{{"混ぜた声です", "steam", std::nullopt}};
            };
            return out;
        };
        web::set_flow_web_deps(std::move(d));
    }
    ~App() {
        web::wait_flow_web_idle_for_test(std::chrono::seconds(60));
        web::reset_flow_web_for_test();
        for (const char* k : {"DISCUTERE_FLOW_ROUNDS", "DISCUTERE_FLOW_TURNS_PER_ROUND", "DISCUTERE_FLOW_PERSONA_COUNT", "DISCUTERE_FLOW_INFOGATE_ENABLED"})
            env::set_for_test(k, std::nullopt);
        config::reset_config_for_test();
    }
};

NewPaper paper(const std::string& sid, std::vector<std::string> tags = {}) {
    return NewPaper{sid, "周回の報酬", std::move(tags), {}, "", std::string("# 議題\n周回の報酬\n\n# 議論の経過\n古い経過")};
}

void conclude(const std::string& sid) {
    db::get_flow_db()->run("INSERT INTO flow_conclusion (session_id, paper_id, summary, concluded, created_at) VALUES (?, 'p', '結論です', 1, 1)", {sid});
}

} // namespace

TEST_CASE("やり直し: 対象外の議論は理由つきで断る") {
    App app;
    CHECK_EQ(call(app.router, "POST", "/api/flow/none/redo", Json::object()).status, 404);
    persist_draft_paper(paper("draft"), "discussion");
    CHECK_EQ(call(app.router, "POST", "/api/flow/draft/redo", Json::object()).status, 409);
    persist_paper(paper("done"), "discussion");
    conclude("done");
    CHECK_EQ(call(app.router, "POST", "/api/flow/done/redo", Json::object()).status, 409);
    persist_paper(paper("spar"), "sparring");
    CHECK_EQ(call(app.router, "POST", "/api/flow/spar/redo", Json::object()).status, 400);
    persist_paper(paper("live"), "discussion");
    const RunningSession running("live");
    CHECK_EQ(call(app.router, "POST", "/api/flow/live/redo", Json::object()).status, 409);
    CHECK_EQ(call(app.router, "POST", "/api/flow/live/rediscuss", Json::object()).status, 409);
}

TEST_CASE("やり直し: 止まった議論を同じ番号で最初から回し、終わると印が外れる") {
    App app;
    persist_paper(paper("stopped"), "discussion");
    CHECK(!is_session_running("stopped"));
    const auto res = call(app.router, "POST", "/api/flow/stopped/redo", Json::object());
    CHECK_EQ(res.status, 200);
    CHECK_EQ(body_json(res)["sessionId"].get<std::string>(), std::string("stopped"));
    CHECK(web::wait_flow_web_idle_for_test(std::chrono::seconds(300)));
    CHECK(!is_session_running("stopped"));
    CHECK(body_json(call(app.router, "GET", "/api/flow/stopped/status"))["done"].get<bool>());
}

TEST_CASE("再議論: 下書きは 1 つだけ作り、元の議論は残す") {
    App app;
    CHECK_EQ(call(app.router, "POST", "/api/flow/none/rediscuss", Json::object()).status, 404);
    persist_paper(paper("done"), "discussion");
    conclude("done");
    const auto first = body_json(call(app.router, "POST", "/api/flow/done/rediscuss", Json::object()));
    const auto sid = first["sessionId"].get<std::string>();
    CHECK(str::starts_with(sid, "rediscussion-"));
    CHECK_EQ(body_json(call(app.router, "POST", "/api/flow/done/rediscuss", Json::object()))["sessionId"].get<std::string>(), sid);
    const auto draft = get_draft_paper(sid);
    CHECK(draft.has_value());
    CHECK_EQ(draft->bodyMd, std::string("# 議題\n周回の報酬"));
    CHECK_EQ(get_paper_snapshot("done")->status, std::string("started"));
}

TEST_CASE("書き出し: HTML とまとめを添付で返し、下書き・不明な形式は断る") {
    App app;
    persist_paper(paper("done"), "discussion");
    conclude("done");
    const auto html = call(app.router, "GET", "/api/flow/done/transcript");
    CHECK_EQ(html.status, 200);
    CHECK_EQ(html.headers.get("Content-Type").value_or(""), std::string("text/html; charset=utf-8"));
    CHECK_EQ(html.headers.get("Content-Disposition").value_or(""), std::string("attachment; filename=\"discussion-done.html\""));
    CHECK(html.body.find("結論です") != std::string::npos);
    const auto text = call(app.router, "GET", "/api/flow/done/transcript?format=text");
    CHECK_EQ(text.status, 200);
    CHECK(text.body.find("結論です") != std::string::npos);
    CHECK_EQ(call(app.router, "GET", "/api/flow/done/transcript?format=pdf").status, 400);
    CHECK_EQ(call(app.router, "GET", "/api/flow/none/transcript").status, 404);
    persist_draft_paper(paper("draft"), "discussion");
    CHECK_EQ(call(app.router, "GET", "/api/flow/draft/transcript").status, 404);
}

TEST_CASE("材料の追加: 入力の検査と機密タグの扱い") {
    App app;
    persist_draft_paper(paper("d1"), "improvement");
    CHECK_EQ(call(app.router, "POST", "/api/flow/d1/paper/enrich", Json{{"kind", "free"}, {"terms", "x"}}).status, 400);
    CHECK_EQ(call(app.router, "POST", "/api/flow/d1/paper/enrich", Json{{"kind", "similar_games"}, {"terms", " "}}).status, 400);
    CHECK_EQ(call(app.router, "POST", "/api/flow/none/paper/enrich", Json{{"kind", "voices"}}).status, 409);
    persist_draft_paper(paper("secret", {"機密"}), "improvement");
    CHECK_EQ(call(app.router, "POST", "/api/flow/secret/paper/enrich", Json{{"kind", "voices"}}).status, 400);
    call(app.router, "POST", "/api/flow/secret/paper/enrich", Json{{"kind", "similar_games"}, {"terms", "ゲームA"}});
    CHECK(app.collected.empty());  // 機密の議論では声を集めない
}

TEST_CASE("材料の追加: 類似ゲームの声を集めてペーパーに反映する") {
    App app;
    persist_draft_paper(paper("d1"), "improvement");
    const auto res = call(app.router, "POST", "/api/flow/d1/paper/enrich", Json{{"kind", "similar_games"}, {"terms", "「ゲームA」、ゲームB, ゲームA"}});
    CHECK_EQ(res.status, 200);
    const Json body = body_json(res);
    CHECK(body["applied"].get<bool>());
    CHECK(!body["notices"].empty());
    CHECK_EQ(app.collected.size(), std::size_t(1));
    CHECK(app.collected[0].similarGames == std::vector<std::string>({"ゲームA", "ゲームB"}));
    CHECK(get_draft_paper("d1")->bodyMd.find("材料を足した補足") != std::string::npos);
}

TEST_CASE("材料の追加: 処理中に人が編集したら上書きしない") {
    App app;
    persist_draft_paper(paper("d1"), "improvement");
    const Json before = body_json(call(app.router, "GET", "/api/flow/d1/paper"));
    const auto block_id = before["blocks"][0]["id"].get<std::string>();
    app.llm->on_edit = [&app, block_id] {
        const auto r = call(app.router, "POST", "/api/flow/d1/paper/block/apply", Json{{"blockId", block_id}, {"newText", "# 議題\n人が直した議題"}});
        CHECK_EQ(r.status, 200);
    };
    const auto res = call(app.router, "POST", "/api/flow/d1/paper/enrich", Json{{"kind", "similar_games"}, {"terms", "ゲームA"}});
    CHECK_EQ(app.llm->edits.load(), 1);
    CHECK_EQ(res.status, 409);
    CHECK(get_draft_paper("d1")->bodyMd.find("人が直した議題") != std::string::npos);
}

TEST_CASE("開始: 類似ゲームの声を集めて準備結果に出す (企画は議題のゲームを探さない)") {
    App app;
    const auto start = [&](const char* flow, Json tags) {
        const auto res = call(app.router, "POST", "/api/flow/start",
                              Json{{"flow", flow}, {"theme", "周回の報酬"}, {"tags", std::move(tags)}, {"similarGames", "ゲームA\nゲームB"}});
        CHECK_EQ(res.status, 200);
        CHECK(web::wait_flow_web_idle_for_test(std::chrono::seconds(120)));
        return body_json(res)["sessionId"].get<std::string>();
    };
    const auto sid = start("議論", Json::array());
    CHECK_EQ(app.collected.size(), std::size_t(1));
    CHECK(!app.collected[0].includeThemeGame.value_or(true));
    CHECK(app.collected[0].similarGames == std::vector<std::string>({"ゲームA", "ゲームB"}));
    const auto info = get_paper_review_info(sid);
    CHECK(info.has_value());
    CHECK_EQ((*info)["userVoices"].size(), std::size_t(2));
    start("改善", Json::array());
    CHECK_EQ(app.collected.size(), std::size_t(2));
    CHECK(app.collected[1].includeThemeGame.value_or(false));
    start("改善", Json::array({"内部"}));
    CHECK_EQ(app.collected.size(), std::size_t(2));  // 内部タグでは集めない
}

DI_TEST_MAIN()
