#include "twinlead/jellyfin/backend.hpp"

#include <algorithm>
#include <atomic>
#include <map>
#include <ctime>
#include <stdexcept>

#include "twinlead/search.hpp"

namespace twinlead::jellyfin {
namespace {

// The time that the backend keeps the channels.
constexpr auto kChannelLifetime = std::chrono::minutes(30);

// A live stream on a Jellyfin server. The server keeps the tuner until close().
class JellyfinStream : public twinlead::LiveStream {
public:
    JellyfinStream(std::shared_ptr<Client> client, LiveSession session)
        : twinlead::LiveStream(client->live_stream(session)), client_(std::move(client)), session_(std::move(session))
    {
    }

    bool needs_reports() const override { return true; }

    void report(bool paused, int64_t position_ms) override
    {
        // The first report starts the playback session. The server then shows it in its dashboard.
        PlayState state = paused ? PlayState::Paused : PlayState::Playing;
        if (!started_) {
            state = PlayState::Started;
        }
        client_->report(session_, state, position_ms);
        started_ = true;
    }

    void stop() override { client_->close(session_); }

private:
    std::shared_ptr<Client> client_;
    LiveSession session_;
    bool started_ = false;
};

// A recording that the server converts. The server keeps the conversion until stop().
class JellyfinTranscode : public twinlead::LiveStream {
public:
    JellyfinTranscode(std::shared_ptr<Client> client, LiveSession session)
        : twinlead::LiveStream(client->live_stream(session)), client_(std::move(client)), session_(std::move(session))
    {
    }

    void stop() override { client_->close(session_); }

private:
    std::shared_ptr<Client> client_;
    LiveSession session_;
};

// The recordings of the user.
class JellyfinRecordings : public twinlead::Recordings {
public:
    explicit JellyfinRecordings(std::shared_ptr<Client> client) : client_(std::move(client)) {}

    RecordingList list() const override
    {
        bool allowed = false;
        auto result = client_->recordings(&allowed);
        can_delete_ = allowed;
        return result;
    }

    // Known after list(). The policy of the user must allow deletes.
    bool can_delete() const override { return can_delete_; }

    void delete_recording(const std::string& episode_id) const override { client_->delete_item(episode_id); }

    StreamRequest stream(const Episode& episode) const override { return client_->recording_stream(episode); }

    bool loads_commercials() const override { return true; }

    std::vector<std::pair<double, double>> commercial_breaks(const Episode& episode) const override
    {
        return client_->commercial_segments(episode.id);
    }

    // With "Transcoded", the server converts the recording.
    std::unique_ptr<twinlead::LiveStream> open(const Episode& episode, StreamFormat format) const override
    {
        if (format != StreamFormat::Transcoded) {
            return twinlead::Recordings::open(episode, format);
        }
        return std::make_unique<JellyfinTranscode>(client_, client_->open_recording(episode));
    }

    void set_position(const std::string& episode_id, int seconds, int duration_seconds) const override
    {
        (void)duration_seconds;
        client_->set_position(episode_id, (int64_t)seconds * 1000);
    }

    void set_watched(const std::string& episode_id, bool watched) const override
    {
        client_->set_played(episode_id, watched);
        if (!watched) {
            // "Not played" keeps a position that the item had before.
            client_->set_position(episode_id, 0);
        }
    }

private:
    std::shared_ptr<Client> client_;
    mutable std::atomic<bool> can_delete_{false};
};

}  // namespace

Backend::Backend(std::shared_ptr<Client> client)
    : client_(std::move(client)), recordings_(std::make_shared<JellyfinRecordings>(client_))
{
}

std::vector<GuideChannelInfo> Backend::channels() const
{
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!channels_.empty() && std::chrono::steady_clock::now() - channels_time_ < kChannelLifetime) {
            return channels_;
        }
    }
    // Send the request without the lock. Two threads can send it at the same time, and the last
    // result stays.
    auto result = client_->channels();
    std::lock_guard<std::mutex> lock(mutex_);
    channels_ = result;
    channels_time_ = std::chrono::steady_clock::now();
    return result;
}

bool Backend::set_favorite(const GuideChannelInfo& channel, bool favorite) const
{
    bool now = client_->set_favorite(channel.id, favorite);
    // The guide gets the channels from the copy for some minutes. Change the copy too.
    std::lock_guard<std::mutex> lock(mutex_);
    for (auto& known : channels_) {
        if (known.id == channel.id) {
            known.favorite = now;
        }
    }
    return now;
}

