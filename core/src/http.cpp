#include "twinlead/http.hpp"

#include <cctype>
#include <stdexcept>

namespace twinlead {

ApiError::ApiError(long status, std::string path, std::string body)
    : std::runtime_error("The server returned " + std::to_string(status) + " for " + path)
    , status_(status)
    , path_(std::move(path))
    , body_(std::move(body))
{
}

std::string escape_segment(const std::string& segment)
{
    if (segment.empty()) {
        throw std::invalid_argument("a path segment must not be empty");
    }

    static const char* hex = "0123456789ABCDEF";
    std::string out;
    out.reserve(segment.size());
    for (unsigned char c : segment) {
        bool unreserved = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' ||
                          c == '.' || c == '_' || c == '~';
        if (unreserved) {
            out += static_cast<char>(c);
        } else {
            out += '%';
            out += hex[c >> 4];
            out += hex[c & 0x0F];
        }
    }
    return out;
}

std::string normalize_server_url(const std::string& text, int default_port)
{
    std::string url;
    for (char c : text) {
        if (!std::isspace((unsigned char)c)) url += c;
    }
    if (url.empty()) {
        return "";
    }
    size_t scheme = url.find("://");
    if (scheme == std::string::npos) {
        url = "http://" + url;
        scheme = 4;
    }
    size_t hostStart = scheme + 3;
    while (url.size() > hostStart && url.back() == '/') {
        url.pop_back();
    }
    size_t pathStart = url.find('/', hostStart);
    std::string authority = url.substr(hostStart, pathStart == std::string::npos ? std::string::npos : pathStart - hostStart);
    if (authority.empty()) {
        return "";
    }
    // An IPv6 address is in brackets, so a ":" after "]" is the port.
    size_t closing = authority.rfind(']');
    size_t colon = authority.rfind(':');
    bool hasPort = colon != std::string::npos && (closing == std::string::npos || colon > closing);
    // Only http gets the default port. An https URL is often a remote address on port 443.
    if (!hasPort && url.rfind("http://", 0) == 0) {
        url.insert(hostStart + authority.size(), ":" + std::to_string(default_port));
    }
    return url;
}

}  // namespace twinlead
