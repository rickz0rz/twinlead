#include "activity/player_activity.hpp"

#include <atomic>
#include <chrono>
#include <mutex>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <ctime>

#include "app_config.hpp"
#include "ui/keys.hpp"
#include "ui/style.hpp"
#include "ui/touch.hpp"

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

constexpr brls::Time kOsdShowTimeUs = 5 * 1000 * 1000;
constexpr brls::Time kTechnicalInfoRefreshUs = 500 * 1000;
// The time that the prompt to skip a commercial break shows.
constexpr brls::Time kSkipPromptUs = 10 * 1000 * 1000;
constexpr double kSeekBackSeconds = 10;
constexpr double kSeekForwardSeconds = 30;
constexpr size_t kMaxSummary = 220;
// The interval between two saves of the watch position of a recording.
constexpr brls::Time kSaveIntervalUs = 10 * 1000 * 1000;
// A recording counts as watched when less than this time remains.
constexpr double kWatchedRemainingSeconds = 120;
// The interval between two reports of a live stream to the server.
constexpr brls::Time kReportIntervalUs = 10 * 1000 * 1000;

std::string formatTime(double seconds)
{
    if (!(seconds > 0)) {
        seconds = 0;
    }
    long total = std::lround(seconds);
    char text[16];
    if (total >= 3600) {
        std::snprintf(text, sizeof(text), "%ld:%02ld:%02ld", total / 3600, (total / 60) % 60, total % 60);
    } else {
        std::snprintf(text, sizeof(text), "%ld:%02ld", total / 60, total % 60);
    }
    return text;
}

std::string shortSummary(const std::string& text)
{
    if (text.size() <= kMaxSummary) {
        return text;
    }
    size_t cut = text.rfind(' ', kMaxSummary);
    return text.substr(0, cut == std::string::npos ? kMaxSummary : cut) + "...";
}

std::string languageName(const std::string& code)
{
    static const std::pair<const char*, const char*> names[] = {
        {"eng", "English"}, {"spa", "Spanish"},  {"fre", "French"}, {"fra", "French"},   {"por", "Portuguese"},
        {"ger", "German"},  {"deu", "German"},   {"ita", "Italian"}, {"chi", "Chinese"}, {"zho", "Chinese"},
        {"kor", "Korean"},  {"jpn", "Japanese"}, {"vie", "Vietnamese"}, {"rus", "Russian"},
    };
    for (const auto& [key, name] : names) {
        if (code == key) {
            return name;
        }
    }
    return code;
}

std::string trackName(const Track& track)
{
    std::string name = track.title.empty() ? languageName(track.language) : track.title;
    if (name.empty()) {
        name = "main/player/track"_i18n + " " + std::to_string(track.id);
    }
    std::string detail = track.codec;
    if (track.channels == 1) {
        detail += " mono";
    } else if (track.channels == 2) {
        detail += " stereo";
    } else if (track.channels == 6) {
        detail += " 5.1";
    } else if (track.channels > 0) {
        detail += " " + std::to_string(track.channels) + "ch";
    }
    return detail.empty() ? name : name + " (" + detail + ")";
}

int64_t now() { return (int64_t)std::time(nullptr); }

}  // namespace

