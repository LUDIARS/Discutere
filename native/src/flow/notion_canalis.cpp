#include "flow/notion_canalis.hpp"

#include <memory>
#include <stdexcept>
#include <utility>

#include "canalis/crawl/notion/client.hpp"
#include "canalis/crawl/notion/crawl.hpp"
#include "canalis/crawl/notion/url.hpp"
#include "canalis/crawl/notion_public/source.hpp"

namespace di::flow {
namespace {

constexpr std::size_t kMaxUrlLength = 2048;

NotionLinkPage to_page(const std::string& url, const std::string& title, int depth, const std::string& markdown) {
    NotionLinkPage page;
    page.url = url;
    page.title = title;
    page.depth = depth;
    page.markdown = markdown;
    return page;
}

} // namespace

bool is_valid_crawl_input(const std::string& url, int depth, int max_pages) {
    return !url.empty() && url.size() <= kMaxUrlLength && canalis::crawl::notion::is_notion_url(url) && depth >= 0 &&
           depth <= MAX_NOTION_DEPTH && max_pages >= 1 && max_pages <= MAX_NOTION_PAGES;
}

NotionCrawlResult crawl_notion_url(const std::string& url, int depth, int max_pages, const CanalisCrawlDeps& deps) {
    if (!is_valid_crawl_input(url, depth, max_pages)) throw std::invalid_argument("invalid Notion crawl input");
    NotionCrawlResult out;
    const auto page_id = canalis::crawl::notion::parse_notion_page_id(url);
    if (deps.api && page_id) {
        const auto r = deps.crawl_page(*deps.api, *page_id, depth, max_pages);
        for (const auto& e : r.errors) out.warnings.push_back("Notion " + e.stage + " 失敗 (" + e.id + "): " + e.message);
        if (r.truncated) out.warnings.push_back("Notion ページ数上限 " + std::to_string(max_pages) + " で打ち切り (" + url + ")");
        if (!r.pages.empty()) {
            for (const auto& p : r.pages) out.pages.push_back(to_page(p.url, p.title, p.depth, p.markdown));
            return out;
        }
        out.warnings.push_back("Notion API で取得できず公開ページ取得へ切替 (" + url + ")");
    }
    const auto pub = deps.crawl_public(url, depth, max_pages);
    for (const auto& e : pub.errors) out.warnings.push_back("Notion 公開ページ取得失敗 (" + e.url + "): " + e.message);
    if (pub.truncated) out.warnings.push_back("Notion ページ数上限 " + std::to_string(max_pages) + " で打ち切り (" + url + ")");
    for (const auto& p : pub.pages) out.pages.push_back(to_page(p.url, p.title, p.depth, p.markdown));
    return out;
}

NotionCrawlResult run_canalis_crawl(const std::string& url, int depth, int max_pages) {
    const std::unique_ptr<canalis::crawl::notion::NotionApiClient> client =
        canalis::crawl::notion::create_notion_client_from_env();
    CanalisCrawlDeps deps;
    deps.api = client.get();
    deps.crawl_page = [](canalis::crawl::notion::NotionApi& api, const std::string& page_id, int max_depth,
                         int max_pages_) {
        canalis::crawl::notion::CrawlOptions options;
        options.max_depth = max_depth;
        options.max_pages = max_pages_;
        return canalis::crawl::notion::crawl_page(api, page_id, options);
    };
    deps.crawl_public = [](const std::string& root_url, int max_depth, int max_pages_) {
        canalis::crawl::notion_public::NotionPublicPageCrawlOptions options;
        options.max_depth = max_depth;
        options.max_pages = max_pages_;
        return canalis::crawl::notion_public::crawl_public_pages(root_url, options);
    };
    return crawl_notion_url(url, depth, max_pages, deps);
}

} // namespace di::flow
