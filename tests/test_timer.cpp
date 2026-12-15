#include "test.h"
#include "webserve/timer.h"
TEST(timer_renewal_cancellation_and_first_entry) {
    webserve::Timer timer; timer.touch(1, -1); CHECK(timer.expired().size() == 1);
    timer.touch(2, -1); timer.touch(2, 60000); CHECK(timer.expired().empty());
    timer.touch(3, -1); timer.erase(3); CHECK(timer.expired().empty()); CHECK(timer.size() == 1);
    for (int i = 0; i < 10000; ++i) timer.touch(2, 60000);
    timer.touch(2, -1); auto expired = timer.expired(); CHECK(expired.size() == 1); CHECK(expired[0] == 2);
}
