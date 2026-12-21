#include "player/playback_session.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <mutex>

#include "app_config.hpp"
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

void PlaybackSession::play(size_t index)
{
    if (index >= queue_.items.size()) {
        return;
    }
    // Save the position of the item that played before, while the player still has it.
    if (index != queue_.index) {
        saveProgress(true);
    }
    queue_.index = index;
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
           openError_.empty() && MpvPlayer::instance().lastError().empty();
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
        // The server closed the stream during a long pause. The buffer has no more video.
        brls::Logger::info("The stream ended {:.0f} s behind live. Open the channel again.", timeline_.behind());
        play(queue_.index);
        return;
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

void PlaybackSession::failPreview(const std::string& error)
{
    brls::Application::notify(error);
    stop();
}

void PlaybackSession::update()
{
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
    ImageCache::instance().setPaused(player.loading());
    updateLive();
    saveProgress(false);
    reportLiveStream();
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
    double startSeconds = queue_.items[index].startSeconds;
    bool live = queue_.items[index].live;
    int count = playCount;
    auto token = playToken;
    auto timing = tuneTiming_;
    brls::async([this, backend, channel, openItem, startSeconds, live, count, token, previous, timing]() {
        if (timing) {
            timing->workerStartUs = monotonicUs();
        }
        std::shared_ptr<twinlead::LiveStream> stream;
        std::string error;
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
                stream = openItem ? openItem() : backend->open_channel(channel);
                if (timing) {
                    timing->streamOpenUs = monotonicUs();
                }
            } catch (const std::exception& e) {
                error = e.what();
            }
            if (stream && *token != count) {
                stopStream(stream);
                return;
            }
        }
        brls::sync([this, stream, error, count, channel, startSeconds, live]() {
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
                       twinlead::config().stream_format == "hls" ? "transcoded" : "original");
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
    if (item.durationSeconds > 0) {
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
    auto recordings = twinlead::recordings();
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

    std::string fileId = item.fileId;
    int seconds = (int)position;
    int duration = (int)length;
    brls::async([recordings, fileId, seconds, duration, sendWatched, then]() {
        try {
            if (sendWatched) {
                recordings->set_watched(fileId, true);
                brls::Logger::info("Recording {}: watched", fileId);
            } else {
                recordings->set_position(fileId, seconds, duration);
                brls::Logger::debug("Recording {}: position {} s", fileId, seconds);
            }
        } catch (const std::exception& e) {
            brls::Logger::warning("Cannot save the watch state of recording {}: {}", fileId, e.what());
        }
        if (then) {
            brls::sync(then);
        }
    });
}

}  // namespace twinlead
