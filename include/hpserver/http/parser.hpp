#pragma once

#include <cstddef>
#include <cstdint>

#include "hpserver/http/request.hpp"

namespace hpserver::http {

// Status codes returned by Parser::feed().
//
// We don't use exceptions: this is the hot path and exceptions
// kill latency predictability. Caller branches on the enum.
enum class ParseStatus : std::uint8_t {
    Done,       // request fully parsed, out_consumed bytes used
    NeedMore,   // valid so far, send more data
    Error,      // malformed; close the connection
    TooLarge,   // exceeded our limits (URI/headers/body)
};

// Configurable limits. Defaults are conservative.
// Tune them per deployment, not in code.
struct ParserLimits {
    std::size_t max_request_line  = 8 * 1024;     // method + URI + version
    std::size_t max_headers_bytes = 16 * 1024;
    std::size_t max_body_bytes    = 1 * 1024 * 1024;
};

// Single-shot parser: build one, feed bytes until it returns
// Done/Error/TooLarge, then drop it. Reusing across requests on a
// keep-alive connection means calling reset().
//
// The buffer passed to feed() must remain valid as long as the
// produced Request is in use — Request stores string_views into it.
class Parser {
public:
    Parser() = default;
    explicit Parser(ParserLimits limits) : limits_(limits) {}

    // Feed a contiguous buffer. On Done, request is filled and
    // out_consumed tells you how many bytes belong to the request
    // (the rest is pipeline traffic for the next parse).
    ParseStatus feed(const char* data, std::size_t len,
                     Request& request, std::size_t& out_consumed) noexcept;

    void reset() noexcept;

    // Exposed for tests and future debug logging.
    [[nodiscard]] std::uint8_t state() const noexcept {
        return static_cast<std::uint8_t>(state_);
    }

private:
    enum class State : std::uint8_t {
        Start,
        Method,
        AfterMethod,        // skipping spaces between method and URI
        Uri,
        AfterUri,           // skipping spaces between URI and version
        Version,
        VersionLF,          // saw \r after version, expect \n
        HeaderStart,        // either header name, or final \r\n
        HeaderName,
        HeaderColon,        // skipping OWS after ':'
        HeaderValue,
        HeaderLF,           // saw \r after header value
        HeadersEndLF,       // saw final \r, expect final \n
        Body,
        Done,
    };

    State        state_         = State::Start;
    std::size_t  pos_           = 0;       // absolute offset since first feed()

    // offsets remembered while we're inside a token
    std::size_t  token_begin_   = 0;
    std::size_t  request_line_bytes_ = 0;
    std::size_t  headers_bytes_      = 0;

    // current header being assembled
    std::string_view cur_header_name_;

    // body bookkeeping (only Content-Length supported for now,
    // chunked encoding is a TODO — see JOURNAL).
    std::size_t  body_remaining_ = 0;
    std::size_t  body_begin_     = 0;
    bool         expect_body_    = false;

    ParserLimits limits_{};
};

}  // namespace hpserver::http
