// twinlead: an unofficial app for the live TV and the recordings of Channels DVR, Plex and
// Jellyfin servers.
//
// Arguments:
//   -s <url>  The server URL, for example http://192.0.2.10:8089. Without it, the app uses the
//             saved server, or shows the server screen.
//   -d        Debug log level.
//   -o <file> Write the log to a file.
//   -v        Show the Borealis debug view.
//   -p <url>  Open the player with this stream at start. For tests.

#include <borealis.hpp>
#ifndef __SWITCH__
#include <borealis/views/edit_text_dialog.hpp>
#endif
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <memory>
#include <set>
#include <string>
#include <utility>
#include <unistd.h>

#include "activity/main_activity.hpp"
#include "activity/player_activity.hpp"
#include "app_config.hpp"
#include "schedule_store.hpp"
#include "twinlead/http.hpp"
#include "log_timing.hpp"
#include "platform/profile.hpp"
#include "player/playback_session.hpp"
#include "ui/image_cache.hpp"
#include "ui/keys.hpp"
#include "ui/test_text.hpp"
#include "ui/style.hpp"
#include "view/guide_grid.hpp"
#include "view/guide_header.hpp"
#include "view/guide_view.hpp"
#include "view/preview_view.hpp"
#include "view/recordings_list.hpp"
#include "view/server_view.hpp"

using namespace brls::literals;

namespace {

constexpr brls::Time kLogSyncIntervalUs = 1000 * 1000;

// Sends the log to a file. The Borealis logger does not flush, so a flush follows each line.
// Ryujinx keeps the written data in a buffer until the app calls fsync. On the Switch, an fsync
// takes about 3 ms, and the mpv messages are written on the UI thread. Thus the app calls fsync
// for each warning and error, and for other lines at most one time each second.
void set_log_file(const char* path)
{
    // Keep the log of the previous run as <path>.1, so a failure is not lost when the app starts again.
    std::string previous = std::string(path) + ".1";
    std::remove(previous.c_str());
    std::rename(path, previous.c_str());
    std::FILE* log = std::fopen(path, "w+");
    if (!log) {
        return;
    }
    brls::Logger::setLogOutput(log);
    // The logger sends the event while it holds its lock, so only one thread uses lastSyncUs at a time.
    brls::Logger::getLogEvent()->subscribe([log, lastSyncUs = brls::Time(0)](auto, brls::LogLevel level,
                                                                             const auto&) mutable {
        brls::Time start = brls::getCPUTimeUsec();
        std::fflush(log);
        if (level <= brls::LogLevel::LOG_WARNING || start - lastSyncUs >= kLogSyncIntervalUs) {
            fsync(fileno(log));
            lastSyncUs = start;
        }
        twinlead::log_timing::writeUs += brls::getCPUTimeUsec() - start;
        twinlead::log_timing::lines++;
    });
    // Write the last lines when the app exits.
    brls::Application::getExitEvent()->subscribe([log]() { fsync(fileno(log)); });
}

}  // namespace

#ifndef __SWITCH__
// True when the focus is in the text dialog of Borealis. There, + and - have other functions, and
// the letter keys type text.
static bool editingText()
{
    for (brls::View* view = brls::Application::getCurrentFocus(); view; view = view->getParent()) {
        if (dynamic_cast<brls::EditTextDialog*>(view)) {
            return true;
        }
    }
    return false;
}

