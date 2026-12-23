#include "api/guide_routes.hpp"

#include <string>

#include "api/web_page.hpp"

namespace di::api {

http::Router guide_routes() {
    http::Router router;
    router.get("/guide", [](http::Request&) { return http::Response::html(std::string(web_page("api/guide.html"))); });
    return router;
}

} // namespace di::api