std::vector<GuideChannel> Backend::guide(int64_t start_unix_seconds, int duration_seconds) const
{
    auto all = channels();
    std::map<std::string, std::string> numbers;
    for (const auto& channel : all) {
        numbers[channel.id] = channel.number;
    }
    auto programs = client_->programs(start_unix_seconds, duration_seconds, numbers);
    std::vector<GuideChannel> result;
    result.reserve(all.size());
    for (auto& channel : all) {
        GuideChannel entry;
        entry.channel = std::move(channel);
        auto found = programs.find(entry.channel.id);
        if (found != programs.end()) {
            entry.airings = std::move(found->second);
        }
        result.push_back(std::move(entry));
    }
    return result;
}

std::vector<GuideSearchResult> Backend::search_guide(const std::string& text) const
{
    auto query = trim_search_text(text);
    if (query.size() < kMinSearchLength) {
        return {};
    }
    std::map<std::string, GuideChannelInfo> channels;
    for (auto& channel : this->channels()) {
        if (!channel.hidden) {
            channels.emplace(channel.id, std::move(channel));
        }
    }
    std::vector<GuideSearchResult> results;
    for (auto& [channel_id, airing] : client_->search_programs(query)) {
        auto found = channels.find(channel_id);
        if (found == channels.end()) {
            continue;
        }
        GuideSearchResult result;
        result.channel = found->second;
        result.airing = std::move(airing);
        result.airing.channel = found->second.number;
        results.push_back(std::move(result));
    }
    return finish_guide_search(std::move(results), (int64_t)std::time(nullptr));
}

std::vector<RecordingJob> Backend::scheduled_recordings() const
{
    std::map<std::string, std::string> numbers;
    for (const auto& channel : channels()) {
        numbers[channel.id] = channel.number;
    }
    return client_->timers(numbers);
}

RecordingJob Backend::record_airing(const Airing& airing, const GuideChannelInfo& channel) const
{
    (void)channel;
    client_->record_program(airing.program_id);
    for (auto& job : scheduled_recordings()) {
        if (job.airing && job.airing->program_id == airing.program_id) {
            return std::move(job);
        }
    }
    throw std::runtime_error("The server did not schedule the recording.");
}

void Backend::cancel_recording(const RecordingJob& job) const
{
    if (!job.rule_id.empty()) {
        throw std::logic_error("the job is not a recording of one airing");
    }
    client_->cancel_timer(job.id);
}

bool Backend::can_record_series(const Airing& airing) const
{
    return std::find(airing.categories.begin(), airing.categories.end(), "Series") != airing.categories.end();
}

std::optional<RecordingRule> Backend::series_recording(const Airing& airing) const
{
    return client_->series_timer(airing.program_id);
}

RecordingRule Backend::record_series(const Airing& airing, const GuideChannelInfo& channel, bool new_only) const
{
    (void)channel;
    client_->record_series(airing.program_id, new_only);
    auto rule = client_->series_timer(airing.program_id);
    if (!rule) {
        throw std::runtime_error("The server did not make the series recording.");
    }
    return *rule;
}

void Backend::cancel_series(const RecordingRule& rule) const
{
    client_->cancel_series_timer(rule.id);
}

RecordingJob Backend::set_skipped(const RecordingJob& job, bool skip) const
{
    // A cancelled timer of a series stays in the list with the status "Cancelled". A new timer
    // for the same program makes it active again.
    if (skip) {
        client_->cancel_timer(job.id);
    } else if (job.airing) {
        client_->record_program(job.airing->program_id);
    }
    for (auto& item : scheduled_recordings()) {
        if (item.id == job.id || (job.airing && item.airing && item.airing->program_id == job.airing->program_id)) {
            return std::move(item);
        }
    }
    throw std::runtime_error("The server did not keep the recording.");
}

std::unique_ptr<twinlead::LiveStream> Backend::open_channel(const GuideChannelInfo& channel, StreamFormat format) const
{
    return std::make_unique<JellyfinStream>(client_, client_->open(channel.id, format == StreamFormat::Transcoded));
}

}  // namespace twinlead::jellyfin