PlayerView::PlayerView(PlayQueue queue)
    : queue(std::move(queue))
{
    // The setting gives the start value. The option of the player changes it for this playback only.
    commercialSkip = twinlead::config().skip_commercials;
    this->inflateFromXMLRes("xml/views/player.xml");
    this->setFocusable(true);
    this->setHideHighlight(true);
    keysSubscription = keys::onChange([this]() { hints->setText(keys::text(hintText)); });
    this->setHideClickAnimation(true);

    // The number keys go to a channel. A sends the typed number at once, and B clears it.
    channelNumber = std::make_unique<ChannelNumberInput>(this, [this](const std::string& typed) { goToChannel(typed); });
    this->registerAction("hints/back"_i18n, brls::BUTTON_B, [this](brls::View*) {
        if (channelNumber->cancel()) {
            return true;
        }
        this->close();
        return true;
    });
    this->registerAction("main/player/pause"_i18n, brls::BUTTON_A, [this](brls::View*) {
        if (channelNumber->submit()) {
            return true;
        }
        MpvPlayer::instance().togglePause();
        this->showOsd();
        return true;
    });
    // The first + shows the OSD, which has a hint for +. A + while the OSD shows opens the
    // options, as + does on the other screens. The OSD stays behind the menu.
    this->registerAction("main/player/options"_i18n, brls::BUTTON_START, [this](brls::View*) {
        bool osdShown = this->osdShown;
        this->showOsd();
        if (osdShown) {
            this->openOptions();
        }
        return true;
    });
    this->registerAction(
        "main/player/skip_commercial"_i18n, brls::BUTTON_X,
        [this](brls::View*) {
            if (this->behindLive()) {
                this->goToLive();
            } else if (brls::getCPUTimeUsec() < skipPromptHideTime) {
                brls::Logger::info("Skip the commercial break to {:.0f} s", skipPromptEnd);
                MpvPlayer::instance().seekAbsolute(skipPromptEnd);
                lastPosition = skipPromptEnd;
                skipPromptHideTime = 0;
            }
            return true;
        },
        true);
    // The navigation buttons include the D-pad and the left stick. An action on them also stops
    // Borealis from trying to move the focus.
    this->registerAction(
        "main/player/back"_i18n, brls::BUTTON_NAV_LEFT,
        [this](brls::View*) {
            this->jog(-kSeekBackSeconds);
            return true;
        },
        true, true);
    this->registerAction(
        "main/player/forward"_i18n, brls::BUTTON_NAV_RIGHT,
        [this](brls::View*) {
            this->jog(kSeekForwardSeconds);
            return true;
        },
        true, true);
    // Up selects the next channel in the list (a higher number), as on a TV remote. Up and down
    // only show the OSD for a recording.
    this->registerAction(
        "main/player/next"_i18n, brls::BUTTON_NAV_UP,
        [this](brls::View*) {
            this->changeItem(1);
            return true;
        },
        true);
    this->registerAction(
        "main/player/previous"_i18n, brls::BUTTON_NAV_DOWN,
        [this](brls::View*) {
            this->changeItem(-1);
            return true;
        },
        true);

    auto* gesture = touch::add(this);
    gesture->onTap = [this](brls::Point point) { tapAt(point); };
    gesture->onDrag = [this](const touch::Drag& drag, bool ended) {
        // One step for each swipe, when the finger comes up.
        constexpr float kMinSwipe = 48;
        if (ended && drag.horizontal && std::fabs(drag.dx()) >= kMinSwipe) {
            touch::press(this, drag.dx() > 0 ? brls::BUTTON_NAV_RIGHT : brls::BUTTON_NAV_LEFT);
        }
    };

    playerSubscription = MpvPlayer::instance().getEvent()->subscribe([this](PlayerEvent event) {
        if (event == PlayerEvent::Failed) {
            this->showOsd();
        } else if (event == PlayerEvent::Ended && this->behindLive()) {
            // The server closed the stream during a long pause. The buffer has no more video.
            brls::Logger::info("The stream ended {:.0f} s behind live. Open the channel again.", liveTimeline.behind());
            this->play(this->queue.index);
        } else if (event == PlayerEvent::Ended) {
            this->ended = true;
            this->saveProgress(true);
            this->close();
        }
    });

    brls::Application::getPlatform()->disableScreenDimming(true, "Playing video", "twinlead");
    play(this->queue.index);
}

PlayerView::~PlayerView()
{
    keysSubscription();
    MpvPlayer::instance().getEvent()->unsubscribe(playerSubscription);
    // Save the position before stop() clears it. The view that opened the player updates after
    // the server has the position.
    saveProgress(true, queue.onClose);
    MpvPlayer::instance().stop();
    *alive = false;
    *playToken = -1;
    stopLiveStream();
    ImageCache::instance().setPaused(false);
    brls::Application::getPlatform()->disableScreenDimming(false, "", "twinlead");
    // The guide focuses the channel that played last.
    brls::sync([]() { twinlead::player_closed()->fire(); });
}

void PlayerView::play(size_t index)
{
    if (index >= queue.items.size()) {
        return;
    }
    // Save the position of the item that played before, while the player still has it.
    if (index != queue.index) {
        saveProgress(true);
    }
    queue.index = index;
    const auto& item = queue.items[index];
    // Up and down change the channel only for live TV with more than one channel.
    if (item.live) {
        twinlead::channel_played(item.channel.number);
        hintText = queue.items.size() > 1 ? "main/player/hints_live"_i18n : "main/player/hints_one_channel"_i18n;
    } else {
        hintText = "main/player/hints_recording"_i18n;
    }
    hints->setText(keys::text(hintText));
    liveTimeline.reset();
    playCount++;
    *playToken = playCount;
    opening = false;
    openError.clear();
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
    shownAiringTime = -1;
    lastPosition = -1;
    savedPosition = item.startSeconds;
    ended = false;
    skipPromptHideTime = 0;
    nextSaveTime = brls::getCPUTimeUsec() + kSaveIntervalUs;
    watchedSent = false;
    updateInfo();
    showOsd();
}

