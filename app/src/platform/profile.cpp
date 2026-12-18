#include "platform/profile.hpp"

#include <borealis.hpp>
#include <borealis/core/font.hpp>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <string>
#include <unistd.h>
#include <climits>
#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif

namespace twinlead::platform {
namespace {

// True on a Steam Deck. The DMI values of the Steam Deck are "Valve" and "Jupiter" (LCD model) or
// "Galileo" (OLED model).
bool isSteamDeck()
{
#if defined(__linux__) && !defined(__SWITCH__)
    std::ifstream vendor("/sys/class/dmi/id/board_vendor");
    std::string value;
    std::getline(vendor, value);
    if (value != "Valve") {
        return false;
    }
    std::ifstream board("/sys/class/dmi/id/board_name");
    std::getline(board, value);
    return value == "Jupiter" || value == "Galileo";
#else
    return false;
#endif
}

Profile findProfile()
{
    if (const char* name = std::getenv("TWINLEAD_PROFILE"); name && *name) {
        if (std::strcmp(name, "deck") == 0) {
            return Profile::SteamDeck;
        }
        if (std::strcmp(name, "desktop") == 0) {
            return Profile::Desktop;
        }
        if (std::strcmp(name, "switch") == 0) {
            return Profile::Switch;
        }
    }
#if defined(__linux__) && !defined(__SWITCH__)
    return isSteamDeck() ? Profile::SteamDeck : Profile::Desktop;
#elif defined(TWINLEAD_MAC_APP)
    // The macOS app has no fonts of the Switch. It shows the desktop UI.
    return Profile::Desktop;
#else
    return Profile::Switch;
#endif
}

}  // namespace

Profile profile()
{
    static const Profile value = findProfile();
    return value;
}

const char* profileName()
{
    switch (profile()) {
        case Profile::SteamDeck: return "deck";
        case Profile::Desktop: return "desktop";
        case Profile::Switch: break;
    }
    return "switch";
}

std::string text(const std::string& key)
{
    return brls::getStr(std::string(profileName()) + "/" + key);
}

void findResources()
{
#if defined(__APPLE__) && defined(TWINLEAD_MAC_APP)
    // In twinlead.app, the program is in Contents/MacOS and the resources are in
    // Contents/Resources/resources.
    char path[PATH_MAX];
    uint32_t size = sizeof(path);
    if (_NSGetExecutablePath(path, &size) != 0) {
        return;
    }
    std::string program(path);
    std::string folder = program.substr(0, program.find_last_of('/')) + "/../Resources";
    if (access((folder + "/resources").c_str(), F_OK) == 0 && chdir(folder.c_str()) == 0) {
        brls::Logger::info("Resources: {}/resources", folder);
    }
#endif
#if defined(__linux__) && !defined(__SWITCH__)
    if (access("resources", F_OK) == 0) {
        return;
    }
    char path[PATH_MAX];
    ssize_t length = readlink("/proc/self/exe", path, sizeof(path) - 1);
    if (length <= 0) {
        return;
    }
    std::string program(path, (size_t)length);
    std::string folder = program.substr(0, program.find_last_of('/')) + "/../share/twinlead";
    if (access((folder + "/resources").c_str(), F_OK) == 0 && chdir(folder.c_str()) == 0) {
        brls::Logger::info("Resources: {}/resources", folder);
    }
#endif
}

void applyBeforeInit()
{
#ifndef __SWITCH__
    if (profile() != Profile::Switch) {
        // The fonts of the Switch belong to Nintendo. The other profiles use open fonts that
        // scripts/make-fonts.py makes from Noto Sans.
        brls::FontLoader::USER_FONT_PATH = BRLS_ASSET("font/TwinleadSans-Regular.ttf");
        brls::FontLoader::USER_ICON_PATH = BRLS_ASSET("font/TwinleadButtons.ttf");
    }
    if (profile() != Profile::SteamDeck) {
        // A window that is larger than 1280x720 shows more of the guide, not larger text. The
        // Steam Deck fills its screen at the original size.
        brls::Application::FIXED_SCALE = 1;
    }
    if (profile() == Profile::SteamDeck) {
        // The screen of the Steam Deck is 1280x800. The layouts use the additional height.
        brls::Application::ORIGINAL_WINDOW_HEIGHT = 800;
        // On a Steam Deck, the app fills the screen. With the TWINLEAD_PROFILE variable on
        // another computer, it shows a window of the size of the screen of the Steam Deck.
        ::VideoContext::FULLSCREEN = isSteamDeck();
    }
    // TWINLEAD_FULLSCREEN=1 starts the app in full screen, for tests of large screens.
    if (const char* fullscreen = std::getenv("TWINLEAD_FULLSCREEN"); fullscreen && std::strcmp(fullscreen, "1") == 0) {
        ::VideoContext::FULLSCREEN = true;
    }
#endif
}

}  // namespace twinlead::platform
