#include "ol_loader/web_page.hpp"

#include <cstdint>
#include <span>

#include "web_files.hpp"

namespace ol::loader {

namespace {

std::string textOf(std::span<const uint8_t> bytes) {
    return {bytes.begin(), bytes.end()};
}

} // namespace

std::optional<HttpAnswer> webAnswer(const HttpRequest &request) {
    if (request.method != "GET") {
        return std::nullopt;
    }
    if (request.path == "/") {
        return HttpAnswer{.body = textOf(web::page), .type = "text/html; charset=utf-8"};
    }
    if (request.path == "/banner.jpg") {
        return HttpAnswer{.body = textOf(web::banner), .type = "image/jpeg", .staysSame = true};
    }
    return std::nullopt;
}

} // namespace ol::loader
