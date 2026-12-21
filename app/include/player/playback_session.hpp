// The playback of the app: the items, the live stream of the server and the state of live TV.
//
// There is one session. The player screen starts it and shows it at full size. In a theme with the
// preview, live TV continues in a corner of the guide after the player screen closes.
//
// Call all functions on the UI thread.

#pragma once

#include <atomic>
#include <borealis.hpp>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "player/mpv_player.hpp"
#include "twinlead/backend.hpp"
#include "twinlead/live_timeline.hpp"
#include "twinlead/models.hpp"

namespace twinlead {

struct TuneTiming;
struct WatchUpdate;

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
    // For a recording: starts the stream in the format. The URL is then empty.
    std::function<std::unique_ptr<twinlead::LiveStream>(twinlead::StreamFormat)> open;
    // For a recording: the length from the list, in seconds. The session uses it for a converted
    // stream, because the length that the player reads from a converted stream can be wrong.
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

class PlaybackSession {
public:
    static PlaybackSession& instance();
    // True when live TV plays in the corner of the guide. It does not make the session.
    static bool previewPlays();
    // Adds guide data to the live items of the queue, for example after the guide loads more. It
    // adds only airings after the ones that an item has. It does not make the session.
    static void addGuideData(const std::vector<twinlead::GuideChannel>& guide);
    // Forgets the watch update of the recording that the server did not confirm yet. Call it when
    // the user changes the watch state in another way, so that a retry does not undo that change.
    // It does not make the session.
    static void forgetWatchUpdate(const std::string& fileId);
    // Sent when the session starts, stops, or goes to the guide or the player screen.
    static brls::VoidEvent* changed();

    // Plays the queue at full size. It first stops the playback of before. When the preview already
    // plays the live channel of the queue, that stream continues.
    void start(PlayQueue queue);
    // Plays another item of the queue. The stream uses the format, or the saved format when there is
    // none. The format is only for this attempt: the next item uses the saved format again.
    void play(size_t index, std::optional<twinlead::StreamFormat> format = std::nullopt);
    // The format of the current attempt.
    twinlead::StreamFormat attemptFormat() const { return attemptFormat_; }
    // Adds an item after the current item and plays it. The previous item is then one step back.
    void insertAndPlay(PlayItem item);
    // Saves the watch position, stops mpv and stops the live stream, so that the tuner becomes free.
    void stop();
    // Continues the playback in the corner of the guide.
    void moveToPreview();
    // True when the playback can continue in the corner of the guide: the theme has the preview,
    // and a live channel plays without an error.
    bool canPreview() const;

    // The main loop calls it after each frame, on all screens. It does nothing before the first use
    // of the session, so that the app does not start mpv before the user plays something.
    static void updateActive();

    bool active() const { return active_; }
    bool inPreview() const { return active_ && preview_; }
    const PlayQueue& queue() const { return queue_; }
    // The item that plays. Call it only while the session is active.
    const PlayItem& item() const { return queue_.items[queue_.index]; }
    bool opening() const { return opening_; }  // The server opens the channel now.
    // Why the server could not open the channel. Empty when it could.
    const std::string& openError() const { return openError_; }

    // The kind of the last failure. The recovery screen gives guidance for Tuner and SignIn.
    enum class Failure { None, Temporary, Tuner, SignIn };
    Failure failure() const { return failure_; }
    // The text for the viewer about the last failure that the session did not recover. Empty when
    // there is none.
    const std::string& failureText() const { return failureText_; }
    // True while the session opens the stream again after an interruption.
    bool recovering() const { return recovering_; }
    // True when the recovery screen can offer "Try Transcoding": the stream is in the original
    // format and the server can convert it.
    bool canTryTranscoding() const;
    // The channel number for the Last Channel action: the last live channel that showed video, or
    // the channel before it when the current channel showed video. Empty when there is none.
    // A failed tune does not change it. A server change clears it.
    std::string lastChannel() const;
    // Opens the current item again after a failure. A recording continues at the position where it
    // stopped. With a format, only this attempt uses it. The viewer selects it on the recovery
    // screen. A failure of this attempt shows the recovery screen again, with no automatic retry.
    void retry(std::optional<twinlead::StreamFormat> format = std::nullopt);

    // The length of the recording that plays, in seconds. 0 when it is not known.
    double length() const;

    // Live TV moves only in the buffer of the player.
    const twinlead::LiveTimeline& timeline() const { return timeline_; }
    bool behindLive() const;
    void seekBy(double seconds);
    void seekToBehind(double secondsBehind);
    // Goes to live after a pause or a move back. When the buffer does not have the live position,
    // it opens the channel again.
    void goToLive();

