// The live TV that continues in a corner of the guide after the player screen closes. It shows the
// playback of PlaybackSession. The guide shows this view only while the session is in the preview.

#pragma once

#include <borealis.hpp>
#include <functional>

namespace twinlead {

class PreviewView : public brls::View {
public:
    PreviewView();
    static brls::View* create() { return new PreviewView(); }

    void draw(NVGcontext* vg, float x, float y, float width, float height, brls::Style style,
              brls::FrameContext* ctx) override;
    // The view does not take the focus, but it takes taps.
    brls::View* hitTest(brls::Point point) override;

    std::function<void()> onTap;
};

}  // namespace twinlead
