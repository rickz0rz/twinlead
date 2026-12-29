#include "twinlead/saved_servers.hpp"

#include <algorithm>
#include <cctype>

namespace twinlead {
namespace {

std::string url_key(const std::string& url)
{
    std::string key;
    for (unsigned char c : url) {
        key += (char)std::tolower(c);
    }
    while (!key.empty() && key.back() == '/') {
        key.pop_back();
    }
    return key;
}

std::string type_key(const std::string& type) { return type.empty() ? "channels" : type; }

std::string text(const nlohmann::json& object, const char* key)
{
    auto found = object.find(key);
    return found != object.end() && found->is_string() ? found->get<std::string>() : std::string();
}

}  // namespace

bool same_server(const SavedServer& a, const SavedServer& b)
{
    if (type_key(a.type) != type_key(b.type)) {
        return false;
    }
    if (!a.id.empty() && !b.id.empty()) {
        return a.id == b.id;
    }
    return url_key(a.url) == url_key(b.url);
}

std::vector<SavedServer> read_saved_servers(const nlohmann::json& config, const SavedServer& current)
{
    std::vector<SavedServer> servers;
    auto list = config.is_object() ? config.find("servers") : config.end();
    if (!config.is_object() || list == config.end() || !list->is_array()) {
        if (!current.url.empty()) {
            servers.push_back(current);
        }
        return servers;
    }
    for (const auto& item : *list) {
        if (!item.is_object()) {
            continue;
        }
        SavedServer server;
        server.name = text(item, "name");
        server.url = text(item, "url");
        server.type = text(item, "type");
        server.user = text(item, "user");
        server.id = text(item, "id");
        server.token = text(item, "token");
        auto formats = item.find("channel_formats");
        if (formats != item.end() && formats->is_array()) {
            for (const auto& format : *formats) {
                if (!format.is_object()) continue;
                GuideChannelInfo channel;
                channel.device_id = text(format, "device");
                channel.id = text(format, "id");
                channel.number = text(format, "number");
                auto mode = text(format, "format");
                if ((!channel.id.empty() || !channel.number.empty()) && (mode == "hls" || mode == "original")) {
                    server.transcode_channel[channel_key(channel)] = mode == "hls";
                }
            }
        }
        if (server.url.empty()) {
            continue;
        }
        bool seen = std::any_of(servers.begin(), servers.end(),
                                [&](const SavedServer& other) { return same_server(other, server); });
        if (!seen) {
            servers.push_back(std::move(server));
        }
    }
    return servers;
}

nlohmann::json saved_servers_json(const std::vector<SavedServer>& servers)
{
    auto list = nlohmann::json::array();
    for (const auto& server : servers) {
        nlohmann::json item = {{"name", server.name}, {"url", server.url}, {"type", server.type}};
        if (!server.user.empty()) item["user"] = server.user;
        if (!server.id.empty()) item["id"] = server.id;
        if (!server.token.empty()) item["token"] = server.token;
        for (const auto& [key, transcode] : server.transcode_channel) {
            const auto& [device, id, number] = key;
            item["channel_formats"].push_back({{"device", device}, {"id", id}, {"number", number},
                                               {"format", transcode ? "hls" : "original"}});
        }
        list.push_back(std::move(item));
    }
    return list;
}

void put_first(std::vector<SavedServer>& servers, SavedServer server)
{
    for (const auto& old : servers) {
        if (same_server(old, server) && old.user == server.user) {
            server.transcode_channel = old.transcode_channel;
            break;
        }
    }
    forget_server(servers, server);
    servers.insert(servers.begin(), std::move(server));
}

void forget_server(std::vector<SavedServer>& servers, const SavedServer& server)
{
    servers.erase(std::remove_if(servers.begin(), servers.end(),
                                 [&](const SavedServer& other) { return same_server(other, server); }),
                  servers.end());
}

}  // namespace twinlead
