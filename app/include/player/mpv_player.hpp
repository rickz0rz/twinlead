// The video player: one mpv instance for the life of the app.
//
// mpv draws with the OpenGL render API into the window framebuffer. The player view calls
// render() each frame, before NanoVG draws the UI, so the UI shows on top of the video.
// The design follows MPVCore of Switchfin (Apache-2.0).

#pragma once

#include <mpv/client.h>
#include <mpv/render_gl.h>

#include <borealis.hpp>
#include <string>
#include <vector>

namespace twinlead {

struct PlayerOptions {
    // The mpv hwdec value. An empty value selects the default of the platform.
    std::string hwdec;
    // The mpv deinterlace value: "yes", "no" or "auto". An empty value selects the default of the platform.
    std::string deinterlace;
    // The level of the mpv messages in the app log. An empty value selects "info".
    std::string logLevel;
    // The mpv audio-channels value. An empty value selects the default of the platform.
    std::string audioChannels;
    // True shows the captions on black boxes. False shows them with a black outline.
    bool captionBackground = false;
    // True shows the captions at the start.
    bool captions = false;
    // The preferred audio language, for the mpv "alang" option. Empty selects the default track.
    std::string audioLanguage;
};

struct Track {
    int64_t id = 0;
    std::string title;
    std::string language;
    std::string codec;
    int channels = 0;  // Audio only. 0 when not known.
    bool selected = false;
};

enum class PlayerEvent {
    FileLoaded,  // The stream is open and the first frame comes soon.
    Ended,       // The stream ended normally.
    Failed,      // The stream did not open or stopped with an error. Read lastError().
    FirstFrame,  // The first frame of the stream after a load. An estimate: mpv starts the playback.
};

class MpvPlayer {
public:
    // Makes the player on first use. Call it on the UI thread, after the window exists.
    static MpvPlayer& instance();

    // Set the options before the first call to instance().
    static void setOptions(PlayerOptions options);

    // Opens a stream. headers are more HTTP header lines for the requests of this stream, for
    // example a token. The log shows the URL but not the headers.
    // bufferSeconds > 0 makes the player wait for that much of the stream before it starts, and
    // after the data stops. It applies only to this file.
    // live makes the buffer larger, so that the user can pause the stream and move back in it.
    void load(const std::string& url, double startSeconds = 0, const std::vector<std::string>& headers = {},
              double bufferSeconds = 0, bool live = false);
    void stop();
    void setPaused(bool paused);
    void togglePause() { setPaused(!paused_); }
    void toggleCaptions();
    // The tracks of one type: "audio", "video" or "sub".
    std::vector<Track> tracks(const std::string& type);
    void selectAudioTrack(int64_t id);
    // Sets the preferred audio language for the next files. Empty selects the default track.
    void setAudioLanguage(const std::string& language);
    // A property as mpv shows it on its OSD, for example "12 Mbps". Empty when not available.
    std::string displayProperty(const char* name);
    bool captions() const { return captions_; }
    // Shows the captions on black boxes (true) or with a black outline (false).
    void setCaptionBackground(bool background);
    bool captionBackground() const { return captionBackground_; }
    void seekRelative(double seconds);
    void seekAbsolute(double seconds);
    // As seekAbsolute, but to the exact time and not to the key frame before it.
    void seekExact(double seconds);

    // Draws the current video frame into the window framebuffer. Call it on the UI thread.
    void render();

    // Draws the current video frame into a NanoVG image of this size in pixels, and returns the image.
    // The player owns the image. Returns 0 when it cannot make the image. Call it on the UI thread.
    int renderImage(NVGcontext* vg, int width, int height);

    // Drops the current video frame when no view drew it since the last call. Without this, mpv
    // waits for a drawing of each frame. Call it one time in each frame of the app.
    void skipUnusedFrame();

    bool paused() const { return paused_; }
    bool idle() const { return idle_; }
    bool buffering() const { return buffering_; }
    // True from load() until the stream opens or fails.
    bool loading() const { return loading_; }
    double position() const { return position_; }  // Seconds. 0 when not known.
    double duration() const { return duration_; }  // Seconds. 0 when not known, for example for live TV.
    // The part of the stream around the position that the buffer has, in seconds. A seek in it needs
    // no request to the server. Both are 0 when the buffer is empty.
    double bufferStart() const { return bufferStart_; }
    double bufferEnd() const { return bufferEnd_; }
    // True when mpv stopped reading, because the buffer is full or the stream ended.
    bool bufferFull() const { return bufferFull_; }
    const std::string& lastError() const { return lastError_; }
    // The HTTP error status of the last failure, for example 404. 0 when there is none. mpv gives
    // it only in its log.
    int httpError() const { return httpError_; }
    // The decoder state for diagnostics, for example "mpeg2video (hw: nvtegra-copy)".
    std::string videoInfo();

    brls::Event<PlayerEvent>* getEvent() { return &event; }

private:
    MpvPlayer();
    void init();
    void shutdown();
    // Draws the video into a framebuffer. flip is true for the window, which has its origin at the bottom.
    void renderTo(unsigned int framebuffer, int width, int height, bool flip);
    void deleteImage();
    void processEvents();
    void readBufferState(const mpv_node* state);
    // Logs a line every 5 seconds while a load does not finish.
    void reportSlowLoad();
    void command(std::initializer_list<const char*> args);
    // With captions on, selects a caption track when none is selected.
    void selectCaptionTrack();

    static void onWakeup(void* self);

    mpv_handle* mpv = nullptr;
    mpv_render_context* renderContext = nullptr;

    // The target of renderImage().
    NVGcontext* imageContext = nullptr;
    int image = 0;
    unsigned int imageTexture = 0;
    unsigned int imageFramebuffer = 0;
    int imageWidth = 0;
    int imageHeight = 0;
    bool frameDrawn = false;  // A view drew the video since the last skipUnusedFrame().

    bool paused_ = false;
    bool captions_ = false;
    bool captionBackground_ = false;
    bool idle_ = true;
    bool buffering_ = false;
    double position_ = 0;
    double duration_ = 0;
    double bufferStart_ = 0;
    double bufferEnd_ = 0;
    bool bufferFull_ = false;
    std::string lastError_;
    int httpError_ = 0;

    // The state of the current load, for the log.
    bool loading_ = false;
    brls::Time loadStartUs_ = 0;
    // True from a load until the first video frame shows. The log then shows the start time.
    bool waitingFirstFrame_ = false;
    uint64_t loadLogLines_ = 0;
    uint64_t loadLogWriteUs_ = 0;
    brls::Time nextLoadReportUs_ = 0;

    brls::Event<PlayerEvent> event;
};

}  // namespace twinlead
