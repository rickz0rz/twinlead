// The header of the tab screens in a theme with "header": "tabs": the logo, the tabs and a clock.
// The tabs are On Now, the guide, the library, the search and the settings. The current screen is the selected tab.
// The L and R buttons (and the - button on the guide) change the screen. A tap on a tab goes to its
// screen, with the same L and R presses.
//
// On the guide, B and Up from the first row move the focus to the tabs (enableFocus). Left and
// Right then select a tab, A goes to it, Down goes back to the guide, and B asks to close the app.
// The Xbox and Windows app does the same.

#pragma once

#include <borealis.hpp>
#include <functional>

namespace twinlead {

class GuideHeader : public brls::View {
public:
    GuideHeader();
    ~GuideHeader() override;
    static brls::View* create() { return new GuideHeader(); }

    enum class Tab { OnNow, Guide, Recordings, Search, Settings };
    void setCurrent(Tab tab) { current = tab; }

    void draw(NVGcontext* vg, float x, float y, float width, float height, brls::Style style,
              brls::FrameContext* ctx) override;
    // Hides the clock in the bottom bar of the screen, because the header has a clock.
    void willAppear(bool resetState) override;
    brls::View* hitTest(brls::Point point) override;
    void onFocusGained() override;
    void onFocusLost() override;

    // Lets the header take the focus. back is the view that gets the focus after Down or A.
    // exit asks to close the app.
    void enableFocus(brls::View* back, std::function<void()> exit);
    // Gives the focus to the header, with the current tab selected.
    void focus();

private:
    void go(int tab);
    void tapAt(brls::Point point);

    // The left and right edges of the tabs at the last draw, in the order of Tab.
    float tabLeft[5] = {};
    float tabRight[5] = {};
    Tab current = Tab::Guide;
    int selected = 0;
    bool focused = false;
    brls::View* back = nullptr;
    int logo = 0;
    int logoWidth = 0;
    int logoHeight = 0;
};

// The strip under the header that says "Couldn't reach <server>. Trying again..." while
// server_lost() is true. The Xbox and Windows app shows the same strip.
class ServerLostStrip : public brls::Box {
public:
    ServerLostStrip();
    ~ServerLostStrip() override;

private:
    void update();
    brls::Label* label = nullptr;
    brls::VoidEvent::Subscription subscription;
};

// Puts a ServerLostStrip in the parent of view, just after view.
void addServerLostStrip(brls::View* view);

}  // namespace twinlead
