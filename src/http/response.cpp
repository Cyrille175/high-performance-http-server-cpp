#include "hpserver/http/response.hpp"

namespace hpserver::http {

namespace {

std::string_view defaultReason(int code) noexcept {
    switch (code) {
        case 200: return "OK";
        case 204: return "No Content";
        case 301: return "Moved Permanently";
        case 302: return "Found";
        case 304: return "Not Modified";
        case 400: return "Bad Request";
        case 401: return "Unauthorized";
        case 403: return "Forbidden";
        case 404: return "Not Found";
        case 405: return "Method Not Allowed";
        case 408: return "Request Timeout";
        case 413: return "Payload Too Large";
        case 414: return "URI Too Long";
        case 500: return "Internal Server Error";
        case 501: return "Not Implemented";
        case 503: return "Service Unavailable";
        default:  return "OK";
    }
}

bool hasHeader(const std::vector<std::pair<std::string, std::string>>& h,
               std::string_view name) {
    for (auto& kv : h) {
        if (kv.first.size() == name.size()) {
            // case-insensitive enough — header names are ASCII.
            bool match = true;
            for (std::size_t i = 0; i < name.size(); ++i) {
                char a = kv.first[i];
                char b = name[i];
                if (a >= 'A' && a <= 'Z') a = static_cast<char>(a + 32);
                if (b >= 'A' && b <= 'Z') b = static_cast<char>(b + 32);
                if (a != b) { match = false; break; }
            }
            if (match) return true;
        }
    }
    return false;
}

}  // namespace

std::string Response::serialize() const {
    std::string_view reason = reason_.empty() ? defaultReason(status_)
                                              : std::string_view(reason_);

    std::string out;
    out.reserve(128 + body_.size());

    out += "HTTP/1.1 ";
    out += std::to_string(status_);
    out += ' ';
    out.append(reason.data(), reason.size());
    out += "\r\n";

    for (auto& kv : headers_) {
        out += kv.first;
        out += ": ";
        out += kv.second;
        out += "\r\n";
    }

    if (!hasHeader(headers_, "Content-Length")) {
        out += "Content-Length: ";
        out += std::to_string(body_.size());
        out += "\r\n";
    }

    if (!hasHeader(headers_, "Connection")) {
        out += "Connection: ";
        out += keep_alive_ ? "keep-alive" : "close";
        out += "\r\n";
    }

    out += "\r\n";
    out += body_;
    return out;
}

}  // namespace hpserver::http