void PlayerView::openChannel(size_t index, std::shared_ptr<twinlead::LiveStream> previous)
{
    auto backend = twinlead::backend();
    if (!backend) {
        if (previous) {
            stopStreamLater(previous);
        }
        openError = "main/guide/no_server"_i18n;
        return;
    }
    opening = true;
    twinlead::GuideChannelInfo channel = queue.items[index].channel;
    auto openItem = queue.items[index].open;
    double startSeconds = queue.items[index].startSeconds;
    bool live = queue.items[index].live;
    int count = playCount;
    auto viewAlive = alive;
    auto token = playToken;
    brls::async([this, backend, channel, openItem, startSeconds, live, count, viewAlive, token, previous]() {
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
            } catch (const std::exception& e) {
                error = e.what();
            }
            if (stream && *token != count) {
                stopStream(stream);
                return;
            }
        }
        brls::sync([this, stream, error, count, viewAlive, channel, startSeconds, live]() {
            if (!*viewAlive || count != this->playCount) {
                // The player closed or plays another item now. Free the tuner.
                if (stream) {
                    stopStreamLater(stream);
                }
                return;
            }
            this->opening = false;
            if (!stream) {
                brls::Logger::error("Cannot open the stream of {}: {}", channel.number, error);
                this->openError = error;
                this->showOsd();
                return;
            }
            this->liveStream = stream;
            this->nextReportTime = 0;
            MpvPlayer::instance().load(stream->request().url, startSeconds, stream->request().headers,
                                       stream->request().buffer_seconds, live);
        });
    });
}

void PlayerView::stopLiveStream()
{
    if (!liveStream) {
        return;
    }
    stopStreamLater(std::move(liveStream));
    liveStream = nullptr;
}

void PlayerView::loadCommercials(size_t index)
{
    const auto& item = queue.items[index];
    if (!item.loadCommercials || !item.commercials.empty()) {
        return;
    }
    auto load = item.loadCommercials;
    int count = playCount;
    auto viewAlive = alive;
    brls::async([this, load, index, count, viewAlive]() {
        std::vector<std::pair<double, double>> breaks;
        try {
            breaks = load();
        } catch (const std::exception& e) {
            brls::Logger::warning("Cannot get the commercial breaks: {}", e.what());
            return;
        }
        brls::sync([this, breaks, index, count, viewAlive]() {
            if (!*viewAlive || count != this->playCount || index >= this->queue.items.size()) {
                return;
            }
            brls::Logger::info("The recording has {} commercial breaks", breaks.size());
            this->queue.items[index].commercials = breaks;
        });
    });
}

double PlayerView::length() const
{
    const auto& item = queue.items[queue.index];
    if (item.durationSeconds > 0) {
        return item.durationSeconds;
    }
    return MpvPlayer::instance().duration();
}

void PlayerView::reportLiveStream()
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

void PlayerView::changeItem(int delta)
{
    // The list wraps around at each end. Only live TV changes the item.
    if (queue.items.size() < 2 || !queue.items[queue.index].live) {
        showOsd();
        return;
    }
    int count = (int)queue.items.size();
    int next = (((int)queue.index + delta) % count + count) % count;
    play((size_t)next);
}

void PlayerView::goToChannel(const std::string& typed)
{
    if (queue.items.empty() || !queue.items[queue.index].live) {
        return;
    }
    std::vector<std::string> numbers;
    for (const auto& item : queue.items) {
        numbers.push_back(item.channel.number);
    }
    if (auto index = twinlead::ChannelEntry::find(numbers, typed)) {
        if (*index != queue.index) {
            play(*index);
        }
        return;
    }
    std::optional<PlayItem> item = queue.findChannel ? queue.findChannel(typed) : std::nullopt;
    if (!item) {
        brls::Application::notify(brls::getStr("main/guide/channel_not_found", typed));
        return;
    }
    size_t next = queue.index + 1;
    queue.items.insert(queue.items.begin() + (long)next, std::move(*item));
    play(next);
}

void PlayerView::jog(double seconds)
{
    if (queue.items[queue.index].live) {
        seekLive(liveTimeline.seek_by(seconds));
    } else if (length() > 0) {
        MpvPlayer::instance().seekRelative(seconds);
    }
    showOsd();
}

