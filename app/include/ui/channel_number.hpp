// Typing a channel number with the number keys of a keyboard, in the guide and the player. The
// digits and "." type the number (the number row or the keypad). A dash counts as a dot after the
// first digit. A box at the top right shows the number. The number goes in 1.5 seconds after the
// last key, or at once when the user presses A (Enter). B (Esc) clears it. The rules are the same
// as in the Xbox and Windows app.

#pragma once

#include <borealis.hpp>
#include <functional>
#include <string>

#include "twinlead/channel_entry.hpp"

namespace twinlead {

class ChannelNumberInput {
public:
    // Reads the keys while the focus is in owner. go gets the typed number.
    ChannelNumberInput(brls::View* owner, std::function<void(const std::string&)> go);
    ~ChannelNumberInput();
    ChannelNumberInput(const ChannelNumberInput&) = delete;
    ChannelNumberInput& operator=(const ChannelNumberInput&) = delete;

    bool active() const { return entry.active(); }
    // Sends the number now. False when no number is typed. Call it from the A action.
    bool submit();
    // Clears the number. False when no number is typed. Call it from the B action.
    bool cancel();
    // Draws the box, with its top right corner at (right, top). After the delay, it sends the
    // number. Call it in each frame of the owner.
    void draw(NVGcontext* vg, float right, float top);

private:
    bool ownsFocus() const;

    brls::View* owner;
    std::function<void(const std::string&)> go;
    twinlead::ChannelEntry entry;
    brls::Time deadline = 0;
    brls::Event<brls::KeyState>::Subscription subscription;
};

}  // namespace twinlead
