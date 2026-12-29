// The configuration of the app: the server URL and the client that uses it.

#pragma once

#include <borealis/core/event.hpp>
#include <borealis/core/view.hpp>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "twinlead/backend.hpp"
#include "twinlead/channelsdvr/client.hpp"
#include "twinlead/jellyfin/client.hpp"
#include "twinlead/plex/client.hpp"
#include "twinlead/saved_servers.hpp"

namespace twinlead {

struct AppConfig {
    // The type of the server: "channels" (the default), "jellyfin" or "plex".
    std::string server_type;
    // The server root, for example "http://192.0.2.10:8089". Empty when no server is chosen.
    std::string server_url;
    // The access token of a Plex or Jellyfin server. The file on the SD card is not encrypted.
    std::string server_token;
    // The user identifier of a Jellyfin server.
    std::string server_user;
    // The machine identifier of a Plex server. Empty for other server types.
    std::string server_id;
    // The servers that the app used before, the last used first (saved_servers.hpp). The current
    // server is in the list too.
    std::vector<twinlead::SavedServer> servers;
    // The DeviceId of this installation for Jellyfin. The app makes it at the first Jellyfin
    // sign-in.
    std::string jellyfin_device_id;
    // The X-Plex-Client-Identifier of this installation. The app makes it at the first Plex
    // sign-in.
    std::string plex_client_id;
    // The name of the server, for example "Living Room". Empty for an address that was typed.
    std::string server_name;
    // The configuration file that the app read, or the file that it looked for.
    std::string config_path;
    // An optional file for the log, from the "log_file" value of the configuration file.
    // It is useful on the Switch without nxlink, and in an emulator.
    std::string log_file;
    // An optional stream that the player opens at start, from "-p <url>" or the "play_url" value.
    // It is for tests, for example in an emulator that cannot send input.
    std::string play_url;
    // The mpv log level, from the "mpv_log_level" value: for example "info" (the default), "v" or "debug".
    std::string mpv_log_level;
    // The mpv "hwdec" and "deinterlace" values. Empty values select the defaults of the platform.
    // Ryujinx needs "hwdec": "no", because it cannot decode MPEG-2 in its NVDEC emulation.
    std::string hwdec;
    std::string deinterlace;
    // The mpv "audio-channels" value. An empty value selects the default of the platform.
    std::string audio_channels;
    // The theme: "purple" (the default), "dark", "light", "system", or the file name of a theme in
    // the "themes" folder of the configuration, without ".json".
    std::string theme;
    // The channel filter of the guide: a twinlead::filter_id value such as "hd", or
    // "collection:<slug>" for a channel collection. Empty means all channels.
    std::string guide_filter;
    // The style of the captions: "outline" (the default, text with a black outline) or
    // "background" (text on black boxes, as on a TV).
    std::string caption_style;
    // Plex lineups can have channel numbers such as "002". When false (the default), the guide
    // shows "2", as Channels DVR does. From the "plex_channel_zeros" value.
    bool plex_channel_zeros = false;
    // In a theme that shows channel names, the guide shows the channel logos instead. From the
    // "always_show_logos" value.
    bool always_show_logos = false;
    // The start value of the automatic commercial skip of the player. From the "skip_commercials"
    // value.
    bool skip_commercials = true;
    // The live channel that played last. The guide focuses it. From the "last_channel",
    // "last_channel_id" and "last_channel_device" keys. Empty before the first channel.
    GuideChannelInfo last_channel;
    // The stream of a Channels DVR server: empty (the default, the original MPEG-TS) or "hls" (HLS
    // that the server transcodes). From the "stream_format" value.
    std::string stream_format;
    // True shows the captions when the player starts. The player saves the last state. From the
    // "captions" value.
    bool captions = false;
    // The language of the audio track that the viewer selected last, for example "spa". The
    // player selects a track in this language when the stream has one. Empty selects the default
    // track. From the "audio_language" value.
    std::string audio_language;
};

// Reads the configuration. The first source that has a server URL wins:
//   1. The "-s <url>" argument.
//   2. The TWINLEAD_SERVER environment variable (desktop only).
//   3. The "server_url" value of the configuration file.
// The configuration file is sdmc:/config/twinlead/config.json on the Switch and
// ~/.config/twinlead/config.json on the desktop.
AppConfig load_config(int argc, char* argv[]);

// The backend for the configured server, or null when no server is configured.
std::shared_ptr<twinlead::Backend> backend();
// Changes each time that the app uses a new backend: for another server, another account or other
// backend options. Capture it with the backend before a request. If it changed when the result
// arrives, the result is from an old server. Do not show it.
int server_generation();
// Makes the backend of the server of the configuration. Call it after set_config().
void start_backend();

// The recordings of the backend. It is null when no server is configured, and for a server type
// that has no recordings in the app.
std::shared_ptr<twinlead::Recordings> recordings();

// The Channels DVR client of the backend. It is null when no server is configured, and for a
// server that is not a Channels DVR server. The recording schedule, favorites and channel
// collections use it.
std::shared_ptr<twinlead::channelsdvr::Client> client();

// The X-Plex-* values of this installation. The first call makes the client identifier and writes
// it to the configuration file.
twinlead::plex::ClientInfo plex_client_info();
// The values of the Jellyfin Authorization header of this installation. The first call makes the
// device identifier and writes it to the configuration file.
twinlead::jellyfin::ClientInfo jellyfin_client_info();

// Uses a new Channels DVR server: makes its backend, writes it to the configuration file and
// sends server_changed(). Returns false when the app cannot write the file. The app then still
// uses the server until it stops.
bool use_server(const std::string& url, const std::string& name);
// The same for a Plex server. token is the access token of the server, and id is its machine
// identifier.
bool use_plex_server(const std::string& url, const std::string& name, const std::string& token,
                     const std::string& id);
// The same for a Jellyfin server. user_id is the user of the token.
bool use_jellyfin_server(const std::string& url, const std::string& name, const std::string& token,
                         const std::string& user_id);

// Uses a saved server with its saved token, with no sign-in.
bool use_saved_server(const twinlead::SavedServer& server);
// Removes a server from the saved servers, with its token. The current server stays in use.
bool forget_saved_server(const twinlead::SavedServer& server);
// The current server as an entry of the saved servers.
twinlead::SavedServer current_server();

// Sent after use_server() changes the server.
brls::VoidEvent* server_changed();

// Sent on the main thread when the server tells the app that the recording schedule changed, or
// that the recordings changed (live updates). After the connection opens again, both are sent.
brls::VoidEvent* schedule_changed();
brls::VoidEvent* recordings_changed();
// Closes the live updates connection. Call it before the app stops.
void stop_live_updates();
// True when the live updates could not reach the server for 3 seconds. The live updates try
// again, and the value is false again when the server answers.
bool server_lost();
// Fired when server_lost() changes. When the server is back, the screens load again.
brls::VoidEvent* server_lost_changed();

// Sent when the person asks for the guide again, from the settings.
brls::VoidEvent* guide_refresh_requested();

// Writes the theme to the configuration file. Returns false when the app cannot write the file.
bool save_theme(const std::string& theme);
// Writes the channel filter of the guide to the configuration file.
bool save_guide_filter(const std::string& filter);
// Writes the caption style to the configuration file.
bool save_caption_style(const std::string& style);
// Writes the plex_channel_zeros value, makes the backend again and sends server_changed(), so
// that the guide gets the channels again.
bool save_plex_channel_zeros(bool keep);

// Write these values to the configuration file. They return false when the app cannot write the file.
bool save_always_show_logos(bool show);
bool save_skip_commercials(bool skip);
// The player calls it when a live channel shows video. It saves last_channel, and the guide focuses
// the channel when it shows next.
void channel_played(const GuideChannelInfo& channel);
// The channel that played since the last call, once. At the start of the app, last_channel.
// Empty when there is none.
GuideChannelInfo take_played_channel();
// Fired when the player closes.
brls::VoidEvent* player_closed();
bool save_stream_format(const std::string& format);
// Writes the caption state of the player to the configuration file.
bool save_captions(bool on);
// Writes the language of the selected audio track to the configuration file.
bool save_audio_language(const std::string& language);
// A temporary format takes priority over a channel preference, then the default in Settings.
twinlead::StreamFormat saved_stream_format();
bool can_save_channel_format();
std::optional<StreamFormat> channel_format(const GuideChannelInfo& channel);
bool save_channel_format(const GuideChannelInfo& channel, std::optional<StreamFormat> format);

const AppConfig& config();
void set_config(AppConfig config);

}  // namespace twinlead
