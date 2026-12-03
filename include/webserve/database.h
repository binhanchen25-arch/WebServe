#pragma once
#include "webserve/config.h"
#include <condition_variable>
#include <memory>
#include <mutex>
#include <string>
#include <vector>
#include <mysql.h>
namespace webserve {
enum class AuthResult { success, invalid, conflict, unavailable };
class Database {
    struct Deleter { void operator()(MYSQL* connection) const { if (connection) mysql_close(connection); } };
    using Connection = std::unique_ptr<MYSQL, Deleter>;
    std::mutex mutex_;
    std::condition_variable ready_;
    std::vector<Connection> available_;
    Connection acquire();
    void release(Connection connection);
public:
    explicit Database(const Config& config);
    ~Database();
    AuthResult authenticate(const std::string& user, const std::string& password, bool registration);
};
}
