#pragma once

#include <array>
#include <cstdint>
#include <string_view>

#include "hpserver/http/method.hpp"

namespace hpserver::http {

// All string_views below point into the buffer the parser was fed.
// The buffer MUST outlive the Request. We don't own anything here.
//
// Headers are kept as a fixed-size array of (name, value) pairs to avoid
// allocating in the hot path. 32 is enough for ~99% of real traffic;
// requests with more headers get rejected (better than silently truncating).
struct Header {
    std::string_view name;
    std::string_view value;
};

constexpr std::size_t kMaxHeaders = 32;

struct Request {
    Method                                 method = Method::Unknown;
    std::string_view                       target;     // raw URI, e.g. "/foo?x=1"
    std::string_view                       path;       // just "/foo"
    std::string_view                       query;      // "x=1" (no leading '?')
    std::uint8_t                           http_major = 0;
    std::uint8_t                           http_minor = 0;
    std::array<Header, kMaxHeaders>        headers{};
    std::size_t                            header_count = 0;
    std::string_view                       body;

    // Helpers used by routing/middleware. Case-insensitive per RFC 9110.
    [[nodiscard]] std::string_view header(std::string_view name) const noexcept;
    [[nodiscard]] bool wantsKeepAlive() const noexcept;
};

}  // namespace hpserver::http
