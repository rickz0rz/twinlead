// The hints show keyboard keys or controller buttons. On the desktop, they show the type of the
// last input: a key press shows keys, a controller button shows buttons. At the start, they show
// buttons when a controller is connected. The Switch always shows buttons.
//
// The key icons are in TwinleadButtons.ttf from U+EE00 (scripts/make-fonts.py).

#pragma once

#include <borealis.hpp>
#include <functional>
#include <string>

namespace twinlead::keys {

// Loads the key icons and starts to monitor the input. Call it after createWindow.
void init();

// Call it once for each frame. It finds a press on a controller.
void poll();

// True when the hints show keyboard keys.
bool showKeys();

// The icon of the button for the current input type.
std::string icon(brls::ControllerButton button);

// Text with the button icons of the Switch font (U+E0E0 and up), with each icon changed to the
// icon of the current input type.
std::string text(const std::string& text);

// The button of an icon at the start of text, or _BUTTON_MAX. It knows the button icons and the
// key icons.
brls::ControllerButton buttonAt(const std::string& text, size_t position);

// Calls the function when the input type changes. The return value removes the function.
using Subscription = std::function<void()>;
Subscription onChange(std::function<void()> function);

}  // namespace twinlead::keys
