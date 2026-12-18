// The header of the tab screens in a theme with "header": "tabs": the logo, the tabs and a clock.
// The tabs are On Now, the guide, the library and the settings. The current screen is the selected tab.
// The L and R buttons (and the - button on the guide) change the screen. The header does not take
// the focus. A tap on a tab goes to its screen, with the same L and R presses.

#pragma once

#include <borealis.hpp>

namespace twinlead {

class GuideHeader : public brls::View {
public:
    GuideHeader();
    ~GuideHeader() override;
    static brls::View* create() { return new GuideHeader(); }

    enum class Tab { OnNow, Guide, Recordings, Settings };
    void setCurrent(Tab tab) { current = tab; }

    void draw(NVGcontext* vg, float x, float y, float width, float height, brls::Style style,
              brls::FrameContext* ctx) override;
    brls::View* hitTest(brls::Point point) override;

private:
    void tapAt(brls::Point point);

    // The left and right edges of the tabs at the last draw, in the order of Tab.
    float tabLeft[4] = {};
    float tabRight[4] = {};
    Tab current = Tab::Guide;
    int logo = 0;
    int logoWidth = 0;
    int logoHeight = 0;
};

}  // namespace twinlead