void PlayerView::seekLive(std::optional<double> target)
{
    if (target) {
        brls::Logger::info("Seek live TV to {:.0f} s behind live", liveTimeline.behind());
        MpvPlayer::instance().seekExact(*target);
    }
}

void PlayerView::goToLive()
{
    if (liveTimeline.live_in_buffer()) {
        seekLive(liveTimeline.seek_to_behind(0));
        MpvPlayer::instance().setPaused(false);
    } else {
        brls::Logger::info("The buffer ends before live. Open the channel again.");
        play(queue.index);
    }
    showOsd();
}

void PlayerView::updateLive()
{
    auto& player = MpvPlayer::instance();
    if (!queue.items[queue.index].live || opening || player.loading()) {
        return;
    }
    twinlead::LiveTimeline::State state;
    state.position = player.position();
    state.buffer_start = player.bufferStart();
    state.buffer_end = player.bufferEnd();
    state.playing = !player.paused() && !player.buffering();
    state.buffer_full = player.bufferFull();
    liveTimeline.update(brls::getCPUTimeUsec() / 1e6, state);
}

bool PlayerView::behindLive() const { return queue.items[queue.index].live && !liveTimeline.at_live(); }

int64_t PlayerView::broadcastTime() const
{
    return now() - (behindLive() ? std::lround(liveTimeline.behind()) : 0);
}

void PlayerView::showOsd() { osdHideTime = brls::getCPUTimeUsec() + kOsdShowTimeUs; }

void PlayerView::tapAt(brls::Point point)
{
    if (promptShown && promptRect.pointInside(point)) {
        touch::press(this, brls::BUTTON_X);
        return;
    }
    if (!osdShown) {
        showOsd();
        return;
    }
    // The hints are in the top panel. Use the height of the panel: the label can have no height.
    if (osdTop->getFrame().pointInside(point) && point.x >= hints->getX()) {
        for (const auto& part : hintParts) {
            if (point.x >= part.left && point.x < part.right) {
                touch::press(this, part.button);
                return;
            }
        }
        showOsd();
        return;
    }
    // The time line. The area is higher than the line, for a finger.
    auto& player = MpvPlayer::instance();
    const auto& item = queue.items[queue.index];
    brls::Rect bar = progress->getFrame();
    constexpr float kTouchMargin = 24;
    bool onBar = point.x >= bar.getMinX() && point.x <= bar.getMaxX() &&
                 std::fabs(point.y - bar.getMidY()) <= kTouchMargin;
    double barFraction = std::clamp((point.x - bar.getMinX()) / bar.getWidth(), 0.0f, 1.0f);
    const twinlead::Airing* airing = item.live ? currentAiring() : nullptr;
    if (airing && onBar) {
        seekLive(liveTimeline.seek_to_behind((double)(now() - airing->time) - barFraction * airing->duration));
        showOsd();
        return;
    }
    if (!item.live && length() > 0 && onBar) {
        double target = length() * barFraction;
        brls::Logger::info("Seek to {:.0f} s", target);
        player.seekAbsolute(target);
        lastPosition = target;
        showOsd();
        return;
    }
    if (osdTop->getFrame().pointInside(point) || osdBottom->getFrame().pointInside(point)) {
        showOsd();
        return;
    }
    // A tap on the video hides the OSD. While the video is paused, the OSD stays.
    osdHideTime = 0;
}

void PlayerView::measureHints(NVGcontext* vg)
{
    const std::string& text = hints->getFullText();
    hintParts.clear();
    // The parts are separated by three spaces.
    static const std::string kSeparator = "   ";
    nvgSave(vg);
    nvgFontFaceId(vg, brls::Application::getFont(brls::FONT_REGULAR));
    nvgFontSize(vg, hints->getFontSize());
    nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_TOP);
    float bounds[4];
    float left = hints->getX();
    size_t start = 0;
    while (start < text.size()) {
        size_t end = text.find(kSeparator, start);
        size_t next = end == std::string::npos ? text.size() : end + kSeparator.size();
        float right = hints->getX() + nvgTextBounds(vg, 0, 0, text.c_str(), text.c_str() + next, bounds);
        // The arrows give no button: a swipe does what they do.
        brls::ControllerButton button = keys::buttonAt(text, start);
        switch (button) {
            case brls::BUTTON_A:
            case brls::BUTTON_B:
            case brls::BUTTON_X:
            case brls::BUTTON_Y:
            case brls::BUTTON_START:
            case brls::BUTTON_BACK: break;
            default: button = brls::_BUTTON_MAX; break;
        }
        if (button != brls::_BUTTON_MAX) {
            hintParts.push_back(HintPart{left, right, button});
        }
        left = right;
        start = next;
    }
    nvgRestore(vg);
}

