#include "webserve/server.h"
#include <arpa/inet.h>
#include <cerrno>
#include <csignal>
#include <stdexcept>
#include <sys/eventfd.h>
#include <sys/socket.h>
#include <sys/uio.h>
#include <unistd.h>
namespace webserve {
Server::Server(Config config): config_(std::move(config)), logger_(config_.log),
    database_(config_.database ? new Database(config_) : nullptr), pool_(config_.threads) {
    try {
        notify_ = eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);
        listener_ = socket(AF_INET, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
        if (notify_ < 0 || listener_ < 0) throw std::runtime_error("cannot create server descriptors");
        int reuse = 1; setsockopt(listener_, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof reuse);
        sockaddr_in address{}; address.sin_family = AF_INET; address.sin_port = htons(config_.port);
        if (inet_pton(AF_INET, config_.bind.c_str(), &address.sin_addr) != 1)
            throw std::runtime_error("--bind must be an IPv4 address");
        if (bind(listener_, reinterpret_cast<sockaddr*>(&address), sizeof address) < 0 || listen(listener_, 512) < 0)
            throw std::runtime_error("cannot bind/listen on " + config_.bind + ":" + std::to_string(config_.port));
        epoller_.add(listener_, EPOLLIN | (config_.edge ? EPOLLET : 0), 1);
        epoller_.add(notify_, EPOLLIN, 2);
    } catch (...) {
        if (listener_ >= 0) close(listener_);
        if (notify_ >= 0) close(notify_);
        throw;
    }
}
Server::~Server() {
    pool_.stop(); // Workers may still post completions; preserve notify_ and database_ until joined.
    for (auto& pair: clients_) close(pair.second.fd);
    if (listener_ >= 0) close(listener_);
    if (notify_ >= 0) close(notify_);
}
void Server::watch(uint64_t id, uint32_t events) {
    epoller_.modify(clients_.at(id).fd, events | EPOLLRDHUP | EPOLLONESHOT |
        (config_.edge ? EPOLLET : 0), id);
}
void Server::close_client(uint64_t id) {
    auto found = clients_.find(id); if (found == clients_.end()) return;
    epoller_.remove(found->second.fd); close(found->second.fd); clients_.erase(found); timer_.erase(id);
}
void Server::accept_clients() {
    for (;;) {
        int fd = accept4(listener_, nullptr, nullptr, SOCK_NONBLOCK | SOCK_CLOEXEC);
        if (fd < 0) {
            if (errno == EINTR) continue;
            if (errno != EAGAIN && errno != EWOULDBLOCK) logger_.write("accept failed errno=" + std::to_string(errno));
            break;
        }
        if (clients_.size() >= static_cast<size_t>(config_.max_connections)) { close(fd); continue; }
        uint64_t id = next_id_++;
        Client client; client.fd = fd; clients_.emplace(id, std::move(client));
        epoller_.add(fd, EPOLLIN | EPOLLRDHUP | EPOLLONESHOT | (config_.edge ? EPOLLET : 0), id);
        timer_.touch(id, config_.timeout_ms);
    }
}
void Server::process(uint64_t id) {
    auto& client = clients_.at(id); Request request;
    ParseResult result = Request::parse(client.input, request);
    if (result == ParseResult::incomplete) { watch(id, EPOLLIN); return; }
    if (result != ParseResult::complete) {
        client.output = Response::text(result == ParseResult::too_large ? 413 : 400, "Invalid request\n");
        client.writing = true; watch(id, EPOLLOUT); return;
    }
    client.busy = true;
    if (!pool_.submit([this, id, request] {
        Response response;
        try { response = handle(request); }
        catch (...) { response = Response::text(500, "Request failed\n"); }
        {
            std::lock_guard<std::mutex> lock(completed_mutex_);
            completed_.push_back({id, std::move(response)});
        }
        uint64_t value = 1;
        while (::write(notify_, &value, sizeof value) < 0 && errno == EINTR) {}
    })) {
        client.busy = false; client.writing = true;
        client.output = Response::text(503, "Worker queue full\n"); watch(id, EPOLLOUT);
    }
}
void Server::read_client(uint64_t id) {
    auto& client = clients_.at(id); char buffer[16384];
    for (;;) {
        ssize_t count = recv(client.fd, buffer, sizeof buffer, 0);
        if (count > 0) {
            client.input.append(buffer, count); timer_.touch(id, config_.timeout_ms);
            if (client.input.size() > 262144) {
                client.output = Response::text(413, "Request buffer limit exceeded\n");
                client.writing = true; watch(id, EPOLLOUT); return;
            }
            if (!config_.edge) break;
        } else if (count == 0) { close_client(id); return; }
        else if (errno == EINTR) continue;
        else if (errno == EAGAIN || errno == EWOULDBLOCK) break;
        else { close_client(id); return; }
    }
    process(id);
}
void Server::write_client(uint64_t id) {
    auto& client = clients_.at(id); auto& response = client.output;
    while (response.sent < response.size()) {
        iovec vectors[2]{}; int count = 0; size_t offset = response.sent;
        if (offset < response.header.size()) {
            vectors[count++] = {const_cast<char*>(response.header.data()) + offset, response.header.size() - offset};
            offset = 0;
        } else offset -= response.header.size();
        size_t body_size = response.file ? response.file->size : response.body.size();
        if (offset < body_size) {
            const char* body = response.file ? static_cast<const char*>(response.file->data) : response.body.data();
            vectors[count++] = {const_cast<char*>(body) + offset, body_size - offset};
        }
        ssize_t written = writev(client.fd, vectors, count);
        if (written > 0) { response.sent += written; timer_.touch(id, config_.timeout_ms); }
        else if (written < 0 && errno == EINTR) continue;
        else if (written < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) { watch(id, EPOLLOUT); return; }
        else { close_client(id); return; }
    }
    logger_.write("response status=" + std::to_string(response.status) + " bytes=" + std::to_string(response.sent));
    if (!response.keep_alive) { close_client(id); return; }
    client.output = Response{}; client.writing = false; process(id);
}
void Server::complete() {
    uint64_t value;
    while (::read(notify_, &value, sizeof value) < 0 && errno == EINTR) {}
    std::deque<Completion> results;
    { std::lock_guard<std::mutex> lock(completed_mutex_); results.swap(completed_); }
    for (auto& result: results) {
        auto found = clients_.find(result.id);
        if (found == clients_.end()) continue; // Timed out; tokens are never reused.
        found->second.output = std::move(result.response); found->second.busy = false;
        found->second.writing = true; watch(result.id, EPOLLOUT);
    }
}
Response Server::handle(const Request& request) {
    if (request.method == "GET") {
        if (request.path == "/health") return Response::text(200, "{\"status\":\"ok\"}\n", request.keep_alive, "application/json");
        std::string path = request.path;
        if (path == "/") path = "/index.html";
        if (path == "/login" || path == "/register") path += ".html";
        return Response::resource(config_.root, path, request.keep_alive);
    }
    if (request.method != "POST") return Response::text(405, "Method not allowed\n", request.keep_alive);
    if (request.path != "/login" && request.path != "/register") return Response::text(404, "Not found\n", request.keep_alive);
    if (!database_) return Response::text(503, "Database is disabled\n", request.keep_alive);
    std::map<std::string,std::string> fields;
    if (!request.form(fields) || !fields.count("username") || !fields.count("password"))
        return Response::text(400, "Invalid form\n", request.keep_alive);
    auto result = database_->authenticate(fields["username"], fields["password"], request.path == "/register");
    switch (result) {
    case AuthResult::success: return Response::text(request.path == "/register" ? 201 : 200, "Success\n", request.keep_alive);
    case AuthResult::invalid: return Response::text(401, "Invalid credentials (password must be 8-128 bytes)\n", request.keep_alive);
    case AuthResult::conflict: return Response::text(409, "Username already exists\n", request.keep_alive);
    default: return Response::text(503, "Database unavailable\n", request.keep_alive);
    }
}
void Server::run(const volatile std::sig_atomic_t& stop) {
    logger_.write("listening on " + config_.bind + ":" + std::to_string(config_.port));
    while (!stop) {
        int count = epoller_.wait(50);
        for (int i = 0; i < count; ++i) {
            const auto event = epoller_.event(i); uint64_t id = event.data.u64;
            if (id == 1) accept_clients();
            else if (id == 2) complete();
            else if (clients_.count(id)) {
                if (event.events & (EPOLLERR | EPOLLHUP | EPOLLRDHUP)) close_client(id);
                else if (event.events & EPOLLIN) read_client(id);
                else if (event.events & EPOLLOUT) write_client(id);
            }
        }
        for (auto id: timer_.expired()) close_client(id);
    }
    logger_.write("shutdown requested");
}
}
