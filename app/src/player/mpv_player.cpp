#include "player/mpv_player.hpp"

#include <glad/glad.h>
#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>
// The declarations of the GL functions of NanoVG. Borealis uses OpenGL 3 on all platforms of the app.
#define NANOVG_GL3 1
#include <nanovg_gl.h>

#include <clocale>
#include <cstring>
#include <string>
#include <utility>

#include "log_timing.hpp"

namespace twinlead {
namespace {

PlayerOptions g_options;

void* getProcAddress(void*, const char* name) { return (void*)glfwGetProcAddress(name); }

void check(int status, const char* what)
{
    if (status < 0) {
        brls::Logger::error("mpv: {} failed: {}", what, mpv_error_string(status));
    }
}

#ifdef __SWITCH__
// Tegra decode with a copy back to memory. The stock devkitPro mpv has no zero-copy path for the
// Tegra decoder, but the copy-back path uses the FFmpeg decoder of devkitPro, which supports it.
// If the decoder fails, mpv uses software decode.
constexpr const char* kDefaultHwdec = "nvtegra-copy";
// Deinterlace runs on the CPU after a copy back. Start with it off and measure on a console.
constexpr const char* kDefaultDeinterlace = "no";
// SDL opens a 5.1 output, but the console plays only the front left and right channels.
// The center channel, which has the dialog, is then lost. A stereo mix keeps it.
constexpr const char* kDefaultAudioChannels = "stereo";
#else
constexpr const char* kDefaultHwdec = "auto-safe";
constexpr const char* kDefaultDeinterlace = "auto";
constexpr const char* kDefaultAudioChannels = "auto-safe";
#endif

// The sizes of the buffer for live TV, after and before the position. mpv also uses the free part of
// the first for the second. Broadcast HD uses approximately 100 MB each minute.
std::pair<const char*, const char*> liveBufferSizes()
{
#ifdef __SWITCH__
    // In applet mode, the app has little memory. Keep the sizes of init().
    if (!brls::Application::getPlatform()->isApplicationMode()) {
        return {"32MiB", "16MiB"};
    }
    return {"256MiB", "256MiB"};
#else
    return {"512MiB", "512MiB"};
#endif
}

void setOption(mpv_handle* mpv, const char* name, const std::string& value)
{
    int status = mpv_set_option_string(mpv, name, value.c_str());
    if (status < 0) {
        brls::Logger::warning("mpv: option {}={} failed: {}", name, value, mpv_error_string(status));
    }
}

void logMessage(const mpv_event_log_message* msg)
{
    std::string text = msg->text ? msg->text : "";
    while (!text.empty() && text.back() == '\n') {
        text.pop_back();
    }
    switch (msg->log_level) {
    case MPV_LOG_LEVEL_FATAL:
    case MPV_LOG_LEVEL_ERROR:
        brls::Logger::error("mpv/{}: {}", msg->prefix, text);
        break;
    case MPV_LOG_LEVEL_WARN:
        brls::Logger::warning("mpv/{}: {}", msg->prefix, text);
        break;
    default:
        brls::Logger::info("mpv/{}: {}", msg->prefix, text);
        break;
    }
}

// The status in a log message such as "http: HTTP error 404 Not Found", or 0.
int httpStatus(const char* text)
{
    static const char kPrefix[] = "HTTP error ";
    const char* found = text ? std::strstr(text, kPrefix) : nullptr;
    return found ? std::atoi(found + sizeof(kPrefix) - 1) : 0;
}

// The captions use a monospace font, as TV captions do. The font comes with the app, so
// captions look the same on each platform. libass on the Switch also has no font provider.
void setupCaptionFont(mpv_handle* mpv)
{
    setOption(mpv, "sub-fonts-dir", BRLS_ASSET("captions"));
    setOption(mpv, "sub-font", "Noto Sans Mono");
#ifdef __SWITCH__
    setOption(mpv, "sub-font-provider", "none");
#endif
    // The mpv default is 38 (in pixels at a window height of 720).
    setOption(mpv, "sub-font-size", "30");
}

// The values of the two caption styles. "opaque-box" draws a black box behind each line, as a TV
// does. The outline size is the space around the text in the box.
void applyCaptionStyle(mpv_handle* mpv, bool background, bool running)
{
    const char* values[][2] = {
        {"sub-border-style", background ? "opaque-box" : "outline-and-shadow"},
        {"sub-outline-size", background ? "4" : "1.65"},
        {"sub-outline-color", "#000000"},
        {"sub-shadow-offset", "0"},
    };
    for (const auto& [name, value] : values) {
        if (running) {
            check(mpv_set_property_string(mpv, name, value), name);
        } else {
            setOption(mpv, name, value);
        }
    }
}

// Property identifiers for mpv_observe_property.
enum PropertyId : uint64_t { kPause = 1, kTimePos, kDuration, kPausedForCache, kIdleActive, kCacheState };

}  // namespace

void MpvPlayer::setOptions(PlayerOptions options) { g_options = std::move(options); }

MpvPlayer& MpvPlayer::instance()
{
    // The player stays until the app exits. The exit event frees mpv while the GL context still exists.
    static MpvPlayer* player = new MpvPlayer();
    return *player;
}

MpvPlayer::MpvPlayer()
{
    init();
    brls::Application::getExitEvent()->subscribe([this]() { shutdown(); });
}

void MpvPlayer::init()
{
    // mpv needs the C locale for numbers.
    std::setlocale(LC_NUMERIC, "C");

    brls::Time initStartUs = brls::getCPUTimeUsec();
    mpv = mpv_create();
    if (!mpv) {
        brls::fatal("mpv_create failed");
    }

    setOption(mpv, "vo", "libmpv");
    setOption(mpv, "idle", "yes");
    setOption(mpv, "terminal", "no");
    setOption(mpv, "config", "no");
    setOption(mpv, "osd-level", "0");
    setOption(mpv, "input-default-bindings", "no");
    setOption(mpv, "input-vo-keyboard", "no");
#ifndef __SWITCH__
    setOption(mpv, "ytdl", "no");
#endif
    setOption(mpv, "user-agent", "twinlead");
    setOption(mpv, "network-timeout", "15");
    // The captions start in the state that the viewer selected last.
    captions_ = g_options.captions;
    setOption(mpv, "sub-visibility", captions_ ? "yes" : "no");
    // mpv selects an audio track in this language when a file has one. Else it selects the default.
    if (!g_options.audioLanguage.empty()) {
        setOption(mpv, "alang", g_options.audioLanguage);
    }
    // Make the track of the closed captions (EIA-608 in the video) when the file opens. Without
    // it, the track comes later, when the first caption arrives, and mpv does not select it.
    setOption(mpv, "sub-create-cc-track", "yes");
    setOption(mpv, "hwdec", g_options.hwdec.empty() ? kDefaultHwdec : g_options.hwdec);
    setOption(mpv, "deinterlace", g_options.deinterlace.empty() ? kDefaultDeinterlace : g_options.deinterlace);
    setOption(mpv, "audio-channels",
              g_options.audioChannels.empty() ? kDefaultAudioChannels : g_options.audioChannels);
#ifdef __SWITCH__
    // The Switch has 3 cores for an app, and a small memory.
    setOption(mpv, "vd-lavc-threads", "3");
    // The default list of mpv does not include MPEG-2, which most cable channels use.
    setOption(mpv, "hwdec-codecs", "all");
    setOption(mpv, "vd-lavc-dr", "yes");
    setOption(mpv, "opengl-glfinish", "yes");
    setOption(mpv, "demuxer-max-bytes", "32MiB");
    setOption(mpv, "demuxer-max-back-bytes", "16MiB");
#endif
    setupCaptionFont(mpv);
    captionBackground_ = g_options.captionBackground;
    applyCaptionStyle(mpv, captionBackground_, false);

    check(mpv_request_log_messages(mpv, g_options.logLevel.empty() ? "info" : g_options.logLevel.c_str()),
          "request log messages");

    if (mpv_initialize(mpv) < 0) {
        brls::fatal("mpv_initialize failed");
    }

    check(mpv_observe_property(mpv, kPause, "pause", MPV_FORMAT_FLAG), "observe pause");
    check(mpv_observe_property(mpv, kTimePos, "time-pos", MPV_FORMAT_DOUBLE), "observe time-pos");
    check(mpv_observe_property(mpv, kDuration, "duration", MPV_FORMAT_DOUBLE), "observe duration");
    check(mpv_observe_property(mpv, kPausedForCache, "paused-for-cache", MPV_FORMAT_FLAG), "observe paused-for-cache");
    check(mpv_observe_property(mpv, kIdleActive, "idle-active", MPV_FORMAT_FLAG), "observe idle-active");
    check(mpv_observe_property(mpv, kCacheState, "demuxer-cache-state", MPV_FORMAT_NODE), "observe demuxer-cache-state");

    mpv_opengl_init_params glInit{getProcAddress, nullptr};
    mpv_render_param params[] = {
        {MPV_RENDER_PARAM_API_TYPE, const_cast<char*>(MPV_RENDER_API_TYPE_OPENGL)},
        {MPV_RENDER_PARAM_OPENGL_INIT_PARAMS, &glInit},
        {MPV_RENDER_PARAM_INVALID, nullptr},
    };
    if (mpv_render_context_create(&renderContext, mpv, params) < 0) {
        brls::fatal("mpv_render_context_create failed");
    }

    // mpv calls onWakeup on its own thread. The events are read on the UI thread.
    mpv_set_wakeup_callback(mpv, onWakeup, this);

    char* version = mpv_get_property_string(mpv, "mpv-version");
    char* ffmpeg = mpv_get_property_string(mpv, "ffmpeg-version");
    brls::Logger::info("mpv: {} (FFmpeg {}), started in {} ms", version ? version : "?", ffmpeg ? ffmpeg : "?",
                       (brls::getCPUTimeUsec() - initStartUs) / 1000);
    mpv_free(version);
    mpv_free(ffmpeg);
}

void MpvPlayer::shutdown()
{
    deleteImage();
    if (renderContext) {
        mpv_render_context_free(renderContext);
        renderContext = nullptr;
    }
    if (mpv) {
        mpv_terminate_destroy(mpv);
        mpv = nullptr;
    }
}

void MpvPlayer::onWakeup(void* self)
{
    brls::sync([self]() { static_cast<MpvPlayer*>(self)->processEvents(); });
}

void MpvPlayer::processEvents()
{
    // mpv gives the log messages after the other events. The log has the HTTP status of a failure,
    // so the Failed event goes out after the last message.
    bool failed = false;
    while (mpv) {
        mpv_event* e = mpv_wait_event(mpv, 0);
        if (e->event_id == MPV_EVENT_NONE) {
            break;
        }

        switch (e->event_id) {
        case MPV_EVENT_LOG_MESSAGE:
            logMessage(static_cast<mpv_event_log_message*>(e->data));
            if (int status = httpStatus(static_cast<mpv_event_log_message*>(e->data)->text)) {
                httpError_ = status;
            }
            break;

        case MPV_EVENT_PROPERTY_CHANGE: {
            auto* p = static_cast<mpv_event_property*>(e->data);
            bool known = p->data != nullptr;
            switch (e->reply_userdata) {
            case kPause:
                paused_ = known && *static_cast<int*>(p->data);
                break;
            case kTimePos:
                position_ = known ? *static_cast<double*>(p->data) : 0;
                break;
            case kDuration:
                duration_ = known ? *static_cast<double*>(p->data) : 0;
                break;
            case kPausedForCache: {
                bool buffering = known && *static_cast<int*>(p->data);
                if (buffering && !buffering_ && !waitingFirstFrame_) {
                    brls::Logger::info("mpv: waiting for the stream");
                }
                buffering_ = buffering;
                break;
            }
            case kIdleActive:
                idle_ = !known || *static_cast<int*>(p->data);
                break;
            case kCacheState:
                readBufferState(known ? static_cast<mpv_node*>(p->data) : nullptr);
                break;
            }
            break;
        }

        case MPV_EVENT_START_FILE:
            // A new stream started, so a failure of the old stream is not important now.
            failed = false;
            lastError_.clear();
            buffering_ = true;
            brls::Logger::info("mpv: opening, {} ms after the load", (brls::getCPUTimeUsec() - loadStartUs_) / 1000);
            break;

        case MPV_EVENT_FILE_LOADED:
            buffering_ = false;
            loading_ = false;
            brls::Logger::info("mpv: playing {}, {} ms after the load", videoInfo(),
                               (brls::getCPUTimeUsec() - loadStartUs_) / 1000);
            selectCaptionTrack();
            event.fire(PlayerEvent::FileLoaded);
            break;

        case MPV_EVENT_PLAYBACK_RESTART:
            // The first restart after a load is the first frame. Later restarts come from seeks.
            if (waitingFirstFrame_) {
                waitingFirstFrame_ = false;
                brls::Logger::info("mpv: first frame, {} ms after the load. Log writes since the load: {} lines, {} ms",
                                   (brls::getCPUTimeUsec() - loadStartUs_) / 1000, log_timing::lines - loadLogLines_,
                                   (log_timing::writeUs - loadLogWriteUs_) / 1000);
                event.fire(PlayerEvent::FirstFrame);
            }
            break;

        case MPV_EVENT_END_FILE: {
            auto* end = static_cast<mpv_event_end_file*>(e->data);
            buffering_ = false;
            static const char* reasons[] = {"end of stream", "", "stopped", "quit", "error", "redirect"};
            int reason = (int)end->reason;
            brls::Logger::info("mpv: stream closed: {}", reason >= 0 && reason < 6 ? reasons[reason] : "unknown");
            if (end->reason == MPV_END_FILE_REASON_ERROR || end->reason == MPV_END_FILE_REASON_EOF) {
                loading_ = false;
            }
            if (end->reason == MPV_END_FILE_REASON_EOF) {
                event.fire(PlayerEvent::Ended);
            } else if (end->reason == MPV_END_FILE_REASON_ERROR) {
                lastError_ = mpv_error_string(end->error);
                brls::Logger::error("mpv: playback failed: {}", lastError_);
                failed = true;
            }
            break;
        }

        default:
            break;
        }
    }
    if (failed) {
        event.fire(PlayerEvent::Failed);
    }
}

void MpvPlayer::readBufferState(const mpv_node* state)
{
    bufferStart_ = 0;
    bufferEnd_ = 0;
    bufferFull_ = false;
    if (!state || state->format != MPV_FORMAT_NODE_MAP) {
        return;
    }
    for (int i = 0; i < state->u.list->num; i++) {
        const char* key = state->u.list->keys[i];
        const mpv_node& value = state->u.list->values[i];
        if ((std::strcmp(key, "idle") == 0 || std::strcmp(key, "eof") == 0) && value.format == MPV_FORMAT_FLAG) {
            bufferFull_ = bufferFull_ || value.u.flag != 0;
        } else if (std::strcmp(key, "seekable-ranges") == 0 && value.format == MPV_FORMAT_NODE_ARRAY) {
            for (int k = 0; k < value.u.list->num; k++) {
                const mpv_node& range = value.u.list->values[k];
                if (range.format != MPV_FORMAT_NODE_MAP) {
                    continue;
                }
                double start = 0;
                double end = 0;
                for (int n = 0; n < range.u.list->num; n++) {
                    if (range.u.list->values[n].format != MPV_FORMAT_DOUBLE) {
                        continue;
                    }
                    (std::strcmp(range.u.list->keys[n], "start") == 0 ? start : end) = range.u.list->values[n].u.double_;
                }
                // More than one range is possible after a seek. Use the range of the position.
                if (bufferEnd_ <= bufferStart_ || (position_ >= start && position_ <= end)) {
                    bufferStart_ = start;
                    bufferEnd_ = end;
                }
            }
        }
    }
}

void MpvPlayer::command(std::initializer_list<const char*> args)
{
    if (!mpv) {
        return;
    }
    std::vector<const char*> cmd(args);
    cmd.push_back(nullptr);
    check(mpv_command_async(mpv, 0, cmd.data()), cmd[0]);
}

void MpvPlayer::load(const std::string& url, double startSeconds, const std::vector<std::string>& headers,
                     double bufferSeconds, bool live)
{
    brls::Logger::info("mpv: load {} at {:.0f} s, buffer {:.0f} s", url, startSeconds, bufferSeconds);
    if (mpv) {
        // The option applies to the files that load after it, so set it before each load. An
        // empty list removes the headers of the stream before.
        std::vector<mpv_node> values(headers.size());
        for (size_t i = 0; i < headers.size(); i++) {
            values[i].format = MPV_FORMAT_STRING;
            values[i].u.string = const_cast<char*>(headers[i].c_str());
        }
        mpv_node_list list{(int)values.size(), values.data(), nullptr};
        mpv_node node;
        node.format = MPV_FORMAT_NODE_ARRAY;
        node.u.list = &list;
        check(mpv_set_property(mpv, "http-header-fields", MPV_FORMAT_NODE, &node), "set http-header-fields");
    }
    loading_ = true;
    loadStartUs_ = brls::getCPUTimeUsec();
    waitingFirstFrame_ = true;
    loadLogLines_ = log_timing::lines;
    loadLogWriteUs_ = log_timing::writeUs;
    nextLoadReportUs_ = loadStartUs_ + 5 * 1000 * 1000;
    position_ = 0;
    duration_ = 0;
    readBufferState(nullptr);
    lastError_.clear();
    httpError_ = 0;
    // Options for this file only. mpv sets them again to the global values at the next load.
    std::vector<std::string> fileOptions;
    if (startSeconds > 0) {
        fileOptions.push_back("start=" + std::to_string(startSeconds));
    }
    if (bufferSeconds > 0) {
        fileOptions.push_back("cache-pause-initial=yes");
        fileOptions.push_back("cache-pause-wait=" + std::to_string(bufferSeconds));
    }
    if (live) {
        auto [forward, back] = liveBufferSizes();
        fileOptions.push_back(std::string("demuxer-max-bytes=") + forward);
        fileOptions.push_back(std::string("demuxer-max-back-bytes=") + back);
    }
    if (!fileOptions.empty()) {
        std::string options;
        for (const auto& option : fileOptions) {
            options += (options.empty() ? "" : ",") + option;
        }
        // The fourth argument of loadfile changed in mpv 0.38 (an index came before the options).
#if MPV_CLIENT_API_VERSION >= MPV_MAKE_VERSION(2, 3)
        command({"loadfile", url.c_str(), "replace", "-1", options.c_str()});
#else
        command({"loadfile", url.c_str(), "replace", options.c_str()});
#endif
    } else {
        command({"loadfile", url.c_str(), "replace"});
    }
    setPaused(false);
}

void MpvPlayer::stop()
{
    loading_ = false;
    // A late event of the stopped stream must not count as the first frame of the next stream.
    waitingFirstFrame_ = false;
    command({"stop"});
}

void MpvPlayer::setPaused(bool paused)
{
    if (!mpv) {
        return;
    }
    int flag = paused ? 1 : 0;
    check(mpv_set_property_async(mpv, 0, "pause", MPV_FORMAT_FLAG, &flag), "set pause");
}

void MpvPlayer::toggleCaptions()
{
    if (!mpv) {
        return;
    }
    captions_ = !captions_;
    g_options.captions = captions_;
    int flag = captions_ ? 1 : 0;
    check(mpv_set_property_async(mpv, 0, "sub-visibility", MPV_FORMAT_FLAG, &flag), "set sub-visibility");
    selectCaptionTrack();
}

void MpvPlayer::setCaptionBackground(bool background)
{
    captionBackground_ = background;
    // The next start of mpv uses the new style too.
    g_options.captionBackground = background;
    if (mpv) {
        applyCaptionStyle(mpv, background, true);
    }
}

void MpvPlayer::selectCaptionTrack()
{
    if (!mpv || !captions_) {
        return;
    }
    auto subs = tracks("sub");
    std::string names;
    for (const auto& track : subs) {
        names += (names.empty() ? "" : ", ") + std::to_string(track.id) + " " + track.codec +
                 (track.selected ? " (selected)" : "");
    }
    brls::Logger::info("mpv: caption tracks: {}", names.empty() ? "none" : names);
    if (subs.empty()) {
        return;
    }
    for (const auto& track : subs) {
        if (track.selected) {
            return;
        }
    }
    int64_t id = subs.front().id;
    check(mpv_set_property_async(mpv, 0, "sid", MPV_FORMAT_INT64, &id), "set sid");
}

std::vector<Track> MpvPlayer::tracks(const std::string& type)
{
    std::vector<Track> result;
    if (!mpv) {
        return result;
    }
    mpv_node list;
    if (mpv_get_property(mpv, "track-list", MPV_FORMAT_NODE, &list) < 0) {
        return result;
    }
    if (list.format == MPV_FORMAT_NODE_ARRAY) {
        for (int i = 0; i < list.u.list->num; i++) {
            const mpv_node& item = list.u.list->values[i];
            if (item.format != MPV_FORMAT_NODE_MAP) {
                continue;
            }
            Track track;
            std::string trackType;
            for (int k = 0; k < item.u.list->num; k++) {
                const char* key = item.u.list->keys[k];
                const mpv_node& value = item.u.list->values[k];
                if (value.format == MPV_FORMAT_STRING) {
                    if (std::strcmp(key, "type") == 0) trackType = value.u.string;
                    else if (std::strcmp(key, "title") == 0) track.title = value.u.string;
                    else if (std::strcmp(key, "lang") == 0) track.language = value.u.string;
                    else if (std::strcmp(key, "codec") == 0) track.codec = value.u.string;
                } else if (value.format == MPV_FORMAT_INT64) {
                    if (std::strcmp(key, "id") == 0) track.id = value.u.int64;
                    else if (std::strcmp(key, "demux-channel-count") == 0) track.channels = (int)value.u.int64;
                } else if (value.format == MPV_FORMAT_FLAG && std::strcmp(key, "selected") == 0) {
                    track.selected = value.u.flag != 0;
                }
            }
            if (trackType == type) {
                result.push_back(std::move(track));
            }
        }
    }
    mpv_free_node_contents(&list);
    return result;
}

void MpvPlayer::setAudioLanguage(const std::string& language)
{
    // The next start of mpv uses the new language too.
    g_options.audioLanguage = language;
    if (mpv) {
        check(mpv_set_property_string(mpv, "alang", language.c_str()), "set alang");
    }
}

void MpvPlayer::selectAudioTrack(int64_t id)
{
    if (!mpv) {
        return;
    }
    check(mpv_set_property_async(mpv, 0, "aid", MPV_FORMAT_INT64, &id), "set aid");
}

std::string MpvPlayer::displayProperty(const char* name)
{
    if (!mpv) {
        return "";
    }
    char* value = mpv_get_property_osd_string(mpv, name);
    std::string result = value ? value : "";
    mpv_free(value);
    return result;
}

void MpvPlayer::seekRelative(double seconds)
{
    std::string value = std::to_string(seconds);
    command({"seek", value.c_str(), "relative"});
}

void MpvPlayer::seekAbsolute(double seconds)
{
    std::string value = std::to_string(seconds);
    command({"seek", value.c_str(), "absolute"});
}

void MpvPlayer::seekExact(double seconds)
{
    std::string value = std::to_string(seconds);
    command({"seek", value.c_str(), "absolute+exact"});
}

std::string MpvPlayer::videoInfo()
{
    if (!mpv) {
        return "";
    }
    char* codec = mpv_get_property_string(mpv, "video-codec");
    char* hwdec = mpv_get_property_string(mpv, "hwdec-current");
    std::string info = std::string(codec ? codec : "unknown codec") + " (hwdec: " + (hwdec ? hwdec : "no") + ")";
    mpv_free(codec);
    mpv_free(hwdec);
    return info;
}

void MpvPlayer::reportSlowLoad()
{
    if (!loading_ || brls::getCPUTimeUsec() < nextLoadReportUs_) {
        return;
    }
    nextLoadReportUs_ += 5 * 1000 * 1000;
    brls::Logger::warning("mpv: still opening after {} s. Idle: {}, cache: {}, network speed: {}",
                          (brls::getCPUTimeUsec() - loadStartUs_) / 1000000, displayProperty("idle-active"),
                          displayProperty("demuxer-cache-state/cache-end"), displayProperty("cache-speed"));
}

void MpvPlayer::renderTo(unsigned int framebuffer, int width, int height, bool flip)
{
    mpv_opengl_fbo fbo{(int)framebuffer, width, height, 0};
    int flipY = flip ? 1 : 0;
    int blockForTargetTime = 0;  // Do not block the UI thread.
    mpv_render_param params[] = {
        {MPV_RENDER_PARAM_OPENGL_FBO, &fbo},
        {MPV_RENDER_PARAM_FLIP_Y, &flipY},
        {MPV_RENDER_PARAM_BLOCK_FOR_TARGET_TIME, &blockForTargetTime},
        {MPV_RENDER_PARAM_INVALID, nullptr},
    };
    mpv_render_context_render(renderContext, params);
    mpv_render_context_report_swap(renderContext);
    frameDrawn = true;
}

void MpvPlayer::render()
{
    reportSlowLoad();
    if (!renderContext) {
        return;
    }

    GLint framebuffer = 0;
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &framebuffer);
    int width = (int)brls::Application::windowWidth;
    int height = (int)brls::Application::windowHeight;
    renderTo((unsigned int)framebuffer, width, height, true);

