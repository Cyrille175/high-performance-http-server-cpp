#include <gtest/gtest.h>

#include <string>
#include <string_view>

#include "hpserver/http/parser.hpp"

using hpserver::http::Method;
using hpserver::http::Parser;
using hpserver::http::ParserLimits;
using hpserver::http::ParseStatus;
using hpserver::http::Request;

namespace {

// Tiny helper so each test stays readable. Parses in one shot.
ParseStatus parseAll(std::string_view raw, Request& req, std::size_t& consumed,
                     ParserLimits limits = {}) {
    Parser p(limits);
    return p.feed(raw.data(), raw.size(), req, consumed);
}

}  // namespace

// ---- happy paths --------------------------------------------------------

TEST(Parser, MinimalGet) {
    Request req;
    std::size_t consumed = 0;
    auto status = parseAll("GET / HTTP/1.1\r\n\r\n", req, consumed);

    ASSERT_EQ(status, ParseStatus::Done);
    EXPECT_EQ(req.method, Method::Get);
    EXPECT_EQ(req.target, "/");
    EXPECT_EQ(req.path, "/");
    EXPECT_EQ(req.query, "");
    EXPECT_EQ(req.http_major, 1);
    EXPECT_EQ(req.http_minor, 1);
    EXPECT_EQ(req.header_count, 0u);
    EXPECT_EQ(consumed, 18u);
}

TEST(Parser, GetWithHeaders) {
    constexpr std::string_view raw =
        "GET /index.html HTTP/1.1\r\n"
        "Host: example.com\r\n"
        "User-Agent: curl/8.1\r\n"
        "Accept: */*\r\n"
        "\r\n";

    Request req;
    std::size_t consumed = 0;
    ASSERT_EQ(parseAll(raw, req, consumed), ParseStatus::Done);
    EXPECT_EQ(req.header_count, 3u);
    EXPECT_EQ(req.header("host"),       "example.com");      // case-insensitive
    EXPECT_EQ(req.header("User-Agent"), "curl/8.1");
    EXPECT_EQ(req.header("ACCEPT"),     "*/*");
    EXPECT_TRUE(req.wantsKeepAlive());
}

TEST(Parser, QueryStringSplit) {
    Request req;
    std::size_t c = 0;
    ASSERT_EQ(parseAll("GET /search?q=hello&n=10 HTTP/1.1\r\n\r\n", req, c),
              ParseStatus::Done);
    EXPECT_EQ(req.path,  "/search");
    EXPECT_EQ(req.query, "q=hello&n=10");
}

TEST(Parser, PostWithBody) {
    constexpr std::string_view raw =
        "POST /submit HTTP/1.1\r\n"
        "Host: x\r\n"
        "Content-Length: 11\r\n"
        "\r\n"
        "hello=world";

    Request req;
    std::size_t c = 0;
    ASSERT_EQ(parseAll(raw, req, c), ParseStatus::Done);
    EXPECT_EQ(req.method, Method::Post);
    EXPECT_EQ(req.body, "hello=world");
    EXPECT_EQ(c, raw.size());
}

TEST(Parser, ConnectionCloseDisablesKeepAlive) {
    Request req;
    std::size_t c = 0;
    parseAll("GET / HTTP/1.1\r\nConnection: close\r\n\r\n", req, c);
    EXPECT_FALSE(req.wantsKeepAlive());
}

TEST(Parser, Http10DefaultsToClose) {
    Request req;
    std::size_t c = 0;
    parseAll("GET / HTTP/1.0\r\n\r\n", req, c);
    EXPECT_FALSE(req.wantsKeepAlive());
}

// ---- incremental feeding (mimics non-blocking I/O) ---------------------

TEST(Parser, ByteByByteFeedingWorks) {
    constexpr std::string_view raw =
        "GET /a HTTP/1.1\r\nHost: h\r\n\r\n";

    Parser p;
    Request req;
    std::size_t consumed = 0;

    for (std::size_t i = 0; i < raw.size() - 1; ++i) {
        auto status = p.feed(raw.data(), i + 1, req, consumed);
        EXPECT_EQ(status, ParseStatus::NeedMore) << "stopped at byte " << i;
    }
    auto status = p.feed(raw.data(), raw.size(), req, consumed);
    EXPECT_EQ(status, ParseStatus::Done);
    EXPECT_EQ(req.target, "/a");
    EXPECT_EQ(consumed, raw.size());
}

