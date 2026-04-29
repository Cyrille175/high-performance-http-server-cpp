#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace hpserver::http {

// Builder for an HTTP response. We collect headers and a body, then
// serialize() produces the wire bytes. Not a hot-path winner — once we
// move to writev() we'll bypass this and write iovecs directly — but
// it's clean enough for the current blocking server and for testing.
class Response {
public:
    Response() = default;
    explicit Response(int status) : status_(status) {}

    Response& setStatus(int code, std::string_view reason = {}) {
        status_ = code;
        if (!reason.empty()) reason_ = std::string(reason);
        return *this;
    }

    Response& addHeader(std::string name, std::string value) {
        headers_.emplace_back(std::move(name), std::move(value));
        return *this;
    }

    Response& setBody(std::string_view body, std::string_view content_type = "text/plain; charset=utf-8") {
        body_.assign(body.data(), body.size());
        addHeader("Content-Type", std::string(content_type));
        return *this;
    }

    Response& setBodyOwned(std::string body, std::string_view content_type) {
        body_ = std::move(body);
        addHeader("Content-Type", std::string(content_type));
        return *this;
    }

    Response& setKeepAlive(bool ka) { keep_alive_ = ka; return *this; }

    [[nodiscard]] std::string serialize() const;

    [[nodiscard]] int status() const noexcept { return status_; }

private:
    int status_     = 200;
    std::string reason_;          // optional override; default lookup if empty
    bool keep_alive_ = true;
    std::vector<std::pair<std::string, std::string>> headers_;
    std::string body_;
};

}  // namespace hpserver::http
