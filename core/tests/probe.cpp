// Reads a live server with the client and prints a summary.
// Usage: twinlead_probe http://<server>:8089
//        twinlead_probe --discover   (finds the servers on the local network)
//        twinlead_probe --psip <file.ts>   (prints the PSIP guide of a recorded RF channel)
//        twinlead_probe --plex http://<server>:32400   (prints the DVRs, channels and guide of Plex)
//
// The Plex option reads the token from the PLEX_TOKEN environment variable and the client
// identifier from PLEX_CLIENT_ID. It never prints the token.
//
// To record an RF channel with an HDHomeRun, for example for 30 seconds:
//   curl -m 30 -o rf.ts http://<hdhomerun>:5004/auto/ch<frequency in Hz>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <ctime>

#include <cstring>

#include "twinlead/channelsdvr/client.hpp"
#include "twinlead/channelsdvr/discovery.hpp"
#include "twinlead/plex/client.hpp"
#include "twinlead/hdhomerun/psip.hpp"

#include <fstream>
#include <map>
#include <vector>

namespace {

// Reads a recorded transport stream in pieces, as a live stream arrives, and prints the guide.
int printPsip(const char* path)
{
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        std::fprintf(stderr, "Cannot open %s\n", path);
        return 1;
    }
    twinlead::hdhomerun::psip::Parser parser;
    std::vector<char> buffer(64 * 1024);
    size_t bytes = 0;
    long complete_at = -1;
    while (file.read(buffer.data(), (std::streamsize)buffer.size()) || file.gcount() > 0) {
        parser.feed(reinterpret_cast<const uint8_t*>(buffer.data()), (size_t)file.gcount());
        bytes += (size_t)file.gcount();
        if (complete_at < 0 && parser.progress().events_complete()) {
            complete_at = (long)bytes;
        }
    }
    auto progress = parser.progress();
    std::printf("%zu packets, %zu bytes\n", parser.packets(), bytes);
    std::printf("EIT sections %d of %d, texts %d of %d\n", progress.eit_sections_seen, progress.eit_sections_expected,
                progress.texts_seen, progress.texts_expected);
    if (complete_at >= 0) {
        std::printf("All EIT sections after %.0f%% of the file\n", 100.0 * (double)complete_at / (double)bytes);
    }

    auto guide = parser.guide();
    std::map<uint16_t, std::vector<const twinlead::hdhomerun::psip::Event*>> by_source;
    for (const auto& event : guide.events) {
        by_source[event.source_id].push_back(&event);
    }
    for (const auto& channel : guide.channels) {
        const auto& events = by_source[channel.source_id];
        double hours = events.empty() ? 0
                       : (double)(events.back()->start + events.back()->duration_seconds - events.front()->start) / 3600;
        std::printf("\n%d.%d %s: %zu events, %.1f h\n", channel.major, channel.minor, channel.short_name.c_str(),
                    events.size(), hours);
        for (size_t i = 0; i < events.size() && i < 4; i++) {
            const auto* event = events[i];
            std::time_t start = (std::time_t)event->start;
            char when[32];
            std::strftime(when, sizeof(when), "%a %H:%M", std::localtime(&start));
            std::printf("  %s %4d min  %s%s%.60s\n", when, event->duration_seconds / 60, event->title.c_str(),
                        event->description.empty() ? "" : "  | ", event->description.c_str());
        }
    }
    return 0;
}

}  // namespace

template <typename F>
auto timed(const char* name, F call)
{
    auto start = std::chrono::steady_clock::now();
    auto result = call();
    auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count();
    std::printf("%-12s %5lld ms\n", name, static_cast<long long>(ms));
    return result;
}

