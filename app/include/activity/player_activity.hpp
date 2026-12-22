// The full-screen player, with an on-screen display (OSD) for the title and the progress.

#pragma once

#include <borealis.hpp>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "player/playback_session.hpp"
#include "twinlead/models.hpp"
#include "ui/channel_number.hpp"
#include "ui/image_cache.hpp"
#include "view/mini_guide.hpp"

namespace twinlead {

class PlayerView : public brls::Box {
public:
    explicit PlayerView(PlayQueue queue);
    ~PlayerView() override;

    void draw(NVGcontext* vg, float x, float y, float width, float height, brls::Style style,
              brls::FrameContext* ctx) override;

private:
    // Shows the item that plays now, after the start and after a change.
    void showItem();
    void changeItem(int delta);
    // Plays the live channel of a typed number. A channel that is not in the items plays after
    // the current item, so that the previous channel is one step back.
    void goToChannel(const std::string& typed);
    // Goes to the channel of PlaybackSession::lastChannel().
    void goToLastChannel();
    void openMiniGuide();
    void closeMiniGuide();
    // Closes the guide and plays the item, when it is not the item that plays.
    void tuneMiniGuide(size_t index);
    void showOsd();
    void close();
    void updateInfo();
    void updateTimes();
    void updateTechnicalInfo();
    void drawProgress(NVGcontext* vg);
    // Touch: a tap on the video shows or hides the OSD. A tap on a hint does what its button does.
    // A tap on the time line goes to that time, and a horizontal swipe goes back or forward, as
    // left and right do.
    void tapAt(brls::Point point);
    // Makes one label for each part of the hint text. Each part starts with the icon of its button.
    void showHints();
    // When normal playback goes into a commercial break, jumps over it. With commercial skip
    // off, shows a prompt instead: X then jumps over the break.
    void skipCommercials();
    // Goes back or forward. Live TV moves only in the buffer of the player, and stops at live.
    void jog(double seconds);
    // A prompt for X at the bottom right, above bottom. remaining > 0 adds a line for the time that
    // remains, from 1 to 0.
    void drawPrompt(NVGcontext* vg, const std::string& label, float right, float bottom, float remaining);
    void drawTechnicalInfo(NVGcontext* vg, float x, float y);
    std::vector<std::string> optionItems();
    void openOptions();
    // After a failure that the session cannot recover: the reason, and Retry, Try Transcoding and
    // a way back.
    void openRecovery();
    void openCaptionStyles(brls::Dropdown* options);
    void openAudioTracks(brls::Dropdown* options);
    // The time of the broadcast that plays: the time now, or an earlier time when live TV is behind.
    int64_t broadcastTime() const;
    // The airing of the current live item at the broadcast time, or null.
    const twinlead::Airing* currentAiring() const;

    brls::Time osdHideTime = 0;
    bool osdShown = false;  // The OSD showed in the last frame.
    brls::Time technicalInfoTime = 0;
    bool showTechnicalInfo = false;
    bool commercialSkip = true;
    // The end of the commercial break of the skip prompt, and the time when the prompt goes away.
    // The prompt shows while skipPromptHideTime is in the future.
    double skipPromptEnd = 0;
    brls::Time skipPromptHideTime = 0;
    double lastPosition = -1;
    std::vector<std::string> technicalInfo;
    struct HintPart {
        brls::Label* label;
        brls::ControllerButton button;  // _BUTTON_MAX for a hint that takes no taps.
    };
    std::vector<HintPart> hintParts;
    brls::Rect promptRect;
    bool promptShown = false;
    int64_t shownAiringTime = -1;
    // True when the playback continues in the preview after this view closes.
    bool keepPlaying = false;
    brls::Event<PlayerEvent>::Subscription playerSubscription;
    brls::VoidEvent::Subscription itemSubscription;
    // The hint text before the change of the icons to keys, and the end of the subscription to
    // the input type.
    std::string hintText;
    std::function<void()> keysSubscription;
    std::unique_ptr<ChannelNumberInput> channelNumber;
    MiniGuide miniGuide;

    BRLS_BIND(brls::Box, osdTop, "player/osd_top");
    BRLS_BIND(brls::Box, osdBottom, "player/osd_bottom");
    BRLS_BIND(brls::Box, progress, "player/progress");
    BRLS_BIND(brls::Label, position, "player/position");
    BRLS_BIND(brls::Label, duration, "player/duration");
    BRLS_BIND(brls::Label, status, "player/status");
    BRLS_BIND(brls::Box, hints, "player/hints");
    BRLS_BIND(RemoteImage, image, "player/image");
    BRLS_BIND(RemoteImage, logo, "player/logo");
    BRLS_BIND(brls::Box, logoPlate, "player/logo_plate");
    BRLS_BIND(brls::Label, title, "player/title");
    BRLS_BIND(brls::Label, subtitle, "player/subtitle");
    BRLS_BIND(brls::Label, summary, "player/summary");
};

class PlayerActivity : public brls::Activity {
public:
    explicit PlayerActivity(PlayQueue queue);
    brls::View* createContentView() override;

private:
    PlayQueue queue;
};

}  // namespace twinlead
