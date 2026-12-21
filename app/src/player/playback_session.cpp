#include "player/playback_session.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <ctime>
#include <mutex>
#include <unordered_map>

#include "app_config.hpp"
#include "twinlead/http.hpp"
#include "twinlead/jellyfin/client.hpp"
#include "twinlead/plex/client.hpp"
#include "ui/image_cache.hpp"
#include "ui/style.hpp"

using namespace brls::literals;

namespace twinlead {
namespace {

// Opens and stops of live streams go one after the other. A server with one free tuner keeps it
// until the stop of the old stream ends. If the next channel opens before that, the server has no
// tuner for it. The Xbox and Windows app waits in the same way, for 5 seconds at most.
std::timed_mutex& tunerMutex()
{
    static std::timed_mutex mutex;
    return mutex;
}

constexpr auto kTunerWait = std::chrono::seconds(5);

// A monotonic time in microseconds, for the times of channel changes.
int64_t monotonicUs()
{
    return std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

// Stops a live stream. Call it on a worker thread, with the tuner lock.
void stopStream(const std::shared_ptr<twinlead::LiveStream>& stream)
{
    try {
        stream->stop();
        brls::Logger::info("Stopped the live stream");
    } catch (const std::exception& e) {
        brls::Logger::warning("Cannot stop the live stream: {}", e.what());
    }
}

// Stops a live stream on a worker thread.
void stopStreamLater(std::shared_ptr<twinlead::LiveStream> stream)
{
    brls::async([stream]() {
        std::unique_lock<std::timed_mutex> lock(tunerMutex(), std::defer_lock);
        if (!lock.try_lock_for(kTunerWait)) {
            brls::Logger::warning("The tuner lock is busy. Stop the live stream without it.");
        }
        stopStream(stream);
    });
}

// The wait before the automatic retry after an interruption. A short network failure can end in it.
constexpr long kRetryDelayMs = 2000;
// A recording that ends earlier than this before its length from the list was interrupted.
constexpr double kEarlyEndSeconds = 60;
// The automatic retry is available again after this time of normal playback.
constexpr brls::Time kNormalPlaybackUs = 30 * 1000 * 1000;

// The player gets more guide data when the airings of the live item end within this time.
constexpr int64_t kGuideMarginSeconds = 30 * 60;
// The time range of that request. It has all channels, so it is short.
constexpr int kGuideExtendSeconds = 60 * 60;
// The wait after a failed request, and after a request that gave no new airing.
constexpr brls::Time kGuideRetryUs = 5LL * 60 * 1000 * 1000;
constexpr brls::Time kGuideEmptyRetryUs = 15LL * 60 * 1000 * 1000;

// The interval between two saves of the watch position of a recording.
constexpr brls::Time kSaveIntervalUs = 10 * 1000 * 1000;
// A recording counts as watched when less than this time remains.
constexpr double kWatchedRemainingSeconds = 120;
// The interval between two reports of a live stream to the server.
constexpr brls::Time kReportIntervalUs = 10 * 1000 * 1000;

}  // namespace

// The times of one channel change. The UI thread sets selectedUs. The worker thread sets the
// other times. A time is 0 until the step occurs.
struct TuneTiming {
    int number = 0;
    int64_t selectedUs = 0;
    std::atomic<int64_t> workerStartUs{0};
    std::atomic<int64_t> streamOpenUs{0};
};

// The latest watch action for one recording that the server did not confirm.
struct WatchUpdate {
    std::string fileId;
    std::shared_ptr<twinlead::Recordings> recordings;
    int generation = 0;
    bool watched = false;  // Else the action is the position.
    int seconds = 0;
    int duration = 0;
    int sequence = 0;      // Increases for each new action.
    bool sending = false;  // A request is open. Only one request for each recording is open.
    brls::Time retryTime = 0;
    // Each function runs after the request that has its action or a later one, also on failure.
    std::vector<std::pair<int, std::function<void()>>> waiters;
};

PlaybackSession* PlaybackSession::created = nullptr;

PlaybackSession& PlaybackSession::instance()
{
    // The session stays until the app exits, as the player does.
    if (!created) {
        created = new PlaybackSession();
    }
    return *created;
}

bool PlaybackSession::previewPlays() { return created && created->inPreview(); }

void PlaybackSession::addGuideData(const std::vector<twinlead::GuideChannel>& guide)
{
    if (created && created->active_) {
        created->mergeGuide(guide);
    }
}

void PlaybackSession::forgetWatchUpdate(const std::string& fileId)
{
    if (created && created->watchUpdates_.erase(fileId) > 0) {
        brls::Logger::info("Recording {}: forget the watch update that the server did not confirm", fileId);
    }
}

brls::VoidEvent* PlaybackSession::changed()
{
    static brls::VoidEvent event;
    return &event;
}

void PlaybackSession::updateActive()
{
    if (created) {
        created->update();
    }
}

PlaybackSession::PlaybackSession()
{
    MpvPlayer::instance().getEvent()->subscribe([this](PlayerEvent playerEvent) { onPlayerEvent(playerEvent); });
    // The channels of the old server do not play on the new one.
    twinlead::server_changed()->subscribe([this]() { stop(); });
    // When the server is back, send the failed watch updates at once.
    twinlead::server_lost_changed()->subscribe([this]() {
        if (!twinlead::server_lost()) {
            for (auto& entry : watchUpdates_) {
                entry.second->retryTime = 0;
            }
        }
    });
    // Borealis drops the tasks that start during the exit. Stop the stream here, so that the
    // server does not keep the tuner.
    brls::Application::getExitEvent()->subscribe([this]() {
        *playToken = -1;
        if (auto stream = std::move(liveStream)) {
            liveStream = nullptr;
            std::unique_lock<std::timed_mutex> lock(tunerMutex(), std::defer_lock);
            (void)lock.try_lock_for(kTunerWait);
            stopStream(stream);
        }
    });
}

bool PlaybackSession::playsChannelOf(const PlayQueue& queue) const
{
    if (!inPreview() || !openError_.empty() || !MpvPlayer::instance().lastError().empty()) {
        return false;
    }
    const PlayItem& next = queue.items[queue.index];
    const PlayItem& current = item();
    return next.live && next.url.empty() && !next.channel.number.empty() &&
           next.channel.number == current.channel.number && next.channel.device_id == current.channel.device_id;
}

void PlaybackSession::start(PlayQueue queue)
{
    if (queue.index >= queue.items.size()) {
        return;
    }
    if (playsChannelOf(queue)) {
        // Keep the stream, the pause and the place behind live. The new queue has the channels that
        // the guide shows now.
        brls::Logger::info("Show the preview at full size");
        queue_ = std::move(queue);
        preview_ = false;
        twinlead::channel_played(item().channel.number);
        changed()->fire();
        return;
    }
    if (active_) {
        saveProgress(true, queue_.onClose);
    }
    size_t index = queue.index;
    queue_ = std::move(queue);
    active_ = true;
    preview_ = false;
    brls::Application::getPlatform()->disableScreenDimming(true, "Playing video", "twinlead");
    play(index);
    changed()->fire();
}

void PlaybackSession::play(size_t index, std::optional<twinlead::StreamFormat> format)
{
    if (index >= queue_.items.size()) {
        return;
    }
    // Save the position of the item that played before, while the player still has it.
    if (index != queue_.index) {
        saveProgress(true);
    }
    queue_.index = index;
    itemRecordings_ = twinlead::recordings();
    itemGeneration_ = twinlead::server_generation();
    attemptFormat_ = format.value_or(twinlead::saved_stream_format());
    failure_ = Failure::None;
    failureText_.clear();
    normalSince_ = 0;
    if (!recoveryPlay_) {
        // The viewer selected the item. Its first interruption gets a retry again.
        retryUsed_ = false;
        recovering_ = false;
        lastPosition_ = queue_.items[index].startSeconds;
        // The wait after an empty guide result was for the previous item.
        nextGuideRequest_ = 0;
    }
    const auto& item = this->item();
    if (item.live) {
        twinlead::channel_played(item.channel.number);
    }
    timeline_.reset();
    playCount++;
    *playToken = playCount;
    opening_ = false;
    openError_.clear();
    if (tuneTiming_) {
        endTuneTiming("cancelled");
    }
    if (item.url.empty() && item.live) {
        tuneTiming_ = std::make_shared<TuneTiming>();
        tuneTiming_->number = ++tuneCount_;
        tuneTiming_->selectedUs = monotonicUs();
    }
    if (item.url.empty() && (item.live || item.open)) {
        MpvPlayer::instance().stop();
        // The open of the next channel first stops this stream.
        std::shared_ptr<twinlead::LiveStream> previous = std::move(liveStream);
        liveStream = nullptr;
        openChannel(index, previous);
    } else {
        stopLiveStream();
        MpvPlayer::instance().load(item.url, item.startSeconds, item.headers, 0, item.live);
    }
    loadCommercials(index);
    savedPosition = item.startSeconds;
    ended = false;
    nextSaveTime = brls::getCPUTimeUsec() + kSaveIntervalUs;
    watchedSent = false;
    itemChangedEvent.fire();
}

void PlaybackSession::insertAndPlay(PlayItem item)
{
    size_t next = queue_.index + 1;
    queue_.items.insert(queue_.items.begin() + (long)next, std::move(item));
    play(next);
}

void PlaybackSession::stop()
{
    if (!active_) {
        return;
    }
    // Save the position before stop() clears it. The view that opened the player updates after
    // the server has the position.
    saveProgress(true, queue_.onClose);
    MpvPlayer::instance().stop();
    active_ = false;
    preview_ = false;
    playCount++;
    *playToken = playCount;
    opening_ = false;
    if (tuneTiming_) {
        endTuneTiming("cancelled");
    }
    stopLiveStream();
    ImageCache::instance().setPaused(false);
    brls::Application::getPlatform()->disableScreenDimming(false, "", "twinlead");
    changed()->fire();
}

bool PlaybackSession::canPreview() const
{
    return style::layout().preview == twinlead::theme::PreviewPosition::Corner && active_ && item().live &&
           openError_.empty() && failureText_.empty() && MpvPlayer::instance().lastError().empty();
}

void PlaybackSession::moveToPreview()
{
    brls::Logger::info("Continue {} in the preview", item().channel.number);
    preview_ = true;
    changed()->fire();
}

void PlaybackSession::onPlayerEvent(PlayerEvent playerEvent)
{
    if (!active_) {
        return;
    }
    if (playerEvent == PlayerEvent::FirstFrame) {
        // The recovery ends when the new stream shows video.
        recovering_ = false;
        if (!opening_ && item().live) {
            const std::string& number = item().channel.number;
            int generation = twinlead::server_generation();
            if (generation != tunedGeneration_) {
                tunedGeneration_ = generation;
                tunedChannel_.clear();
                previousTunedChannel_.clear();
            }
            if (!number.empty() && number != tunedChannel_) {
                previousTunedChannel_ = tunedChannel_;
                tunedChannel_ = number;
            }
        }
        // A stream that the backend did not open yet has no first frame. The event is late.
        if (tuneTiming_ && tuneTiming_->streamOpenUs != 0) {
            endTuneTiming("ok");
        }
        return;
    }
    if (playerEvent == PlayerEvent::Failed && tuneTiming_) {
        endTuneTiming("failed");
    }
    if (playerEvent == PlayerEvent::Ended && behindLive()) {
        // The server closed the stream during a long pause. The buffer has no more video. This is
        // not an interruption, so it does not use the retry.
        brls::Logger::info("The stream ended {:.0f} s behind live. Open the channel again.", timeline_.behind());
        play(queue_.index, attemptFormat_);
        return;
    }
    if (playerEvent == PlayerEvent::Ended && item().live) {
        // Live TV has no end. The server or the network stopped the stream.
        if (recover(Failure::Temporary, "the live stream ended")) {
            return;
        }
        failureText_ = "main/player/stream_ended"_i18n;
        if (preview_) {
            failPreview(failureText_);
        } else {
            event.fire(PlayerEvent::Failed);
        }
        return;
    }
    if (playerEvent == PlayerEvent::Ended && !item().live && item().durationSeconds > 0 &&
        lastPosition_ < item().durationSeconds - kEarlyEndSeconds) {
        // The stream of the recording stopped before the end of the recording.
        if (recover(Failure::Temporary, fmt::format("the recording stopped at {:.0f} s", lastPosition_))) {
            return;
        }
        failureText_ = "main/player/stream_stopped"_i18n;
        event.fire(PlayerEvent::Failed);
        return;
    }
    if (playerEvent == PlayerEvent::Failed) {
        const std::string& error = MpvPlayer::instance().lastError();
        bool signIn = error.find("401") != std::string::npos || error.find("403") != std::string::npos;
        if (recover(signIn ? Failure::SignIn : Failure::Temporary, error)) {
            return;
        }
        failureText_ = "main/player/error"_i18n + "\n" + error;
    }
    if (playerEvent == PlayerEvent::Ended) {
        ended = true;
        saveProgress(true);
        if (preview_) {
            stop();
            return;
        }
    } else if (playerEvent == PlayerEvent::Failed && preview_) {
        failPreview("main/player/error"_i18n);
        return;
    }
    event.fire(playerEvent);
}

bool PlaybackSession::recover(Failure failure, const std::string& reason)
{
    failure_ = failure;
    recovering_ = false;
    normalSince_ = 0;
    if (failure != Failure::Temporary || retryUsed_) {
        brls::Logger::warning("Playback stopped: {}. No automatic retry.", reason);
        return false;
    }
    retryUsed_ = true;
    recovering_ = true;
    brls::Logger::warning("Playback interrupted: {}. Open the stream again in {} ms.", reason, kRetryDelayMs);
    int count = playCount;
    brls::delay(kRetryDelayMs, [this, count]() {
        // The viewer left or selected another item during the wait.
        if (count != playCount || !active_) {
            return;
        }
        reopen(std::nullopt);
    });
    return true;
}

void PlaybackSession::reopen(std::optional<twinlead::StreamFormat> format)
{
    auto& item = queue_.items[queue_.index];
    if (!item.live && lastPosition_ > 0) {
        item.startSeconds = lastPosition_;
        brls::Logger::info("Continue the recording at {:.0f} s", lastPosition_);
    }
    recoveryPlay_ = true;
    play(queue_.index, format ? format : std::optional<twinlead::StreamFormat>(attemptFormat_));
    recoveryPlay_ = false;
}

bool PlaybackSession::canTryTranscoding() const
{
    auto backend = twinlead::backend();
    return active_ && attemptFormat_ == twinlead::StreamFormat::Original && backend && backend->can_transcode() &&
           (item().live || item().open);
}

void PlaybackSession::retry(std::optional<twinlead::StreamFormat> format)
{
    if (!active_) {
        return;
    }
    brls::Logger::info("Retry {}", format == twinlead::StreamFormat::Transcoded ? "with transcoding" : "the stream");
    retryUsed_ = true;
    recovering_ = true;
    reopen(format);
}

void PlaybackSession::failPreview(const std::string& error)
{
    brls::Application::notify(error);
    stop();
}

void PlaybackSession::update()
{
    // A failed save at the close of the player is sent again also when no item plays.
    retryWatchUpdates();
    if (!active_) {
        return;
    }
    if (preview_ && style::layout().preview == twinlead::theme::PreviewPosition::None) {
        // The user selected a theme without the preview.
        stop();
        return;
    }
    auto& player = MpvPlayer::instance();
    // On a screen without the video, mpv must still go to its next frame.
    player.skipUnusedFrame();
    // During a recovery, the playback is not normal until the first frame of the new stream.
    bool normal = !recovering_ && !opening_ && openError_.empty() && failureText_.empty() &&
                  player.lastError().empty() && !player.idle() && !player.loading() && !player.buffering() &&
                  !player.paused();
    if (normal) {
        brls::Time now = brls::getCPUTimeUsec();
        if (normalSince_ == 0) {
            normalSince_ = now;
        } else if (retryUsed_ && now - normalSince_ >= kNormalPlaybackUs) {
            brls::Logger::info("Playback is normal again. The next interruption gets a retry.");
            retryUsed_ = false;
        }
        if (!item().live && player.position() > 0) {
            lastPosition_ = player.position();
        }
    } else {
        normalSince_ = 0;
    }
    ImageCache::instance().setPaused(player.loading());
    updateLive();
    saveProgress(false);
    reportLiveStream();
    extendAirings();
}

std::string PlaybackSession::lastChannel() const
{
    if (tunedGeneration_ != twinlead::server_generation() || !active_ || !item().live) {
        return "";
    }
    // After a failed tune, the current channel is not in the history. Then go back to the last
    // channel that showed video.
    return item().channel.number == tunedChannel_ ? previousTunedChannel_ : tunedChannel_;
}

void PlaybackSession::extendAirings()
{
    const auto& item = this->item();
    if (!item.live || item.channel.number.empty() || guideRequestOpen_ ||
        brls::getCPUTimeUsec() < nextGuideRequest_) {
        return;
    }
    int64_t now = (int64_t)std::time(nullptr);
    int64_t end = twinlead::airings_end(item.airings);
    if (end - now > kGuideMarginSeconds) {
        return;
    }
    auto backend = twinlead::backend();
    if (!backend) {
        return;
    }
    // After a long sleep, the airings can end long ago. Then start at the current half hour.
    int64_t from = std::max(end, now - now % 1800);
    int generation = twinlead::server_generation();
    guideRequestOpen_ = true;
    brls::Logger::info("Player: the airings of {} end in {} min. Get the guide for the next hour.",
                       item.channel.number, (std::max<int64_t>(end, now) - now) / 60);
    brls::async([this, backend, from, generation]() {
        std::vector<twinlead::GuideChannel> guide;
        std::string error;
        try {
            guide = backend->guide(from, kGuideExtendSeconds);
        } catch (const std::exception& e) {
            error = e.what();
        }
        brls::sync([this, guide = std::move(guide), error, generation]() {
            guideRequestOpen_ = false;
            // The result of an old server must not go to the channels of the new one.
            if (generation != twinlead::server_generation() || !active_) {
                return;
            }
            if (!error.empty()) {
                brls::Logger::warning("Player: cannot get the guide: {}. Try again in 5 min.", error);
                nextGuideRequest_ = brls::getCPUTimeUsec() + kGuideRetryUs;
                return;
            }
            size_t added = mergeGuide(guide);
            if (added > 0) {
                brls::Logger::info("Player: {} new airings for the current channel", added);
                nextGuideRequest_ = 0;
            } else {
                brls::Logger::info("Player: no new airings for the current channel. Try again in 15 min.");
                nextGuideRequest_ = brls::getCPUTimeUsec() + kGuideEmptyRetryUs;
            }
        });
    });
}

size_t PlaybackSession::mergeGuide(const std::vector<twinlead::GuideChannel>& guide)
{
    std::unordered_map<std::string, const twinlead::GuideChannel*> byNumber;
    for (const auto& entry : guide) {
        byNumber[entry.channel.number] = &entry;
    }
    size_t current = 0;
    for (size_t i = 0; i < queue_.items.size(); i++) {
        auto& item = queue_.items[i];
        if (!item.live) {
            continue;
        }
        auto found = byNumber.find(item.channel.number);
        if (found == byNumber.end()) {
            continue;
        }
        size_t added = twinlead::append_airings(item.airings, found->second->airings);
        if (i == queue_.index) {
            current = added;
        }
    }
    return current;
}

void PlaybackSession::openChannel(size_t index, std::shared_ptr<twinlead::LiveStream> previous)
{
    auto backend = twinlead::backend();
    if (!backend) {
        if (previous) {
            stopStreamLater(previous);
        }
        openError_ = "main/guide/no_server"_i18n;
        return;
    }
    opening_ = true;
    twinlead::GuideChannelInfo channel = queue_.items[index].channel;
    auto openItem = queue_.items[index].open;
    auto format = attemptFormat_;
    double startSeconds = queue_.items[index].startSeconds;
    bool live = queue_.items[index].live;
    int count = playCount;
    auto token = playToken;
    auto timing = tuneTiming_;
    brls::async([this, backend, channel, openItem, format, startSeconds, live, count, token, previous, timing]() {
        if (timing) {
            timing->workerStartUs = monotonicUs();
        }
        std::shared_ptr<twinlead::LiveStream> stream;
        std::string error;
        Failure failure = Failure::Temporary;
        {
            std::unique_lock<std::timed_mutex> lock(tunerMutex(), std::defer_lock);
            if (!lock.try_lock_for(kTunerWait)) {
                brls::Logger::warning("The stop of the last live stream takes too long. Open the channel now.");
            }
            if (previous) {
                stopStream(previous);
            }
            // After fast channel changes, open only the last channel.
            if (*token != count) {
                return;
            }
            try {
                stream = openItem ? openItem(format) : backend->open_channel(channel, format);
                if (timing) {
                    timing->streamOpenUs = monotonicUs();
                }
            } catch (const twinlead::ApiError& e) {
                error = e.what();
                if (e.status() == 401 || e.status() == 403) {
                    failure = Failure::SignIn;
                }
            } catch (const twinlead::plex::TuneError& e) {
                error = e.what();
                failure = Failure::Tuner;
            } catch (const twinlead::jellyfin::TuneError& e) {
                error = e.what();
                failure = Failure::Tuner;
            } catch (const std::exception& e) {
                error = e.what();
            }
            if (stream && *token != count) {
                stopStream(stream);
                return;
            }
        }
        brls::sync([this, stream, error, failure, count, channel, startSeconds, live]() {
            if (count != this->playCount) {
                // The session stopped or plays another item now. Free the tuner.
                if (stream) {
                    stopStreamLater(stream);
                }
                return;
            }
            this->opening_ = false;
            if (!stream) {
                brls::Logger::error("Cannot open the stream of {}: {}", channel.number, error);
                if (this->tuneTiming_) {
                    this->endTuneTiming("failed");
                }
                this->openError_ = error;
                if (this->recover(failure, error)) {
                    return;
                }
                this->failureText_ = "main/player/open_error"_i18n + "\n" + error;
                if (this->preview_) {
                    this->failPreview("main/player/open_error"_i18n);
                } else {
                    this->event.fire(PlayerEvent::Failed);
                }
                return;
            }
            this->liveStream = stream;
            this->nextReportTime = 0;
            MpvPlayer::instance().load(stream->request().url, startSeconds, stream->request().headers,
                                       stream->request().buffer_seconds, live);
        });
    });
}

void PlaybackSession::endTuneTiming(const char* result)
{
    auto timing = std::move(tuneTiming_);
    tuneTiming_ = nullptr;
    int64_t now = monotonicUs();
    int64_t workerStart = timing->workerStartUs;
    int64_t streamOpen = timing->streamOpenUs;
    bool frame = std::string(result) == "ok";
    // An interval that did not occur shows as "-".
    auto ms = [](int64_t from, int64_t to) {
        return from != 0 && to != 0 ? std::to_string((to - from) / 1000) : std::string("-");
    };
    auto backend = twinlead::backend();
    // No URL and no address: the line names only the type of server and the stream format.
    brls::Logger::info("Tune {}: {}. Queue {} ms, open {} ms, first frame {} ms, total {} ms. Server {}, format {}",
                       timing->number, result, ms(timing->selectedUs, workerStart), ms(workerStart, streamOpen),
                       frame ? ms(streamOpen, now) : std::string("-"), frame ? ms(timing->selectedUs, now) : std::string("-"),
                       backend ? backend->server_type() : std::string("none"),
                       attemptFormat_ == twinlead::StreamFormat::Transcoded ? "transcoded" : "original");
}

void PlaybackSession::stopLiveStream()
{
    if (!liveStream) {
        return;
    }
    stopStreamLater(std::move(liveStream));
    liveStream = nullptr;
}

void PlaybackSession::loadCommercials(size_t index)
{
    const auto& item = queue_.items[index];
    if (!item.loadCommercials || !item.commercials.empty()) {
        return;
    }
    auto load = item.loadCommercials;
    int count = playCount;
    brls::async([this, load, index, count]() {
        std::vector<std::pair<double, double>> breaks;
        try {
            breaks = load();
        } catch (const std::exception& e) {
            brls::Logger::warning("Cannot get the commercial breaks: {}", e.what());
            return;
        }
        brls::sync([this, breaks, index, count]() {
            if (count != this->playCount || index >= this->queue_.items.size()) {
                return;
            }
            brls::Logger::info("The recording has {} commercial breaks", breaks.size());
            this->queue_.items[index].commercials = breaks;
        });
    });
}

double PlaybackSession::length() const
{
    const auto& item = queue_.items[queue_.index];
    // The length that the player reads from a converted stream can be wrong.
    if (item.durationSeconds > 0 && attemptFormat_ == twinlead::StreamFormat::Transcoded) {
        return item.durationSeconds;
    }
    return MpvPlayer::instance().duration();
}

void PlaybackSession::reportLiveStream()
{
    auto& player = MpvPlayer::instance();
    if (!liveStream || !liveStream->needs_reports() || player.loading()) {
        return;
    }
    brls::Time now = brls::getCPUTimeUsec();
    if (now < nextReportTime) {
        return;
    }
    nextReportTime = now + kReportIntervalUs;
    auto stream = liveStream;
    bool paused = player.paused();
    int64_t positionMs = (int64_t)(std::max(player.position(), 0.0) * 1000);
    brls::async([stream, paused, positionMs]() {
        try {
            stream->report(paused, positionMs);
        } catch (const std::exception& e) {
            brls::Logger::warning("Cannot report the live stream: {}", e.what());
        }
    });
}

void PlaybackSession::seekBy(double seconds) { seekLive(timeline_.seek_by(seconds)); }

void PlaybackSession::seekToBehind(double secondsBehind) { seekLive(timeline_.seek_to_behind(secondsBehind)); }

void PlaybackSession::seekLive(std::optional<double> target)
{
    if (target) {
        brls::Logger::info("Seek live TV to {:.0f} s behind live", timeline_.behind());
        MpvPlayer::instance().seekExact(*target);
    }
}

void PlaybackSession::goToLive()
{
    if (timeline_.live_in_buffer()) {
        seekLive(timeline_.seek_to_behind(0));
        MpvPlayer::instance().setPaused(false);
    } else {
        brls::Logger::info("The buffer ends before live. Open the channel again.");
        play(queue_.index);
    }
}

void PlaybackSession::updateLive()
{
    auto& player = MpvPlayer::instance();
    if (!item().live || opening_ || player.loading()) {
        return;
    }
    twinlead::LiveTimeline::State state;
    state.position = player.position();
    state.buffer_start = player.bufferStart();
    state.buffer_end = player.bufferEnd();
    state.paused = player.paused();
    state.buffer_full = player.bufferFull();
    timeline_.update(brls::getCPUTimeUsec() / 1e6, state);
}

bool PlaybackSession::behindLive() const { return active_ && item().live && !timeline_.at_live(); }

void PlaybackSession::saveProgress(bool force, std::function<void()> then)
{
    auto finish = [then]() {
        if (then) {
            brls::sync(then);
        }
    };
    const auto& item = this->item();
    auto recordings = itemRecordings_;
    auto& player = MpvPlayer::instance();
    double position = player.position();
    double length = this->length();
    if (item.live || item.fileId.empty() || !recordings || (!ended && (position <= 0 || player.loading()))) {
        finish();
        return;
    }
    brls::Time now = brls::getCPUTimeUsec();
    if (!force && now < nextSaveTime) {
        return;
    }
    nextSaveTime = now + kSaveIntervalUs;

    // Near the end, the recording counts as watched, as in the other Channels apps.
    bool watched = ended || (length > 0 && length - position <= kWatchedRemainingSeconds);
    bool sendWatched = watched && !watchedSent;
    bool sendPosition = !watched && std::fabs(position - savedPosition) >= 1;
    if (!sendWatched && !sendPosition) {
        finish();
        return;
    }
    watchedSent = watchedSent || sendWatched;
    savedPosition = position;

    // The newest action replaces an action that the server did not confirm yet.
    auto& update = watchUpdates_[item.fileId];
    if (!update) {
        update = std::make_shared<WatchUpdate>();
        update->fileId = item.fileId;
    }
    update->recordings = recordings;
    update->generation = itemGeneration_;
    update->watched = sendWatched;
    update->seconds = (int)position;
    update->duration = (int)length;
    update->sequence++;
    if (then) {
        update->waiters.emplace_back(update->sequence, std::move(then));
    }
    // An open request sends the newest action when it ends.
    if (!update->sending) {
        sendWatchUpdate(update);
    }
}

void PlaybackSession::sendWatchUpdate(const std::shared_ptr<WatchUpdate>& update)
{
    update->sending = true;
    int sequence = update->sequence;
    auto recordings = update->recordings;
    std::string fileId = update->fileId;
    bool watched = update->watched;
    int seconds = update->seconds;
    int duration = update->duration;
    brls::async([this, update, sequence, recordings, fileId, watched, seconds, duration]() {
        bool ok = true;
        try {
            if (watched) {
                recordings->set_watched(fileId, true);
                brls::Logger::info("Recording {}: watched", fileId);
            } else {
                recordings->set_position(fileId, seconds, duration);
                brls::Logger::debug("Recording {}: position {} s", fileId, seconds);
            }
        } catch (const std::exception& e) {
            ok = false;
            brls::Logger::warning("Cannot save the watch state of recording {}: {}", fileId, e.what());
        }
        brls::sync([this, update, sequence, ok]() { onWatchUpdateDone(update, sequence, ok); });
    });
}

void PlaybackSession::onWatchUpdateDone(const std::shared_ptr<WatchUpdate>& update, int sequence, bool ok)
{
    update->sending = false;
    std::vector<std::function<void()>> ready;
    auto& waiters = update->waiters;
    for (auto it = waiters.begin(); it != waiters.end();) {
        if (it->first <= sequence) {
            ready.push_back(std::move(it->second));
            it = waiters.erase(it);
        } else {
            ++it;
        }
    }
    // forgetWatchUpdate() can have removed the update, or a newer update can be in its place.
    auto found = watchUpdates_.find(update->fileId);
    if (found != watchUpdates_.end() && found->second == update) {
        if (ok && update->sequence == sequence) {
            watchUpdates_.erase(found);
        } else if (ok) {
            // A newer action came during the request.
            sendWatchUpdate(update);
        } else {
            update->retryTime = brls::getCPUTimeUsec() + kSaveIntervalUs;
        }
    }
    for (auto& function : ready) {
        function();
    }
}

void PlaybackSession::retryWatchUpdates()
{
    if (watchUpdates_.empty()) {
        return;
    }
    brls::Time now = brls::getCPUTimeUsec();
    int generation = twinlead::server_generation();
    for (auto it = watchUpdates_.begin(); it != watchUpdates_.end();) {
        auto update = it->second;
        if (update->sending) {
            ++it;
            continue;
        }
        if (update->generation != generation) {
            // Another server or account is in use now. Do not send the update to it.
            brls::Logger::warning("Recording {}: the server changed. The last watch state was not saved.",
                                  update->fileId);
            it = watchUpdates_.erase(it);
            continue;
        }
        if (now >= update->retryTime && !twinlead::server_lost()) {
            brls::Logger::info("Recording {}: send the watch state again", update->fileId);
            sendWatchUpdate(update);
        }
        ++it;
    }
}

}  // namespace twinlead
