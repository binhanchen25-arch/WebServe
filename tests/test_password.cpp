#include "test.h"
#include "webserve/password.h"
TEST(password_salts_and_verification) {
    auto first = webserve::hash_password("a password"), second = webserve::hash_password("a password");
    CHECK(first != second); CHECK(webserve::verify_password("a password", first));
    CHECK(!webserve::verify_password("wrong", first)); CHECK(!webserve::verify_password("a password", "invalid"));
}
