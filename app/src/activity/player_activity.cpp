#include "activity/player_activity.hpp"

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


constexpr brls::Time kOsdShowTimeUs = 5 * 1000 * 1000;
constexpr brls::Time kTechnicalInfoRefreshUs = 500 * 1000;
// The time that the prompt to skip a commercial break shows.
constexpr brls::Time kSkipPromptUs = 10 * 1000 * 1000;
constexpr double kSeekBackSeconds = 10;
constexpr double kSeekForwardSeconds = 30;
constexpr size_t kMaxSummary = 220;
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

PlaybackSession& session() { return PlaybackSession::instance(); }

}  // namespace

PlayerView::PlayerView(PlayQueue queue)
{
    // The setting gives the start value. The option of the player changes it for this playback only.
    commercialSkip = twinlead::config().skip_commercials;
    this->inflateFromXMLRes("xml/views/player.xml");
    this->setFocusable(true);
    this->setHideHighlight(true);
    keysSubscription = keys::onChange([this]() { showHints(); });
    this->setHideClickAnimation(true);

    // The number keys go to a channel. A sends the typed number at once, and B clears it.
    channelNumber = std::make_unique<ChannelNumberInput>(this, [this](const std::string& typed) { goToChannel(typed); });
    this->registerAction("hints/back"_i18n, brls::BUTTON_B, [this](brls::View*) {
        if (channelNumber->cancel()) {
            return true;
        }
        if (miniGuide.isOpen()) {
            closeMiniGuide();
            return true;
        }
        // Above the guide, live TV continues in the preview.
        this->keepPlaying = session().canPreview() && brls::Application::getActivitiesStack().size() == 2;
        this->close();
        return true;
    });
    this->registerAction("main/player/pause"_i18n, brls::BUTTON_A, [this](brls::View*) {
        if (channelNumber->submit()) {
            return true;
        }
        if (miniGuide.isOpen()) {
            tuneMiniGuide(miniGuide.selected());
            return true;
        }
        MpvPlayer::instance().togglePause();
        this->showOsd();
        return true;
    });
    // The first + shows the OSD, which has a hint for +. A + while the OSD shows opens the
    // options, as + does on the other screens. The OSD stays behind the menu.
    this->registerAction("main/player/options"_i18n, brls::BUTTON_START, [this](brls::View*) {
        if (miniGuide.isOpen()) {
            return true;
        }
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
            if (miniGuide.isOpen()) {
                return true;
            }
            if (session().behindLive()) {
                session().goToLive();
                this->showOsd();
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
            // The guide keeps the place behind live.
            if (!miniGuide.isOpen()) this->jog(-kSeekBackSeconds);
            return true;
        },
        true, true);
    this->registerAction(
        "main/player/forward"_i18n, brls::BUTTON_NAV_RIGHT,
        [this](brls::View*) {
            if (!miniGuide.isOpen()) this->jog(kSeekForwardSeconds);
            return true;
        },
        true, true);
    // Up selects the next channel in the list (a higher number), as on a TV remote. Up and down
    // only show the OSD for a recording.
    this->registerAction(
        "main/player/next"_i18n, brls::BUTTON_NAV_UP,
        [this](brls::View*) {
            // In the guide, up moves up the list, to a lower number.
            if (miniGuide.isOpen()) {
                miniGuide.move(-1, session().queue().items.size());
                return true;
            }
            this->changeItem(1);
            return true;
        },
        true);
    this->registerAction(
        "main/player/previous"_i18n, brls::BUTTON_NAV_DOWN,
        [this](brls::View*) {
            if (miniGuide.isOpen()) {
                miniGuide.move(1, session().queue().items.size());
                return true;
            }
            this->changeItem(-1);
            return true;
        },
        true);

    // R goes back to the last channel, as the Last button of a TV remote does.
    this->registerAction(
        "main/player/last_channel"_i18n, brls::BUTTON_RB,
        [this](brls::View*) {
            if (!miniGuide.isOpen()) this->goToLastChannel();
            return true;
        },
        true);

    // Y opens the guide over the video, and closes it again.
    this->registerAction(
        "main/guide/title"_i18n, brls::BUTTON_Y,
        [this](brls::View*) {
            if (miniGuide.isOpen()) {
                closeMiniGuide();
            } else {
                openMiniGuide();
            }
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

    playerSubscription = session().getEvent()->subscribe([this](PlayerEvent event) {
        if (event == PlayerEvent::Failed) {
            this->showOsd();
            this->openRecovery();
        } else if (event == PlayerEvent::Ended) {
            this->close();
        }
    });
    session().start(std::move(queue));
    showItem();
    itemSubscription = session().itemChanged()->subscribe([this]() { this->showItem(); });
}

PlayerView::~PlayerView()
{
    keysSubscription();
    session().getEvent()->unsubscribe(playerSubscription);
    session().itemChanged()->unsubscribe(itemSubscription);
    // The stream can fail between the press of B and the close.
    if (keepPlaying && session().canPreview()) {
        session().moveToPreview();
    } else {
        session().stop();
    }
    // The guide focuses the channel that played last.
    brls::sync([]() { twinlead::player_closed()->fire(); });
}

void PlayerView::showItem()
{
    const auto& item = session().item();
    // Up and down change the channel only for live TV with more than one channel.
    if (item.live) {
        hintText = session().queue().items.size() > 1 ? "main/player/hints_live"_i18n
                                                      : "main/player/hints_one_channel"_i18n;
    } else {
        hintText = "main/player/hints_recording"_i18n;
    }
    showHints();
    shownAiringTime = -1;
    lastPosition = -1;
    skipPromptHideTime = 0;
    updateInfo();
    showOsd();
}

void PlayerView::changeItem(int delta)
{
    // The list wraps around at each end. Only live TV changes the item.
    const auto& queue = session().queue();
    if (queue.items.size() < 2 || !session().item().live) {
        showOsd();
        return;
    }
    int count = (int)queue.items.size();
    int next = (((int)queue.index + delta) % count + count) % count;
    session().play((size_t)next);
}

void PlayerView::goToChannel(const std::string& typed)
{
    const auto& queue = session().queue();
    if (!session().item().live) {
        return;
    }
    std::vector<std::string> numbers;
    for (const auto& item : queue.items) {
        numbers.push_back(item.channel.number);
    }
    if (auto index = twinlead::ChannelEntry::find(numbers, typed)) {
        if (*index != queue.index) {
            session().play(*index);
        }
        return;
    }
    std::optional<PlayItem> item = queue.findChannel ? queue.findChannel(typed, nullptr) : std::nullopt;
    if (!item) {
        brls::Application::notify(brls::getStr("main/guide/channel_not_found", typed));
        return;
    }
    session().insertAndPlay(std::move(*item));
}

void PlayerView::goToLastChannel()
{
    const auto* channel = session().lastChannel();
    if (!channel) {
        showOsd();
        return;
    }
    const auto& queue = session().queue();
    for (size_t i = 0; i < queue.items.size(); i++) {
        if (queue.items[i].live && channel_key(queue.items[i].channel) == channel_key(*channel)) {
            brls::Logger::info("Go to the last channel {}", channel->number);
            session().play(i);
            return;
        }
    }
    // The channel is not in the list of this player, for example after a filter change.
    std::optional<PlayItem> item = queue.findChannel ? queue.findChannel(channel->number, channel) : std::nullopt;
    if (!item) {
        brls::Application::notify(brls::getStr("main/guide/channel_not_found", channel->number));
        return;
    }
    brls::Logger::info("Go to the last channel {}", channel->number);
    session().insertAndPlay(std::move(*item));
}

void PlayerView::openMiniGuide()
{
    // Only live TV with more than one channel has a guide.
    if (!session().item().live || session().queue().items.size() < 2) {
        showOsd();
        return;
    }
    brls::Logger::info("Mini-guide: open");
    miniGuide.open(session().queue().index);
}

void PlayerView::closeMiniGuide()
{
    miniGuide.close();
    // The OSD stays away, so that the video shows at once.
    osdHideTime = 0;
}

void PlayerView::tuneMiniGuide(size_t index)
{
    closeMiniGuide();
    if (index == session().queue().index || index >= session().queue().items.size()) {
        return;
    }
    brls::Logger::info("Mini-guide: tune to {}", session().queue().items[index].channel.number);
    session().play(index);
}

void PlayerView::jog(double seconds)
{
    if (session().item().live) {
        session().seekBy(seconds);
    } else if (session().length() > 0) {
        MpvPlayer::instance().seekRelative(seconds);
    }
    showOsd();
}

int64_t PlayerView::broadcastTime() const
{
    return now() - (session().behindLive() ? std::lround(session().timeline().behind()) : 0);
}

void PlayerView::showOsd() { osdHideTime = brls::getCPUTimeUsec() + kOsdShowTimeUs; }

void PlayerView::tapAt(brls::Point point)
{
    // In the guide, a tap on a row selects the channel, and a second tap plays it. A tap on the
    // video closes the guide.
    if (miniGuide.isOpen()) {
        if (auto index = miniGuide.itemAt(point)) {
            if (*index == miniGuide.selected()) {
                tuneMiniGuide(*index);
            } else {
                miniGuide.move((int)*index - (int)miniGuide.selected(), session().queue().items.size());
            }
        } else if (!miniGuide.contains(point)) {
            closeMiniGuide();
        }
        return;
    }
    if (promptShown && promptRect.pointInside(point)) {
        touch::press(this, brls::BUTTON_X);
        return;
    }
    if (!osdShown) {
        showOsd();
        return;
    }
    // The hints are in the bottom panel. A tap goes to the nearest hint in its row, so the space
    // between the hints also counts, for a finger.
    brls::Rect hintRow = hints->getFrame();
    constexpr float kHintMargin = 16;
    if (point.y >= hintRow.getMinY() - kHintMargin && point.y <= hintRow.getMaxY() + kHintMargin) {
        const HintPart* nearest = nullptr;
        float distance = 0;
        for (const auto& part : hintParts) {
            brls::Rect frame = part.label->getFrame();
            float d = point.x < frame.getMinX() ? frame.getMinX() - point.x
                      : point.x > frame.getMaxX() ? point.x - frame.getMaxX() : 0;
            if (!nearest || d < distance) {
                nearest = &part;
                distance = d;
            }
        }
        if (nearest && nearest->button != brls::_BUTTON_MAX) {
            touch::press(this, nearest->button);
        } else {
            showOsd();
        }
        return;
    }
    // The time line. The area is higher than the line, for a finger.
    auto& player = MpvPlayer::instance();
    const auto& item = session().item();
    brls::Rect bar = progress->getFrame();
    constexpr float kTouchMargin = 24;
    bool onBar = point.x >= bar.getMinX() && point.x <= bar.getMaxX() &&
                 std::fabs(point.y - bar.getMidY()) <= kTouchMargin;
    double barFraction = std::clamp((point.x - bar.getMinX()) / bar.getWidth(), 0.0f, 1.0f);
    const twinlead::Airing* airing = item.live ? currentAiring() : nullptr;
    if (airing && onBar) {
        session().seekToBehind((double)(now() - airing->time) - barFraction * airing->duration);
        showOsd();
        return;
    }
    if (!item.live && session().length() > 0 && onBar) {
        double target = session().length() * barFraction;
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

void PlayerView::showHints()
{
    std::string text = keys::text(hintText);
    hints->clearViews();
    hintParts.clear();
    // The parts are separated by three spaces.
    static const std::string kSeparator = "   ";
    size_t start = 0;
    while (start < text.size()) {
        size_t end = text.find(kSeparator, start);
        std::string part = text.substr(start, end == std::string::npos ? std::string::npos : end - start);
        start = end == std::string::npos ? text.size() : end + kSeparator.size();
        if (part.empty()) {
            continue;
        }
        auto* label = new brls::Label();
        label->setText(part);
        label->setFontSize(20);
        label->setTextColor(style::osdText());
        label->setSingleLine(true);
        hints->addView(label);
        // The arrows give no button: a swipe does what they do.
        brls::ControllerButton button = keys::buttonAt(part, 0);
        switch (button) {
            case brls::BUTTON_A:
            case brls::BUTTON_B:
            case brls::BUTTON_X:
            case brls::BUTTON_Y:
            case brls::BUTTON_RB:
            case brls::BUTTON_START:
            case brls::BUTTON_BACK: break;
            default: button = brls::_BUTTON_MAX; break;
        }
        hintParts.push_back(HintPart{label, button});
    }
}

void PlayerView::openRecovery()
{
    std::string text = session().failureText();
    if (session().failure() == PlaybackSession::Failure::Tuner) {
        text += "\n\n" + "main/player/tuner_busy"_i18n;
    } else if (session().failure() == PlaybackSession::Failure::SignIn) {
        text += "\n\n" + "main/player/sign_in_error"_i18n;
    }
    auto* dialog = new brls::Dialog(text);
    bool live = session().active() && session().item().live;
    auto addReturn = [this, dialog, live]() {
        dialog->addButton(live ? "main/player/return_to_guide"_i18n : "main/player/return_to_library"_i18n,
                          [this]() { this->close(); });
    };
    // The first button has the focus. A retry or another format does not help when the server does
    // not have the stream, so the way back comes first.
    bool notFound = session().failure() == PlaybackSession::Failure::NotFound;
    if (notFound) {
        addReturn();
    }
    // The buttons act after the dialog closes.
    dialog->addButton("main/player/retry"_i18n, []() { brls::sync([]() { session().retry(); }); });
    if (!notFound && session().canTryTranscoding()) {
        dialog->addButton("main/player/try_transcoding"_i18n, []() {
            brls::sync([]() { session().retry(twinlead::StreamFormat::Transcoded); });
        });
    }
    if (!notFound) {
        addReturn();
    }
    dialog->open();
}

void PlayerView::close()
{
    // Pop on the next frame. The view must not delete itself during its own action.
    brls::sync([]() { brls::Application::popActivity(brls::TransitionAnimation::NONE); });
}

const twinlead::Airing* PlayerView::currentAiring() const
{
    const auto& item = session().item();
    int64_t t = broadcastTime();
    if (!item.airings) {
        return nullptr;
    }
    for (const auto& airing : *item.airings) {
        if (airing.is_on_at(t)) {
            return &airing;
        }
    }
    return nullptr;
}

void PlayerView::updateInfo()
{
    const auto& item = session().item();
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
    const auto& item = session().item();
    if (item.live) {
        const twinlead::Airing* airing = currentAiring();
        if (airing) {
            position->setText(style::clockTime(airing->time));
            duration->setText(style::clockTime(airing->ends_at()));
        } else {
            position->setText(session().behindLive() ? "-" + formatTime(session().timeline().behind()) : "main/player/live"_i18n);
            duration->setText("");
        }
    } else {
        position->setText(formatTime(player.position()));
        duration->setText(session().length() > 0 ? formatTime(session().length()) : "");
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
        "main/settings/stream_format"_i18n + ": " +
            (session().attemptFormat() == StreamFormat::Transcoded ? "main/settings/stream_transcoded"_i18n
                                                                  : "main/settings/stream_original"_i18n),
        "main/player/info/retries"_i18n + ": " + std::to_string(session().retryCount()),
    };
    if (session().tuneMs() >= 0) {
        technicalInfo.push_back("main/player/info/tune"_i18n + ": " + std::to_string(session().tuneMs()) + " ms");
    }
}

std::vector<std::string> PlayerView::optionItems()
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
    if (session().item().live && can_save_channel_format() && !session().item().channel.number.empty()) {
        auto format = channel_format(session().item().channel);
        auto name = !format ? "main/player/use_settings"_i18n
                    : *format == StreamFormat::Transcoded ? "main/settings/stream_transcoded"_i18n
                                                          : "main/settings/stream_original"_i18n;
        items.push_back("main/player/channel_format"_i18n + ": " + name);
    } else if (!session().item().commercials.empty()) {
        items.push_back("main/player/skip_commercials"_i18n + ": " +
                        (commercialSkip ? "main/player/on"_i18n : "main/player/off"_i18n));
    }
    return items;
}

void PlayerView::openOptions()
{
    // An on/off row changes its value at once. A row with more values opens a list on top of the
    // menu. The menu stays open in both cases and shows the new value. B closes it.
    auto* dropdown = new brls::Dropdown("main/player/options"_i18n, optionItems(), [](int) {});
    dropdown->setStayOpen([this, dropdown](int selected) -> std::vector<std::string> {
        switch (selected) {
        case 0:
            MpvPlayer::instance().toggleCaptions();
            twinlead::save_captions(MpvPlayer::instance().captions());
            break;
        case 1:
            brls::sync([this, dropdown]() { this->openCaptionStyles(dropdown); });
            break;
        case 2:
            brls::sync([this, dropdown]() { this->openAudioTracks(dropdown); });
            break;
        case 3:
            showTechnicalInfo = !showTechnicalInfo;
            technicalInfoTime = 0;
            break;
        case 4:
            if (session().item().live) {
                // The preference applies to the next tune. Do not interrupt playback.
                const auto& channel = session().item().channel;
                auto format = channel_format(channel);
                if (!format) format = StreamFormat::Transcoded;
                else if (*format == StreamFormat::Transcoded) format = StreamFormat::Original;
                else format.reset();
                if (!save_channel_format(channel, format)) {
                    brls::Application::notify(brls::getStr("main/server/save_error", config().config_path));
                }
            } else {
                commercialSkip = !commercialSkip;
            }
            break;
        default:
            break;
        }
        return optionItems();
    });
    brls::Application::pushActivity(new brls::Activity(dropdown));
}

void PlayerView::openCaptionStyles(brls::Dropdown* options)
{
    std::vector<std::string> names = {"main/player/caption_outline"_i18n, "main/player/caption_background"_i18n};
    int current = MpvPlayer::instance().captionBackground() ? 1 : 0;
    auto* dropdown = new brls::Dropdown(
        "main/player/caption_style"_i18n, names,
        [](int selected) {
            if (selected == 0 || selected == 1) {
                bool background = selected == 1;
                MpvPlayer::instance().setCaptionBackground(background);
                twinlead::save_caption_style(background ? "background" : "outline");
            }
        },
        current, [this, options](int) { options->setValue(1, optionItems()[1]); });
    brls::Application::pushActivity(new brls::Activity(dropdown));
}

void PlayerView::openAudioTracks(brls::Dropdown* options)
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
                // The next channels and recordings use a track in this language when they have
                // one. A track without a language clears the preference.
                const std::string& language = tracks[selected].language;
                MpvPlayer::instance().setAudioLanguage(language);
                twinlead::save_audio_language(language);
                brls::Logger::info("Audio language: {}", language.empty() ? "default" : language);
            }
        },
        selectedIndex,
        [options, tracks](int selected) {
            // mpv changes the track a moment later. The row shows the selected track at once.
            if (selected >= 0 && selected < (int)tracks.size()) {
                options->setValue(2, "main/player/audio"_i18n + ": " + trackName(tracks[selected]));
            }
        });
    brls::Application::pushActivity(new brls::Activity(dropdown));
}

