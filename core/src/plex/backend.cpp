#include "twinlead/plex/backend.hpp"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <ctime>
#include <map>
#include <set>
#include <stdexcept>

#include "twinlead/search.hpp"

namespace twinlead::plex {
namespace {

// The time that the backend keeps the DVRs and their channels.
constexpr auto kLineupLifetime = std::chrono::minutes(30);

// A live stream on a Plex server. The server keeps the tuner for the session.
class PlexStream : public twinlead::LiveStream {
public:
    PlexStream(std::shared_ptr<Client> client, LiveSession session)
        : twinlead::LiveStream(client->live_stream(session)), client_(std::move(client)), session_(std::move(session))
    {
    }

    bool needs_reports() const override { return true; }

    void report(bool paused, int64_t position_ms) override
    {
        client_->timeline(session_, paused ? PlayState::Paused : PlayState::Playing, position_ms);
    }

    void stop() override
    {
        // Without the stopped state, the server shows the session as playing until its time limit.
        try {
            client_->timeline(session_, PlayState::Stopped, 0);
        } catch (const std::exception&) {
            // The stop requests below end the session also.
        }
        client_->stop(session_);
    }

private:
    std::shared_ptr<Client> client_;
    LiveSession session_;
};

// A recording that the server converts. The server keeps the conversion until stop().
class PlexTranscode : public twinlead::LiveStream {
public:
    PlexTranscode(std::shared_ptr<Client> client, const std::string& rating_key, std::string playback_session)
        : twinlead::LiveStream(client->transcoded_stream(rating_key, playback_session)),
          client_(std::move(client)),
          playback_session_(std::move(playback_session))
    {
    }

    void stop() override { client_->stop_transcode(playback_session_); }

private:
    std::shared_ptr<Client> client_;
    std::string playback_session_;
};

// The DVR recordings in the TV show and movie libraries of the server.
class PlexRecordings : public twinlead::Recordings {
public:
    explicit PlexRecordings(std::shared_ptr<Client> client) : client_(std::move(client)) {}

    RecordingList list() const override
    {
        RecordingList recordings;
        for (const auto& section : client_->library_sections()) {
            client_->add_recordings(section, recordings);
        }
        // Without the answer, the app does not offer a delete. The list still shows.
        try {
            can_delete_ = client_->media_deletion_allowed();
        } catch (const std::exception&) {
            can_delete_ = false;
        }
        return recordings;
    }

    // Known after list(). The server setting "Allow media deletion" is off by default.
    bool can_delete() const override { return can_delete_; }

    void delete_recording(const std::string& episode_id) const override { client_->delete_item(episode_id); }

    StreamRequest stream(const Episode& episode) const override { return client_->media_stream(episode.media_key); }

    bool loads_commercials() const override { return true; }

    std::vector<std::pair<double, double>> commercial_breaks(const Episode& episode) const override
    {
        return client_->commercial_markers(episode.id);
    }

    // With "Transcoded", the server converts the recording. Episode::id is the rating key.
    std::unique_ptr<twinlead::LiveStream> open(const Episode& episode, StreamFormat format) const override
    {
        if (format != StreamFormat::Transcoded) {
            return twinlead::Recordings::open(episode, format);
        }
        return std::make_unique<PlexTranscode>(client_, episode.id, new_identifier());
    }

    void set_position(const std::string& episode_id, int seconds, int duration_seconds) const override
    {
        (void)duration_seconds;
        client_->set_progress(episode_id, (int64_t)seconds * 1000);
    }