// Prints the Live TV data of a Plex Media Server.
int printPlex(const char* url)
{
    const char* token = std::getenv("PLEX_TOKEN");
    const char* identifier = std::getenv("PLEX_CLIENT_ID");
    if (!token || !*token) {
        std::fprintf(stderr, "Set PLEX_TOKEN to the token of the server.\n");
        return 1;
    }
    twinlead::plex::ClientInfo info;
    info.identifier = identifier && *identifier ? identifier : twinlead::plex::new_identifier();
    info.version = "probe";
    twinlead::plex::Client client(url, token, info);

    std::printf("Server: %s\n", client.friendly_name().c_str());
    auto dvrs = client.dvrs();
    std::printf("DVRs: %zu\n", dvrs.size());
    for (const auto& dvr : dvrs) {
        std::printf("DVR %s, guide %s\n", dvr.key.c_str(), dvr.epg_identifier.c_str());
        for (const auto& device : dvr.devices) {
            std::printf("  %s %s: %d tuners, %s, %zu channel mappings\n", device.make.c_str(), device.model.c_str(),
                        device.tuners, device.status.c_str(), device.channels.size());
        }

        auto start = std::chrono::steady_clock::now();
        auto channels = client.channels(dvr);
        size_t visible = 0;
        for (const auto& channel : channels) {
            visible += channel.hidden ? 0 : 1;
        }
        std::printf("  Channels: %zu, %zu that a tuner can tune (%.1f s)\n", channels.size(), visible,
                    std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count());

        start = std::chrono::steady_clock::now();
        auto now = (int64_t)std::time(nullptr);
        auto guide = client.guide(dvr, now, 3 * 3600);
        size_t airings = 0;
        for (const auto& channel : guide) {
            airings += channel.airings.size();
        }
        std::printf("  Guide for 3 hours: %zu channels, %zu airings (%.1f s)\n", guide.size(), airings,
                    std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count());
        for (size_t i = 0; i < guide.size() && i < 3; i++) {
            const auto& channel = guide[i];
            std::printf("    %s %s:", channel.channel.number.c_str(), channel.channel.call_sign.c_str());
            for (size_t j = 0; j < channel.airings.size() && j < 3; j++) {
                const auto& airing = channel.airings[j];
                std::printf(" [%s%s%s, %d min]", airing.title.c_str(), airing.episode_title.empty() ? "" : ": ",
                            airing.episode_title.c_str(), airing.duration / 60);
            }
            std::printf("\n");
        }
    }
    return 0;
}

int main(int argc, char** argv)
{
    if (argc < 2) {
        std::fprintf(stderr, "Usage: twinlead_probe http://<server>:8089 | --discover | --psip <file.ts> | --plex http://<server>:32400\n");
        return 2;
    }

    if (std::strcmp(argv[1], "--plex") == 0 && argc >= 3) {
        try {
            return printPlex(argv[2]);
        } catch (const std::exception& error) {
            std::fprintf(stderr, "Error: %s\n", error.what());
            return 1;
        }
    }
    if (std::strcmp(argv[1], "--psip") == 0 && argc >= 3) {
        return printPsip(argv[2]);
    }

    if (std::strcmp(argv[1], "--discover") == 0) {
        auto servers = timed("discover", [] { return twinlead::channelsdvr::discover_servers(); });
        for (const auto& server : servers) {
            std::printf("  %s  %s  %s  %s\n", server.name.c_str(), server.url().c_str(), server.host.c_str(),
                        server.version.c_str());
        }
        return servers.empty() ? 1 : 0;
    }

    try {
        twinlead::channelsdvr::Client client(argv[1]);
        auto status = timed("status", [&] { return client.server_status(); });
        std::printf("  %s %s\n", status.name.c_str(), status.version.c_str());

        auto list = timed("channels", [&] { return client.channels(); });
        std::printf("  %zu channels\n", list.size());

        auto now = timed("guide/now", [&] { return client.guide_now(); });
        auto guide = timed("guide 3h", [&] { return client.guide(std::time(nullptr), 3 * 3600); });
        size_t airings = 0;
        for (const auto& g : guide) {
            airings += g.airings.size();
        }
        std::printf("  %zu channels, %zu airings\n", guide.size(), airings);

        auto episodes = timed("episodes", [&] { return client.episodes(); });
        std::printf("  %zu episodes\n", episodes.size());
        auto jobs = timed("jobs", [&] { return client.recording_jobs(); });
        std::printf("  %zu jobs\n", jobs.size());
    } catch (const std::exception& error) {
        std::fprintf(stderr, "error: %s\n", error.what());
        return 1;
    }
    return 0;
}
