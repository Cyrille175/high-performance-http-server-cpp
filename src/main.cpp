#include <atomic>
#include <csignal>
#include <cstring>
#include <iostream>
#include <string>
#include <string_view>

#include "hpserver/http/parser.hpp"
#include "hpserver/net/socket.hpp"

// First real iteration: blocking accept(), one client at a time, but with a
// proper parser, routing and keep-alive. Concurrency comes next (epoll +
// thread pool, week 2).

namespace {

std::atomic<bool> g_running{true};

void onSignal(int) { g_running = false; }

// Build a minimal response. Plain string concat for now — once we move
// to a real Response type with iovec writes, this goes away.
std::string makeResponse(int status, std::string_view reason,
                         std::string_view body, bool keep_alive) {
    std::string out;
    out.reserve(128 + body.size());
    out += "HTTP/1.1 ";
    out += std::to_string(status);
    out += ' ';
    out += reason;
    out += "\r\nContent-Type: text/plain; charset=utf-8";
    out += "\r\nContent-Length: ";
    out += std::to_string(body.size());
    out += "\r\nConnection: ";
    out += keep_alive ? "keep-alive" : "close";
    out += "\r\n\r\n";
    out += body;
    return out;
}

// Crude routing — fine for now, will become a real router in week 1.
std::string route(const hpserver::http::Request& req) {
    using hpserver::http::Method;
    bool ka = req.wantsKeepAlive();

    if (req.method == Method::Get) {
        if (req.path == "/")        return makeResponse(200, "OK", "hpserver up\n", ka);
        if (req.path == "/hello")   return makeResponse(200, "OK", "hello!\n", ka);
        if (req.path == "/goodbye") return makeResponse(200, "OK", "bye!\n", ka);
    }
    return makeResponse(404, "Not Found", "not found\n", ka);
}

void serveConnection(hpserver::net::Socket client) {
    using namespace hpserver::http;

    // One buffer per connection. 16 KB is way more than any well-behaved
    // request line + headers; bodies bigger than that take multiple recvs.
    std::string buf;
    buf.reserve(16 * 1024);

    Parser parser;

    while (g_running) {
        char chunk[4096];
        std::size_t n = client.recv(chunk, sizeof(chunk));
        if (n == 0) return;             // peer closed
        buf.append(chunk, n);

        // Drain as many pipelined requests as we can from the buffer.
        while (true) {
            Request req;
            std::size_t consumed = 0;
            auto status = parser.feed(buf.data(), buf.size(), req, consumed);

            if (status == ParseStatus::NeedMore) break;     // recv more

            if (status != ParseStatus::Done) {
                // Error or TooLarge: send 400 and bail.
                auto resp = makeResponse(400, "Bad Request", "bad request\n", false);
                client.sendAll(resp.data(), resp.size());
                return;
            }

            auto resp = route(req);
            client.sendAll(resp.data(), resp.size());

            if (!req.wantsKeepAlive()) return;

            // shift remaining bytes (the next pipelined request, if any)
            buf.erase(0, consumed);
            parser.reset();

            if (buf.empty()) break;
        }
    }
}

}  // namespace

int main() {
    std::signal(SIGINT,  onSignal);
    std::signal(SIGTERM, onSignal);
    std::signal(SIGPIPE, SIG_IGN);   // we'd rather see EPIPE on send

    try {
        auto listener = hpserver::net::Socket::listenTcp("0.0.0.0", 8080);
        std::cout << "hpserver on http://0.0.0.0:8080\n"
                  << "  GET /        -> hpserver up\n"
                  << "  GET /hello   -> hello!\n"
                  << "  GET /goodbye -> bye!\n"
                  << "  anything else -> 404\n";

        while (g_running) {
            // accept() is still blocking. Each client is served sequentially
            // until we add the event loop in week 2.
            try {
                serveConnection(listener.accept());
            } catch (const std::exception& e) {
                // One bad client must not kill the server.
                std::cerr << "client error: " << e.what() << '\n';
            }
        }
    } catch (const std::exception& e) {
        std::cerr << "fatal: " << e.what() << '\n';
        return 1;
    }
    return 0;
}
