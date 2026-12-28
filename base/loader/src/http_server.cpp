#include "ol_loader/http_server.hpp"

#include <algorithm>
#include <array>
#include <cerrno>
#include <optional>

#include <fcntl.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

namespace ol::loader {

namespace {

using namespace std::chrono_literals;

constexpr auto timeBetweenTries = 1s;
constexpr auto timeBetweenSigns = 15s;

/* A stream that takes no more than this is lost. */
constexpr size_t mostWaiting = size_t{256} * 1024;

bool hasToWait() {
    return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR;
}

/* It never waits, and a lost connection is an error instead of a signal, which would end the loader. */
bool prepare(const Socket &socket) {
    const int on = 1;
    return fcntl(socket.file(), F_SETFL, O_NONBLOCK) == 0 &&
           setsockopt(socket.file(), SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof on) == 0;
}

Socket listenOn(uint16_t port) {
    constexpr int mostWaitingToConnect = 8;
    const int on = 1;
    sockaddr_in address = {};
    address.sin_family = AF_INET;
    address.sin_port = htons(port);
    address.sin_addr.s_addr = htonl(INADDR_ANY);
    Socket listener(socket(AF_INET, SOCK_STREAM, 0));
    const bool isOpen = listener && prepare(listener) &&
                        setsockopt(listener.file(), SOL_SOCKET, SO_REUSEADDR, &on, sizeof on) == 0 &&
                        bind(listener.file(), reinterpret_cast<const sockaddr *>(&address), sizeof address) == 0 &&
                        listen(listener.file(), mostWaitingToConnect) == 0;
    return isOpen ? std::move(listener) : Socket();
}

const char *nameOf(int32_t status) {
    switch (status) {
    case 200:
        return "OK";
    case 400:
        return "Bad Request";
    case 404:
        return "Not Found";
    case 405:
        return "Method Not Allowed";
    case 503:
        return "Service Unavailable";
    default:
        return "Error";
    }
}

/* The first line, such as "GET /v1/info HTTP/1.1". */
std::optional<HttpRequest> parse(std::string_view text) {
    const std::string_view line = text.substr(0, text.find("\r\n"));
    const size_t first = line.find(' ');
    const size_t second = line.rfind(' ');
    if (first == std::string_view::npos || first == second || !line.substr(second + 1).starts_with("HTTP/1.")) {
        return std::nullopt;
    }
    const std::string_view target = line.substr(first + 1, second - first - 1);
    if (!target.starts_with('/')) {
        return std::nullopt;
    }
    return HttpRequest{.method = line.substr(0, first), .path = target.substr(0, target.find('?'))};
}

std::string write(const HttpAnswer &answer) {
    std::string text = "HTTP/1.1 " + std::to_string(answer.status) + " " + nameOf(answer.status) +
                       "\r\nCache-Control: no-store\r\nConnection: close\r\nContent-Type: ";
    if (answer.isStream) {
        return text + "text/event-stream\r\n\r\n";
    }
    return text + "application/json\r\nContent-Length: " + std::to_string(answer.json.size()) + "\r\n\r\n" +
           answer.json;
}

} // namespace

Socket::~Socket() {
    if (file_ >= 0) {
        close(file_);
    }
}

HttpServer::HttpServer(uint16_t port, Handler handler, std::chrono::milliseconds patience)
    : wantedPort_(port), handler_(std::move(handler)), patience_(patience) {
    openListener();
}

uint16_t HttpServer::port() const {
    sockaddr_in address = {};
    socklen_t size = sizeof address;
    const bool isKnown = listener_ && getsockname(listener_.file(), reinterpret_cast<sockaddr *>(&address), &size) == 0;
    return isKnown ? ntohs(address.sin_port) : 0;
}

void HttpServer::poll() {
    if (!listener_ && Clock::now() >= nextTry_) {
        openListener();
    }
    acceptAll();
    keepStreamsAlive();
    for (Connection &connection : connections_) {
        if (connection.state != State::Answering) {
            read(connection);
        }
        if (connection.state == State::Answering || connection.state == State::Streaming) {
            send(connection);
        }
        if (connection.state != State::Streaming && Clock::now() >= connection.deadline) {
            connection.state = State::Closed;
        }
    }
    std::erase_if(connections_, [](const Connection &connection) { return connection.state == State::Closed; });
}

void HttpServer::openListener() {
    listener_ = listenOn(wantedPort_);
    nextTry_ = Clock::now() + timeBetweenTries;
}

void HttpServer::acceptAll() {
    while (listener_ && connections_.size() < mostConnections) {
        Socket socket(accept(listener_.file(), nullptr, nullptr));
        if (!socket) {
            /* The console may close it, such as in rest mode. */
            if (!hasToWait() && errno != ECONNABORTED) {
                listener_ = Socket();
            }
            return;
        }
        if (prepare(socket)) {
            connections_.push_back({.socket = std::move(socket), .deadline = Clock::now() + patience_});
        }
    }
}

void HttpServer::read(Connection &connection) {
    std::array<char, 1024> bytes = {};
    while (connection.state != State::Closed) {
        const ssize_t size = recv(connection.socket.file(), bytes.data(), bytes.size(), 0);
        if (size <= 0) {
            if (size == 0 || !hasToWait()) {
                connection.state = State::Closed;
            }
            return;
        }
        if (connection.state == State::Streaming) {
            continue; /* there is nothing more to ask for */
        }
        connection.in.append(bytes.data(), static_cast<size_t>(size));
        if (connection.in.find("\r\n\r\n") != std::string::npos || connection.in.size() > longestRequest) {
            answer(connection);
            return;
        }
    }
}

void HttpServer::answer(Connection &connection) {
    const auto request = connection.in.size() <= longestRequest ? parse(connection.in) : std::nullopt;
    HttpAnswer answer = request ? handler_(*request) : HttpAnswer{.status = 400, .json = R"({"error":"bad_request"})"};
    if (answer.isStream && streams() >= mostStreams) {
        answer = {.status = 503, .json = R"({"error":"busy"})"};
    }
    connection.out = write(answer);
    connection.deadline = Clock::now() + patience_;
    connection.state = answer.isStream ? State::Streaming : State::Answering;
}

void HttpServer::send(Connection &connection) const {
    while (!connection.out.empty()) {
        const ssize_t size = ::send(connection.socket.file(), connection.out.data(), connection.out.size(), 0);
        if (size < 0) {
            if (!hasToWait() || connection.out.size() > mostWaiting) {
                connection.state = State::Closed;
            }
            return;
        }
        connection.out.erase(0, static_cast<size_t>(size));
    }
    if (connection.state == State::Answering) {
        connection.state = State::Closed;
    }
}

void HttpServer::sendEvent(std::string_view name, std::string_view json) {
    for (Connection &connection : connections_) {
        if (connection.state == State::Streaming) {
            connection.out.append("event: ").append(name).append("\ndata: ").append(json).append("\n\n");
        }
    }
}

/* A comment, which programs leave out. A connection that is gone shows when it is sent. */
void HttpServer::keepStreamsAlive() {
    if (Clock::now() < nextSign_) {
        return;
    }
    nextSign_ = Clock::now() + timeBetweenSigns;
    for (Connection &connection : connections_) {
        if (connection.state == State::Streaming) {
            connection.out.append(":\n\n");
        }
    }
}

size_t HttpServer::streams() const {
    return static_cast<size_t>(std::ranges::count(connections_, State::Streaming, &Connection::state));
}

} // namespace ol::loader
