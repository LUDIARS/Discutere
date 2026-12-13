#pragma once
// Notion リンク 1 本の取得 (Canalis C++ 版 canalis::crawl を直接リンクして呼ぶ)。
// 以前の Node サイドカー native/sidecar/canalis-crawl.ts の crawlNotionUrl と同じ手順・同じ warn の文言:
//   - env NOTION_TOKEN があれば Notion API で crawl_page (子ページを depth まで)。1 ページも取れなければ公開ページへ切替
//   - 無ければ crawl_public_pages (導入済みの Edge / Chrome で公開ページを取得し、本文中のページリンクを depth まで)
// token は Canalis が env から読む。Discutere のコードは token を受け取らず、ログにも出さない。
#include <functional>
#include <string>

#include "canalis/crawl/notion/types.hpp"
#include "canalis/crawl/notion_public/types.hpp"
#include "flow/notion_link.hpp"

namespace di::flow {

/** Canalis の境界 (テストで差し替える)。api が null なら公開ページ取得だけ。 */
struct CanalisCrawlDeps {
    canalis::crawl::notion::NotionApi* api = nullptr;
    std::function<canalis::crawl::notion::PageCrawlResult(canalis::crawl::notion::NotionApi& api,
                                                          const std::string& page_id, int max_depth, int max_pages)>
        crawl_page;
    std::function<canalis::crawl::notion_public::NotionPublicCrawlResult(const std::string& url, int max_depth,
                                                                         int max_pages)>
        crawl_public;
};

/** 入力の検査 (URL は Notion の http(s)・2048 字以内、depth 0..MAX_NOTION_DEPTH、max_pages 1..MAX_NOTION_PAGES)。 */
bool is_valid_crawl_input(const std::string& url, int depth, int max_pages);

/** 1 リンクを取得する (取得手順と warn の文言は移植前の resolveNotionUrl と同じ)。入力が不正なら std::invalid_argument。 */
NotionCrawlResult crawl_notion_url(const std::string& url, int depth, int max_pages, const CanalisCrawlDeps& deps);

/** 既定の取得: env NOTION_TOKEN から Notion API クライアントを作り、本物の Canalis で crawl_notion_url を呼ぶ。 */
NotionCrawlResult run_canalis_crawl(const std::string& url, int depth, int max_pages);

} // namespace di::flow
