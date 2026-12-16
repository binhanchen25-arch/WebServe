#include "test.h"
#include "webserve/thread_pool.h"
#include <atomic>
#include <future>
TEST(thread_pool_drains_and_contains_task_exceptions) {
    std::atomic<int> count{0}; webserve::ThreadPool pool(3, 1000);
    CHECK(pool.submit([] { throw std::runtime_error("expected"); }));
    for (int i = 0; i < 200; ++i) CHECK(pool.submit([&] { ++count; }));
    pool.stop(); CHECK(count == 200); CHECK(!pool.submit([] {}));
}
TEST(thread_pool_rejects_overflow) {
    webserve::ThreadPool pool(1, 1); std::promise<void> entered, release;
    auto released = release.get_future().share();
    CHECK(pool.submit([&] { entered.set_value(); released.wait(); })); entered.get_future().wait();
    bool accepted = pool.submit([] {}), overflow = pool.submit([] {});
    release.set_value(); pool.stop(); CHECK(accepted); CHECK(!overflow);
}