    void set_watched(const std::string& episode_id, bool watched) const override
    {
        client_->set_watched(episode_id, watched);
    }

private:
    std::shared_ptr<Client> client_;
    mutable std::atomic<bool> can_delete_{false};
};

}  // namespace

std::string strip_leading_zeros(const std::string& number)
{
    size_t zeros = 0;
    while (zeros < number.size() && number[zeros] == '0') {
        zeros++;
    }
    // Keep the last zero before a dot or at the end: "000" is "0", "00.1" is "0.1".
    if (zeros > 0 && (zeros == number.size() || number[zeros] == '.')) {
        zeros--;
    }
    // Change only a number: "0A" stays "0A".
    if (zeros == 0 || !std::isdigit(static_cast<unsigned char>(number[zeros]))) {
        return number;
    }
    return number.substr(zeros);
}

Backend::Backend(std::shared_ptr<Client> client, BackendOptions options)
    : client_(std::move(client)), options_(options), recordings_(std::make_shared<PlexRecordings>(client_))
{
}

std::vector<Backend::Lineup> Backend::lineups() const
{
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!lineups_.empty() && std::chrono::steady_clock::now() - lineups_time_ < kLineupLifetime) {
            return lineups_;
        }
    }
    // Send the requests without the lock. Two threads can send them at the same time, and the
    // last result stays.
    std::vector<Lineup> result;
    // The guide works without the favorites, for example when plex.tv does not answer.
    std::set<std::string> favorites;
    std::string machine;
    try {
        machine = machine_identifier();
        for (const auto& favorite : client_->favorite_channels()) {
            favorites.insert(favorite.source + " " + favorite.id);
        }
    } catch (const std::exception&) {
    }
    for (auto& dvr : client_->dvrs()) {
        if (dvr.epg_identifier.empty()) {
            continue;
        }
        Lineup lineup;
        lineup.channels = client_->channels(dvr);
        std::string source = favorite_source(machine, dvr);
        for (auto& channel : lineup.channels) {
            lineup.server_numbers[channel.id] = channel.number;
            channel.favorite = favorites.count(source + " " + channel.id) > 0;
        }
        if (options_.strip_leading_zeros) {
            for (auto& channel : lineup.channels) {
                channel.number = strip_leading_zeros(channel.number);
            }
        }
        lineup.dvr = std::move(dvr);
        result.push_back(std::move(lineup));
    }
    std::lock_guard<std::mutex> lock(mutex_);
    lineups_ = result;
    lineups_time_ = std::chrono::steady_clock::now();
    return result;
}

RecordingSettings Backend::recording_settings() const
{
    RecordingSettings settings;
    auto dvrs = client_->dvrs();
    if (!dvrs.empty()) {
        settings.padding = dvrs.front().padding;
    }
    return settings;
}

std::string Backend::machine_identifier() const
{
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!machine_identifier_.empty()) {
            return machine_identifier_;
        }
    }
    auto value = client_->machine_identifier();
    if (value.empty()) {
        throw std::runtime_error("The server has no machine identifier");
    }
    std::lock_guard<std::mutex> lock(mutex_);
    machine_identifier_ = value;
    return value;
}

bool Backend::set_favorite(const GuideChannelInfo& channel, bool favorite) const
{
    std::optional<Lineup> found;
    for (const auto& lineup : lineups()) {
        bool match = lineup.dvr.key == channel.device_id;
        if (!match && channel.device_id.empty()) {
            match = lineup.server_numbers.count(channel.id) > 0;
        }
        if (match) {
            found = lineup;
            break;
        }
    }
    if (!found) {
        throw std::runtime_error("The server has no DVR " + channel.device_id);
    }
    std::string source = favorite_source(machine_identifier(), found->dvr);

    // Read the list just before the change, so that a change in another app stays.
    auto list = client_->favorite_channels();
    list.erase(std::remove_if(list.begin(), list.end(),
                              [&](const FavoriteChannel& item) { return item.source == source && item.id == channel.id; }),
               list.end());
    if (favorite) {
        auto number = found->server_numbers.find(channel.id);
        list.push_back({source, channel.id, channel.name, channel.image,
                        number != found->server_numbers.end() ? number->second : channel.number});
    }
    client_->set_favorite_channels(list);

    // The guide gets the channels from the copy for some minutes. Change the copy too.
    std::lock_guard<std::mutex> lock(mutex_);
    for (auto& lineup : lineups_) {
        if (lineup.dvr.key != found->dvr.key) continue;
        for (auto& known : lineup.channels) {
            if (known.id == channel.id) known.favorite = favorite;
        }
    }
    return favorite;
}

