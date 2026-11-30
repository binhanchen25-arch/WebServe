#pragma once
#include <memory>
#include <string>
namespace webserve {
struct MappedFile {
    void* data = nullptr;
    size_t size = 0;
    ~MappedFile();
};
struct Response {
    int status = 200;
    bool keep_alive = false;
    std::string header, body;
    std::shared_ptr<MappedFile> file;
    size_t sent = 0;
    size_t size() const { return header.size() + (file ? file->size : body.size()); }
    static Response text(int status, const std::string& body, bool keep_alive = false,
                         const std::string& type = "text/plain; charset=utf-8");
    static Response resource(const std::string& root, const std::string& path, bool keep_alive);
    void finish(const std::string& type, size_t length);
};
}
