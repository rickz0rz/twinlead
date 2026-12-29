#include "app_config.hpp"
#include "catalog_store.hpp"

#include <borealis/core/logger.hpp>
#include <borealis/core/thread.hpp>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <functional>
#include <nlohmann/json.hpp>
#include <sys/stat.h>

#include "platform/profile.hpp"
#include "ui/image_cache.hpp"
#include "twinlead/channelsdvr/backend.hpp"
#include "twinlead/jellyfin/backend.hpp"
#include "twinlead/live_updates.hpp"
#include "twinlead/plex/backend.hpp"

namespace twinlead {
namespace {

std::shared_ptr<twinlead::Backend> g_backend;
AppConfig g_config;
brls::VoidEvent g_server_changed;
int g_server_generation = 0;
brls::VoidEvent g_schedule_changed;
brls::VoidEvent g_recordings_changed;
// The live updates of the current server. The number changes with each backend, so that a
// change of an old connection is not sent.
std::unique_ptr<twinlead::LiveUpdates> g_live;
int g_live_number = 0;
// The server-lost strip waits this long, so that a server that restarts does not show it.
constexpr long kServerLostDelayMs = 3000;
bool g_server_lost = false;
bool g_server_reachable = true;
size_t g_server_lost_task = 0;
brls::VoidEvent g_server_lost_changed;

void set_server_lost(bool lost)
{
    if (lost == g_server_lost) {
        return;
    }
    g_server_lost = lost;
    g_server_lost_changed.fire();
}

// Called on the UI thread with the state of the server of the live updates.
void set_server_reachable(bool reachable)
{
    g_server_reachable = reachable;
    if (g_server_lost_task) {
        brls::cancelDelay(g_server_lost_task);
        g_server_lost_task = 0;
    }
    if (reachable) {
        set_server_lost(false);
        return;
    }
    int number = g_live_number;
    g_server_lost_task = brls::delay(kServerLostDelayMs, [number]() {
        g_server_lost_task = 0;
        if (number == g_live_number && !g_server_reachable) {
            set_server_lost(true);
        }
    });
}

// The configuration file in the folder with the given name.
std::string config_file_path(const char* folder)
{
#ifdef __SWITCH__
    return std::string("sdmc:/config/") + folder + "/config.json";
#else
    const char* home = std::getenv("HOME");
    return std::string(home ? home : ".") + "/.config/" + folder + "/config.json";
#endif
}

// The name of the app was "channels-switch" before version 0.3.0.
constexpr const char* kOldFolder = "channels-switch";
constexpr const char* kFolder = "twinlead";

// True when the configuration file has no "servers" value.
bool servers_missing = false;

// Reads the configuration file into result. A missing file is not an error.
void read_config_file(AppConfig& result)
{
    std::ifstream file(result.config_path);
    if (!file) {
        return;
    }
    try {
        auto json = nlohmann::json::parse(file);
        result.server_type = json.value("server_type", "");
        result.server_url = json.value("server_url", "");
        result.server_token = json.value("server_token", "");
        result.plex_client_id = json.value("plex_client_id", "");
        result.server_name = json.value("server_name", "");
        result.server_user = json.value("server_user", "");
        result.jellyfin_device_id = json.value("jellyfin_device_id", "");
        result.log_file = json.value("log_file", "");
        result.play_url = json.value("play_url", "");
        result.mpv_log_level = json.value("mpv_log_level", "");
        result.hwdec = json.value("hwdec", "");
        result.deinterlace = json.value("deinterlace", "");
        result.audio_channels = json.value("audio_channels", "");
        result.theme = json.value("theme", "");
        // Version 0.6 and earlier used longer IDs for these themes.
        if (result.theme == "mediacenter7") result.theme = "mc7";
        if (result.theme == "mediacenterxp") result.theme = "mcxp";
        result.guide_filter = json.value("guide_filter", "");
        result.caption_style = json.value("caption_style", "");
        result.plex_channel_zeros = json.value("plex_channel_zeros", false);
        result.always_show_logos = json.value("always_show_logos", false);
        result.skip_commercials = json.value("skip_commercials", true);
        result.last_channel.number = json.value("last_channel", std::string());
        result.last_channel.id = json.value("last_channel_id", std::string());
        result.last_channel.device_id = json.value("last_channel_device", std::string());
        result.stream_format = json.value("stream_format", "");
        result.captions = json.value("captions", false);
        result.audio_language = json.value("audio_language", "");
        result.server_id = json.value("server_id", "");
        // An older version wrote no list. Then the list starts with the current server, and
        // load_config() writes it.
        servers_missing = !json.contains("servers");
        twinlead::SavedServer current;
        current.name = result.server_name;
        current.url = result.server_url;
        current.type = result.server_type;
        current.user = result.server_user;
        current.id = result.server_id;
        current.token = result.server_token;
        result.servers = twinlead::read_saved_servers(json, current);
    } catch (const std::exception& error) {
        brls::Logger::error("Cannot read {}: {}", result.config_path, error.what());
    }
}

// Makes each folder of the path of a file. A folder that exists is not an error.
void make_folders(const std::string& file)
{
    size_t position = file.find('/', file.find(":/") == std::string::npos ? 1 : file.find(":/") + 2);
    while (position != std::string::npos) {
        mkdir(file.substr(0, position).c_str(), 0755);
        position = file.find('/', position + 1);
    }
}

// Moves the configuration file of the old app name to the new folder, when the new folder has no
// file. Thus a user keeps the server and the settings after the change of the name.
void move_old_config(const std::string& path)
{
    std::string old = config_file_path(kOldFolder);
    if (std::ifstream(path) || !std::ifstream(old)) {
        return;
    }
    make_folders(path);
    if (std::rename(old.c_str(), path.c_str()) == 0) {
        brls::Logger::info("Moved {} to {}", old, path);
    } else {
        brls::Logger::warning("Cannot move {} to {}", old, path);
    }
}

// Changes values of the configuration file. It keeps the other values of the file.
bool save_values(const std::string& path, const std::function<void(nlohmann::json&)>& change)
{
    nlohmann::json json = nlohmann::json::object();
    if (std::ifstream file(path); file) {
        try {
            json = nlohmann::json::parse(file);
        } catch (const std::exception& error) {
            brls::Logger::warning("{} is not valid JSON. The app writes a new file: {}", path, error.what());
        }
    }
    if (!json.is_object()) {
        json = nlohmann::json::object();
    }
    change(json);

    make_folders(path);
    // Write a new file, then replace the old file, so a failure does not leave half a file.
    std::string temporary = path + ".new";
    {
        std::ofstream file(temporary, std::ios::trunc);
        if (!file) {
            return false;
        }
        file << json.dump(2) << "\n";
        if (!file) {
            return false;
        }
    }
    std::remove(path.c_str());
    return std::rename(temporary.c_str(), path.c_str()) == 0;
}

bool save_server(const AppConfig& config)
{
    return save_values(config.config_path, [&](nlohmann::json& json) {
        json["server_url"] = config.server_url;
        auto set_or_erase = [&json](const char* key, const std::string& value) {
            if (value.empty()) {
                json.erase(key);
            } else {
                json[key] = value;
            }
        };
        set_or_erase("server_name", config.server_name);
        set_or_erase("server_type", config.server_type);
        set_or_erase("server_token", config.server_token);
        set_or_erase("server_user", config.server_user);
        set_or_erase("server_id", config.server_id);
        json["servers"] = twinlead::saved_servers_json(config.servers);
    });
}

std::shared_ptr<twinlead::Backend> make_server_backend(const AppConfig& config)
{
    if (config.server_url.empty()) {
        return nullptr;
    }
    if (config.server_type == "plex") {
        auto client = std::make_shared<twinlead::plex::Client>(config.server_url, config.server_token,
                                                               plex_client_info());
        twinlead::plex::BackendOptions options;
        options.strip_leading_zeros = !config.plex_channel_zeros;
        return std::make_shared<twinlead::plex::Backend>(client, options);
    }
    if (config.server_type == "jellyfin") {
        auto client = std::make_shared<twinlead::jellyfin::Client>(config.server_url, jellyfin_client_info(),
                                                                   config.server_token, config.server_user);
        return std::make_shared<twinlead::jellyfin::Backend>(client);
    }
    auto client = std::make_shared<twinlead::channelsdvr::Client>(config.server_url);
    return std::make_shared<twinlead::channelsdvr::Backend>(client);
}

// The backend of the server. The player gives the stream format to each open request.
std::shared_ptr<twinlead::Backend> make_backend(const AppConfig& config)
{
    return make_server_backend(config);
}

// Keeps the backend. The images of a Plex library need the token. Images from other servers do
// not get it.
void start_live_updates()
{
    // Stopping a connection can take up to 1 second. Do it in the background.
    if (g_live) {
        brls::async([old = std::shared_ptr<twinlead::LiveUpdates>(std::move(g_live))]() {});
    }
    int number = ++g_live_number;
    // A new server, or no server: nothing is lost yet.
    set_server_reachable(true);
    auto feed = g_backend ? g_backend->live_feed() : std::nullopt;
    if (!feed) {
        return;
    }
    auto onChange = [number](int changes) {
        brls::sync([number, changes]() {
            if (number != g_live_number) {
                return;
            }
            brls::Logger::info("Live update: {}{}", changes & twinlead::kScheduleChange ? "schedule " : "",
                               changes & twinlead::kRecordingsChange ? "recordings" : "");
            if (changes & twinlead::kScheduleChange) g_schedule_changed.fire();
            if (changes & twinlead::kRecordingsChange) {
                invalidate_recording_catalog();
                g_recordings_changed.fire();
            }
        });
    };
    // The messages have no token and no URL.
    auto onLog = [](const std::string& text) { brls::Logger::info("{}", text); };
    auto onReachable = [number](bool reachable) {
        brls::sync([number, reachable]() {
            if (number != g_live_number) {
                return;
            }
            brls::Logger::info("Live updates: the server is {}", reachable ? "reachable" : "not reachable");
            set_server_reachable(reachable);
        });
    };
    g_live = std::make_unique<twinlead::LiveUpdates>(std::move(*feed), onChange, onLog, onReachable);
}

void set_backend(std::shared_ptr<twinlead::Backend> backend)
{
    invalidate_recording_catalog();
    g_backend = std::move(backend);
    ++g_server_generation;
    start_live_updates();
    if (g_backend && g_config.server_type == "plex") {
        std::string prefix = g_config.server_url;
        while (!prefix.empty() && prefix.back() == '/') {
            prefix.pop_back();
        }
        ImageCache::setServerHeaders(prefix + "/", {"X-Plex-Token: " + g_config.server_token});
    } else {
        ImageCache::setServerHeaders("", {});
    }
}

// Uses the server of g_config and writes it to the configuration file.
bool change_server()
{
    brls::Logger::info("Use the {} server {}", g_config.server_type.empty() ? "channels" : g_config.server_type,
                       g_config.server_url);
    set_backend(make_backend(g_config));
    twinlead::put_first(g_config.servers, current_server());
    bool saved = save_server(g_config);
    if (!saved) {
        brls::Logger::error("Cannot write {}", g_config.config_path);
    }
    g_server_changed.fire();
    return saved;
}

}  // namespace

AppConfig load_config(int argc, char* argv[])
{
    AppConfig result;
    result.config_path = config_file_path(kFolder);
    move_old_config(result.config_path);
    read_config_file(result);

#ifndef __SWITCH__
    if (const char* env = std::getenv("TWINLEAD_SERVER"); env && *env) {
        result.server_url = env;
        result.server_name.clear();
        result.server_type.clear();
        result.server_token.clear();
        result.server_user.clear();
    }
#endif

    for (int i = 1; i + 1 < argc; i++) {
        if (std::strcmp(argv[i], "-s") == 0) {
            result.server_url = argv[i + 1];
            result.server_name.clear();
            result.server_type.clear();
            result.server_token.clear();
            result.server_user.clear();
        } else if (std::strcmp(argv[i], "-p") == 0) {
            result.play_url = argv[i + 1];
        }
    }

    if (servers_missing && !result.servers.empty()) {
        auto servers = twinlead::saved_servers_json(result.servers);
        if (!save_values(result.config_path, [&](nlohmann::json& json) { json["servers"] = servers; })) {
            brls::Logger::error("Cannot write {}", result.config_path);
        }
    }
    return result;
}

std::shared_ptr<twinlead::Backend> backend() { return g_backend; }

int server_generation() { return g_server_generation; }

void start_backend() { set_backend(make_backend(g_config)); }

std::shared_ptr<twinlead::Recordings> recordings() { return g_backend ? g_backend->recordings() : nullptr; }

std::shared_ptr<twinlead::channelsdvr::Client> client() { return g_backend ? g_backend->channels_dvr() : nullptr; }

namespace {

std::string platform_name()
{
#if defined(__SWITCH__)
    return "Nintendo Switch";
#elif defined(__APPLE__)
    return "macOS";
#else
    return "Linux";
#endif
}

// The name of the device in the device list of the server or the account.
std::string device_name()
{
    return platform::profile() == platform::Profile::SteamDeck ? "Steam Deck" : platform_name();
}

}  // namespace

twinlead::jellyfin::ClientInfo jellyfin_client_info()
{
    if (g_config.jellyfin_device_id.empty()) {
        g_config.jellyfin_device_id = twinlead::plex::new_identifier();
        std::string id = g_config.jellyfin_device_id;
        if (!save_values(g_config.config_path, [&id](nlohmann::json& json) { json["jellyfin_device_id"] = id; })) {
            brls::Logger::error("Cannot write {}", g_config.config_path);
        }
    }
    twinlead::jellyfin::ClientInfo info;
    info.device = device_name();
    info.device_id = g_config.jellyfin_device_id;
    info.version = APP_VERSION;
    return info;
}

twinlead::plex::ClientInfo plex_client_info()
{
    if (g_config.plex_client_id.empty()) {
        g_config.plex_client_id = twinlead::plex::new_identifier();
        std::string id = g_config.plex_client_id;
        if (!save_values(g_config.config_path, [&id](nlohmann::json& json) { json["plex_client_id"] = id; })) {
            brls::Logger::error("Cannot write {}", g_config.config_path);
        }
    }
    twinlead::plex::ClientInfo info;
    info.identifier = g_config.plex_client_id;
    info.version = APP_VERSION;
    info.platform = platform_name();
    info.device_name = device_name();
    return info;
}

bool use_server(const std::string& url, const std::string& name)
{
    g_config.server_type.clear();
    g_config.server_url = url;
    g_config.server_name = name;
    g_config.server_token.clear();
    g_config.server_user.clear();
    g_config.server_id.clear();
    return change_server();
}

bool use_plex_server(const std::string& url, const std::string& name, const std::string& token,
                     const std::string& id)
{
    g_config.server_type = "plex";
    g_config.server_url = url;
    g_config.server_name = name;
    g_config.server_token = token;
    g_config.server_user.clear();
    g_config.server_id = id;
    return change_server();
}

bool use_jellyfin_server(const std::string& url, const std::string& name, const std::string& token,
                         const std::string& user_id)
{
    g_config.server_type = "jellyfin";
    g_config.server_url = url;
    g_config.server_name = name;
    g_config.server_token = token;
    g_config.server_user = user_id;
    g_config.server_id.clear();
    return change_server();
}

bool use_saved_server(const twinlead::SavedServer& server)
{
    g_config.server_type = server.type == "channels" ? "" : server.type;
    g_config.server_url = server.url;
    g_config.server_name = server.name;
    g_config.server_token = server.token;
    g_config.server_user = server.user;
    g_config.server_id = server.id;
    return change_server();
}

bool forget_saved_server(const twinlead::SavedServer& server)
{
    brls::Logger::info("Forget the {} server {}", server.type.empty() ? "channels" : server.type, server.url);
    twinlead::forget_server(g_config.servers, server);
    auto servers = twinlead::saved_servers_json(g_config.servers);
    bool saved = save_values(g_config.config_path, [&](nlohmann::json& json) { json["servers"] = servers; });
    if (!saved) {
        brls::Logger::error("Cannot write {}", g_config.config_path);
    }
    return saved;
}

twinlead::SavedServer current_server()
{
    twinlead::SavedServer server;
    server.name = g_config.server_name;
    server.url = g_config.server_url;
    server.type = g_config.server_type;
    server.user = g_config.server_user;
    server.id = g_config.server_id;
    server.token = g_config.server_token;
    return server;
}

brls::VoidEvent* server_changed() { return &g_server_changed; }
brls::VoidEvent* schedule_changed() { return &g_schedule_changed; }
brls::VoidEvent* recordings_changed() { return &g_recordings_changed; }

void stop_live_updates()
{
    ++g_live_number;
    g_live.reset();
}

brls::VoidEvent* guide_refresh_requested()
{
    static brls::VoidEvent event;
    return &event;
}

const AppConfig& config() { return g_config; }
void set_config(AppConfig config) { g_config = std::move(config); }

bool save_theme(const std::string& theme)
{
    g_config.theme = theme;
    bool saved = save_values(g_config.config_path, [&](nlohmann::json& json) { json["theme"] = theme; });
    if (!saved) {
        brls::Logger::error("Cannot write {}", g_config.config_path);
    }
    return saved;
}

bool save_caption_style(const std::string& style)
{
    g_config.caption_style = style;
    bool saved = save_values(g_config.config_path, [&](nlohmann::json& json) { json["caption_style"] = style; });
    if (!saved) {
        brls::Logger::error("Cannot write {}", g_config.config_path);
    }
    return saved;
}

bool save_captions(bool on)
{
    if (g_config.captions == on) {
        return true;
    }
    g_config.captions = on;
    bool saved = save_values(g_config.config_path, [&](nlohmann::json& json) { json["captions"] = on; });
    if (!saved) {
        brls::Logger::error("Cannot write {}", g_config.config_path);
    }
    return saved;
}

bool save_audio_language(const std::string& language)
{
    if (g_config.audio_language == language) {
        return true;
    }
    g_config.audio_language = language;
    bool saved = save_values(g_config.config_path, [&](nlohmann::json& json) { json["audio_language"] = language; });
    if (!saved) {
        brls::Logger::error("Cannot write {}", g_config.config_path);
    }
    return saved;
}

bool save_plex_channel_zeros(bool keep)
{
    g_config.plex_channel_zeros = keep;
    bool saved = save_values(g_config.config_path, [&](nlohmann::json& json) { json["plex_channel_zeros"] = keep; });
    if (!saved) {
        brls::Logger::error("Cannot write {}", g_config.config_path);
    }
    set_backend(make_backend(g_config));
    g_server_changed.fire();
    return saved;
}

bool save_always_show_logos(bool show)
{
    g_config.always_show_logos = show;
    bool saved = save_values(g_config.config_path, [&](nlohmann::json& json) { json["always_show_logos"] = show; });
    if (!saved) {
        brls::Logger::error("Cannot write {}", g_config.config_path);
    }
    return saved;
}

namespace {
// The channel for the guide to focus. Empty after the guide took it.
GuideChannelInfo g_played_channel;
bool g_played_channel_set = false;
}  // namespace

void channel_played(const GuideChannelInfo& channel)
{
    if (channel.number.empty()) return;
    g_played_channel = channel;
    g_played_channel_set = true;
    if (g_config.last_channel.number == channel.number && channel_key(g_config.last_channel) == channel_key(channel)) {
        return;
    }
    g_config.last_channel = channel;
    save_values(g_config.config_path, [&](nlohmann::json& json) {
        json["last_channel"] = channel.number;
        json["last_channel_id"] = channel.id;
        json["last_channel_device"] = channel.device_id;
    });
}

GuideChannelInfo take_played_channel()
{
    auto channel = g_played_channel_set ? g_played_channel : g_config.last_channel;
    g_played_channel = {};
    g_played_channel_set = true;
    return channel;
}

bool server_lost() { return g_server_lost; }

brls::VoidEvent* server_lost_changed() { return &g_server_lost_changed; }

brls::VoidEvent* player_closed()
{
    static brls::VoidEvent event;
    return &event;
}

bool save_skip_commercials(bool skip)
{
    g_config.skip_commercials = skip;
    bool saved = save_values(g_config.config_path, [&](nlohmann::json& json) { json["skip_commercials"] = skip; });
    if (!saved) {
        brls::Logger::error("Cannot write {}", g_config.config_path);
    }
    return saved;
}

twinlead::StreamFormat saved_stream_format()
{
    return g_config.stream_format == "hls" ? twinlead::StreamFormat::Transcoded : twinlead::StreamFormat::Original;
}

namespace {

SavedServer* saved_current_server()
{
    auto current = current_server();
    for (auto& server : g_config.servers) {
        if (same_server(server, current) && server.user == current.user) return &server;
    }
    return nullptr;
}

}  // namespace

bool can_save_channel_format()
{
    return g_backend && g_backend->can_transcode() && saved_current_server();
}

std::optional<StreamFormat> channel_format(const GuideChannelInfo& channel)
{
    if (auto* server = saved_current_server()) {
        auto it = server->transcode_channel.find(channel_key(channel));
        if (it != server->transcode_channel.end()) {
            return it->second ? StreamFormat::Transcoded : StreamFormat::Original;
        }
    }
    return std::nullopt;
}

bool save_channel_format(const GuideChannelInfo& channel, std::optional<StreamFormat> format)
{
    auto* server = saved_current_server();
    if (!server) return false;
    auto key = channel_key(channel);
    auto before = server->transcode_channel;
    if (format) {
        server->transcode_channel[key] = *format == StreamFormat::Transcoded;
    } else {
        server->transcode_channel.erase(key);
    }
    bool ok = save_values(g_config.config_path, [](nlohmann::json& json) {
        json["servers"] = saved_servers_json(g_config.servers);
    });
    if (!ok) server->transcode_channel = std::move(before);
    return ok;
}

bool save_stream_format(const std::string& format)
{
    g_config.stream_format = format;
    bool saved = save_values(g_config.config_path, [&](nlohmann::json& json) { json["stream_format"] = format; });
    if (!saved) {
        brls::Logger::error("Cannot write {}", g_config.config_path);
    }
    return saved;
}

bool save_guide_filter(const std::string& filter)
{
    g_config.guide_filter = filter;
    bool saved = save_values(g_config.config_path, [&](nlohmann::json& json) { json["guide_filter"] = filter; });
    if (!saved) {
        brls::Logger::error("Cannot write {}", g_config.config_path);
    }
    return saved;
}

}  // namespace twinlead
