#pragma once
// 使い方ガイド (GET /guide)。本文は native/web/api/guide.html。"/" に mount する前提。loopback 前提で guard 無し。
#include "infra/http.hpp"

namespace di::api {

http::Router guide_routes();

} // namespace di::api
