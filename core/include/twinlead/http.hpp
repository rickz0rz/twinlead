// The HTTP layer of the client. The client uses an interface, so tests can supply responses
// without a network.

#pragma once

#include <atomic>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

namespace twinlead {

struct HttpResponse {
    long status = 0;
    std::string body;
};

// What the player needs to open a stream: the URL and more HTTP header lines. A header line keeps
// a token out of the URL, because the player writes the URL to the log.
struct StreamRequest {
    std::string url;
    std::vector<std::string> headers;  // For example "X-Plex-Token: <token>".
    // The seconds of stream that the player keeps before it starts, and before it continues
    // after the data stops. 0 means the default of the player. A stream that the server makes in
    // short segments at the live edge needs some seconds, else the audio stops for short times.
    double buffer_seconds = 0;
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
// 7 times smaller with gzip. Each thread reuses its own curl handle.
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
    // A worker can stop its own transfers on exit, also for a transport that other threads use.
    static thread_local const std::atomic<bool>* thread_cancel;
    // The User-Agent header. Some image servers, for example Wikimedia, refuse a request without
    // one. A new transport gets the value of default_user_agent.
    std::string user_agent;

    // Set this before the first transport is made, for example to "twinlead/1.0.0".
    static std::string default_user_agent;
};

// The server sent a status code that is not a success code.
class ApiError : public std::runtime_error {
public:
    ApiError(long status, std::string path, std::string body);

    long status() const { return status_; }
    const std::string& path() const { return path_; }
    // The start of the response body, for diagnostics.
    const std::string& body() const { return body_; }

private:
    long status_;
    std::string path_;
    std::string body_;
};

// Encodes a path segment. Only the unreserved characters of RFC 3986 stay unchanged. Throws
// std::invalid_argument for an empty segment.
std::string escape_segment(const std::string& segment);

// Makes a server URL from text that a person typed. It adds "http://" when there is no scheme. An
// http URL without a port gets default_port. It removes spaces and a "/" at the end. Returns an
// empty string when the text has no host.
std::string normalize_server_url(const std::string& text, int default_port);

}  // namespace twinlead