    // mpv changes the GL state. NanoVG expects the window framebuffer and the full viewport.
    glBindFramebuffer(GL_FRAMEBUFFER, (GLuint)framebuffer);
    glViewport(0, 0, width, height);
}

int MpvPlayer::renderImage(NVGcontext* vg, int width, int height)
{
    reportSlowLoad();
    if (!renderContext || width <= 0 || height <= 0) {
        return 0;
    }

    GLint framebuffer = 0;
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &framebuffer);
    if (width != imageWidth || height != imageHeight || vg != imageContext) {
        deleteImage();
        imageContext = vg;
        imageWidth = width;
        imageHeight = height;
        GLint texture = 0;
        glGetIntegerv(GL_TEXTURE_BINDING_2D, &texture);
        glGenTextures(1, &imageTexture);
        glBindTexture(GL_TEXTURE_2D, imageTexture);
        // No alpha, so that the video always covers the UI behind it.
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB8, width, height, 0, GL_RGB, GL_UNSIGNED_BYTE, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glBindTexture(GL_TEXTURE_2D, (GLuint)texture);
        glGenFramebuffers(1, &imageFramebuffer);
        glBindFramebuffer(GL_FRAMEBUFFER, imageFramebuffer);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, imageTexture, 0);
        if (glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE) {
            image = nvglCreateImageFromHandleGL3(vg, imageTexture, width, height, NVG_IMAGE_NODELETE);
        } else {
            brls::Logger::error("Cannot make the framebuffer of the preview");
        }
    }
    if (image) {
        renderTo(imageFramebuffer, width, height, false);
    }
    glBindFramebuffer(GL_FRAMEBUFFER, (GLuint)framebuffer);
    glViewport(0, 0, (GLsizei)brls::Application::windowWidth, (GLsizei)brls::Application::windowHeight);
    return image;
}

void MpvPlayer::deleteImage()
{
    if (image) {
        nvgDeleteImage(imageContext, image);
        image = 0;
    }
    if (imageFramebuffer) {
        glDeleteFramebuffers(1, &imageFramebuffer);
        imageFramebuffer = 0;
    }
    if (imageTexture) {
        glDeleteTextures(1, &imageTexture);
        imageTexture = 0;
    }
    imageWidth = 0;
    imageHeight = 0;
}

void MpvPlayer::skipUnusedFrame()
{
    if (!frameDrawn && renderContext) {
        reportSlowLoad();
        int skip = 1;
        int blockForTargetTime = 0;
        mpv_render_param params[] = {
            {MPV_RENDER_PARAM_SKIP_RENDERING, &skip},
            {MPV_RENDER_PARAM_BLOCK_FOR_TARGET_TIME, &blockForTargetTime},
            {MPV_RENDER_PARAM_INVALID, nullptr},
        };
        mpv_render_context_render(renderContext, params);
        mpv_render_context_report_swap(renderContext);
    }
    frameDrawn = false;
}

}  // namespace twinlead
