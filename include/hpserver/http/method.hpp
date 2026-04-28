#pragma once

#include <string_view>

namespace hpserver::http {

// We support the methods we actually care about. UNKNOWN catches the rest
// so callers can decide whether to 405 or 501. Adding more is trivial but
// pointless until something needs them.
enum class Method : unsigned char {
    Unknown = 0,
    Get,
    Head,
    Post,
    Put,
    Delete,
    Options,
    Patch,
};

// Match against a span of bytes (not null-terminated).
// Case-sensitive on purpose: HTTP/1.1 methods are upper-case by spec
// (RFC 9110 §9.1). Lowercase "get" is malformed, not lenient.
Method methodFromBytes(const char* data, std::size_t len) noexcept;

std::string_view methodName(Method m) noexcept;

}  // namespace hpserver::http