// On the desktop, Borealis maps only Enter (A), Escape (B) and the arrow keys. This adds keys for
// the other buttons of the Switch: = and - for + and -, X, Y, L and R, and F for a press of the right
// stick.
static void addKeyboardButtons()
{
    static std::set<int> held;
    brls::Application::getPlatform()->getInputManager()->getKeyboardKeyStateChanged()->subscribe(
        [](brls::KeyState state) {
            brls::ControllerButton button;
            switch (state.key) {
                case brls::BRLS_KBD_KEY_EQUAL:
                case brls::BRLS_KBD_KEY_KP_ADD: button = brls::BUTTON_START; break;
                case brls::BRLS_KBD_KEY_MINUS:
                case brls::BRLS_KBD_KEY_KP_SUBTRACT: button = brls::BUTTON_BACK; break;
                case brls::BRLS_KBD_KEY_X: button = brls::BUTTON_X; break;
                case brls::BRLS_KBD_KEY_Y: button = brls::BUTTON_Y; break;
                case brls::BRLS_KBD_KEY_L: button = brls::BUTTON_LB; break;
                case brls::BRLS_KBD_KEY_R: button = brls::BUTTON_RB; break;
                case brls::BRLS_KBD_KEY_Q: button = brls::BUTTON_LT; break;
                case brls::BRLS_KBD_KEY_E: button = brls::BUTTON_RT; break;
                case brls::BRLS_KBD_KEY_F: button = brls::BUTTON_RSB; break;
                default: return;
            }
            if (!state.pressed) {
                held.erase(state.key);
                return;
            }
            // GLFW repeats a held key. Send one press for each press of the key.
            // + is Shift and = on most keyboards. Thus Shift is allowed for =.
            int mods = button == brls::BUTTON_START ? state.mods & ~brls::BRLS_KBD_MODIFIER_SHIFT : state.mods;
            if (!held.insert(state.key).second || mods != 0 || editingText()) {
                return;
            }
            brls::Application::onControllerButtonPressed(button, false);
        });
}

// Sends one touch through the hit test and the gestures of Borealis, as the touch screen does:
// the finger goes down at the first point, moves to the last point in 10 frames, stays for
// holdFrames frames, and comes up.
static void simulateTouch(brls::Point from, brls::Point to, int holdFrames)
{
    struct Touch {
        brls::Point from, to;
        int moveFrames = 10;
        int holdFrames = 0;
        int frame = 0;
        brls::View* view = nullptr;
    };
    auto touch = std::make_shared<Touch>(Touch{from, to, 10, holdFrames});
    auto step = std::make_shared<std::function<void()>>();
    *step = [touch, step]() {
        auto stack = brls::Application::getActivitiesStack();
        if (stack.empty()) {
            return;
        }
        brls::TouchState state;
        int total = touch->moveFrames + touch->holdFrames;
        if (touch->frame == 0) {
            state.phase = brls::TouchPhase::START;
            state.position = touch->from;
            touch->view = stack.back()->getContentView()->hitTest(touch->from);
        } else {
            float t = std::min(1.0f, (float)touch->frame / touch->moveFrames);
            state.position = brls::Point(touch->from.x + (touch->to.x - touch->from.x) * t,
                                         touch->from.y + (touch->to.y - touch->from.y) * t);
            state.phase = touch->frame > total ? brls::TouchPhase::END : brls::TouchPhase::STAY;
        }
        if (touch->view) {
            touch->view->gestureRecognizerRequest(state, brls::MouseState(), touch->view);
        }
        if (state.phase != brls::TouchPhase::END) {
            touch->frame++;
            brls::delay(16, [step]() { (*step)(); });
        }
    };
    (*step)();
}

