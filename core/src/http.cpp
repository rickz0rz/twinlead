#include "twinlead/http.hpp"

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

}  // namespace twinlead
