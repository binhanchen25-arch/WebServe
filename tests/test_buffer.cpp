#include "test.h"
#include "webserve/buffer.h"
TEST(buffer_preserves_unread_bytes) {
    webserve::Buffer buffer; buffer.append("abcdef"); buffer.consume(4); buffer.append("0123456789");
    CHECK(buffer.str() == "ef0123456789"); CHECK(buffer.size() == 12);
    buffer.consume(buffer.size()); CHECK(buffer.size() == 0);
    bool threw = false; try { buffer.consume(1); } catch (const std::out_of_range&) { threw = true; }
    CHECK(threw);
}
