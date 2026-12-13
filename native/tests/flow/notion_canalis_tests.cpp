// Notion リンク 1 本の取得 (flow/notion_canalis) の確認。以前のサイドカーの検査 (tests/golden/w2-H-canalis-crawl.check.ts) と
// 同じ観点を、本物の Canalis の crawl_page と偽の Notion API で見る。公開ページの取得は差し替える。ネットワークには触れない。
#include "check.hpp"

#include <map>
#include <stdexcept>

#include "base/json.hpp"
#include "canalis/crawl/notion/crawl.hpp"
#include "flow/notion_canalis.hpp"

using namespace di;
using namespace di::flow;
namespace cn = canalis::crawl::notion;
namespace cp = canalis::crawl::notion_public;

namespace {

const std::string kRootHex = "0123456789abcdef0123456789abcdef";
const std::string kRootId = "01234567-89ab-cdef-0123-456789abcdef";
const std::string kUrl = "https://www.notion.so/ws/Spec-" + kRootHex;

Json child_page(const std::string& id, const std::string& title) {
    return Json{{"id", id}, {"type", "child_page"}, {"child_page", Json{{"title", title}}}};
}

/** ROOT → C1 → C2 → C3 の連鎖。forbidden なら全部失敗する。 */
class ChainApi final : public cn::NotionApi {
public:
    explicit ChainApi(bool forbidden = false) : forbidden_(forbidden) {}
    cn::Paged query_database(const std::string&, const std::optional<std::string>&) override { return {}; }
    cn::Paged get_block_children(const std::string& id, const std::optional<std::string>&) override {
        if (forbidden_) throw std::runtime_error("forbidden");
        cn::Paged out;
        const auto it = tree_.find(id);
        if (it != tree_.end()) out.results = it->second;
        return out;
    }
    Json retrieve_page(const std::string& id) override {
        if (forbidden_) throw std::runtime_error("forbidden");
        return Json{{"id", id},
                    {"url", "https://www.notion.so/" + id},
                    {"properties",
                     Json{{"title", Json{{"type", "title"}, {"title", Json::array({Json{{"plain_text", "T-" + id}}})}}}}}};
    }

private:
    bool forbidden_;
    std::map<std::string, std::vector<Json>> tree_{
        {kRootId,
         {Json{{"id", "p0"}, {"type", "paragraph"},
               {"paragraph", Json{{"rich_text", Json::array({Json{{"plain_text", "ルート本文"}}})}}}},
          child_page("c1", "C1")}},
        {"c1", {child_page("c2", "C2")}},
        {"c2", {child_page("c3", "C3")}},
        {"c3", {}}};
};

struct PublicCall {
    std::string url;
    int max_depth;
    int max_pages;
};

CanalisCrawlDeps deps(cn::NotionApi* api, std::vector<PublicCall>* calls) {
    CanalisCrawlDeps d;
    d.api = api;
    d.crawl_page = [](cn::NotionApi& a, const std::string& page_id, int max_depth, int max_pages) {
        cn::CrawlOptions o;
        o.max_depth = max_depth;
        o.max_pages = max_pages;
        return cn::crawl_page(a, page_id, o);
    };
    d.crawl_public = [calls](const std::string& url, int max_depth, int max_pages) {
        if (calls) calls->push_back({url, max_depth, max_pages});
        cp::NotionPublicCrawlResult r;
        r.root_url = url;
        r.pages.push_back({url, "公開ページ", 0, "", "公開本文"});
        r.errors.push_back({"https://acme.notion.site/Gone", "404"});
        r.truncated = true;
        return r;
    };
    return d;
}

std::vector<std::string> titles(const NotionCrawlResult& r) {
    std::vector<std::string> out;
    for (const auto& p : r.pages) out.push_back(std::to_string(p.depth) + ":" + p.title);
    return out;
}

} // namespace

TEST_CASE("token あり: crawl_page で深さ N まで辿る (0 / 2 / 3)") {
    ChainApi api;
    CHECK_EQ(titles(crawl_notion_url(kUrl, 2, 50, deps(&api, nullptr))),
             (std::vector<std::string>{"0:T-" + kRootId, "1:T-c1", "2:T-c2"}));
    CHECK_EQ(crawl_notion_url(kUrl, 0, 50, deps(&api, nullptr)).pages.size(), 1u);
    CHECK_EQ(crawl_notion_url(kUrl, 3, 50, deps(&api, nullptr)).pages.size(), 4u);
}

TEST_CASE("token あり: ページ数上限で打ち切ると warn を出す (移植前と同じ文言)") {
    ChainApi api;
    const auto r = crawl_notion_url(kUrl, 3, 2, deps(&api, nullptr));
    CHECK_EQ(r.pages.size(), 2u);
    bool found = false;
    for (const auto& w : r.warnings) found = found || w == "Notion ページ数上限 2 で打ち切り (" + kUrl + ")";
    CHECK(found);
}

TEST_CASE("token あり: API で 1 ページも取れなければ公開ページへ切り替える") {
    ChainApi api(true);
    std::vector<PublicCall> calls;
    const auto r = crawl_notion_url(kUrl, 1, 5, deps(&api, &calls));
    CHECK_EQ(calls.size(), 1u);
    CHECK_EQ(r.pages.at(0).title, std::string("公開ページ"));
    bool switched = false;
    for (const auto& w : r.warnings) switched = switched || w == "Notion API で取得できず公開ページ取得へ切替 (" + kUrl + ")";
    CHECK(switched);
}

TEST_CASE("token なし: 公開ページだけを取り、失敗と打ち切りを warn にする") {
    std::vector<PublicCall> calls;
    const auto r = crawl_notion_url(kUrl, 2, 7, deps(nullptr, &calls));
    CHECK_EQ(calls.size(), 1u);
    CHECK_EQ(calls.at(0).max_depth, 2);
    CHECK_EQ(calls.at(0).max_pages, 7);
    CHECK_EQ(r.pages.at(0).markdown, std::string("公開本文"));
    CHECK_EQ(r.warnings, (std::vector<std::string>{"Notion 公開ページ取得失敗 (https://acme.notion.site/Gone): 404",
                                                   "Notion ページ数上限 7 で打ち切り (" + kUrl + ")"}));
}

TEST_CASE("入力の検査 (以前のサイドカーの parseCrawlInput と同じ範囲)") {
    CHECK(is_valid_crawl_input(kUrl, 0, 1));
    CHECK(is_valid_crawl_input(kUrl, MAX_NOTION_DEPTH, MAX_NOTION_PAGES));
    CHECK(!is_valid_crawl_input(kUrl, MAX_NOTION_DEPTH + 1, 1));
    CHECK(!is_valid_crawl_input(kUrl, 1, 0));
    CHECK(!is_valid_crawl_input(kUrl, 1, MAX_NOTION_PAGES + 1));
    CHECK(!is_valid_crawl_input("https://example.com/x", 1, 1));
    CHECK(!is_valid_crawl_input("https://www.notion.so/" + std::string(2100, 'a'), 1, 1));
    CHECK(!is_valid_crawl_input("", 1, 1));
    CHECK_THROWS(crawl_notion_url("https://example.com/x", 1, 1, deps(nullptr, nullptr)));
}

DI_TEST_MAIN()
