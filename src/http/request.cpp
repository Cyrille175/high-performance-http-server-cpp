#include "hpserver/http/request.hpp"

#include <cctype>

namespace hpserver::http {

namespace {

bool iequal(std::string_view a, std::string_view b) noexcept {
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i) {
        // tolower works on the ASCII range we care about; HTTP header names
        // are ASCII per spec, anything else is already a parse error upstream.
        if (std::tolower(static_cast<unsigned char>(a[i]))
            != std::tolower(static_cast<unsigned char>(b[i]))) {
            return false;
        }
    }
    return true;
}

}  // namespace

std::string_view Request::header(std::string_view name) const noexcept {
    for (std::size_t i = 0; i < header_count; ++i) {
        if (iequal(headers[i].name, name)) {
            return headers[i].value;
        }
    }
    return {};
}

bool Request::wantsKeepAlive() const noexcept {
    auto conn = header("Connection");
    if (http_major == 1 && http_minor == 1) {
        // 1.1 default = keep-alive, unless explicitly closed.
        return !iequal(conn, "close");
    }
    // 1.0 default = close, unless explicitly kept alive.
    return iequal(conn, "keep-alive");
}

}  // namespace hpserver::http
