#include "webserve/database.h"
#include "webserve/password.h"
#include <chrono>
#include <cstring>
#include <stdexcept>
namespace webserve {
namespace {
struct StatementDeleter { void operator()(MYSQL_STMT* statement) const { if (statement) mysql_stmt_close(statement); } };
using Statement = std::unique_ptr<MYSQL_STMT, StatementDeleter>;
struct ThreadContext { ThreadContext() { mysql_thread_init(); } ~ThreadContext() { mysql_thread_end(); } };
MYSQL_BIND input(const std::string& text, unsigned long& length) {
    MYSQL_BIND result{}; length = text.size(); result.buffer_type = MYSQL_TYPE_STRING;
    result.buffer = const_cast<char*>(text.data()); result.buffer_length = length; result.length = &length;
    return result;
}
}
Database::Database(const Config& config) {
    if (mysql_library_init(0, nullptr, nullptr)) throw std::runtime_error("mysql library init failed");
    try {
        for (int i = 0; i < config.db_pool; ++i) {
            Connection connection(mysql_init(nullptr));
            if (!connection) throw std::runtime_error("mysql init failed");
            unsigned int timeout = 3;
            mysql_options(connection.get(), MYSQL_OPT_CONNECT_TIMEOUT, &timeout);
            mysql_options(connection.get(), MYSQL_OPT_READ_TIMEOUT, &timeout);
            mysql_options(connection.get(), MYSQL_OPT_WRITE_TIMEOUT, &timeout);
            if (!mysql_real_connect(connection.get(), config.db_host.c_str(), config.db_user.c_str(),
                config.db_password.c_str(), config.db_name.c_str(), config.db_port, nullptr, 0))
                throw std::runtime_error("database connection failed: " + std::string(mysql_error(connection.get())));
            mysql_set_character_set(connection.get(), "utf8mb4"); available_.push_back(std::move(connection));
        }
    } catch (...) { available_.clear(); mysql_library_end(); throw; }
}
Database::~Database() { available_.clear(); mysql_library_end(); }
Database::Connection Database::acquire() {
    std::unique_lock<std::mutex> lock(mutex_);
    if (!ready_.wait_for(lock, std::chrono::seconds(2), [this] { return !available_.empty(); })) return {};
    Connection connection = std::move(available_.back()); available_.pop_back(); return connection;
}
void Database::release(Connection connection) {
    { std::lock_guard<std::mutex> lock(mutex_); available_.push_back(std::move(connection)); }
    ready_.notify_one();
}
AuthResult Database::authenticate(const std::string& user, const std::string& password, bool registration) {
    if (user.empty() || user.size() > 64 || password.size() < 8 || password.size() > 128) return AuthResult::invalid;
    ThreadContext context;
    Connection connection = acquire(); if (!connection) return AuthResult::unavailable;
    // Return the connection on every exit, including exceptions.
    struct Return {
        Database* pool; Connection& connection;
        ~Return() { pool->release(std::move(connection)); }
    } guard{this, connection};
    if (mysql_ping(connection.get())) return AuthResult::unavailable;
    Statement statement(mysql_stmt_init(connection.get()));
    if (!statement) return AuthResult::unavailable;
    std::string query = registration ? "INSERT INTO users(username,password_hash) VALUES(?,?)" :
                                      "SELECT password_hash FROM users WHERE username=?";
    if (mysql_stmt_prepare(statement.get(), query.data(), query.size())) return AuthResult::unavailable;
    unsigned long user_length = 0, hash_length = 0;
    std::string hash = registration ? hash_password(password) : "";
    MYSQL_BIND parameters[2] = {input(user, user_length), input(hash, hash_length)};
    if (mysql_stmt_bind_param(statement.get(), parameters) || mysql_stmt_execute(statement.get()))
        return mysql_stmt_errno(statement.get()) == 1062 ? AuthResult::conflict : AuthResult::unavailable;
    if (registration) return AuthResult::success;
    char value[256]{}; unsigned long length = 0; my_bool is_null = 0, error = 0;
    MYSQL_BIND result{}; result.buffer_type = MYSQL_TYPE_STRING; result.buffer = value;
    result.buffer_length = sizeof value; result.length = &length; result.is_null = &is_null; result.error = &error;
    if (mysql_stmt_bind_result(statement.get(), &result) || mysql_stmt_store_result(statement.get())) return AuthResult::unavailable;
    int fetched = mysql_stmt_fetch(statement.get());
    if (fetched == MYSQL_NO_DATA) return AuthResult::invalid;
    if (fetched != 0 || is_null || error || length > sizeof value) return AuthResult::unavailable;
    return verify_password(password, std::string(value, length)) ? AuthResult::success : AuthResult::invalid;
}
}
