// The HTTP layer of the client. The client uses an interface, so tests can supply responses
// without a network.

#pragma once

#include <atomic>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

namespace channels {

struct HttpResponse {
    long status = 0;
    std::string body;
};

class HttpTransport {
public:
    virtual ~HttpTransport() = default;

    // Sends a GET request. Throws TransportError when no response arrives.
    virtual HttpResponse get(const std::string& url) = 0;

    // Sends a request, for example "PUT" or "DELETE". A body that is not empty goes as JSON.
    // Throws TransportError when no response arrives.
    virtual HttpResponse send(const std::string& method, const std::string& url, const std::string& body = "") = 0;

    // Sends a request with more header lines, for example "Accept: application/json". The
    // default implementation does not send the headers. Throws TransportError when no response
    // arrives.
    virtual HttpResponse send_with_headers(const std::string& method, const std::string& url,
                                           const std::vector<std::string>& headers, const std::string& body = "")
    {
        (void)headers;
        return method == "GET" ? get(url) : send(method, url, body);
    }
};

// The request did not get a response, for example because the connection failed.
class TransportError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

// A transport that uses libcurl. It asks for gzip, because the guide is approximately
// 7 times smaller with gzip. Each call to get() uses its own curl handle, so more than one
// thread can send requests at the same time.
class CurlTransport : public HttpTransport {
public:
    CurlTransport();
    HttpResponse get(const std::string& url) override;
    HttpResponse send(const std::string& method, const std::string& url, const std::string& body = "") override;
    HttpResponse send_with_headers(const std::string& method, const std::string& url,
                                   const std::vector<std::string>& headers, const std::string& body = "") override;

    long connect_timeout_seconds = 10;
    long timeout_seconds = 60;
    // When this flag becomes true, a request that runs stops soon with TransportError.
    const std::atomic<bool>* cancel = nullptr;
    // The User-Agent header. Some image servers, for example Wikimedia, refuse a request without
    // one. A new transport gets the value of default_user_agent.
    std::string user_agent;

    // Set this before the first transport is made, for example to "twinlead/1.0.0".
    static std::string default_user_agent;
};

}  // namespace channels
