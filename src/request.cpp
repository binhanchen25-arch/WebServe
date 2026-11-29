#include "webserve/request.h"
#include <algorithm>
#include <cctype>
#include <sstream>
namespace webserve {
namespace {
std::string lower(std::string text) {
    for (auto& c: text) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return text;
}
std::string trim(std::string text) {
    auto first = text.find_first_not_of(" \t");
    if (first == std::string::npos) return "";
    return text.substr(first, text.find_last_not_of(" \t") - first + 1);
}
int hex(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}
}
bool Request::decode(const std::string& input, std::string& output, bool form) {
    output.clear();
    for (size_t i = 0; i < input.size(); ++i) {
        char c = input[i];
        if (c == '%') {
            if (i + 2 >= input.size() || hex(input[i+1]) < 0 || hex(input[i+2]) < 0) return false;
            c = static_cast<char>(hex(input[i+1]) * 16 + hex(input[i+2])); i += 2;
        } else if (form && c == '+') c = ' ';
        if (static_cast<unsigned char>(c) < 32 || c == 127) return false;
        output.push_back(c);
    }
    return true;
}
ParseResult Request::parse(Buffer& buffer, Request& result) {
    const std::string raw = buffer.str();
    size_t end = raw.find("\r\n\r\n");
    if (end == std::string::npos) return raw.size() > 16384 ? ParseResult::too_large : ParseResult::incomplete;
    if (end > 16384) return ParseResult::too_large;
    Request request;
    std::istringstream lines(raw.substr(0, end)); std::string line, target, extra;
    if (!std::getline(lines, line)) return ParseResult::invalid;
    if (!line.empty() && line.back() == '\r') line.pop_back();
    std::istringstream first(line);
    if (!(first >> request.method >> target >> request.version) || first >> extra ||
        (request.version != "HTTP/1.1" && request.version != "HTTP/1.0")) return ParseResult::invalid;
    if (target.empty() || target[0] != '/' || target.find('#') != std::string::npos ||
        !decode(target.substr(0, target.find('?')), request.path)) return ParseResult::invalid;
    if (request.path.find('\\') != std::string::npos) return ParseResult::invalid;
    std::istringstream components(request.path); std::string component;
    while (std::getline(components, component, '/')) if (component == "..") return ParseResult::invalid;
    while (std::getline(lines, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        size_t colon = line.find(':');
        if (colon == std::string::npos || colon == 0) return ParseResult::invalid;
        std::string name = lower(line.substr(0, colon)), value = trim(line.substr(colon + 1));
        for (unsigned char c: name) if (!std::isalnum(c) && c != '-') return ParseResult::invalid;
        for (unsigned char c: value) if ((c < 32 && c != '\t') || c == 127) return ParseResult::invalid;
        if (!request.headers.emplace(name, value).second) return ParseResult::invalid;
    }
    if (request.version == "HTTP/1.1" && (!request.headers.count("host") || request.headers["host"].empty()))
        return ParseResult::invalid;
    if (request.headers.count("transfer-encoding") || request.headers.count("expect")) return ParseResult::invalid;
    size_t length = 0;
    if (request.headers.count("content-length")) {
        const auto& value = request.headers["content-length"];
        if (value.empty()) return ParseResult::invalid;
        for (unsigned char c: value) {
            if (!std::isdigit(c)) return ParseResult::invalid;
            length = length * 10 + (c - '0');
            if (length > 65536) return ParseResult::too_large;
        }
    }
    if (raw.size() < end + 4 + length) return ParseResult::incomplete;
    request.body = raw.substr(end + 4, length);
    std::string connection = lower(request.headers["connection"]);
    request.keep_alive = request.version == "HTTP/1.1";
    std::istringstream tokens(connection);
    while (std::getline(tokens, component, ',')) {
        component = trim(component);
        if (component == "close") { request.keep_alive = false; break; }
        if (component == "keep-alive") request.keep_alive = true;
    }
    buffer.consume(end + 4 + length); result = std::move(request); return ParseResult::complete;
}
bool Request::form(std::map<std::string, std::string>& fields) const {
    fields.clear();
    auto type = headers.find("content-type");
    if (type == headers.end() || type->second.substr(0, type->second.find(';')) != "application/x-www-form-urlencoded") return false;
    std::istringstream stream(body); std::string pair;
    while (std::getline(stream, pair, '&')) {
        size_t split = pair.find('='); std::string key, value;
        if (split == std::string::npos || !decode(pair.substr(0, split), key, true) ||
            !decode(pair.substr(split + 1), value, true) || key.empty() || !fields.emplace(key, value).second) return false;
    }
    return true;
}
}