void PlayerView::close()
{
    // Pop on the next frame. The view must not delete itself during its own action.
    brls::sync([]() { brls::Application::popActivity(brls::TransitionAnimation::NONE); });
}

const twinlead::Airing* PlayerView::currentAiring() const
{
    const auto& item = queue.items[queue.index];
    int64_t t = broadcastTime();
    for (const auto& airing : item.airings) {
        if (airing.is_on_at(t)) {
            return &airing;
        }
    }
    return nullptr;
}

void PlayerView::updateInfo()
{
    const auto& item = queue.items[queue.index];
    const twinlead::Airing* airing = currentAiring();
    shownAiringTime = airing ? airing->time : 0;
    logo->setUrl(ImageCache::sized(item.logo, 300, 200));
    logoPlate->setVisibility(item.logo.empty() ? brls::Visibility::GONE : brls::Visibility::VISIBLE);

    if (airing == nullptr) {
        image->setUrl(item.image);
        image->setVisibility(item.image.empty() ? brls::Visibility::GONE : brls::Visibility::VISIBLE);
        title->setText(item.title);
        subtitle->setText(item.subtitle);
        summary->setText(shortSummary(item.summary));
        return;
    }

    image->setVisibility(brls::Visibility::VISIBLE);
    image->setUrl(ImageCache::sized(airing->image, 480, 270));
    title->setText(style::displayTitle(*airing));

    std::vector<std::string> parts;
    if (!item.channelLabel.empty()) {
        parts.push_back(item.channelLabel);
    }
    if (!airing->episode_title.empty()) {
        parts.push_back(airing->episode_title);
    }
    std::string numbers = style::seasonEpisode(*airing);
    if (!numbers.empty()) {
        parts.push_back(numbers);
    } else if (!airing->original_date.empty()) {
        parts.push_back(style::longDate(airing->original_date));
    }
    std::string line;
    for (size_t i = 0; i < parts.size(); i++) {
        line += (i ? "      " : "") + parts[i];
    }
    subtitle->setText(line);
    summary->setText(shortSummary(airing->summary));
}

void PlayerView::updateTimes()
{
    auto& player = MpvPlayer::instance();
    const auto& item = queue.items[queue.index];
    if (item.live) {
        const twinlead::Airing* airing = currentAiring();
        if (airing) {
            position->setText(style::clockTime(airing->time));
            duration->setText(style::clockTime(airing->ends_at()));
        } else {
            position->setText(behindLive() ? "-" + formatTime(liveTimeline.behind()) : "main/player/live"_i18n);
            duration->setText("");
        }
    } else {
        position->setText(formatTime(player.position()));
        duration->setText(length() > 0 ? formatTime(length()) : "");
    }
}

void PlayerView::updateTechnicalInfo()
{
    auto& player = MpvPlayer::instance();
    auto value = [&player](const char* name) {
        std::string text = player.displayProperty(name);
        return text.empty() ? std::string("-") : text;
    };
    technicalInfo = {
        "main/player/info/video"_i18n + ": " + value("video-codec"),
        "main/player/info/size"_i18n + ": " + value("video-params/w") + " x " + value("video-params/h") + ", " +
            value("container-fps") + " fps",
        "main/player/info/decoder"_i18n + ": " + value("hwdec-current"),
        "main/player/info/deinterlace"_i18n + ": " + value("deinterlace"),
        "main/player/info/dropped"_i18n + ": " + value("decoder-frame-drop-count") + " / " + value("frame-drop-count"),
        "main/player/info/audio"_i18n + ": " + value("audio-codec-name") + ", " + value("audio-params/hr-channels") +
            " > " + value("audio-out-params/hr-channels"),
        "main/player/info/bitrate"_i18n + ": " + value("video-bitrate") + " / " + value("audio-bitrate"),
        "main/player/info/cache"_i18n + ": " + value("demuxer-cache-duration") + " s",
    };
}

