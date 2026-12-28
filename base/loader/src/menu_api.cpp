#include "ol_loader/menu_api.hpp"

#include <string>

#include "ol_build.hpp"
#include "ol_version.hpp"

namespace ol::loader {

namespace {

using namespace std::chrono_literals;

/* The names and versions have no characters that JSON does not allow. */
std::string info() {
    return std::string(R"({"api":1,"menu":")") + version::menuName + R"(","version":")" + version::menu +
           R"(","base":")" + version::base + R"(","build":")" + version::build + R"("})";
}

HttpAnswer answerTo(const HttpRequest &request) {
    const bool isInfo = request.path == "/v1/info";
    const bool isEvents = request.path == "/v1/events";
    if (!isInfo && !isEvents) {
        return {.status = 404, .json = R"({"error":"not_found"})"};
    }
    if (request.method != "GET") {
        return {.status = 405, .json = R"({"error":"bad_request"})"};
    }
    return isEvents ? HttpAnswer{.isStream = true} : HttpAnswer{.json = info()};
}

} // namespace

MenuApi::MenuApi(uint16_t port) : server_(port, answerTo) {}

void MenuApi::poll() {
    /* Until there are real ones. */
    if (Clock::now() >= nextTest_) {
        nextTest_ = Clock::now() + 1s;
        server_.sendEvent("test", R"({"count":)" + std::to_string(++tests_) + "}");
    }
    server_.poll();
}

} // namespace ol::loader
