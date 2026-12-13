#pragma once

#include <fstream>
#include <map>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

#include "channels/http.hpp"

inline std::string read_fixture(const std::string& name)
{
    std::ifstream file(std::string(CHANNELS_FIXTURES_DIR) + "/" + name, std::ios::binary);
    if (!file) {
        throw std::runtime_error("missing fixture " + name);
    }
    std::stringstream text;
    text << file.rdbuf();
    return text.str();
}

// Sends a fixture for each known path, and 404 for all other paths. It records each URL.
class FixtureTransport : public channels::HttpTransport {
public:
    // Records a request that changes the server as "<method> <url>", and its body. It answers
    // with status 200 and an empty object.
    channels::HttpResponse send(const std::string& method, const std::string& url, const std::string& body) override
    {
        requests.push_back(method + " " + url);
        bodies.push_back(body);
        return {200, "{}"};
    }

    channels::HttpResponse get(const std::string& url) override
    {
        requests.push_back(url);
        auto path = url.substr(url.find('/', url.find("://") + 3));
        auto query = path.find('?');
        if (query != std::string::npos) {
            path.resize(query);
        }

        static const std::map<std::string, std::string> routes = {
            {"/status", "status.json"},
            {"/dvr", "dvr.json"},
            {"/api/v1/channels", "channels.json"},
            {"/api/v1/shows", "shows.json"},
            {"/api/v1/shows/30713987", "show.json"},
            {"/api/v1/episodes", "episodes.json"},
            {"/devices/ANY/guide", "guide.json"},
            {"/devices/ANY/guide/now", "guide-now.json"},
            {"/dvr/jobs", "jobs.json"},
            {"/dvr/rules", "rules.json"},
            {"/dvr/collections/channels", "collections.json"},
            {"/dvr/collections/channels/my-favorites", "collection.json"},
        };

        auto route = routes.find(path);
        if (route == routes.end()) {
            return {404, "404 not found"};
        }
        return {200, read_fixture(route->second)};
    }

    std::vector<std::string> requests;
    std::vector<std::string> bodies;
};
