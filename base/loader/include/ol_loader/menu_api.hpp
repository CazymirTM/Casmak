#pragma once

#include <chrono>
#include <cstdint>

#include "ol_loader/http_server.hpp"

namespace ol::loader {

/*
 * Lets other programs use the menu:
 *
 *     GET /v1/info      which menu this is
 *     GET /v1/events    what happens, for as long as the connection stays open
 */
class MenuApi {
  public:
    static constexpr uint16_t usualPort = 8114;

    explicit MenuApi(uint16_t port = usualPort);

    void poll();

    [[nodiscard]] const HttpServer &server() const { return server_; }

  private:
    using Clock = std::chrono::steady_clock;

    HttpServer server_;
    Clock::time_point nextTest_;
    uint32_t tests_ = 0;
};

} // namespace ol::loader
