// The On Now tab: a tile for each channel of the guide filter, with the program on now. It is the
// first tab, on the left of the guide. R and B go back to the guide.
//
// The guide is the first screen, so it exists while this tab is open. The tab gets its channels
// from the guide and does not load them again.

#pragma once

#include <borealis.hpp>
#include <string>

#include "ui/touch.hpp"
#include "view/guide_header.hpp"
#include "view/guide_view.hpp"

namespace twinlead {

// The tiles in rows. The view draws them itself, because a filter can have hundreds of channels.
class OnNowGrid : public brls::View {
public:
    explicit OnNowGrid(GuideView* guide);
    ~OnNowGrid() override;

    void draw(NVGcontext* vg, float x, float y, float width, float height, brls::Style style,
              brls::FrameContext* ctx) override;

private:
    void move(int delta);
    // Touch: a tap watches the channel, as A does. A long press shows the details, as + does. A
    // vertical drag scrolls the rows.
    int tileAt(brls::Point point) const;
    void dragRows(const touch::Drag& drag);
    // Makes the hints of A and + available or not.
    void updateActions();
    // The program on now on the channel of the tile, or null.
    const twinlead::Airing* onNow(size_t index) const;

    GuideView* guide;
    brls::VoidEvent::Subscription rowsChanged;
    size_t focus = 0;
    size_t topRow = 0;
    int columns = 1;
    int visibleRows = 1;
    // The places of the last draw, for touch.
    float drawX = 0;
    float drawY = 0;
    float tileWidth = 0;
    float tileHeight = 0;
    size_t dragTopRow = 0;
};

class OnNowView : public brls::Box {
public:
    explicit OnNowView(GuideView* guide);
    ~OnNowView() override;

private:
    GuideView* guide;
    brls::VoidEvent::Subscription rowsChanged;
    brls::Label* filter = nullptr;
};

class OnNowActivity : public brls::Activity {
public:
    explicit OnNowActivity(GuideView* guide) : guide(guide) {}
    brls::View* createContentView() override;

private:
    GuideView* guide;
};

}  // namespace twinlead
