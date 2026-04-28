#include "hpserver/http/parser.hpp"

#include <cctype>
#include <charconv>
#include <cstring>

namespace hpserver::http {

namespace {

// "token" per RFC 9110 §5.6.2: any visible ASCII except separators.
// We only check the cheap conditions; the parser itself rejects the rest
// implicitly by transitioning on specific delimiters.
constexpr bool isTokenChar(char c) noexcept {
    // No control chars, no space, no separator. Cheap test:
    // anything in printable range minus the 16 separator chars.
    if (c <= 0x20 || c == 0x7F) return false;
    switch (c) {
        case '(': case ')': case '<': case '>': case '@':
        case ',': case ';': case ':': case '\\': case '"':
        case '/': case '[': case ']': case '?': case '=':
        case '{': case '}':
            return false;
        default:
            return true;
    }
}

constexpr bool isVchar(char c) noexcept {
    // visible ASCII; HTTP allows obs-text too but we reject it for sanity.
    return c >= 0x20 && c < 0x7F;
}

// Parse a non-negative decimal Content-Length without allocating.
// Returns -1 on garbage. We deliberately don't accept leading '+', spaces,
// or trailing junk — that's invalid per RFC 9110.
long long parseContentLength(std::string_view s) noexcept {
    if (s.empty()) return -1;
    long long n = 0;
    for (char c : s) {
        if (c < '0' || c > '9') return -1;
        // overflow guard: 1e15 is comfortably below INT64_MAX, plenty.
        if (n > 1'000'000'000'000LL) return -1;
        n = n * 10 + (c - '0');
    }
    return n;
}

}  // namespace

void Parser::reset() noexcept {
    state_ = State::Start;
    pos_ = 0;
    token_begin_ = 0;
    request_line_bytes_ = 0;
    headers_bytes_ = 0;
    cur_header_name_ = {};
    body_remaining_ = 0;
    body_begin_ = 0;
    expect_body_ = false;
}

// The big one. Reads one byte, transitions, repeats.
//
// Style note: yes, this is a 200-line switch. I tried splitting each state
// into its own function — it was slower (no inlining across TUs reliably)
// and harder to read because the state transitions are the structure.
// A single switch is the right shape here.
ParseStatus Parser::feed(const char* data, std::size_t len,
                         Request& request, std::size_t& out_consumed) noexcept {
    out_consumed = 0;

    while (pos_ < len) {
        const char c = data[pos_];

        switch (state_) {

            // -------------------- request line --------------------

            case State::Start:
                // Tolerate leading CRLFs from sloppy clients (RFC 9112 §2.2 says
                // servers SHOULD; cheap to do).
                if (c == '\r' || c == '\n') { ++pos_; continue; }
                if (!isTokenChar(c)) return ParseStatus::Error;
                token_begin_ = pos_;
                state_ = State::Method;
                break;

            case State::Method:
                if (c == ' ') {
                    auto m = methodFromBytes(data + token_begin_, pos_ - token_begin_);
                    if (m == Method::Unknown) return ParseStatus::Error;
                    request.method = m;
                    state_ = State::AfterMethod;
                } else if (!isTokenChar(c)) {
                    return ParseStatus::Error;
                }
                break;

            case State::AfterMethod:
                if (c == ' ') break;            // tolerate multiple spaces
                if (!isVchar(c)) return ParseStatus::Error;
                token_begin_ = pos_;
                state_ = State::Uri;
                break;

            case State::Uri:
                if (c == ' ') {
                    request.target = std::string_view(data + token_begin_,
                                                      pos_ - token_begin_);
                    // split path / query
                    auto qpos = request.target.find('?');
                    if (qpos == std::string_view::npos) {
                        request.path = request.target;
                        request.query = {};
                    } else {
                        request.path = request.target.substr(0, qpos);
                        request.query = request.target.substr(qpos + 1);
                    }
                    state_ = State::AfterUri;
                } else if (!isVchar(c)) {
                    return ParseStatus::Error;
                }
                break;

            case State::AfterUri:
                if (c == ' ') break;
                if (c != 'H') return ParseStatus::Error;
                token_begin_ = pos_;
                state_ = State::Version;
                break;

            case State::Version:
                // We expect exactly "HTTP/X.Y" then \r. Cheaper to check at the
                // end than to verify each byte; if the client lies, we error out
                // when we hit \r.
                if (c == '\r') {
                    auto v = std::string_view(data + token_begin_, pos_ - token_begin_);
                    // "HTTP/1.1" — 8 chars, fixed shape.
                    if (v.size() != 8 || v.compare(0, 5, "HTTP/") != 0
                        || v[6] != '.'
                        || !std::isdigit(static_cast<unsigned char>(v[5]))
                        || !std::isdigit(static_cast<unsigned char>(v[7]))) {
                        return ParseStatus::Error;
                    }
                    request.http_major = static_cast<std::uint8_t>(v[5] - '0');
                    request.http_minor = static_cast<std::uint8_t>(v[7] - '0');
                    request_line_bytes_ = pos_ + 1;
                    if (request_line_bytes_ > limits_.max_request_line) {
                        return ParseStatus::TooLarge;
                    }
                    state_ = State::VersionLF;
                } else if (!isVchar(c)) {
                    return ParseStatus::Error;
                }
                break;

            case State::VersionLF:
                if (c != '\n') return ParseStatus::Error;
                state_ = State::HeaderStart;
                break;

            // -------------------- headers --------------------

            case State::HeaderStart:
                // Either start a new header, or this is the final empty line.
                if (c == '\r') {
                    state_ = State::HeadersEndLF;
                    break;
                }
                if (request.header_count >= kMaxHeaders) {
                    return ParseStatus::TooLarge;
                }
                if (!isTokenChar(c)) return ParseStatus::Error;
                token_begin_ = pos_;
                state_ = State::HeaderName;
                break;

            case State::HeaderName:
                if (c == ':') {
                    cur_header_name_ = std::string_view(data + token_begin_,
                                                       pos_ - token_begin_);
                    state_ = State::HeaderColon;
                } else if (!isTokenChar(c)) {
                    return ParseStatus::Error;
                }
                break;

            case State::HeaderColon:
                // Skip optional whitespace between ':' and value (OWS).
                if (c == ' ' || c == '\t') break;
                if (c == '\r') {
                    // empty header value — legal per spec
                    request.headers[request.header_count++] =
                        Header{cur_header_name_, std::string_view{}};
                    state_ = State::HeaderLF;
                    break;
                }
                if (!isVchar(c)) return ParseStatus::Error;
                token_begin_ = pos_;
                state_ = State::HeaderValue;
                break;

            case State::HeaderValue:
                if (c == '\r') {
                    // RFC 9110 §5.5: trim trailing OWS. Leading OWS already skipped.
                    std::size_t end = pos_;
                    while (end > token_begin_
                           && (data[end - 1] == ' ' || data[end - 1] == '\t')) {
                        --end;
                    }
                    request.headers[request.header_count++] = Header{
                        cur_header_name_,
                        std::string_view(data + token_begin_, end - token_begin_),
                    };
                    state_ = State::HeaderLF;
                } else if (!isVchar(c) && c != '\t' && c != ' ') {
                    return ParseStatus::Error;
                }
                break;

            case State::HeaderLF:
                if (c != '\n') return ParseStatus::Error;
                headers_bytes_ = pos_ + 1 - request_line_bytes_;
                if (headers_bytes_ > limits_.max_headers_bytes) {
                    return ParseStatus::TooLarge;
                }
                state_ = State::HeaderStart;
                break;

            case State::HeadersEndLF:
                if (c != '\n') return ParseStatus::Error;

                // headers complete — figure out body
                {
                    auto te = request.header("Transfer-Encoding");
                    if (!te.empty()) {
                        // chunked encoding not implemented yet.
                        // TODO: handle "chunked" — see JOURNAL day 4.
                        return ParseStatus::Error;
                    }
                    auto cl = request.header("Content-Length");
                    if (cl.empty()) {
                        body_remaining_ = 0;
                    } else {
                        long long n = parseContentLength(cl);
                        if (n < 0) return ParseStatus::Error;
                        if (static_cast<std::size_t>(n) > limits_.max_body_bytes) {
                            return ParseStatus::TooLarge;
                        }
                        body_remaining_ = static_cast<std::size_t>(n);
                    }
                }

                ++pos_;  // consume the final \n before checking for body
                if (body_remaining_ == 0) {
                    state_ = State::Done;
                    out_consumed = pos_;
                    return ParseStatus::Done;
                }
                body_begin_ = pos_;
                state_ = State::Body;
                continue;  // skip the ++pos_ at the end of the loop

            // -------------------- body --------------------

            case State::Body: {
                std::size_t available = len - pos_;
                std::size_t take = available < body_remaining_
                                       ? available : body_remaining_;
                pos_ += take;
                body_remaining_ -= take;
                if (body_remaining_ == 0) {
                    request.body = std::string_view(data + body_begin_,
                                                    pos_ - body_begin_);
                    state_ = State::Done;
                    out_consumed = pos_;
                    return ParseStatus::Done;
                }
                // need more bytes; out_consumed stays 0 because we haven't
                // finished a request yet.
                return ParseStatus::NeedMore;
            }

            case State::Done:
                // Shouldn't be feeding more after Done — caller should reset()
                // first. Treat as programmer error gracefully.
                out_consumed = pos_;
                return ParseStatus::Done;
        }

        ++pos_;
    }

    return ParseStatus::NeedMore;
}

}  // namespace hpserver::http
