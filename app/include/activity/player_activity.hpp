// The full-screen player, with an on-screen display (OSD) for the title and the progress.

#pragma once

#include <atomic>
#include <borealis.hpp>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "twinlead/backend.hpp"
#include "twinlead/live_timeline.hpp"
#include "twinlead/models.hpp"
#include "player/mpv_player.hpp"
#include "ui/channel_number.hpp"
#include "ui/image_cache.hpp"

namespace twinlead {

struct PlayItem {
    std::string title;     // For example "2.1 WAAA".
    std::string subtitle;  // For example the program that is on now.
    // The stream. For a live channel of the guide, the URL is empty and the player opens the
    // channel with the backend.
    std::string url;
    // HTTP header lines for the stream, for example the token of a Plex server.
    std::vector<std::string> headers;
    bool live = false;
    double startSeconds = 0;  // The resume position of a recording.
    std::string channelLabel;  // For example "2.1  WAAA". Empty for a recording.
    std::string logo;
    // For live TV: the guide of the channel. The overlay shows the airing that is on now.
    std::vector<twinlead::Airing> airings;
    // For a recording: the image and the summary for the overlay, and the commercial breaks as
    // start and end times in seconds.
    std::string image;
    std::string summary;
    std::vector<std::pair<double, double>> commercials;
    // For a recording: the file on the server. The player saves the watch position to it.
    // Empty for live TV and for a URL from "-p".
    std::string fileId;
    // For live TV from the guide: the channel that the player opens.
    twinlead::GuideChannelInfo channel;
    // For a recording that the server converts: starts the stream. The URL is then empty.
    std::function<std::unique_ptr<twinlead::LiveStream>()> open;
    // For a recording that the server converts: the length from the list, in seconds. The length
    // that the player reads from a converted stream can be wrong.
    double durationSeconds = 0;
    // For a recording on Plex or Jellyfin: gets the commercial breaks from the server. The player
    // calls it on a worker thread after the start.
    std::function<std::vector<std::pair<double, double>>()> loadCommercials;
};

// The items that the player can change between. For live TV, these are the channels, and the
// up and down buttons select the previous and next channel. Up and down do not change a recording.
struct PlayQueue {
    std::vector<PlayItem> items;
    size_t index = 0;
    // Called after the player closes, when the server has the last watch position.
    std::function<void()> onClose;
    // For live TV: finds a typed channel number that the items do not have, for example a channel
    // that the filter of the guide hides.
    std::function<std::optional<PlayItem>(const std::string& typed)> findChannel;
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
    // Plays the live channel of a typed number. A channel that is not in the items plays after
    // the current item, so that the previous channel is one step back.
    void goToChannel(const std::string& typed);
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
    // Finds the parts of the hint text, for taps. Each part starts with the icon of its button.
    void measureHints(NVGcontext* vg);
    // When normal playback goes into a commercial break, jumps over it. With commercial skip
    // off, shows a prompt instead: X then jumps over the break.
    void skipCommercials();
    // Goes back or forward. Live TV moves only in the buffer of the player, and stops at live.
    void jog(double seconds);
    // Goes to live after a pause or a move back. When the buffer does not have the live position,
    // it opens the channel again.
    void goToLive();
    void seekLive(std::optional<double> target);
    void updateLive();
    bool behindLive() const;
    // A prompt for X at the bottom right, above bottom. remaining > 0 adds a line for the time that
    // remains, from 1 to 0.
    void drawPrompt(NVGcontext* vg, const std::string& label, float right, float bottom, float remaining);
    // Sends the watch position of a recording to the server: each 10 seconds while it plays, and
    // with force when the item changes or the player closes. Near the end, it marks the recording
    // as watched. then runs on the main thread after the request, also when there is no request.
    void saveProgress(bool force, std::function<void()> then = nullptr);
    void drawTechnicalInfo(NVGcontext* vg, float x, float y);
    // Opens a live channel of the guide with the backend, on a background thread, then plays it.
    // Opens the live channel or the converted recording of the item. It first stops previous, the
    // stream of the last item.
    void openChannel(size_t index, std::shared_ptr<twinlead::LiveStream> previous);
    // Stops the live stream of the backend, if there is one. The request goes on a background
    // thread, so the tuner becomes free while the next channel opens.
    void stopLiveStream();
    // Gets the commercial breaks of the item from the server, when the list did not have them.
    void loadCommercials(size_t index);
    // The length of the recording that plays, in seconds. 0 when it is not known.
    double length() const;
    // Tells the server each 10 seconds that the live stream still plays, when the backend needs it.
    void reportLiveStream();
    void openOptions();
    void openAudioTracks();
    // The time of the broadcast that plays: the time now, or an earlier time when live TV is behind.
    int64_t broadcastTime() const;
    // The airing of the current live item at the broadcast time, or null.
    const twinlead::Airing* currentAiring() const;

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
    struct HintPart {
        float left;
        float right;
        brls::ControllerButton button;
    };
    std::vector<HintPart> hintParts;
    brls::Rect promptRect;
    bool promptShown = false;
    twinlead::LiveTimeline liveTimeline;
    int64_t shownAiringTime = -1;
    // The live stream of the backend that plays now. Null for a recording and for a URL.
    std::shared_ptr<twinlead::LiveStream> liveStream;
    // The value of playCount for the worker threads. -1 after the player closes.
    std::shared_ptr<std::atomic<int>> playToken = std::make_shared<std::atomic<int>>(0);
    // Changes for each item that plays. A channel that opens after the user changed the item
    // again is stopped and not played.
    int playCount = 0;
    bool opening = false;     // The backend opens the channel now.
    std::string openError;    // Why the backend could not open the channel.
    brls::Time nextReportTime = 0;
    // False after the view is deleted. The callbacks of the background threads read it.
    std::shared_ptr<bool> alive = std::make_shared<bool>(true);
    brls::Event<PlayerEvent>::Subscription playerSubscription;
    // The hint text before the change of the icons to keys, and the end of the subscription to
    // the input type.
    std::string hintText;
    std::function<void()> keysSubscription;
    std::unique_ptr<ChannelNumberInput> channelNumber;

    BRLS_BIND(brls::Box, osdTop, "player/osd_top");
    BRLS_BIND(brls::Box, osdBottom, "player/osd_bottom");
    BRLS_BIND(brls::Box, progress, "player/progress");
    BRLS_BIND(brls::Label, position, "player/position");
    BRLS_BIND(brls::Label, duration, "player/duration");
    BRLS_BIND(brls::Label, status, "player/status");
    BRLS_BIND(brls::Label, hints, "player/hints");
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
