#include "hpserver/http/method.hpp"

#include <cstring>

namespace hpserver::http {

// Hand-rolled because std::unordered_map for 8 entries is silly,
// and we'd need a string_view key with custom hash anyway.
//
// Branch order matches expected frequency: GET dominates real traffic,
// POST is second. The rest is alphabetical-ish.
Method methodFromBytes(const char* data, std::size_t len) noexcept {
    if (len == 3) {
        if (std::memcmp(data, "GET", 3) == 0) return Method::Get;
        if (std::memcmp(data, "PUT", 3) == 0) return Method::Put;
    } else if (len == 4) {
        if (std::memcmp(data, "POST", 4) == 0) return Method::Post;
        if (std::memcmp(data, "HEAD", 4) == 0) return Method::Head;
    } else if (len == 5) {
        if (std::memcmp(data, "PATCH", 5) == 0) return Method::Patch;
    } else if (len == 6) {
        if (std::memcmp(data, "DELETE", 6) == 0) return Method::Delete;
    } else if (len == 7) {
        if (std::memcmp(data, "OPTIONS", 7) == 0) return Method::Options;
    }
    return Method::Unknown;
}

std::string_view methodName(Method m) noexcept {
    switch (m) {
        case Method::Get:     return "GET";
        case Method::Head:    return "HEAD";
        case Method::Post:    return "POST";
        case Method::Put:     return "PUT";
        case Method::Delete:  return "DELETE";
        case Method::Options: return "OPTIONS";
        case Method::Patch:   return "PATCH";
        case Method::Unknown:
        default:              return "UNKNOWN";
    }
}

}  // namespace hpserver::http