void PlayerView::openOptions()
{
    auto& player = MpvPlayer::instance();
    std::string audio = "main/player/audio"_i18n;
    for (const auto& track : player.tracks("audio")) {
        if (track.selected) {
            audio += ": " + trackName(track);
        }
    }
    std::vector<std::string> items = {
        "main/player/captions"_i18n + ": " + (player.captions() ? "main/player/on"_i18n : "main/player/off"_i18n),
        "main/player/caption_style"_i18n + ": " +
            (player.captionBackground() ? "main/player/caption_background"_i18n : "main/player/caption_outline"_i18n),
        audio,
        "main/player/technical_info"_i18n + ": " + (showTechnicalInfo ? "main/player/on"_i18n : "main/player/off"_i18n),
    };
    if (!queue.items[queue.index].commercials.empty()) {
        items.push_back("main/player/skip_commercials"_i18n + ": " +
                        (commercialSkip ? "main/player/on"_i18n : "main/player/off"_i18n));
    }
    auto* dropdown = new brls::Dropdown("main/player/options"_i18n, items, [this](int selected) {
        switch (selected) {
        case 0:
            MpvPlayer::instance().toggleCaptions();
            break;
        case 1: {
            bool background = !MpvPlayer::instance().captionBackground();
            MpvPlayer::instance().setCaptionBackground(background);
            twinlead::save_caption_style(background ? "background" : "outline");
            break;
        }
        case 2:
            // Open the list of tracks after this menu closes.
            brls::sync([this]() { this->openAudioTracks(); });
            break;
        case 3:
            showTechnicalInfo = !showTechnicalInfo;
            technicalInfoTime = 0;
            break;
        case 4:
            commercialSkip = !commercialSkip;
            break;
        default:
            break;
        }
    });
    brls::Application::pushActivity(new brls::Activity(dropdown));
}

void PlayerView::openAudioTracks()
{
    auto tracks = MpvPlayer::instance().tracks("audio");
    if (tracks.empty()) {
        brls::Application::notify("main/player/no_audio"_i18n);
        return;
    }
    std::vector<std::string> names;
    int selectedIndex = 0;
    for (size_t i = 0; i < tracks.size(); i++) {
        names.push_back(trackName(tracks[i]));
        if (tracks[i].selected) {
            selectedIndex = (int)i;
        }
    }
    auto* dropdown = new brls::Dropdown(
        "main/player/audio"_i18n, names,
        [tracks](int selected) {
            if (selected >= 0 && selected < (int)tracks.size()) {
                MpvPlayer::instance().selectAudioTrack(tracks[selected].id);
            }
        },
        selectedIndex);
    brls::Application::pushActivity(new brls::Activity(dropdown));
}

void PlayerView::draw(NVGcontext* vg, float x, float y, float width, float height, brls::Style drawStyle,
                      brls::FrameContext* ctx)
{
    auto& player = MpvPlayer::instance();

    // The video goes first, directly into the framebuffer. NanoVG draws the overlay on top later in the frame.
    player.render();
    ImageCache::instance().setPaused(player.loading());

    updateLive();
    skipCommercials();
    saveProgress(false);
    reportLiveStream();

    // A live channel goes to its next program while it plays.
    const twinlead::Airing* airing = currentAiring();
    if ((airing ? airing->time : 0) != shownAiringTime) {
        updateInfo();
    }

    // The status shows at all times when there is something to report.
    std::string statusText;
    if (!openError.empty()) {
        statusText = "main/player/open_error"_i18n + "\n" + openError;
    } else if (opening) {
        statusText = "main/player/tuning"_i18n;
    } else if (!player.lastError().empty()) {
        statusText = "main/player/error"_i18n + "\n" + player.lastError();
    } else if (player.buffering()) {
        statusText = "main/player/buffering"_i18n;
    } else if (player.paused()) {
        statusText = "main/player/paused"_i18n;
    }
    status->setText(statusText);
    status->setVisibility(statusText.empty() ? brls::Visibility::INVISIBLE : brls::Visibility::VISIBLE);

    // While a menu such as the options covers the player, the OSD stays. It goes away some
    // seconds after the menu closes.
    auto stack = brls::Application::getActivitiesStack();
    if (!stack.empty() && stack.back() != this->getParentActivity()) {
        showOsd();
    }
    bool osdVisible = brls::getCPUTimeUsec() < osdHideTime || player.paused() || !player.lastError().empty() ||
                      !openError.empty();
    osdShown = osdVisible;
    auto osdVisibility = osdVisible ? brls::Visibility::VISIBLE : brls::Visibility::INVISIBLE;
    osdTop->setVisibility(osdVisibility);
    osdBottom->setVisibility(osdVisibility);
    if (osdVisible) {
        updateTimes();
    }

    if (showTechnicalInfo && brls::getCPUTimeUsec() >= technicalInfoTime) {
        technicalInfoTime = brls::getCPUTimeUsec() + kTechnicalInfoRefreshUs;
        updateTechnicalInfo();
    }

    brls::Box::draw(vg, x, y, width, height, drawStyle, ctx);

    if (osdVisible) {
        drawProgress(vg);
        measureHints(vg);
    }
    if (showTechnicalInfo) {
        drawTechnicalInfo(vg, x + 40, y + 110);
    }
    // The prompt is above the bottom panel of the OSD when it shows. "Go to Live" shows only with
    // the OSD, because the user can watch behind live for a long time.
    float promptBottom = osdVisible ? osdBottom->getY() : y + height;
    bool skipPrompt = brls::getCPUTimeUsec() < skipPromptHideTime;
    bool livePrompt = osdVisible && behindLive();
    promptShown = skipPrompt || livePrompt;
    if (livePrompt) {
        drawPrompt(vg, "main/player/go_to_live"_i18n, x + width, promptBottom, 0);
    } else if (skipPrompt) {
        float remaining = (float)(skipPromptHideTime - brls::getCPUTimeUsec()) / kSkipPromptUs;
        drawPrompt(vg, "main/player/skip_commercial"_i18n, x + width, promptBottom, remaining);
    }
    // Below the top panel of the OSD.
    channelNumber->draw(vg, x + width - 40, y + 80);
}

