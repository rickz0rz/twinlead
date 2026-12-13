#pragma once

#include <string>

namespace twinlead::platform {

// The device that the app runs on. The profile selects the button icons, the fonts and the
// platform text (resources/i18n/<locale>/<profile>.json).
enum class Profile {
    Switch,     // The Switch, and the macOS build, which shows the Switch UI.
    SteamDeck,  // A Steam Deck.
    Desktop,    // Linux on a computer.
};

// The profile of this run. The TWINLEAD_PROFILE environment variable ("switch", "deck" or
// "desktop") replaces the profile that the app finds, so you can see the UI of each device.
Profile profile();

// The name of the profile, which is also the name of its text file: "switch", "deck" or "desktop".
const char* profileName();

// A text of resources/i18n/<locale>/<profile>.json, for example text("title").
std::string text(const std::string& key);

// On Linux, the desktop build reads its resources from ./resources. An installed app (for example
// an AppImage or a Flatpak) has them in <program folder>/../share/twinlead/resources. When
// ./resources is not there, this function goes to that folder. Call it first in main.
void findResources();

// Sets the fonts, the window size and full screen of the profile. Call before brls::Application::init.
void applyBeforeInit();

}  // namespace twinlead::platform
