#pragma once
#include "webserve/config.h"
#include "webserve/database.h"
#include "webserve/epoller.h"
#include "webserve/logger.h"
#include "webserve/request.h"
#include "webserve/response.h"
#include "webserve/thread_pool.h"
#include "webserve/timer.h"
#include <atomic>
#include <csignal>
#include <deque>
#include <map>
#include <memory>
#include <mutex>
namespace webserve {
class Server {
    struct Client { int fd; Buffer input; Response output; bool busy = false, writing = false; };
    struct Completion { uint64_t id; Response response; };
    Config config_;
    Logger logger_;
    std::unique_ptr<Database> database_;
    ThreadPool pool_;
    Epoller epoller_;
    Timer timer_;
    int listener_ = -1, notify_ = -1;
    uint64_t next_id_ = 3;
    std::map<uint64_t, Client> clients_;
    std::mutex completed_mutex_;
    std::deque<Completion> completed_;
    void accept_clients();
    void read_client(uint64_t id);
    void write_client(uint64_t id);
    void process(uint64_t id);
    void complete();
    void close_client(uint64_t id);
    void watch(uint64_t id, uint32_t events);
    Response handle(const Request& request);
public:
    explicit Server(Config config);
    ~Server();
    void run(const volatile std::sig_atomic_t& stop);
};
}