// Presses buttons from the TWINLEAD_TEST_INPUT environment variable, for tests on the desktop.
// The value is a list such as "down,down,right,a,wait,x". The first button comes after 5 seconds,
// then one each half second. "wait" adds one second. Touches are "tap:X:Y", "hold:X:Y" and
// "drag:X1:Y1:X2:Y2", in the coordinates of the 1280 x 720 window. "text:VALUE" gives the text to the
// next keyboard (test_text.hpp). "keys:VALUE" presses keyboard keys: digits, "." and "-", one each
// 0.3 seconds.
static void scheduleTestInput()
{
    const char* value = std::getenv("TWINLEAD_TEST_INPUT");
    if (!value || !*value) {
        return;
    }
    static const std::pair<const char*, brls::ControllerButton> names[] = {
        {"up", brls::BUTTON_NAV_UP},     {"down", brls::BUTTON_NAV_DOWN}, {"left", brls::BUTTON_NAV_LEFT},
        {"right", brls::BUTTON_NAV_RIGHT}, {"a", brls::BUTTON_A},         {"b", brls::BUTTON_B},
        {"x", brls::BUTTON_X},           {"y", brls::BUTTON_Y},           {"lb", brls::BUTTON_LB},
        {"rb", brls::BUTTON_RB},         {"lt", brls::BUTTON_LT},         {"rt", brls::BUTTON_RT},
        {"plus", brls::BUTTON_START},
        {"minus", brls::BUTTON_BACK},    {"rsb", brls::BUTTON_RSB},
    };
    long when = 5000;
    std::string list = value;
    size_t start = 0;
    while (start <= list.size()) {
        size_t end = list.find(',', start);
        std::string name = list.substr(start, end == std::string::npos ? std::string::npos : end - start);
        start = end == std::string::npos ? list.size() + 1 : end + 1;
        if (name == "wait") {
            when += 1000;
            continue;
        }
        if (name.rfind("text:", 0) == 0) {
            std::string text = name.substr(5);
            brls::delay(when, [text]() {
                brls::Logger::info("Test input: text");
                twinlead::test_text::pending() = text;
            });
            when += 500;
            continue;
        }
        if (name.rfind("keys:", 0) == 0) {
            for (char c : name.substr(5)) {
                brls::BrlsKeyboardScancode key = c == '.'   ? brls::BRLS_KBD_KEY_PERIOD
                                                 : c == '-' ? brls::BRLS_KBD_KEY_MINUS
                                                            : (brls::BrlsKeyboardScancode)(brls::BRLS_KBD_KEY_0 + (c - '0'));
                brls::delay(when, [key]() {
                    brls::Logger::info("Test input: key {}", (int)key);
                    auto* event = brls::Application::getPlatform()->getInputManager()->getKeyboardKeyStateChanged();
                    event->fire(brls::KeyState{key, 0, true});
                    event->fire(brls::KeyState{key, 0, false});
                });
                when += 300;
            }
            continue;
        }
        if (name.rfind("tap:", 0) == 0 || name.rfind("hold:", 0) == 0 || name.rfind("drag:", 0) == 0) {
            float v[4] = {};
            int count = std::sscanf(name.c_str() + name.find(':') + 1, "%f:%f:%f:%f", &v[0], &v[1], &v[2], &v[3]);
            brls::Point from(v[0], v[1]);
            brls::Point to = count == 4 ? brls::Point(v[2], v[3]) : from;
            int hold = name[0] == 'h' ? 45 : 0;
            brls::delay(when, [from, to, hold, name]() {
                brls::Logger::info("Test input: {}", name);
                simulateTouch(from, to, hold);
            });
            when += 1000;
            continue;
        }
        for (const auto& [key, button] : names) {
            if (name == key) {
                brls::delay(when, [button = button]() {
                    brls::Logger::info("Test input: button {}", (int)button);
                    brls::Application::onControllerButtonPressed(button, false);
                });
                when += 500;
            }
        }
    }
}
#endif