void PlayerView::drawPrompt(NVGcontext* vg, const std::string& label, float right, float bottom, float remaining)
{
    constexpr float kMargin = 40;
    constexpr float kPaddingX = 22;
    constexpr float kHeight = 56;
    std::string text = keys::icon(brls::BUTTON_X) + "  " + label;
    nvgFontFaceId(vg, brls::Application::getFont(brls::FONT_REGULAR));
    nvgFontSize(vg, 22);
    float bounds[4];
    float textWidth = nvgTextBounds(vg, 0, 0, text.c_str(), nullptr, bounds);
    float boxWidth = textWidth + 2 * kPaddingX;
    float boxX = right - kMargin - boxWidth;
    float boxY = bottom - kMargin / 2 - kHeight;
    promptRect = brls::Rect(boxX, boxY, boxWidth, kHeight);

    nvgBeginPath(vg);
    nvgRoundedRect(vg, boxX, boxY, boxWidth, kHeight, 8);
    nvgFillColor(vg, nvgRGBA(0, 0, 0, 200));
    nvgFill(vg);

    // A line at the bottom shows the time until the prompt goes away.
    if (remaining > 0) {
        nvgBeginPath(vg);
        nvgRect(vg, boxX + 8, boxY + kHeight - 6, (boxWidth - 16) * std::min(remaining, 1.0f), 3);
        nvgFillColor(vg, style::progress());
        nvgFill(vg);
    }

    nvgFillColor(vg, style::osdText());
    nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);
    nvgText(vg, boxX + kPaddingX, boxY + kHeight / 2 - 2, text.c_str(), nullptr);
}

void PlayerView::drawTechnicalInfo(NVGcontext* vg, float x, float y)
{
    constexpr float kLineHeight = 24;
    constexpr float kPadding = 16;
    nvgFontFaceId(vg, brls::Application::getFont(brls::FONT_REGULAR));
    nvgFontSize(vg, 17);

    float width = 0;
    float bounds[4];
    for (const auto& line : technicalInfo) {
        width = std::max(width, nvgTextBounds(vg, 0, 0, line.c_str(), nullptr, bounds));
    }
    float height = kLineHeight * technicalInfo.size();

    nvgBeginPath(vg);
    nvgRoundedRect(vg, x, y, width + 2 * kPadding, height + 2 * kPadding, 8);
    nvgFillColor(vg, nvgRGBA(0, 0, 0, 200));
    nvgFill(vg);

    nvgFillColor(vg, style::osdText());
    nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_TOP);
    for (size_t i = 0; i < technicalInfo.size(); i++) {
        nvgText(vg, x + kPadding, y + kPadding + i * kLineHeight, technicalInfo[i].c_str(), nullptr);
    }
}

