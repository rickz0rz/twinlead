#include "ui/channel_number.hpp"

#include <algorithm>

#include "ui/style.hpp"

namespace twinlead {

namespace {

constexpr brls::Time kDelayUs = (brls::Time)twinlead::ChannelEntry::kDelayMs * 1000;

}  // namespace

ChannelNumberInput::ChannelNumberInput(brls::View* owner, std::function<void(const std::string&)> go)
    : owner(owner), go(std::move(go))
{
    auto* input = brls::Application::getPlatform()->getInputManager();
    subscription = input->getKeyboardKeyStateChanged()->subscribe([this](brls::KeyState state) {
        if (!state.pressed || !ownsFocus()) {
            return;
        }
        bool typed = false;
        int key = (int)state.key;
        if (key >= brls::BRLS_KBD_KEY_0 && key <= brls::BRLS_KBD_KEY_9) {
            typed = entry.add_digit(key - brls::BRLS_KBD_KEY_0);
        } else if (key >= brls::BRLS_KBD_KEY_KP_0 && key <= brls::BRLS_KBD_KEY_KP_9) {
            typed = entry.add_digit(key - brls::BRLS_KBD_KEY_KP_0);
        } else if (key == brls::BRLS_KBD_KEY_PERIOD || key == brls::BRLS_KBD_KEY_KP_DECIMAL) {
            typed = entry.add_dot();
        } else if ((key == brls::BRLS_KBD_KEY_MINUS || key == brls::BRLS_KBD_KEY_KP_SUBTRACT) && entry.active()) {
            // A dash counts as a dot, but only in a number, so that the dash keeps other uses.
            typed = entry.add_dot();
        }
        if (typed || entry.active()) {
            deadline = brls::getCPUTimeUsec() + kDelayUs;
        }
    });
}

ChannelNumberInput::~ChannelNumberInput()
{
    brls::Application::getPlatform()->getInputManager()->getKeyboardKeyStateChanged()->unsubscribe(subscription);
}

bool ChannelNumberInput::ownsFocus() const
{
    for (brls::View* view = brls::Application::getCurrentFocus(); view; view = view->getParent()) {
        if (view == owner) {
            return true;
        }
    }
    return false;
}

bool ChannelNumberInput::submit()
{
    if (!entry.active()) {
        return false;
    }
    std::string number = entry.take();
    if (!number.empty() && go) {
        go(number);
    }
    return true;
}

bool ChannelNumberInput::cancel()
{
    if (!entry.active()) {
        return false;
    }
    entry.clear();
    return true;
}

void ChannelNumberInput::draw(NVGcontext* vg, float right, float top)
{
    if (!entry.active()) {
        return;
    }
    if (brls::getCPUTimeUsec() >= deadline) {
        // Send the number after this frame, so that the owner does not change while it draws.
        brls::sync([this]() { submit(); });
        return;
    }
    std::string text = entry.text() + "_";
    nvgFontFaceId(vg, brls::Application::getFont(brls::FONT_REGULAR));
    nvgFontSize(vg, 44);
    float bounds[4];
    nvgTextBounds(vg, 0, 0, "00.00000_", nullptr, bounds);
    float width = std::max(bounds[2] - bounds[0], 0.0f);
    nvgTextBounds(vg, 0, 0, text.c_str(), nullptr, bounds);
    width = std::max(width * 0.6f, bounds[2] - bounds[0]) + 40;
    float height = 72;
    nvgBeginPath(vg);
    nvgRoundedRect(vg, right - width, top, width, height, 8);
    nvgFillColor(vg, nvgRGBA(0, 0, 0, 0xD9));
    nvgFill(vg);
    nvgBeginPath(vg);
    nvgRoundedRect(vg, right - width + 1, top + 1, width - 2, height - 2, 7);
    nvgStrokeColor(vg, nvgRGBA(255, 255, 255, 0x55));
    nvgStrokeWidth(vg, 2);
    nvgStroke(vg);
    nvgFillColor(vg, nvgRGB(255, 255, 255));
    nvgTextAlign(vg, NVG_ALIGN_RIGHT | NVG_ALIGN_MIDDLE);
    nvgText(vg, right - 20, top + height / 2, text.c_str(), nullptr);
}

}  // namespace twinlead
