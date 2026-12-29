#include <curl/curl.h>

#include <mutex>

#include "twinlead/http.hpp"

namespace twinlead {
namespace {

size_t write_body(char* data, size_t size, size_t count, void* user)
{
    static_cast<std::string*>(user)->append(data, size * count);
    return size * count;
}

// Stops the transfer when the cancel flag is true. curl calls this function often, also while it
// connects.
int check_cancel(void* user, curl_off_t, curl_off_t, curl_off_t, curl_off_t)
{
    const auto* cancel = static_cast<const std::atomic<bool>*>(user);
    return (cancel && cancel->load()) || (CurlTransport::thread_cancel && *CurlTransport::thread_cancel);
}

// Workers can share DNS and TLS data with locks. Each worker must keep its own connections.
class SharedCache {
public:
    SharedCache()
    {
        share_ = curl_share_init();
        if (!share_) {
            return;
        }
        curl_share_setopt(share_, CURLSHOPT_LOCKFUNC, lock);
        curl_share_setopt(share_, CURLSHOPT_UNLOCKFUNC, unlock);
        curl_share_setopt(share_, CURLSHOPT_USERDATA, this);
        curl_share_setopt(share_, CURLSHOPT_SHARE, CURL_LOCK_DATA_SSL_SESSION);
        curl_share_setopt(share_, CURLSHOPT_SHARE, CURL_LOCK_DATA_DNS);
    }
    CURLSH* get() const { return share_; }

private:
    static void lock(CURL*, curl_lock_data data, curl_lock_access, void* user)
    {
        static_cast<SharedCache*>(user)->mutexes_[data].lock();
    }
    static void unlock(CURL*, curl_lock_data data, void* user) { static_cast<SharedCache*>(user)->mutexes_[data].unlock(); }

    CURLSH* share_ = nullptr;
    std::mutex mutexes_[CURL_LOCK_DATA_LAST];
};

// The cache stays until the process ends. Requests on other threads can run at exit, so the app
// does not delete it.
CURLSH* shared_cache()
{
    static auto* cache = new SharedCache();
    return cache->get();
}

struct CurlHandle {
    CURL* handle = curl_easy_init();
    ~CurlHandle() { curl_easy_cleanup(handle); }
};

}  // namespace

thread_local const std::atomic<bool>* CurlTransport::thread_cancel = nullptr;
std::string CurlTransport::default_user_agent = "twinlead";

CurlTransport::CurlTransport() : user_agent(default_user_agent)
{
    // curl_global_init is not thread-safe. Do it one time only.
    static std::once_flag once;
    std::call_once(once, [] { curl_global_init(CURL_GLOBAL_DEFAULT); });
}

HttpResponse CurlTransport::get(const std::string& url) { return send("GET", url); }

HttpResponse CurlTransport::send(const std::string& method, const std::string& url, const std::string& body)
{
    return send_with_headers(method, url, {}, body);
}

HttpResponse CurlTransport::send_with_headers(const std::string& method, const std::string& url,
                                              const std::vector<std::string>& extra_headers, const std::string& body)
{
    // Each worker reuses its connections. Reset the options before the request data expires.
    thread_local CurlHandle curl;
    if (!curl.handle) {
        throw TransportError("curl_easy_init failed");
    }

    HttpResponse response;
    char error[CURL_ERROR_SIZE] = {};

    curl_easy_setopt(curl.handle, CURLOPT_URL, url.c_str());
    if (CURLSH* share = shared_cache()) {
        curl_easy_setopt(curl.handle, CURLOPT_SHARE, share);
    }
    if (method != "GET") {
        curl_easy_setopt(curl.handle, CURLOPT_CUSTOMREQUEST, method.c_str());
    }
    struct curl_slist* headers = nullptr;
    for (const auto& line : extra_headers) {
        headers = curl_slist_append(headers, line.c_str());
    }
    if (!body.empty()) {
        headers = curl_slist_append(headers, "Content-Type: application/json");
        curl_easy_setopt(curl.handle, CURLOPT_POSTFIELDS, body.c_str());
        curl_easy_setopt(curl.handle, CURLOPT_POSTFIELDSIZE, (long)body.size());
    }
    if (headers) {
        curl_easy_setopt(curl.handle, CURLOPT_HTTPHEADER, headers);
    }
    curl_easy_setopt(curl.handle, CURLOPT_WRITEFUNCTION, write_body);
    curl_easy_setopt(curl.handle, CURLOPT_WRITEDATA, &response.body);
    curl_easy_setopt(curl.handle, CURLOPT_ERRORBUFFER, error);
    // An empty string asks for each encoding that this build of curl can decode, for example gzip.
    curl_easy_setopt(curl.handle, CURLOPT_ACCEPT_ENCODING, "");
    curl_easy_setopt(curl.handle, CURLOPT_CONNECTTIMEOUT, connect_timeout_seconds);
    curl_easy_setopt(curl.handle, CURLOPT_TIMEOUT, timeout_seconds);
    // Signals do not work with threads, and the Switch has no signals.
    curl_easy_setopt(curl.handle, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(curl.handle, CURLOPT_FOLLOWLOCATION, 1L);
    if (!user_agent.empty()) {
        curl_easy_setopt(curl.handle, CURLOPT_USERAGENT, user_agent.c_str());
    }
    if (cancel || thread_cancel) {
        curl_easy_setopt(curl.handle, CURLOPT_NOPROGRESS, 0L);
        curl_easy_setopt(curl.handle, CURLOPT_XFERINFOFUNCTION, check_cancel);
        curl_easy_setopt(curl.handle, CURLOPT_XFERINFODATA, cancel);
    }

    CURLcode code = curl_easy_perform(curl.handle);
    if (code == CURLE_OK) {
        curl_easy_getinfo(curl.handle, CURLINFO_RESPONSE_CODE, &response.status);
    }
    curl_easy_reset(curl.handle);
    curl_slist_free_all(headers);
    if (code != CURLE_OK) {
        throw TransportError(method + " " + url + " failed: " + (error[0] ? error : curl_easy_strerror(code)));
    }

    return response;
}

}  // namespace twinlead
