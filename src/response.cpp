#include "webserve/response.h"
#include <cerrno>
#include <fcntl.h>
#include <map>
#include <sstream>
#include <vector>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
namespace webserve {
MappedFile::~MappedFile() { if (data && size) munmap(data, size); }
void Response::finish(const std::string& type, size_t length) {
    static const std::map<int, std::string> reasons{{200,"OK"},{201,"Created"},{400,"Bad Request"},
        {401,"Unauthorized"},{403,"Forbidden"},{404,"Not Found"},{405,"Method Not Allowed"},
        {409,"Conflict"},{413,"Payload Too Large"},{500,"Internal Server Error"},{503,"Service Unavailable"}};
    header = "HTTP/1.1 " + std::to_string(status) + " " + reasons.at(status) + "\r\n";
    header += "Content-Type: " + type + "\r\nContent-Length: " + std::to_string(length);
    header += "\r\nConnection: " + std::string(keep_alive ? "keep-alive" : "close");
    header += "\r\nX-Content-Type-Options: nosniff\r\n";
    if (status == 405) header += "Allow: GET, POST\r\n";
    header += "\r\n";
}
Response Response::text(int status, const std::string& body, bool keep_alive, const std::string& type) {
    Response response; response.status = status; response.body = body; response.keep_alive = keep_alive;
    response.finish(type, body.size()); return response;
}
Response Response::resource(const std::string& root, const std::string& path, bool keep_alive) {
    // Walk beneath the root with openat/O_NOFOLLOW: do not follow user-controlled symlinks.
    int fd = open(root.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (fd < 0) return text(500, "Resource root unavailable\n", false);
    std::istringstream stream(path); std::string item; std::vector<std::string> parts;
    while (std::getline(stream, item, '/')) {
        if (item == "..") { close(fd); return text(403, "Forbidden\n", keep_alive); }
        if (!item.empty() && item != ".") parts.push_back(item);
    }
    if (parts.empty()) parts.push_back("index.html");
    for (size_t i = 0; i < parts.size(); ++i) {
        int flags = O_RDONLY | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK;
        if (i + 1 < parts.size()) flags |= O_DIRECTORY;
        int next = openat(fd, parts[i].c_str(), flags); int error = errno; close(fd); fd = next;
        if (fd < 0) return text(error == EACCES || error == ELOOP ? 403 : 404, "Resource unavailable\n", keep_alive);
    }
    struct stat info{};
    if (fstat(fd, &info) < 0 || !S_ISREG(info.st_mode)) { close(fd); return text(404, "Not found\n", keep_alive); }
    Response response; response.keep_alive = keep_alive;
    response.file = std::make_shared<MappedFile>(); response.file->size = static_cast<size_t>(info.st_size);
    if (info.st_size) {
        response.file->data = mmap(nullptr, info.st_size, PROT_READ, MAP_PRIVATE, fd, 0);
        if (response.file->data == MAP_FAILED) {
            response.file->data = nullptr; close(fd); return text(500, "Cannot map file\n");
        }
    }
    close(fd);
    static const std::map<std::string,std::string> types{{"html","text/html; charset=utf-8"},
        {"css","text/css; charset=utf-8"},{"js","text/javascript; charset=utf-8"},{"json","application/json"},
        {"png","image/png"},{"jpg","image/jpeg"},{"svg","image/svg+xml"},{"txt","text/plain; charset=utf-8"},
        {"mp4","video/mp4"},{"ico","image/x-icon"}};
    std::string name = parts.back(); auto dot = name.find_last_of('.');
    auto type = types.find(dot == std::string::npos ? "" : name.substr(dot + 1));
    response.finish(type == types.end() ? "application/octet-stream" : type->second, response.file->size);
    return response;
}
}