// ---- malformed / hostile ----------------------------------------------

TEST(Parser, RejectsLowercaseMethod) {
    Request req;
    std::size_t c = 0;
    EXPECT_EQ(parseAll("get / HTTP/1.1\r\n\r\n", req, c), ParseStatus::Error);
}

TEST(Parser, RejectsBogusVersion) {
    Request req;
    std::size_t c = 0;
    EXPECT_EQ(parseAll("GET / HTTP/9.x\r\n\r\n", req, c), ParseStatus::Error);
}

TEST(Parser, RejectsMissingColonInHeader) {
    Request req;
    std::size_t c = 0;
    EXPECT_EQ(parseAll("GET / HTTP/1.1\r\nHost example.com\r\n\r\n", req, c),
              ParseStatus::Error);
}

TEST(Parser, RejectsControlCharInUri) {
    std::string raw = "GET /a\x01b HTTP/1.1\r\n\r\n";
    Request req;
    std::size_t c = 0;
    EXPECT_EQ(parseAll(raw, req, c), ParseStatus::Error);
}

TEST(Parser, RejectsNegativeContentLength) {
    Request req;
    std::size_t c = 0;
    EXPECT_EQ(parseAll(
        "POST /x HTTP/1.1\r\nContent-Length: -5\r\n\r\nhello", req, c),
        ParseStatus::Error);
}

TEST(Parser, RejectsChunkedForNow) {
    // chunked is a TODO. Until then we explicitly reject so we don't smuggle.
    Request req;
    std::size_t c = 0;
    EXPECT_EQ(parseAll(
        "POST /x HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n0\r\n\r\n",
        req, c),
        ParseStatus::Error);
}

// ---- limits ------------------------------------------------------------

TEST(Parser, RejectsTooLongRequestLine) {
    ParserLimits limits;
    limits.max_request_line = 32;

    std::string raw = "GET /";
    raw.append(100, 'a');  // 100-char URI overshoots limit
    raw += " HTTP/1.1\r\n\r\n";

    Request req;
    std::size_t c = 0;
    EXPECT_EQ(parseAll(raw, req, c, limits), ParseStatus::TooLarge);
}

TEST(Parser, RejectsTooManyHeaders) {
    std::string raw = "GET / HTTP/1.1\r\n";
    for (int i = 0; i < 64; ++i) {
        raw += "X-H" + std::to_string(i) + ": v\r\n";
    }
    raw += "\r\n";

    Request req;
    std::size_t c = 0;
    EXPECT_EQ(parseAll(raw, req, c), ParseStatus::TooLarge);
}

TEST(Parser, RejectsBodyOverLimit) {
    ParserLimits limits;
    limits.max_body_bytes = 4;

    Request req;
    std::size_t c = 0;
    EXPECT_EQ(parseAll(
        "POST /x HTTP/1.1\r\nContent-Length: 9999\r\n\r\n", req, c, limits),
        ParseStatus::TooLarge);
}

// ---- pipelining --------------------------------------------------------

TEST(Parser, ConsumedReportsExactRequestSize) {
    // Two pipelined requests in one buffer; first parse returns Done with
    // consumed = size of first request, leaving the rest for the next parse.
    std::string raw =
        "GET /a HTTP/1.1\r\n\r\n"
        "GET /b HTTP/1.1\r\n\r\n";

    Parser p;
    Request req1;
    std::size_t c1 = 0;
    ASSERT_EQ(p.feed(raw.data(), raw.size(), req1, c1), ParseStatus::Done);
    EXPECT_EQ(req1.target, "/a");
    EXPECT_LT(c1, raw.size());

    p.reset();
    Request req2;
    std::size_t c2 = 0;
    ASSERT_EQ(p.feed(raw.data() + c1, raw.size() - c1, req2, c2),
              ParseStatus::Done);
    EXPECT_EQ(req2.target, "/b");
}