int main(int argc, char* argv[])
{
    // Line buffering for stdout, so that nxlink and a terminal show each log line at once.
    std::setvbuf(stdout, nullptr, _IOLBF, 0);
    // The image workers and the async tasks also write to the log. Without the lock, two threads
    // can use the log file at the same time and crash in fflush.
    brls::Logger::setThreadSafeLogging(true);
    twinlead::platform::findResources();
    twinlead::CurlTransport::default_user_agent = "twinlead/" APP_VERSION;

    for (int i = 1; i < argc; i++) {
        if (std::strcmp(argv[i], "-d") == 0) {
            brls::Logger::setLogLevel(brls::LogLevel::LOG_DEBUG);
        } else if (std::strcmp(argv[i], "-o") == 0 && i + 1 < argc) {
            set_log_file(argv[++i]);
        } else if (std::strcmp(argv[i], "-v") == 0) {
            brls::Application::enableDebuggingView(true);
        }
    }

    auto config = twinlead::load_config(argc, argv);
    if (!config.log_file.empty()) {
        set_log_file(config.log_file.c_str());
    }
    if (!config.server_url.empty()) {
        brls::Logger::info("Server: {} ({})", config.server_url, config.server_type.empty() ? "channels" : config.server_type);
    } else {
        brls::Logger::warning("No server URL. Searched: {}", config.config_path);
    }
    twinlead::MpvPlayer::setOptions({config.hwdec, config.deinterlace, config.mpv_log_level, config.audio_channels,
                                     config.caption_style == "background", config.captions, config.audio_language});
    twinlead::set_config(std::move(config));
    twinlead::start_backend();

    twinlead::platform::applyBeforeInit();
    if (!brls::Application::init()) {
        brls::Logger::error("Unable to init Borealis application");
        return EXIT_FAILURE;
    }

    brls::Application::createWindow(twinlead::platform::text("title"));
#ifndef __SWITCH__
    // Borealis sets the first size of the content before it knows the scale factor of the
    // display. Set the size again, so that a large first window gets the correct scale.
    brls::Application::setWindowSize(brls::Application::windowWidth, brls::Application::windowHeight);
#endif
#ifdef __SWITCH__
    // In applet mode (from the album), the app has little memory and only 2 network sessions.
    if (brls::Application::getPlatform()->isApplicationMode()) {
        brls::Logger::info("Application mode: 12 network sessions");
    } else {
        brls::Logger::warning("Applet mode: 2 network sessions. Start the app from a game for better results.");
        brls::sync([]() { brls::Application::notify("main/applet_mode"_i18n); });
    }
#endif
    // + opens the Options menu of the guide, which has "Exit". A global + would close the app at once.
    brls::Application::setGlobalQuit(false);

    std::string themeError = twinlead::style::applyTheme(twinlead::config().theme);
    if (!themeError.empty()) {
        brls::sync([themeError]() {
            brls::Application::notify(brls::getStr("main/theme/error", twinlead::config().theme, themeError));
        });
    }

    brls::Application::registerXMLView("ScreenFrame", twinlead::style::ScreenFrame::create);
    brls::Application::registerXMLView("RemoteImage", twinlead::RemoteImage::create);
    brls::Application::registerXMLView("GuideGrid", twinlead::GuideGrid::create);
    brls::Application::registerXMLView("GuideHeader", twinlead::GuideHeader::create);
    brls::Application::registerXMLView("PreviewView", twinlead::PreviewView::create);
    brls::Application::registerXMLView("GuideView", twinlead::GuideView::create);
    brls::Application::registerXMLView("RecordingsList", twinlead::RecordingsList::create);

    brls::Application::pushActivity(new MainActivity());
    if (!twinlead::backend()) {
        // No server is chosen: show the server screen first.
        brls::Application::pushActivity(new twinlead::ServerActivity(true), brls::TransitionAnimation::NONE);
    }
    if (const auto& url = twinlead::config().play_url; !url.empty()) {
        twinlead::PlayQueue queue;
        queue.items.push_back({url, "", url, {}, false, 0});
        brls::Application::pushActivity(new twinlead::PlayerActivity(std::move(queue)), brls::TransitionAnimation::NONE);
    }

#ifndef __SWITCH__
    scheduleTestInput();
    addKeyboardButtons();
#endif
    twinlead::keys::init();

    while (brls::Application::mainLoop()) {
        twinlead::keys::poll();
        twinlead::PlaybackSession::updateActive();
        twinlead::update_schedule();
    }

    twinlead::stop_live_updates();
    return EXIT_SUCCESS;
}
