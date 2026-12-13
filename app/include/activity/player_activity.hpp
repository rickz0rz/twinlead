// The full-screen player, with an on-screen display (OSD) for the title and the progress.

#pragma once

#include <borealis.hpp>
#include <functional>
#include <string>
#include <vector>

#include "channels/models.hpp"
#include "player/mpv_player.hpp"
#include "ui/image_cache.hpp"

namespace twinlead {

struct PlayItem {
    std::string title;     // For example "2.1 WAAA".
    std::string subtitle;  // For example the program that is on now.
    std::string url;
    bool live = false;
    double startSeconds = 0;  // The resume position of a recording.
    std::string channelLabel;  // For example "2.1  WAAA". Empty for a recording.
    std::string logo;
    // For live TV: the guide of the channel. The overlay shows the airing that is on now.
    std::vector<channels::Airing> airings;
    // For a recording: the image and the summary for the overlay, and the commercial breaks as
    // start and end times in seconds.
    std::string image;
    std::string summary;
    std::vector<std::pair<double, double>> commercials;
    // For a recording: the file on the server. The player saves the watch position to it.
    // Empty for live TV and for a URL from "-p".
    std::string fileId;
};

// The items that the player can change between. For live TV, these are the channels, and the
// up and down buttons select the previous and next channel. Up and down do not change a recording.
struct PlayQueue {
    std::vector<PlayItem> items;
    size_t index = 0;
    // Called after the player closes, when the server has the last watch position.
    std::function<void()> onClose;
};

class PlayerView : public brls::Box {
public:
    explicit PlayerView(PlayQueue queue);
    ~PlayerView() override;

    void draw(NVGcontext* vg, float x, float y, float width, float height, brls::Style style,
              brls::FrameContext* ctx) override;

private:
    void play(size_t index);
    void changeItem(int delta);
    void showOsd();
    void close();
    void updateInfo();
    void updateTimes();
    void updateTechnicalInfo();
    void drawProgress(NVGcontext* vg);
    // When normal playback goes into a commercial break, jumps over it. With commercial skip
    // off, shows a prompt instead: X then jumps over the break.
    void skipCommercials();
    void drawSkipPrompt(NVGcontext* vg, float x, float y, float width, float height);
    // Sends the watch position of a recording to the server: each 10 seconds while it plays, and
    // with force when the item changes or the player closes. Near the end, it marks the recording
    // as watched. then runs on the main thread after the request, also when there is no request.
    void saveProgress(bool force, std::function<void()> then = nullptr);
    void drawTechnicalInfo(NVGcontext* vg, float x, float y);
    void openOptions();
    void openAudioTracks();
    // The airing of the current live item that is on now, or null.
    const channels::Airing* currentAiring() const;

    PlayQueue queue;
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
    double savedPosition = -1;
    brls::Time nextSaveTime = 0;
    bool watchedSent = false;
    bool ended = false;  // The current recording played to its end.
    std::vector<std::string> technicalInfo;
    int64_t shownAiringTime = -1;
    brls::Event<PlayerEvent>::Subscription playerSubscription;

    BRLS_BIND(brls::Box, osdTop, "player/osd_top");
    BRLS_BIND(brls::Box, osdBottom, "player/osd_bottom");
    BRLS_BIND(brls::Box, progress, "player/progress");
    BRLS_BIND(brls::Label, position, "player/position");
    BRLS_BIND(brls::Label, duration, "player/duration");
    BRLS_BIND(brls::Label, status, "player/status");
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
