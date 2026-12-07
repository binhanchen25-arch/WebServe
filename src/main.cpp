#include "webserve/server.h"
#include <csignal>
#include <iostream>
namespace {
volatile std::sig_atomic_t stopping = 0;
void stop(int) { stopping = 1; }
}
int main(int argc, char** argv) {
    if (argc == 2 && std::string(argv[1]) == "--help") {
        std::cout << "WebServe --bind IPv4 --port N --root DIR --threads N --timeout-ms N\n"
                     "         --lt --database --db-pool N --log FILE --max-connections N\n"
                     "Database credentials: WEBSERVE_DB_{HOST,PORT,USER,PASSWORD,NAME}\n";
        return 0;
    }
    std::signal(SIGPIPE, SIG_IGN); std::signal(SIGINT, stop); std::signal(SIGTERM, stop);
    try { webserve::Server server(webserve::Config::load(argc, argv)); server.run(stopping); }
    catch (const std::exception& error) { std::cerr << "webserve: " << error.what() << '\n'; return 1; }
}
