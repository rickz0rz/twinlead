// The servers that the app used before, in the "servers" value of the configuration file. The
// Xbox and Windows app reads and writes the same format.
//
// An entry is {"name", "url", "type", "user", "id", "token"}, the last used first. "type" is empty
// for Channels DVR. "id" is the machine identifier of a Plex server. The app writes "id",
// "user" and "token" only when they are not empty.

#pragma once

#include <nlohmann/json.hpp>
#include "twinlead/models.hpp"
#include <string>
#include <vector>

namespace twinlead {

struct SavedServer {
    std::string name;
    std::string url;
    std::string type;
    std::string user;
    std::string id;
    std::string token;
    // A missing entry uses the format in Settings.
    std::map<ChannelKey, bool> transcode_channel;
};

// True when the two entries are the same server: the same type and the same id when both have an
// id, else the same type and the same URL. The URLs match with no difference between upper and
// lower case, and without a slash at the end. An empty type is the same as "channels".
bool same_server(const SavedServer& a, const SavedServer& b);

// Reads the "servers" value of the configuration. When it is missing or is not a list, the list
// has only current, when current has a URL. An empty list stays empty. The function skips entries
// with no URL, and a second entry for the same server.
std::vector<SavedServer> read_saved_servers(const nlohmann::json& config, const SavedServer& current);

nlohmann::json saved_servers_json(const std::vector<SavedServer>& servers);

// Puts the server at the start of the list. An entry for the same server is removed first.
void put_first(std::vector<SavedServer>& servers, SavedServer server);

// Removes the entry for the server.
void forget_server(std::vector<SavedServer>& servers, const SavedServer& server);

}  // namespace twinlead