std::vector<GuideChannel> Backend::guide(int64_t start_unix_seconds, int duration_seconds) const
{
    std::vector<GuideChannel> result;
    for (const auto& lineup : lineups()) {
        std::map<std::string, std::vector<Airing>> airings;
        for (auto& channel : client_->guide(lineup.dvr, start_unix_seconds, duration_seconds)) {
            airings[channel.channel.id] = std::move(channel.airings);
        }
        for (const auto& channel : lineup.channels) {
            GuideChannel entry;
            entry.channel = channel;
            auto found = airings.find(channel.id);
            if (found != airings.end()) {
                entry.airings = std::move(found->second);
            }
            result.push_back(std::move(entry));
        }
    }
    return result;
}

std::vector<GuideSearchResult> Backend::search_guide(const std::string& text) const
{
    auto query = trim_search_text(text);
    if (query.size() < kMinSearchLength) {
        return {};
    }
    std::vector<GuideSearchResult> results;
    for (const auto& lineup : lineups()) {
        std::map<std::string, const GuideChannelInfo*> channels;
        for (const auto& channel : lineup.channels) {
            if (!channel.hidden) {
                channels.emplace(channel.id, &channel);
            }
        }
        // The channels come in the order of the items, so the first channel of an airing is first.
        for (auto& entry : client_->search_guide(lineup.dvr, query)) {
            auto found = channels.find(entry.channel.id);
            if (found == channels.end()) {
                continue;
            }
            for (auto& airing : entry.airings) {
                GuideSearchResult result;
                result.channel = *found->second;
                result.airing = std::move(airing);
                result.airing.channel = found->second->number;
                results.push_back(std::move(result));
            }
        }
    }
    return finish_guide_search(std::move(results), (int64_t)std::time(nullptr));
}

std::unique_ptr<twinlead::LiveStream> Backend::open_channel(const GuideChannelInfo& channel, StreamFormat format) const
{
    // A channel from a scheduled recording has no DVR key. Then use the DVR that has the channel.
    for (const auto& lineup : lineups()) {
        bool match = lineup.dvr.key == channel.device_id;
        if (!match && channel.device_id.empty()) {
            match = std::any_of(lineup.channels.begin(), lineup.channels.end(),
                                [&](const GuideChannelInfo& known) { return known.id == channel.id; });
        }
        if (match) {
            auto session = client_->tune(lineup.dvr, channel.id, new_identifier());
            session.transcode = format == StreamFormat::Transcoded;
            return std::make_unique<PlexStream>(client_, std::move(session));
        }
    }
    throw TuneError("The server has no DVR " + channel.device_id);
}

std::vector<RecordingJob> Backend::scheduled_recordings() const
{
    auto jobs = client_->scheduled_recordings();
    // RecordingJob::channels keeps the numbers of the server, because the airings of the guide
    // also have them. Only the number that the app shows changes.
    if (options_.strip_leading_zeros) {
        for (auto& job : jobs) {
            if (job.airing) {
                job.airing->channel = strip_leading_zeros(job.airing->channel);
            }
        }
    }
    return jobs;
}

RecordingJob Backend::record_airing(const Airing& airing, const GuideChannelInfo& channel) const
{
    (void)channel;
    auto key = client_->record_airing(airing);
    // The server can record the airing on another channel of the same station. Find the job by
    // its subscription, or else by the program and the start time.
    for (auto& job : scheduled_recordings()) {
        bool same = !key.empty() ? job.subscription_id == key
                                 : job.airing && job.airing->program_id == airing.program_id &&
                                       job.airing->time == airing.time;
        if (same) {
            return std::move(job);
        }
    }
    throw std::runtime_error("The server did not schedule the recording.");
}

void Backend::cancel_recording(const RecordingJob& job) const
{
    if (!job.rule_id.empty() || job.subscription_id.empty()) {
        throw std::logic_error("the job is not a recording of one airing");
    }
    client_->delete_subscription(job.subscription_id);
}

std::optional<RecordingRule> Backend::series_recording(const Airing& airing) const
{
    return client_->series_subscription(airing.series_id);
}

RecordingRule Backend::record_series(const Airing& airing, const GuideChannelInfo& channel, bool new_only) const
{
    (void)channel;
    client_->record_series(airing, new_only);
    auto rule = client_->series_subscription(airing.series_id);
    if (!rule) {
        throw std::runtime_error("The server did not make the series recording.");
    }
    return *rule;
}

void Backend::cancel_series(const RecordingRule& rule) const
{
    client_->delete_subscription(rule.id);
}

}  // namespace twinlead::plex
