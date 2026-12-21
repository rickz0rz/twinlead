#include "ui/keys.hpp"

#include "platform/profile.hpp"

#include <cmath>
#include <cstdint>
#include <list>
#include <memory>

#ifdef __GLFW__
#include <GLFW/glfw3.h>
#endif

namespace twinlead::keys {

namespace {

bool keyboard = false;
std::list<std::shared_ptr<std::function<void()>>> listeners;

// The icon code points of each button. The key code points are the same as in
// scripts/make-fonts.py. Zero means no icon.
struct Icons {
    brls::ControllerButton button;
    char32_t buttonIcon;
    char32_t keyIcon;
};

constexpr Icons kIcons[] = {
    {brls::BUTTON_A, 0xE0E0, 0xEE00},      // Enter
    {brls::BUTTON_B, 0xE0E1, 0xEE01},      // Esc
    {brls::BUTTON_X, 0xE0E2, 0xEE02},      // X
    {brls::BUTTON_Y, 0xE0E3, 0xEE03},      // Y
    {brls::BUTTON_LB, 0xE0E4, 0xEE04},     // L
    {brls::BUTTON_RB, 0xE0E5, 0xEE05},     // R
    {brls::BUTTON_LT, 0xE0E6, 0xEE06},     // Q
    {brls::BUTTON_RT, 0xE0E7, 0xEE07},     // E
    {brls::BUTTON_START, 0xE0EF, 0xEE08},  // +
    {brls::BUTTON_BACK, 0xE0F0, 0xEE09},   // -
    {brls::BUTTON_RSB, 0xE105, 0xEE0E},    // F
    {brls::BUTTON_UP, 0xE0EB, 0xEE0A},
    {brls::BUTTON_DOWN, 0xE0EC, 0xEE0B},
    {brls::BUTTON_LEFT, 0xE0ED, 0xEE0C},
    {brls::BUTTON_RIGHT, 0xE0EE, 0xEE0D},
    {brls::BUTTON_NAV_UP, 0xE0EB, 0xEE0A},
    {brls::BUTTON_NAV_DOWN, 0xE0EC, 0xEE0B},
    {brls::BUTTON_NAV_LEFT, 0xE0ED, 0xEE0C},
    {brls::BUTTON_NAV_RIGHT, 0xE0EE, 0xEE0D},
};

// All the code points are from U+E000 to U+EFFF: three bytes in UTF-8.
std::string utf8(char32_t code)
{
    std::string result;
    result += (char)(0xE0 | (code >> 12));
    result += (char)(0x80 | ((code >> 6) & 0x3F));
    result += (char)(0x80 | (code & 0x3F));
    return result;
}

// The code point at position when it is a three-byte character from U+E000, otherwise 0.
char32_t codeAt(const std::string& text, size_t position)
{
    if (position + 3 > text.size() || (unsigned char)text[position] != 0xEE) {
        return 0;
    }
    return 0xE000 | (((unsigned char)text[position + 1] & 0x3F) << 6) | ((unsigned char)text[position + 2] & 0x3F);
}

void setKeyboard(bool value)
{
    if (keyboard == value) {
        return;
    }
    keyboard = value;
    brls::Logger::debug("Hints show {}", keyboard ? "keys" : "controller buttons");
    brls::Application::getGlobalHintsUpdateEvent()->fire();
    // A function can remove itself. Copy the list first.
    auto copy = listeners;
    for (auto& listener : copy) {
        (*listener)();
    }
}

#ifdef __GLFW__
// True when a controller is connected.
bool controllerConnected()
{
    for (int id = GLFW_JOYSTICK_1; id <= GLFW_JOYSTICK_LAST; id++) {
        if (glfwJoystickIsGamepad(id)) {
            return true;
        }
    }
    return false;
}

// True when a controller button goes down, or a stick or a trigger moves past the middle. Only a
// change counts: a button that stays down, or a stick that drifts, does not change the hints back
// after a key press.
bool controllerUsed()
{
    // For each controller: the buttons and axes that were active at the last call.
    static uint32_t lastActive[GLFW_JOYSTICK_LAST + 1] = {};
    bool used = false;
    for (int id = GLFW_JOYSTICK_1; id <= GLFW_JOYSTICK_LAST; id++) {
        GLFWgamepadstate state;
        if (!glfwJoystickIsGamepad(id) || !glfwGetGamepadState(id, &state)) {
            lastActive[id] = 0;
            continue;
        }
        uint32_t active = 0;
        for (int button = 0; button <= GLFW_GAMEPAD_BUTTON_LAST; button++) {
            if (state.buttons[button] == GLFW_PRESS) {
                active |= 1u << button;
            }
        }
        // The sticks are at 0 in the middle. The triggers are at -1 when they are released.
        for (int axis = 0; axis <= GLFW_GAMEPAD_AXIS_LAST; axis++) {
            float value = state.axes[axis];
            bool trigger = axis == GLFW_GAMEPAD_AXIS_LEFT_TRIGGER || axis == GLFW_GAMEPAD_AXIS_RIGHT_TRIGGER;
            if (trigger ? value > 0.5f : std::fabs(value) > 0.5f) {
                active |= 1u << (16 + axis);
            }
        }
        if (active & ~lastActive[id]) {
            used = true;
        }
        lastActive[id] = active;
    }
    return used;
}
#endif

}  // namespace

void init()
{
#ifdef __GLFW__
    if (platform::profile() == platform::Profile::Switch) {
        // The macOS build uses the icon font of the Switch, which has no keys. Add the key icons
        // of the open button font after it.
        NVGcontext* vg = brls::Application::getNVGContext();
        if (brls::Application::loadFontFromFile("twinlead/keys", BRLS_ASSET("font/TwinleadButtons.ttf"))) {
            nvgAddFallbackFontId(vg, brls::Application::getFont(brls::FONT_REGULAR),
                                 brls::Application::getFont("twinlead/keys"));
        } else {
            brls::Logger::warning("Cannot load the key icons");
        }
    }
    keyboard = !controllerConnected();
    brls::Hint::keyIconOverride = [](brls::ControllerButton button) { return keyboard ? icon(button) : ""; };
    brls::Application::getPlatform()->getInputManager()->getKeyboardKeyStateChanged()->subscribe(
        [](brls::KeyState state) {
            if (state.pressed) {
                setKeyboard(true);
            }
        });
#endif
}

void poll()
{
#ifdef __GLFW__
    // Call controllerUsed on each frame, also when the hints show buttons, so that it knows the
    // last state.
    if (controllerUsed()) {
        setKeyboard(false);
    }
#endif
}

bool showKeys()
{
    return keyboard;
}

std::string icon(brls::ControllerButton button)
{
    for (const auto& icons : kIcons) {
        if (icons.button == button) {
            return utf8(keyboard ? icons.keyIcon : icons.buttonIcon);
        }
    }
    return "";
}

std::string text(const std::string& text)
{
    if (!keyboard) {
        return text;
    }
    std::string result;
    result.reserve(text.size());
    for (size_t i = 0; i < text.size();) {
        char32_t code = codeAt(text, i);
        const Icons* found = nullptr;
        for (const auto& icons : kIcons) {
            if (code != 0 && icons.buttonIcon == code) {
                found = &icons;
                break;
            }
        }
        if (found) {
            result += utf8(found->keyIcon);
            i += 3;
        } else {
            result += text[i++];
        }
    }
    return result;
}

brls::ControllerButton buttonAt(const std::string& text, size_t position)
{
    char32_t code = codeAt(text, position);
    if (code == 0) {
        return brls::_BUTTON_MAX;
    }
    for (const auto& icons : kIcons) {
        if (icons.buttonIcon == code || icons.keyIcon == code) {
            return icons.button;
        }
    }
    return brls::_BUTTON_MAX;
}

Subscription onChange(std::function<void()> function)
{
    auto entry = std::make_shared<std::function<void()>>(std::move(function));
    listeners.push_back(entry);
    return [entry]() { listeners.remove(entry); };
}

}  // namespace twinlead::keys
