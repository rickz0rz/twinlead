// The header of the guide in a theme with "header": "tabs": the logo, the names of the screens
// and a clock. The names show the screens that the guide opens: the guide itself, the recordings
// (the - button) and the options (the + button). The header does not take the focus.

#pragma once

#include <borealis.hpp>

namespace twinlead {

class GuideHeader : public brls::View {
public:
    GuideHeader();
    ~GuideHeader() override;
    static brls::View* create() { return new GuideHeader(); }

    void draw(NVGcontext* vg, float x, float y, float width, float height, brls::Style style,
              brls::FrameContext* ctx) override;

private:
    int logo = 0;
    int logoWidth = 0;
    int logoHeight = 0;
};

}  // namespace twinlead