void PlayerView::drawProgress(NVGcontext* vg)
{
    auto& player = MpvPlayer::instance();
    const auto& item = queue.items[queue.index];

    double fraction = -1;
    double liveFraction = -1;  // The live position, when playback is behind it.
    if (item.live) {
        const twinlead::Airing* airing = currentAiring();
        if (airing && airing->duration > 0) {
            fraction = (double)(broadcastTime() - airing->time) / airing->duration;
            if (behindLive()) {
                liveFraction = std::clamp((double)(now() - airing->time) / airing->duration, 0.0, 1.0);
            }
        }
    } else if (length() > 0) {
        fraction = player.position() / length();
    }
    if (fraction < 0) {
        return;
    }
    fraction = std::clamp(fraction, 0.0, 1.0);

    float x = progress->getX();
    float y = progress->getY();
    float w = progress->getWidth();
    float h = progress->getHeight();

    nvgBeginPath(vg);
    nvgRoundedRect(vg, x, y, w, h, h / 2);
    nvgFillColor(vg, nvgRGBA(255, 255, 255, 60));
    nvgFill(vg);

    // The part between the position and live.
    if (liveFraction > fraction) {
        nvgBeginPath(vg);
        nvgRoundedRect(vg, x, y, w * (float)liveFraction, h, h / 2);
        nvgFillColor(vg, nvgRGBA(255, 255, 255, 110));
        nvgFill(vg);
    }

    nvgBeginPath(vg);
    nvgRoundedRect(vg, x, y, w * (float)fraction, h, h / 2);
    nvgFillColor(vg, style::progress());
    nvgFill(vg);

    // The commercial breaks of a recording show in yellow.
    if (!item.live && length() > 0) {
        for (const auto& [start, end] : item.commercials) {
            float left = x + w * (float)std::clamp(start / length(), 0.0, 1.0);
            float right = x + w * (float)std::clamp(end / length(), 0.0, 1.0);
            nvgBeginPath(vg);
            nvgRect(vg, left, y, std::max(right - left, 2.0f), h);
            nvgFillColor(vg, nvgRGBA(255, 205, 80, 210));
            nvgFill(vg);
        }
    }

    // A marker shows the position.
    nvgBeginPath(vg);
    nvgRoundedRect(vg, x + w * (float)fraction - 2, y - 8, 4, h + 16, 2);
    nvgFillColor(vg, style::osdText());
    nvgFill(vg);

    // Live TV shows its distance from live below the marker.
    if (item.live) {
        std::string text = behindLive() ? "-" + formatTime(liveTimeline.behind()) : "main/player/live"_i18n;
        nvgFontFaceId(vg, brls::Application::getFont(brls::FONT_REGULAR));
        nvgFontSize(vg, 15);
        nvgTextAlign(vg, NVG_ALIGN_CENTER | NVG_ALIGN_TOP);
        nvgText(vg, std::clamp(x + w * (float)fraction, x + 18, x + w - 18), y + h + 11, text.c_str(), nullptr);
    }
}

void PlayerView::skipCommercials()
{
    auto& player = MpvPlayer::instance();
    const auto& item = queue.items[queue.index];
    if (item.live || item.commercials.empty() || player.loading()) {
        return;
    }
    double position = player.position();
    if (position <= 0) {
        return;  // mpv does not know the position yet.
    }
    double previous = lastPosition;
    lastPosition = position;
    // Skip a break when normal playback goes into it, or when playback starts in it. A seek moves
    // more than 2 seconds, so the user can seek into a break to watch it.
    bool firstPosition = previous < 0;
    bool playing = !firstPosition && position > previous && position - previous < 2;
    for (const auto& [start, end] : item.commercials) {
        if (position < start || position >= end - 1) {
            continue;
        }
        bool entered = playing && previous < start + 0.5;
        bool startedInside = firstPosition && item.startSeconds <= start + 0.5;
        if (!(entered || startedInside)) {
            return;
        }
        if (commercialSkip) {
            brls::Logger::info("Skip the commercial break from {:.0f} s to {:.0f} s", start, end);
            player.seekAbsolute(end);
            lastPosition = end;
            brls::Application::notify("main/player/skipped"_i18n);
        } else {
            // The other Channels apps show a prompt for some seconds. X skips the break.
            skipPromptEnd = end;
            skipPromptHideTime = brls::getCPUTimeUsec() + kSkipPromptUs;
        }
        return;
    }
    // The prompt goes away when playback is not in its break.
    skipPromptHideTime = 0;
}

PlayerActivity::PlayerActivity(PlayQueue queue)
    : queue(std::move(queue))
{
}

brls::View* PlayerActivity::createContentView() { return new PlayerView(queue); }

void PlayerView::saveProgress(bool force, std::function<void()> then)
{
    auto finish = [then]() {
        if (then) {
            brls::sync(then);
        }
    };
    const auto& item = queue.items[queue.index];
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
