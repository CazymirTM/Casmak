#pragma once

#include <chrono>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace ol::loader {

/* Closes itself. */
class Socket {
  public:
    Socket() = default;
    explicit Socket(int file) : file_(file) {}
    Socket(Socket &&other) noexcept : file_(std::exchange(other.file_, -1)) {}
    Socket &operator=(Socket &&other) noexcept {
        std::swap(file_, other.file_);
        return *this;
    }
    Socket(const Socket &) = delete;
    Socket &operator=(const Socket &) = delete;
    ~Socket();

    [[nodiscard]] int file() const { return file_; }
    explicit operator bool() const { return file_ >= 0; }

  private:
    int file_ = -1;
};

struct HttpRequest {
    std::string_view method;
    std::string_view path; /* without what follows a question mark */
};

struct HttpAnswer {
    int32_t status = 200;
    std::string json;
    bool isStream = false; /* it never ends, and gets what sendEvent sends */
};

/*
 * A small HTTP server for the local network. It never waits for anybody, so that the loader can do its other work, and
 * has to be polled often. Each connection gets one answer.
 */
class HttpServer {
  public:
    using Handler = std::function<HttpAnswer(const HttpRequest &request)>;

    static constexpr size_t mostConnections = 8;
    static constexpr size_t mostStreams = 4;
    static constexpr size_t longestRequest = 4096;
    static constexpr std::chrono::milliseconds usualPatience{5000};

    /* With port 0 the system picks one. `patience` is for a request to come in, and for an answer to go out. */
    HttpServer(uint16_t port, Handler handler, std::chrono::milliseconds patience = usualPatience);

    void poll();

    /* To all streams. The text may not have line breaks. */
    void sendEvent(std::string_view name, std::string_view json);

    /* 0 while it is not open. */
    [[nodiscard]] uint16_t port() const;

    [[nodiscard]] size_t connections() const { return connections_.size(); }

  private:
    using Clock = std::chrono::steady_clock;
    enum class State : uint8_t { Reading, Answering, Streaming, Closed };

    struct Connection {
        Socket socket;
        Clock::time_point deadline;
        State state = State::Reading;
        std::string in;
        std::string out;
    };

    void openListener();
    void acceptAll();
    void read(Connection &connection);
    void answer(Connection &connection);
    void send(Connection &connection) const;
    void keepStreamsAlive();
    [[nodiscard]] size_t streams() const;

    uint16_t wantedPort_;
    Handler handler_;
    std::chrono::milliseconds patience_;
    Socket listener_;
    Clock::time_point nextTry_;
    Clock::time_point nextSign_;
    std::vector<Connection> connections_;
};

} // namespace ol::loader
