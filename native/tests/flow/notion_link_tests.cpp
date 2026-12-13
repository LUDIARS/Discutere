// w2-H: src/flow/notion-link.ts の移植の確認 (tests/flow/notion-link.test.ts + golden)。
// 取得は差し替え (偽の crawler)。取得手順 (token あり=crawl_page で深さ N / 無し=公開ページ) は
// tests/flow/notion_canalis_tests.cpp で確かめる。
#include "w2h_support.hpp"

#include <chrono>

#include "base/strings.hpp"
#include "flow/notion_link.hpp"

using namespace di;
using namespace di::flow;

TEST_CASE("depth directive and URL detection match Node / Canalis (golden)") {
    for (const auto& c : w2h::fx()["notionDepth"]) {
        const auto d = parse_notion_depth(c["text"].get<std::string>());
        CHECK_EQ(w2h::s(d ? Json(*d) : Json(nullptr)), w2h::s(c["depth"]));
    }
    for (const auto& c : w2h::fx()["notionUrls"]) CHECK_EQ(w2h::s(Json(find_notion_urls(c["text"].get<std::string>()))), w2h::s(c["urls"]));
    for (const auto& c : w2h::fx()["isNotion"]) CHECK_EQ(is_notion_url(c["u"].get<std::string>()), c["ok"].get<bool>());
}

TEST_CASE("expand: md, headings by depth, warnings and failure isolation match Node (golden)") {
    const auto& g = w2h::fx()["notionExpand"];
    std::vector<std::string> warns;
    ExpandNotionOpts o;
    o.warn = [&](const std::string& m) { warns.push_back(m); };
    o.crawler = [](const std::string& url, int depth, int max_pages) {
        if (url.find("Other") != std::string::npos) throw std::runtime_error("timeout");
        NotionCrawlResult r;
        r.pages = {{url, "公開ページ", 0, "公開本文\n"}, {"", "", 1, "子本文"}, {"https://acme.notion.site/Deep", "深い", 7, ""}};
        // サイドカーは取得時の warn を順に返す (移植前の文言)
        r.warnings.push_back("Notion 公開ページ取得失敗 (https://acme.notion.site/Gone): 404");
        if (depth == 1) r.warnings.push_back("Notion ページ数上限 " + std::to_string(max_pages) + " で打ち切り (" + url + ")");
        return r;
    };
    CHECK_EQ(expand_notion_links(g["text"].get<std::string>(), o), g["md"].get<std::string>());
    CHECK_EQ(w2h::s(Json(warns)), w2h::s(g["warns"]));
}

TEST_CASE("expand: no links is empty, defaults and overrides of depth / pages (notion-link.test.ts)") {
    std::vector<std::pair<int, int>> seen;
    ExpandNotionOpts o;
    o.crawler = [&](const std::string& url, int depth, int max_pages) {
        seen.emplace_back(depth, max_pages);
        return NotionCrawlResult{{{url, "T", 0, "本文"}}, {}};
    };
    CHECK_EQ(expand_notion_links("https://example.com/x だけ", o), std::string());
    const std::string url = "https://www.notion.so/ws/Spec-0123456789abcdef0123456789abcdef";
    CHECK(str::starts_with(expand_notion_links(url + "。", o), "# Notion 資料\n\n## T\n出典: " + url));
    expand_notion_links(url + " 深さ:0", o);
    expand_notion_links(url + " 深さ:99", o);
    o.depth = 9;
    o.maxPages = 100000;
    expand_notion_links(url, o);
    CHECK_EQ(seen, (std::vector<std::pair<int, int>>{{2, 50}, {0, 50}, {5, 50}, {5, MAX_NOTION_PAGES}}));
    // 取得失敗は warn して空
    std::vector<std::string> warns;
    ExpandNotionOpts f;
    f.crawler = [](const std::string&, int, int) -> NotionCrawlResult { throw std::runtime_error("timeout"); };
    f.warn = [&](const std::string& m) { warns.push_back(m); };
    CHECK_EQ(expand_notion_links(url, f), std::string());
    CHECK(warns.size() == 1 && warns[0].find("timeout") != std::string::npos);
}

TEST_CASE("boundary: huge text is scanned linearly, links are capped") {
    const auto t0 = std::chrono::steady_clock::now();
    std::string text;
    for (int i = 0; i < 200'000; ++i) text += "https:// depth:: 深さ ";
    CHECK(find_notion_urls(text).empty());
    CHECK(!parse_notion_depth(text));
    CHECK(find_notion_urls("https://" + std::string(2'000'000, 'a')).empty());
    CHECK_EQ(*parse_notion_depth("depth:" + std::string(100'000, '9')), MAX_NOTION_DEPTH);
    std::string many;
    for (std::size_t i = 0; i < MAX_NOTION_LINKS + 5; ++i) many += "https://acme.notion.site/p" + std::to_string(i) + " ";
    CHECK_EQ(find_notion_urls(many).size(), MAX_NOTION_LINKS + 5);
    int calls = 0;
    std::vector<std::string> warns;
    ExpandNotionOpts o;
    o.crawler = [&](const std::string& url, int, int) {
        ++calls;
        return NotionCrawlResult{{{url, "T", 0, ""}}, {}};
    };
    o.warn = [&](const std::string& m) { warns.push_back(m); };
    expand_notion_links(many, o);
    CHECK_EQ(calls, static_cast<int>(MAX_NOTION_LINKS));
    CHECK_EQ(warns.size(), 1u);
    CHECK(std::chrono::steady_clock::now() - t0 < std::chrono::seconds(10));
}

DI_TEST_MAIN()