void PlayerView::draw(NVGcontext* vg, float x, float y, float width, float height, brls::Style drawStyle,
                      brls::FrameContext* ctx)
{
    auto& player = MpvPlayer::instance();

    // The video goes first, directly into the framebuffer. NanoVG draws the overlay on top later in the frame.
    player.render();
    skipCommercials();

    // A live channel goes to its next program while it plays.
    const twinlead::Airing* airing = currentAiring();
    if ((airing ? airing->time : 0) != shownAiringTime) {
        updateInfo();
    }

    // The status shows at all times when there is something to report.
    std::string statusText;
    if (session().recovering()) {
        statusText = "main/player/reconnecting"_i18n;
    } else if (!session().failureText().empty()) {
        statusText = session().failureText();
    } else if (!session().openError().empty()) {
        statusText = "main/player/open_error"_i18n + "\n" + session().openError();
    } else if (session().opening()) {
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
    // A menu over the player closes the guide.
    if (miniGuide.isOpen() && !stack.empty() && stack.back() != this->getParentActivity()) {
        closeMiniGuide();
    }
    miniGuide.closeWhenIdle();
    // The guide takes the place of the OSD.
    bool osdVisible = !miniGuide.isOpen() &&
                      (brls::getCPUTimeUsec() < osdHideTime || player.paused() || !player.lastError().empty() ||
                       !session().failureText().empty() || !session().openError().empty());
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
    }
    if (showTechnicalInfo) {
        drawTechnicalInfo(vg, x + 40, y + 110);
    }
    // The prompt is above the bottom panel of the OSD when it shows. "Go to Live" shows only with
    // the OSD, because the user can watch behind live for a long time.
    float promptBottom = osdVisible ? osdBottom->getY() : y + height;
    bool skipPrompt = brls::getCPUTimeUsec() < skipPromptHideTime;
    bool livePrompt = osdVisible && session().behindLive();
    if (miniGuide.isOpen()) {
        skipPrompt = false;
        miniGuide.draw(vg, x, y, width, height, session().queue(), session().queue().index, now());
    }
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
    const auto& item = session().item();

    double fraction = -1;
    double liveFraction = -1;  // The live position, when playback is behind it.
    if (item.live) {
        const twinlead::Airing* airing = currentAiring();
        if (airing && airing->duration > 0) {
            fraction = (double)(broadcastTime() - airing->time) / airing->duration;
            if (session().behindLive()) {
                liveFraction = std::clamp((double)(now() - airing->time) / airing->duration, 0.0, 1.0);
            }
        }
    } else if (session().length() > 0) {
        fraction = player.position() / session().length();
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
    if (!item.live && session().length() > 0) {
        for (const auto& [start, end] : item.commercials) {
            float left = x + w * (float)std::clamp(start / session().length(), 0.0, 1.0);
            float right = x + w * (float)std::clamp(end / session().length(), 0.0, 1.0);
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
        std::string text = session().behindLive() ? "-" + formatTime(session().timeline().behind()) : "main/player/live"_i18n;
        nvgFontFaceId(vg, brls::Application::getFont(brls::FONT_REGULAR));
        nvgFontSize(vg, 15);
        nvgTextAlign(vg, NVG_ALIGN_CENTER | NVG_ALIGN_TOP);
        nvgText(vg, std::clamp(x + w * (float)fraction, x + 18, x + w - 18), y + h + 11, text.c_str(), nullptr);
    }
}

void PlayerView::skipCommercials()
{
    auto& player = MpvPlayer::instance();
    const auto& item = session().item();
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

}  // namespace twinlead
