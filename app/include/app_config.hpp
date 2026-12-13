// The configuration of the app: the server URL and the client that uses it.

#pragma once

#include <borealis/core/event.hpp>
#include <borealis/core/view.hpp>
#include <memory>
#include <string>

#include "twinlead/channelsdvr/client.hpp"

namespace twinlead {

struct AppConfig {
    // The server root, for example "http://192.0.2.10:8089". Empty when no server is chosen.
    std::string server_url;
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
    // The theme: "purple" (the default), "dark", "light" or "system".
    std::string theme;
    // The channel filter of the guide: a twinlead::filter_id value such as "hd", or
    // "collection:<slug>" for a channel collection. Empty means all channels.
    std::string guide_filter;
    // The style of the captions: "outline" (the default, text with a black outline) or
    // "background" (text on black boxes, as on a TV).
    std::string caption_style;
};

// Reads the configuration. The first source that has a server URL wins:
//   1. The "-s <url>" argument.
//   2. The TWINLEAD_SERVER environment variable (desktop only).
//   3. The "server_url" value of the configuration file.
// The configuration file is sdmc:/config/twinlead/config.json on the Switch and
// ~/.config/twinlead/config.json on the desktop.
AppConfig load_config(int argc, char* argv[]);

// The client for the configured server, or null when no server is configured.
std::shared_ptr<twinlead::channelsdvr::Client> client();
void set_client(std::shared_ptr<twinlead::channelsdvr::Client> client);

// Uses a new server: makes its client, writes it to the configuration file and sends
// server_changed(). Returns false when the app cannot write the file. The app then still uses the
// server until it stops.
bool use_server(const std::string& url, const std::string& name);

// Sent after use_server() changes the server.
brls::VoidEvent* server_changed();

// Writes the theme to the configuration file. Returns false when the app cannot write the file.
bool save_theme(const std::string& theme);
// Writes the channel filter of the guide to the configuration file.
bool save_guide_filter(const std::string& filter);
// Writes the caption style to the configuration file.
bool save_caption_style(const std::string& style);

const AppConfig& config();
void set_config(AppConfig config);

}  // namespace twinlead