    // Sent when another item plays, also when the same channel opens again.
    brls::VoidEvent* itemChanged() { return &itemChangedEvent; }
    // Sent at full size: the stream failed, or it played to its end.
    brls::Event<PlayerEvent>* getEvent() { return &event; }

private:
    PlaybackSession();
    void update();
    bool playsChannelOf(const PlayQueue& queue) const;
    void onPlayerEvent(PlayerEvent playerEvent);
    // The stream failed in the preview. There is no player screen to show the error.
    void failPreview(const std::string& error);
    // Opens the live channel or the converted recording of the item with the backend, on a
    // background thread, then plays it. It first stops previous, the stream of the last item.
    void openChannel(size_t index, std::shared_ptr<twinlead::LiveStream> previous);
    // Stops the live stream of the backend, if there is one. The request goes on a background
    // thread, so the tuner becomes free while the next channel opens.
    void stopLiveStream();
    // Gets the commercial breaks of the item from the server, when the list did not have them.
    void loadCommercials(size_t index);
    void seekLive(std::optional<double> target);
    void updateLive();
    // Sends the watch position of a recording to the server: each 10 seconds while it plays, and
    // with force when the item changes or the player closes. Near the end, it marks the recording
    // as watched. then runs on the main thread after the request, also when there is no request.
    void saveProgress(bool force, std::function<void()> then = nullptr);
    // Tells the server each 10 seconds that the live stream still plays, when the backend needs it.
    void reportLiveStream();
    // Sends the latest action of the update to the server on a background thread.
    void sendWatchUpdate(const std::shared_ptr<WatchUpdate>& update);
    void onWatchUpdateDone(const std::shared_ptr<WatchUpdate>& update, int sequence, bool ok);
    // Sends the watch updates again that failed. Updates for an old server are dropped.
    void retryWatchUpdates();
    // Writes the times of the current channel change to the log, with its result.
    void endTuneTiming(const char* result);
    // Handles an interruption: a failure, or an unexpected end of live TV. For a temporary failure,
    // it opens the stream again one time, after a short wait. Returns true when it does. Else the
    // caller reports the failure.
    bool recover(Failure failure, const std::string& reason);
    // Plays the current item again, in the format or in the format of the last attempt.
    void reopen(std::optional<twinlead::StreamFormat> format);
    // Gets more guide data from the server when the airings of the live item end soon.
    void extendAirings();
    // Adds the guide data to the live items of the queue. Returns the number of added airings for
    // the current item.
    size_t mergeGuide(const std::vector<twinlead::GuideChannel>& guide);

    PlayQueue queue_;
    bool active_ = false;
    bool preview_ = false;
    bool opening_ = false;
    std::string openError_;
    twinlead::StreamFormat attemptFormat_ = twinlead::StreamFormat::Original;
    // Recovery. Each interruption gets one automatic retry. The retry is available again after
    // 30 seconds of normal playback, and when the viewer plays another item.
    Failure failure_ = Failure::None;
    std::string failureText_;
    bool retryUsed_ = false;
    bool recovering_ = false;
    bool recoveryPlay_ = false;  // play() runs for a recovery, not for a selection of the viewer.
    brls::Time normalSince_ = 0;
    double lastPosition_ = 0;  // The last position of a recording, for the recovery.
    // The guide request of extendAirings(). Only one is open. After a failure or an empty result,
    // the next request waits.
    // The last two live channels that showed video, and the server of them.
    std::string tunedChannel_;
    std::string previousTunedChannel_;
    int tunedGeneration_ = 0;
    bool guideRequestOpen_ = false;
    brls::Time nextGuideRequest_ = 0;
    twinlead::LiveTimeline timeline_;
    // The live stream of the backend that plays now. Null for a recording and for a URL.
    std::shared_ptr<twinlead::LiveStream> liveStream;
    // Changes for each item that plays, and when the session stops. A channel that opens after a
    // change is stopped and not played.
    int playCount = 0;
    // The value of playCount for the worker threads.
    std::shared_ptr<std::atomic<int>> playToken = std::make_shared<std::atomic<int>>(0);
    brls::Time nextReportTime = 0;
    // The last position and the watched flag that the session gave to watchUpdates_ for the item.
    double savedPosition = -1;
    brls::Time nextSaveTime = 0;
    bool watchedSent = false;
    // The recordings of the server of the item, and the server generation, from the start of the
    // item. The watch state goes to this server, also after a server change.
    std::shared_ptr<twinlead::Recordings> itemRecordings_;
    int itemGeneration_ = 0;
    // The watch updates that the server did not confirm, by file ID. Only in memory: the app does
    // not keep them after it exits.
    std::map<std::string, std::shared_ptr<WatchUpdate>> watchUpdates_;
    bool ended = false;  // The current recording played to its end.
    // The times of the channel change that has no first frame yet. Null when there is none.
    std::shared_ptr<TuneTiming> tuneTiming_;
    int tuneCount_ = 0;

    static PlaybackSession* created;  // Null before the first use.
    brls::VoidEvent itemChangedEvent;
    brls::Event<PlayerEvent> event;
};

}  // namespace twinlead
