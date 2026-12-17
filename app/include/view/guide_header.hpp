// The header of the tab screens in a theme with "header": "tabs": the logo, the tabs and a clock.
// The tabs are On Now, the guide, the library and the settings. The current screen is the selected tab.
// The L and R buttons (and the - button on the guide) change the screen. The header does not take
// the focus.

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

private:
    Tab current = Tab::Guide;
    int logo = 0;
    int logoWidth = 0;
    int logoHeight = 0;
};

}  // namespace twinlead
