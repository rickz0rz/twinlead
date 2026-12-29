#include "twinlead/plex/client.hpp"

#include <algorithm>
#include <chrono>
#include <cctype>
#include <cstdio>
#include <map>
#include <random>

#include <nlohmann/json.hpp>

namespace twinlead::plex {
namespace {

// A season number from this value is a year.
constexpr int64_t kFirstYearSeason = 1900;
// The subscription type of "All Episodes" of a show.
constexpr int64_t kSubscriptionShow = 2;
// The "Airings" setting of a show subscription: 1 is "New Airings Only", 0 is "New and Repeat
// Airings".
constexpr const char* kOnlyNewAirings = "onlyNewAirings";

using nlohmann::json;

// Plex sends some numbers as strings, for example "enabled": "1". These functions accept both
// types and give a default value when the key is missing or null.
std::string text(const json& object, const char* key)
{
    auto item = object.find(key);
    if (item == object.end() || item->is_null()) {
        return {};
    }
    if (item->is_string()) {
        return item->get<std::string>();
    }
    if (item->is_number_integer()) {
        return std::to_string(item->get<int64_t>());
    }
    return item->dump();
}

int64_t number(const json& object, const char* key, int64_t fallback = 0)
{
    auto item = object.find(key);
    if (item == object.end() || item->is_null()) {
        return fallback;
    }
    if (item->is_number()) {
        return item->get<int64_t>();
    }
    if (item->is_string()) {
        try {
            return std::stoll(item->get<std::string>());
        } catch (const std::exception&) {
            return fallback;
        }
    }
    return fallback;
}

bool flag(const json& object, const char* key)
{
    auto item = object.find(key);
    if (item == object.end() || item->is_null()) {
        return false;
    }
    if (item->is_boolean()) {
        return item->get<bool>();
    }
    return number(object, key) != 0;
}

const json& list(const json& object, const char* key)
{
    static const json empty = json::array();
    auto item = object.find(key);
    return item != object.end() && item->is_array() ? *item : empty;
}

const json& container(const json& document)
{
    static const json empty = json::object();
    auto item = document.find("MediaContainer");
    return item != document.end() && item->is_object() ? *item : empty;
}

json parse_body(const std::string& body, const std::string& path)
{
    try {
        return json::parse(body);
    } catch (const json::exception& error) {
        throw std::runtime_error("The response for " + path + " is not JSON: " + error.what());
    }
}

// Encodes a query value. Only the unreserved characters of RFC 3986 stay unchanged.
std::string encode(const std::string& value)
{
    static const char* hex = "0123456789ABCDEF";
    std::string out;
    for (unsigned char c : value) {
        if (std::isalnum(c) || c == '-' || c == '.' || c == '_' || c == '~') {
            out += (char)c;
        } else {
            out += '%';
            out += hex[c >> 4];
            out += hex[c & 15];
        }
    }
    return out;
}

std::vector<std::string> client_headers(const ClientInfo& client)
{
    std::vector<std::string> lines = {
        "Accept: application/json",
        "X-Plex-Client-Identifier: " + client.identifier,
        "X-Plex-Product: " + client.product,
    };
    if (!client.version.empty()) {
        lines.push_back("X-Plex-Version: " + client.version);
    }
    if (!client.platform.empty()) {
        lines.push_back("X-Plex-Platform: " + client.platform);
    }
    if (!client.device_name.empty()) {
        lines.push_back("X-Plex-Device-Name: " + client.device_name);
    }
    return lines;
}

// The start of a body, for ApiError. A long body does not help to find the problem.
std::string body_start(const std::string& body) { return body.substr(0, 300); }

// Removes the query, so that an error never shows a token that is in the query.
std::string path_only(const std::string& path_and_query) { return path_and_query.substr(0, path_and_query.find('?')); }

Pin read_pin(const json& item)
{
    Pin pin;
    pin.id = number(item, "id");
    pin.code = text(item, "code");
    pin.expires_at = text(item, "expiresAt");
    pin.auth_token = text(item, "authToken");
    return pin;
}

// The order to try the connections of a server: local addresses first, the relay last.
int connection_rank(const Connection& connection)
{
    if (connection.relay) {
        return 2;
    }
    return connection.local ? 0 : 1;
}

// The stream request needs a client profile. The server finds the base profile from the name
// (X-Plex-Client-Profile-Name) or else from X-Plex-Platform. It has no profile for most
// platforms, for example "macOS", and then it refuses the request with status 400. This
// addition lets the server copy the streams of a broadcast. Without it, the server converts
// MPEG-2 video to H.264.
const char* kProfileExtra = "add-transcode-target(type=videoProfile&context=streaming&protocol=hls&container=mpegts"
                            "&videoCodec=h264,hevc,mpeg2video&audioCodec=aac,ac3,eac3,mp3)";

// The profile addition for a converted stream. Only H.264 and AAC are allowed, so the server
// converts all other codecs.
const char* kTranscodeProfileExtra =
    "add-transcode-target(type=videoProfile&context=streaming&protocol=hls&container=mpegts"
    "&videoCodec=h264&audioCodec=aac)";

// The parameters that make the server convert the video and the audio.
const char* kTranscodeParams = "&directStream=0&directStreamAudio=0&videoResolution=1920x1080&maxVideoBitrate=8000";

const char* state_name(PlayState state)
{
    switch (state) {
        case PlayState::Playing: return "playing";
        case PlayState::Paused: return "paused";
        case PlayState::Buffering: return "buffering";
        case PlayState::Stopped: return "stopped";
    }
    return "stopped";
}

// The best picture for the guide: a still of the episode, then the background art, then the
// poster.
std::string airing_image(const json& item)
{
    for (const char* type : {"snapshot", "background", "coverPoster"}) {
        for (const auto& image : list(item, "Image")) {
            if (text(image, "type") == type && !text(image, "url").empty()) {
                return text(image, "url");
            }
        }
    }
    auto thumb = text(item, "thumb");
    return thumb.empty() ? text(item, "grandparentThumb") : thumb;
}

Airing read_airing(const json& item, const json& media)
{
    Airing airing;
    airing.source = "plex";
    airing.channel = text(media, "channelVcn");
    airing.time = number(media, "beginsAt");
    airing.duration = (int)std::max<int64_t>(0, number(media, "endsAt") - airing.time);
    airing.summary = text(item, "summary");
    airing.image = airing_image(item);
    airing.program_id = text(item, "guid");
    airing.content_rating = text(item, "contentRating");

    auto type = text(item, "type");
    if (type == "episode") {
        airing.title = text(item, "grandparentTitle");
        airing.episode_title = text(item, "title");
        // News and paid programs often have the name of the show as the episode title.
        if (airing.episode_title == airing.title) {
            airing.episode_title.clear();
        }
        airing.series_id = text(item, "grandparentGuid");
        airing.original_date = text(item, "originallyAvailableAt").substr(0, 10);
        // Some guide data uses the year as the season, and a date as the episode number, for
        // example "S2026 E1217". The app shows no numbers for those.
        auto season = number(item, "parentIndex");
        if (season > 0 && season < kFirstYearSeason) {
            airing.season_number = (int)season;
            if (number(item, "index") > 0) {
                airing.episode_number = (int)number(item, "index");
            }
        }
        airing.categories.push_back("Series");
    } else {
        airing.title = text(item, "title");
        if (type == "movie") {
            airing.movie_id = airing.program_id;
            airing.categories.push_back("Movie");
        }
        if (item.contains("year")) {
            airing.release_year = (int)number(item, "year");
        }
    }
    if (airing.title.empty()) {
        airing.title = text(item, "title");
    }

    for (const auto& genre : list(item, "Genre")) {
        auto tag = text(genre, "tag");
        // Some guide data has a genre two times.
        if (tag.empty() || std::find(airing.genres.begin(), airing.genres.end(), tag) != airing.genres.end()) {
            continue;
        }
        airing.genres.push_back(tag);
        // Gracenote names these kinds of sports programs, as in the guide of Channels DVR.
        if (tag == "Sports event" || tag == "Sports non-event") {
            airing.categories.push_back(tag);
        }
    }
    if (text(media, "premiere") == "1") {
        airing.tags.push_back("New");
    }
    return airing;
}

}  // namespace

std::string new_identifier()
{
    // The random device can be weak or missing on some systems, for example with newlib on the
    // Switch. The clock adds more variation to the seed.
    uint64_t seed = (uint64_t)std::chrono::high_resolution_clock::now().time_since_epoch().count();
    try {
        std::random_device device;
        seed ^= ((uint64_t)device() << 32) ^ device();
    } catch (const std::exception&) {
    }
    std::mt19937_64 random(seed);
    uint64_t high = random();
    uint64_t low = random();
    high = (high & ~0xF000ULL) | 0x4000ULL;                       // Version 4.
    low = (low & 0x3FFFFFFFFFFFFFFFULL) | 0x8000000000000000ULL;  // The RFC 4122 variant.

    char out[37];
    std::snprintf(out, sizeof(out), "%08x-%04x-%04x-%04x-%012llx", (unsigned)(high >> 32),
                  (unsigned)((high >> 16) & 0xFFFF), (unsigned)(high & 0xFFFF), (unsigned)(low >> 48),
                  (unsigned long long)(low & 0xFFFFFFFFFFFFULL));
    return out;
}

bool Dvr::can_tune(const std::string& channel_key) const
{
    for (const auto& device : devices) {
        for (const auto& mapping : device.channels) {
            if (mapping.enabled && mapping.channel_key == channel_key) {
                return true;
            }
        }
    }
    return false;
}

// ---------------------------------------------------------------------------------------------
// Account

Account::Account(ClientInfo client, std::shared_ptr<HttpTransport> transport, std::string base_url)
    : client_(std::move(client))
    , transport_(std::move(transport))
    , base_url_(std::move(base_url))
{
    while (!base_url_.empty() && base_url_.back() == '/') {
        base_url_.pop_back();
    }
}

HttpResponse Account::request(const std::string& method, const std::string& path, const std::string& token) const
{
    auto lines = client_headers(client_);
    if (!token.empty()) {
        lines.push_back("X-Plex-Token: " + token);
    }
    return transport_->send_with_headers(method, base_url_ + path, lines);
}

Pin Account::create_pin() const
{
    // Without "strong=true" the code has four characters, which a person can type at kLinkUrl.
    const std::string path = "/api/v2/pins";
    auto response = request("POST", path, "");
    if (response.status < 200 || response.status >= 300) {
        throw ApiError(response.status, path, body_start(response.body));
    }
    return read_pin(parse_body(response.body, path));
}

Pin Account::check_pin(int64_t pin_id) const
{
    const std::string path = "/api/v2/pins/" + std::to_string(pin_id);
    auto response = request("GET", path, "");
    if (response.status < 200 || response.status >= 300) {
        throw ApiError(response.status, path, body_start(response.body));
    }
    return read_pin(parse_body(response.body, path));
}

bool Account::token_valid(const std::string& token) const
{
    const std::string path = "/api/v2/user";
    auto response = request("GET", path, token);
    if (response.status == 401) {
        return false;
    }
    if (response.status < 200 || response.status >= 300) {
        throw ApiError(response.status, path, body_start(response.body));
    }
    return true;
}

std::vector<Server> Account::servers(const std::string& token) const
{
    const std::string path = "/api/v2/resources?includeHttps=1&includeRelay=1";
    auto response = request("GET", path, token);
    if (response.status < 200 || response.status >= 300) {
        throw ApiError(response.status, path_only(path), body_start(response.body));
    }
    auto document = parse_body(response.body, path_only(path));

    std::vector<Server> servers;
    if (!document.is_array()) {
        return servers;
    }
    for (const auto& item : document) {
        // "provides" is a list with commas, for example "server" or "player,pubsub-player".
        auto provides = "," + text(item, "provides") + ",";
        if (provides.find(",server,") == std::string::npos) {
            continue;
        }
        Server server;
        server.name = text(item, "name");
        server.machine_identifier = text(item, "clientIdentifier");
        server.version = text(item, "productVersion");
        server.access_token = text(item, "accessToken");
        server.owned = flag(item, "owned");
        for (const auto& entry : list(item, "connections")) {
            Connection connection;
            connection.uri = text(entry, "uri");
            connection.address = text(entry, "address");
            connection.port = (int)number(entry, "port");
            connection.protocol = text(entry, "protocol");
            connection.local = flag(entry, "local");
            connection.relay = flag(entry, "relay");
            server.connections.push_back(std::move(connection));
        }
        std::stable_sort(server.connections.begin(), server.connections.end(),
                         [](const Connection& a, const Connection& b) { return connection_rank(a) < connection_rank(b); });
        servers.push_back(std::move(server));
    }
    return servers;
}

// ---------------------------------------------------------------------------------------------
// Client

Client::Client(std::string base_url, std::string token, ClientInfo client, std::shared_ptr<HttpTransport> transport)
    : base_url_(std::move(base_url))
    , token_(std::move(token))
    , client_(std::move(client))
    , transport_(std::move(transport))
{
    while (!base_url_.empty() && base_url_.back() == '/') {
        base_url_.pop_back();
    }
}

std::vector<std::string> Client::headers(const std::string& playback_session) const
{
    auto lines = client_headers(client_);
    lines.push_back("X-Plex-Token: " + token_);
    if (!playback_session.empty()) {
        lines.push_back("X-Plex-Session-Identifier: " + playback_session);
    }
    return lines;
}

LiveFeed Client::live_feed() const
{
    auto lines = client_headers(client_);
    lines.push_back("X-Plex-Token: " + token_);
    return LiveFeed{LiveServer::Plex, base_url_ + "/:/websockets/notifications", lines, ""};
}

std::string Client::request(const std::string& method, const std::string& path_and_query,
                            const std::string& playback_session) const
{
    auto response = transport_->send_with_headers(method, base_url_ + path_and_query, headers(playback_session));
    if (response.status < 200 || response.status >= 300) {
        throw ApiError(response.status, path_only(path_and_query), body_start(response.body));
    }
    return std::move(response.body);
}

std::string Client::client_query(const std::string& playback_session, bool transcode, bool with_token) const
{
    std::string query = "X-Plex-Client-Identifier=" + encode(client_.identifier) +
                        "&X-Plex-Product=" + encode(client_.product) + "&X-Plex-Session-Identifier=" +
                        encode(playback_session) + "&X-Plex-Client-Profile-Name=Generic" +
                        "&X-Plex-Client-Profile-Extra=" + encode(transcode ? kTranscodeProfileExtra : kProfileExtra);
    if (!client_.platform.empty()) {
        query += "&X-Plex-Platform=" + encode(client_.platform);
    }
    return with_token ? query + "&X-Plex-Token=" + encode(token_) : query;
}

bool Client::media_deletion_allowed() const
{
    // The server root has allowMediaDeletion only when the setting is on.
    return flag(container(parse_body(request("GET", "/"), "/")), "allowMediaDeletion");
}

void Client::delete_item(const std::string& rating_key) const
{
    request("DELETE", "/library/metadata/" + escape_segment(rating_key));
}

std::string favorite_source(const std::string& machine_identifier, const Dvr& dvr)
{
    return "server://" + machine_identifier + "/" + dvr.epg_identifier;
}

std::string Client::machine_identifier() const
{
    return text(container(parse_body(request("GET", "/"), "/")), "machineIdentifier");
}

namespace {

// The service of plex.tv that keeps the favorite channels. Plex Web sends the provider version.
constexpr const char* kFavoriteChannelsUrl = "https://epg.provider.plex.tv/settings/favoriteChannels";
constexpr const char* kFavoriteChannelsPath = "/settings/favoriteChannels";

}  // namespace

std::vector<FavoriteChannel> Client::favorite_channels() const
{
    auto lines = headers("");
    lines.push_back("X-Plex-Provider-Version: 5.1");
    auto response = transport_->send_with_headers("GET", kFavoriteChannelsUrl, lines);
    if (response.status < 200 || response.status >= 300) {
        throw ApiError(response.status, kFavoriteChannelsPath, body_start(response.body));
    }
    auto document = parse_body(response.body, kFavoriteChannelsPath);
    std::vector<FavoriteChannel> channels;
    for (const auto& item : list(container(document), "FavoriteChannel")) {
        FavoriteChannel channel{text(item, "source"), text(item, "id"), text(item, "title"), text(item, "thumb"),
                                text(item, "vcn")};
        if (!channel.source.empty() && !channel.id.empty()) {
            channels.push_back(std::move(channel));
        }
    }
    return channels;
}

void Client::set_favorite_channels(const std::vector<FavoriteChannel>& channels) const
{
    json body = json::array();
    for (const auto& channel : channels) {
        body.push_back({{"source", channel.source},
                        {"id", channel.id},
                        {"title", channel.title},
                        {"thumb", channel.thumb},
                        {"vcn", channel.vcn}});
    }
    auto lines = headers("");
    lines.push_back("X-Plex-Provider-Version: 5.1");
    auto response = transport_->send_with_headers("PUT", kFavoriteChannelsUrl, lines, body.dump());
    if (response.status < 200 || response.status >= 300) {
        throw ApiError(response.status, kFavoriteChannelsPath, body_start(response.body));
    }
}

std::string Client::friendly_name() const
{
    return text(container(parse_body(request("GET", "/"), "/")), "friendlyName");
}

std::vector<Dvr> Client::dvrs() const
{
    const std::string path = "/livetv/dvrs";
    auto document = parse_body(request("GET", path), path);

    std::vector<Dvr> dvrs;
    for (const auto& item : list(container(document), "Dvr")) {
        Dvr dvr;
        dvr.key = text(item, "key");
        dvr.uuid = text(item, "uuid");
        dvr.epg_identifier = text(item, "epgIdentifier");
        dvr.lineup_title = text(item, "lineupTitle");
        for (const auto& setting : list(item, "Setting")) {
            auto id = text(setting, "id");
            if (id == "startOffsetMinutes") dvr.padding.start_seconds = (int)number(setting, "value") * 60;
            if (id == "endOffsetMinutes") dvr.padding.end_seconds = (int)number(setting, "value") * 60;
        }
        for (const auto& entry : list(item, "Device")) {
            TunerDevice device;
            device.key = text(entry, "key");
            device.make = text(entry, "make");
            device.model = text(entry, "model");
            device.tuners = (int)number(entry, "tuners");
            device.status = text(entry, "status");
            for (const auto& map : list(entry, "ChannelMapping")) {
                ChannelMapping mapping;
                mapping.channel_key = text(map, "channelKey");
                mapping.device_channel = text(map, "deviceIdentifier");
                mapping.enabled = flag(map, "enabled");
                device.channels.push_back(std::move(mapping));
            }
            dvr.devices.push_back(std::move(device));
        }
        dvrs.push_back(std::move(dvr));
    }
    return dvrs;
}

std::vector<GuideChannelInfo> Client::channels(const Dvr& dvr) const
{
    if (dvr.epg_identifier.empty()) {
        throw std::invalid_argument("the DVR has no guide provider");
    }
    const std::string path = "/" + dvr.epg_identifier + "/lineups/dvr/channels";
    auto document = parse_body(request("GET", path), path);

    std::vector<GuideChannelInfo> channels;
    for (const auto& item : list(container(document), "Channel")) {
        GuideChannelInfo channel;
        channel.id = text(item, "gridKey");
        if (channel.id.empty()) {
            channel.id = text(item, "id");
        }
        channel.device_id = dvr.key;
        channel.number = text(item, "vcn");
        channel.name = text(item, "title");
        channel.call_sign = text(item, "callSign");
        channel.image = text(item, "thumb");
        // Only the HD channels have the isHd field.
        channel.hd = flag(item, "isHd");
        channel.hidden = !dvr.can_tune(channel.id);
        channels.push_back(std::move(channel));
    }
    return channels;
}

namespace {

// Adds the airings of a guide item to the channels, as guide() does.
void add_guide_item(const Dvr& dvr, const json& item, std::vector<GuideChannel>& guide,
                    std::map<std::string, size_t>& index)
{
    // An item has one Media entry for each airing on a channel.
    for (const auto& media : list(item, "Media")) {
        auto key = text(media, "channelIdentifier");
        if (key.empty()) {
            continue;
        }
        auto found = index.find(key);
        if (found == index.end()) {
            GuideChannel channel;
            channel.channel.id = key;
            channel.channel.device_id = dvr.key;
            channel.channel.number = text(media, "channelVcn");
            channel.channel.call_sign = text(media, "channelCallSign");
            channel.channel.title = text(media, "channelTitle");
            channel.channel.name = channel.channel.call_sign;
            channel.channel.image = text(media, "channelThumb");
            channel.channel.hidden = !dvr.can_tune(key);
            found = index.emplace(key, guide.size()).first;
            guide.push_back(std::move(channel));
        }
        guide[found->second].airings.push_back(read_airing(item, media));
    }
}

}  // namespace

std::vector<GuideChannel> Client::guide(const Dvr& dvr, int64_t start_unix_seconds, int duration_seconds) const
{
    if (duration_seconds <= 0) {
        throw std::invalid_argument("the guide window must not be empty");
    }
    if (dvr.epg_identifier.empty()) {
        throw std::invalid_argument("the DVR has no guide provider");
    }
    // type 1 is a movie and type 4 is an episode. The filters select the airings that end after
    // the start of the window and start before its end.
    const std::string path = "/" + dvr.epg_identifier + "/grid";
    auto query = "?type=1%2C4&sort=beginsAt&endsAt%3E=" + std::to_string(start_unix_seconds + 1) +
                 "&beginsAt%3C=" + std::to_string(start_unix_seconds + duration_seconds - 1);
    auto document = parse_body(request("GET", path + query), path);

    std::vector<GuideChannel> guide;
    std::map<std::string, size_t> index;
    for (const auto& item : list(container(document), "Metadata")) {
        add_guide_item(dvr, item, guide, index);
    }
    for (auto& channel : guide) {
        std::stable_sort(channel.airings.begin(), channel.airings.end(),
                         [](const Airing& a, const Airing& b) { return a.time < b.time; });
    }
    return guide;
}


std::vector<GuideChannel> Client::search_guide(const Dvr& dvr, const std::string& text_to_find) const
{
    if (dvr.epg_identifier.empty()) {
        throw std::invalid_argument("the DVR has no guide provider");
    }
    const std::string path = "/" + dvr.epg_identifier + "/hubs/search";
    auto document = parse_body(request("GET", path + "?query=" + encode(text_to_find) + "&limit=100"), path);
    std::vector<GuideChannel> guide;
    std::map<std::string, size_t> index;
    for (const auto& hub : list(container(document), "Hub")) {
        auto type = text(hub, "type");
        if (type != "episode" && type != "movie") {
            continue;
        }
        for (const auto& item : list(hub, "Metadata")) {
            add_guide_item(dvr, item, guide, index);
        }
    }
    return guide;
}

LiveSession Client::tune(const Dvr& dvr, const std::string& channel_key, const std::string& playback_session) const
{
    if (playback_session.empty()) {
        throw std::invalid_argument("tune needs a playback session identifier");
    }
    auto path = "/livetv/dvrs/" + escape_segment(dvr.key) + "/channels/" +
                escape_segment(channel_key) + "/tune";
    auto document = parse_body(request("POST", path, playback_session), path);
    const auto& root = container(document);

    // A failed tune is a success status with "status": -1 and a message.
    if (number(root, "status", 0) < 0) {
        auto message = text(root, "message");
        throw TuneError(message.empty() ? "The server could not tune the channel." : message);
    }

    const auto& subscriptions = list(root, "MediaSubscription");
    if (subscriptions.empty() || list(subscriptions[0], "MediaGrabOperation").empty()) {
        throw TuneError("The server did not start a live TV session.");
    }
    const auto& grab = list(subscriptions[0], "MediaGrabOperation")[0];
    auto metadata = grab.find("Metadata");
    if (metadata == grab.end() || !metadata->is_object() || list(*metadata, "Media").empty()) {
        throw TuneError("The server did not start a live TV session.");
    }
    const auto& media = list(*metadata, "Media")[0];

    LiveSession session;
    session.id = text(media, "uuid");
    session.playback_session = playback_session;
    session.grab_key = text(grab, "key");
    session.key = text(*metadata, "key");
    session.rating_key = text(*metadata, "ratingKey");
    session.video_codec = text(media, "videoCodec");
    session.audio_codec = text(media, "audioCodec");
    if (session.id.empty()) {
        throw TuneError("The server did not start a live TV session.");
    }
    return session;
}

namespace {

// The start of an HLS stream of the universal transcoder for a path on the server.
std::string transcode_path(const std::string& path, const std::string& playback_session, bool transcode)
{
    return "/video/:/transcode/universal/start.m3u8?hasMDE=1&path=" + encode(path) +
           "&mediaIndex=0&partIndex=0&protocol=hls&fastSeek=1&directPlay=0" +
           (transcode ? std::string(kTranscodeParams) : std::string("&directStream=1&directStreamAudio=1")) +
           "&location=lan&session=" + encode(playback_session);
}

std::string live_path(const LiveSession& session, bool transcode)
{
    return transcode_path("/livetv/sessions/" + session.id, session.playback_session, transcode);
}

}  // namespace

std::string Client::live_stream_url(const LiveSession& session) const
{
    return base_url_ + live_path(session, session.transcode) + "&" +
           client_query(session.playback_session, session.transcode);
}

StreamRequest Client::live_stream(const LiveSession& session) const
{
    StreamRequest stream;
    stream.url = base_url_ + live_path(session, session.transcode) + "&" +
                 client_query(session.playback_session, session.transcode, false);
    stream.headers.push_back("X-Plex-Token: " + token_);
    // The server makes segments of 1 second while the tuner sends the channel. A player at the
    // live edge waits for each segment.
    stream.buffer_seconds = 3;
    return stream;
}

void Client::timeline(const LiveSession& session, PlayState state, int64_t time_ms) const
{
    auto query = "/:/timeline?ratingKey=" + encode(session.rating_key) + "&key=" + encode(session.key) +
                 "&state=" + state_name(state) + "&time=" + std::to_string(time_ms);
    request("POST", query, session.playback_session);
}

void Client::stop(const LiveSession& session) const
{
    // Each step can fail with 404 when the server ended the session already.
    auto ignore_missing = [](auto&& step) {
        try {
            step();
        } catch (const ApiError& error) {
            if (error.status() != 404) {
                throw;
            }
        }
    };
    ignore_missing(
        [&] { request("GET", "/video/:/transcode/universal/stop?session=" + encode(session.playback_session)); });
    if (!session.grab_key.empty()) {
        ignore_missing([&] { request("DELETE", session.grab_key); });
    }
}

std::vector<RecordingJob> Client::scheduled_recordings() const
{
    const std::string path = "/media/subscriptions/scheduled";
    auto document = parse_body(request("GET", path), path);

    std::vector<RecordingJob> jobs;
    for (const auto& operation : list(container(document), "MediaGrabOperation")) {
        auto status = text(operation, "status");
        auto metadata = operation.find("Metadata");
        if (status == "complete" || metadata == operation.end() || !metadata->is_object()) {
            continue;
        }
        const auto& media_list = list(*metadata, "Media");
        if (media_list.empty()) {
            continue;
        }
        auto index = (size_t)std::max<int64_t>(0, number(operation, "mediaIndex"));
        const auto& media = media_list[index < media_list.size() ? index : 0];

        RecordingJob job;
        job.id = text(operation, "key");
        job.airing = read_airing(*metadata, media);
        job.airing->image = image_url(job.airing->image, 480, 270);
        job.name = job.airing->title;
        job.time = job.airing->time;
        job.duration = job.airing->duration;
        // The operation lists each channel of the station that can record the airing. The guide
        // can show the airing on any of them. The list also has the other airings of the episode,
        // at other times: skip those.
        job.channels.push_back(job.airing->channel);
        for (const auto& other : media_list) {
            auto vcn = text(other, "channelVcn");
            if (vcn.empty() || number(other, "beginsAt") != job.airing->time) {
                continue;
            }
            auto id = text(other, "channelIdentifier");
            if (!id.empty()) job.channel_ids.push_back(id);
            if (std::find(job.channels.begin(), job.channels.end(), vcn) == job.channels.end()) {
                job.channels.push_back(vcn);
            }
        }
        job.channel_id = text(media, "channelIdentifier");
        job.channel_name = text(media, "channelCallSign");
        // A job of a series has the subscription of the show. A job of one airing has a
        // subscription of its own.
        job.subscription_id = text(operation, "mediaSubscriptionID");
        if (job.subscription_id == text(*metadata, "grandparentSubscriptionID")) {
            job.rule_id = job.subscription_id;
        }
        job.failed = status == "error";
        job.error = text(operation, "error");
        // The other grabs that need the same tuners.
        auto conflicts = operation.find("Conflicts");
        job.conflict = conflicts != operation.end() && conflicts->is_object() &&
                       !list(*conflicts, "MediaGrabOperation").empty();
        jobs.push_back(std::move(job));
    }
    return jobs;
}

std::string Client::record_airing(const Airing& airing) const
{
    return subscribe(airing, false, false);
}

std::string Client::record_series(const Airing& airing, bool new_only) const
{
    return subscribe(airing, true, new_only);
}

std::string Client::subscribe(const Airing& airing, bool series, bool new_only) const
{
    if (airing.program_id.empty()) {
        throw std::invalid_argument("The airing has no guid");
    }
    const std::string path = "/media/subscriptions/template";
    auto document = parse_body(request("GET", path + "?guid=" + encode(airing.program_id)), path);

    // The template has one subscription for the airing (type 1 for a movie, 4 for an episode)
    // and one for the show (type 2).
    for (const auto& item : list(container(document), "SubscriptionTemplate")) {
        for (const auto& subscription : list(item, "MediaSubscription")) {
            auto type = number(subscription, "type");
            if (series ? type != kSubscriptionShow : (type != 1 && type != 4)) {
                continue;
            }
            // The same order as in Plex Web: the settings, the library, then "parameters" (a
            // query string that the server made, sent as it is) and the type. Plex Web does not
            // send targetSectionLocationID, and the server refuses it with status 400.
            std::string query;
            for (const auto& setting : list(subscription, "Setting")) {
                auto id = text(setting, "id");
                std::string value = text(setting, "value");
                if (series && id == kOnlyNewAirings) {
                    value = new_only ? "1" : "0";
                }
                if (!id.empty()) {
                    query += "prefs%5B" + encode(id) + "%5D=" + encode(value) + "&";
                }
            }
            query += "targetLibrarySectionID=" + encode(text(subscription, "targetLibrarySectionID"));
            query += "&includeGrabs=1&" + text(subscription, "parameters") + "&type=" + std::to_string(type);
            const std::string create = "/media/subscriptions";
            auto created = parse_body(request("POST", create + "?" + query), create);
            const auto& added = list(container(created), "MediaSubscription");
            return added.empty() ? std::string() : text(added[0], "key");
        }
    }
    throw std::runtime_error(series ? "The server cannot record this show." : "The server cannot record this airing.");
}

std::optional<RecordingRule> Client::series_subscription(const std::string& show_guid) const
{
    if (show_guid.empty()) {
        return std::nullopt;
    }
    const std::string path = "/media/subscriptions";
    auto document = parse_body(request("GET", path), path);
    for (const auto& subscription : list(container(document), "MediaSubscription")) {
        if (number(subscription, "type") != kSubscriptionShow) {
            continue;
        }
        // The show is one object in this list, not an array.
        auto found = subscription.find("Directory");
        if (found == subscription.end()) {
            continue;
        }
        json shows = found->is_array() ? *found : json::array({*found});
        for (const auto& show : shows) {
            if (!show.is_object() || text(show, "guid") != show_guid) {
                continue;
            }
            RecordingRule rule;
            rule.id = text(subscription, "key");
            rule.name = text(show, "title");
            rule.series_id = show_guid;
            // The list has no settings. The subscription itself has them.
            const std::string one = path + "/" + escape_segment(rule.id);
            auto details = parse_body(request("GET", one), one);
            for (const auto& item : list(container(details), "MediaSubscription")) {
                for (const auto& setting : list(item, "Setting")) {
                    if (text(setting, "id") == kOnlyNewAirings) {
                        rule.new_only = text(setting, "value") == "1";
                    }
                }
            }
            return rule;
        }
    }
    return std::nullopt;
}

void Client::delete_subscription(const std::string& subscription_key) const
{
    request("DELETE", "/media/subscriptions/" + escape_segment(subscription_key));
}

std::vector<LibrarySection> Client::library_sections() const
{
    const std::string path = "/library/sections";
    auto document = parse_body(request("GET", path), path);
    std::vector<LibrarySection> sections;
    for (const auto& item : list(container(document), "Directory")) {
        sections.push_back({text(item, "key"), text(item, "type"), text(item, "title")});
    }
    return sections;
}

namespace {

// The number of items in one page of a library request.
constexpr int kPageSize = 200;
// The library type numbers of the "type" filter.
constexpr int kTypeMovie = 1;
constexpr int kTypeEpisode = 4;
// The identifier of the library for the watch state requests.
constexpr const char* kLibraryIdentifier = "com.plexapp.plugins.library";

// The DVR media of an item, or null when the item is not a recording.
const json* dvr_media(const json& item)
{
    for (const auto& media : list(item, "Media")) {
        if (text(media, "origin") == "dvr") {
            return &media;
        }
    }
    return nullptr;
}

std::vector<std::string> tags(const json& item, const char* key)
{
    std::vector<std::string> result;
    for (const auto& entry : list(item, key)) {
        auto tag = text(entry, "tag");
        if (!tag.empty()) {
            result.push_back(tag);
        }
    }
    return result;
}

}  // namespace

void Client::add_recordings(const LibrarySection& section, RecordingList& recordings) const
{
    bool movies = section.type == "movie";
    if (!movies && section.type != "show") {
        return;
    }
    std::map<std::string, size_t> show_index;
    for (size_t i = 0; i < recordings.shows.size(); i++) {
        show_index[recordings.shows[i].id] = i;
    }
    const std::string movies_id = "section/" + section.key;

    int64_t start = 0;
    while (true) {
        std::string path = "/library/sections/" + encode(section.key) +
                           "/all?type=" + std::to_string(movies ? kTypeMovie : kTypeEpisode) +
                           "&X-Plex-Container-Start=" + std::to_string(start) +
                           "&X-Plex-Container-Size=" + std::to_string(kPageSize);
        auto document = parse_body(request("GET", path), path_only(path));
        const auto& page = container(document);
        const auto& items = list(page, "Metadata");
        for (const auto& item : items) {
            const json* media = dvr_media(item);
            if (media == nullptr) {
                continue;
            }
            Episode episode;
            episode.id = text(item, "ratingKey");
            if (movies) {
                episode.show_id = movies_id;
                episode.title = text(item, "title");
            } else {
                episode.show_id = text(item, "grandparentRatingKey");
                episode.title = text(item, "grandparentTitle");
                episode.episode_title = text(item, "title");
                // Plex uses the show title when the episode has no title of its own.
                if (episode.episode_title == episode.title) {
                    episode.episode_title.clear();
                }
                if (item.contains("parentIndex")) {
                    episode.season_number = (int)number(item, "parentIndex");
                }
                if (item.contains("index")) {
                    episode.episode_number = (int)number(item, "index");
                }
            }
            episode.summary = text(item, "summary");
            episode.full_summary = episode.summary;
            episode.content_rating = text(item, "contentRating");
            // A movie "thumb" is a poster. The header shows a wide image, so a movie uses its "art".
            std::string image = movies && !text(item, "art").empty() ? text(item, "art") : text(item, "thumb");
            episode.image_url = image_url(image, 480, 270);
            episode.duration = number(item, "duration") / 1000.0;
            episode.playback_time = number(item, "viewOffset") / 1000.0;
            episode.watched = number(item, "viewCount") > 0;
            episode.original_air_date = text(item, "originallyAvailableAt");
            episode.genres = tags(item, "Genre");
            episode.created_at_ms = number(item, "addedAt") * 1000;
            auto grab = text(*media, "mediaGrabStatus");
            episode.completed = grab.empty() || grab == "complete";
            episode.processed = true;
            const auto& parts = list(*media, "Part");
            if (!parts.empty()) {
                episode.media_key = text(parts[0], "key");
            }
            if (episode.id.empty() || episode.show_id.empty() || episode.media_key.empty()) {
                continue;
            }

            auto known = show_index.find(episode.show_id);
            if (known == show_index.end()) {
                Show show;
                show.id = episode.show_id;
                if (movies) {
                    show.name = section.title;
                    show.image_url = image_url(text(item, "thumb"), 480, 360);
                } else {
                    show.name = episode.title;
                    show.image_url = image_url(text(item, "grandparentThumb"), 480, 360);
                }
                show.created_at_ms = episode.created_at_ms;
                recordings.shows.push_back(std::move(show));
                known = show_index.emplace(episode.show_id, recordings.shows.size() - 1).first;
            }
            Show& show = recordings.shows[known->second];
            show.episode_count++;
            if (!episode.watched) {
                show.number_unwatched++;
            }
            show.last_recorded_at_ms = std::max(show.last_recorded_at_ms, episode.created_at_ms);
            show.created_at_ms = std::min(show.created_at_ms, episode.created_at_ms);
            recordings.episodes.push_back(std::move(episode));
        }
        start += (int64_t)items.size();
        int64_t total = number(page, "totalSize", start);
        if (items.empty() || start >= total) {
            break;
        }
    }
}

std::string Client::image_url(const std::string& path, int width, int height) const
{
    if (path.empty()) {
        return {};
    }
    if (path.rfind("http://", 0) == 0 || path.rfind("https://", 0) == 0) {
        return path;
    }
    return base_url_ + "/photo/:/transcode?width=" + std::to_string(width) + "&height=" + std::to_string(height) +
           "&minSize=1&upscale=1&url=" + encode(path);
}

StreamRequest Client::media_stream(const std::string& media_key) const
{
    StreamRequest stream;
    stream.url = base_url_ + media_key;
    stream.headers.push_back("X-Plex-Token: " + token_);
    return stream;
}

StreamRequest Client::transcoded_stream(const std::string& rating_key, const std::string& playback_session) const
{
    // After the stop of a conversion, start.m3u8 for the same item answers 400 for some minutes.
    // A decision request with the same query first prevents this. Plex Web also sends it.
    std::string path = transcode_path("/library/metadata/" + rating_key, playback_session, true);
    auto decision = path;
    decision.replace(decision.find("/start.m3u8"), std::string("/start.m3u8").size(), "/decision");
    request("GET", decision + "&" + client_query(playback_session, true, false), playback_session);
    StreamRequest stream;
    stream.url = base_url_ + path + "&" + client_query(playback_session, true, false);
    stream.headers.push_back("X-Plex-Token: " + token_);
    return stream;
}

std::vector<std::pair<double, double>> Client::commercial_markers(const std::string& rating_key) const
{
    const std::string path = "/library/metadata/" + escape_segment(rating_key);
    auto document = parse_body(request("GET", path + "?includeMarkers=1"), path);
    std::vector<std::pair<double, double>> breaks;
    for (const auto& item : list(container(document), "Metadata")) {
        for (const auto& marker : list(item, "Marker")) {
            if (text(marker, "type") != "commercial") {
                continue;
            }
            double start = number(marker, "startTimeOffset") / 1000.0;
            double end = number(marker, "endTimeOffset") / 1000.0;
            if (end > start) {
                breaks.emplace_back(start, end);
            }
        }
    }
    std::sort(breaks.begin(), breaks.end());
    return breaks;
}

void Client::stop_transcode(const std::string& playback_session) const
{
    try {
        request("GET", "/video/:/transcode/universal/stop?session=" + encode(playback_session));
    } catch (const ApiError& error) {
        // 404: the server ended the conversion already.
        if (error.status() != 404) {
            throw;
        }
    }
}

void Client::set_progress(const std::string& rating_key, int64_t time_ms) const
{
    request("GET", "/:/progress?key=" + encode(rating_key) + "&identifier=" + kLibraryIdentifier +
                       "&time=" + std::to_string(time_ms < 0 ? 0 : time_ms) + "&state=stopped");
}

void Client::set_watched(const std::string& rating_key, bool watched) const
{
    request("GET", std::string(watched ? "/:/scrobble" : "/:/unscrobble") + "?key=" + encode(rating_key) +
                       "&identifier=" + kLibraryIdentifier);
}

}  // namespace twinlead::plex
