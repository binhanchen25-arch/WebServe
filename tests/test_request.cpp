#include "test.h"
#include "webserve/request.h"
using namespace webserve;
TEST(parser_waits_for_fragmented_headers_and_body) {
    Buffer buffer; Request request;
    buffer.append("POST /login HTTP/1.1\r\nHost: localhost\r\nContent-Length: 5\r\n\r\nab");
    CHECK(Request::parse(buffer, request) == ParseResult::incomplete);
    buffer.append("cdeGET /health HTTP/1.1\r\nHost: localhost\r\n\r\n");
    CHECK(Request::parse(buffer, request) == ParseResult::complete); CHECK(request.body == "abcde");
    CHECK(Request::parse(buffer, request) == ParseResult::complete); CHECK(request.path == "/health");
    CHECK(buffer.size() == 0);
}
TEST(parser_rejects_ambiguous_and_unsafe_messages) {
    for (const std::string& raw: {
        "GET /%2e%2e/secret HTTP/1.1\r\nHost: x\r\n\r\n",
        "GET / HTTP/1.1\r\nHost: x\r\nContent-Length: 1\r\nContent-Length: 2\r\n\r\na",
        "GET / HTTP/1.1\r\nHost: x\r\nTransfer-Encoding: chunked\r\n\r\n",
        "GET /%00 HTTP/1.1\r\nHost: x\r\n\r\n", "GET / HTTP/1.1\r\n\r\n"}) {
        Buffer buffer; buffer.append(raw); Request request;
        CHECK(Request::parse(buffer, request) == ParseResult::invalid);
    }
}
TEST(parser_limits_and_form_decoding) {
    Buffer buffer; Request request;
    buffer.append("POST / HTTP/1.1\r\nHost: x\r\nContent-Length: 99999999999999999999\r\n\r\n");
    CHECK(Request::parse(buffer, request) == ParseResult::too_large);
    request.headers["content-type"] = "application/x-www-form-urlencoded";
    request.body = "username=a%2Bb&password=test+space%21";
    std::map<std::string,std::string> fields;
    CHECK(request.form(fields)); CHECK(fields["username"] == "a+b"); CHECK(fields["password"] == "test space!");
    request.body = "key=%"; CHECK(!request.form(fields));
}
