#include "view/on_now_view.hpp"

#include <algorithm>
#include <cmath>
#include <ctime>

#include "ui/image_cache.hpp"
#include "view/guide_grid.hpp"
#include "ui/style.hpp"

using namespace brls::literals;

namespace twinlead {
namespace {

constexpr float kMinTileWidth = 210;
constexpr float kGap = 14;
// The title and the line below the image.
constexpr float kTextHeight = 62;
constexpr float kRadius = 4;
constexpr float kProgressHeight = 4;
// The plate of the channel logo in the top left corner of the image.
constexpr float kLogoHeight = 28;
constexpr float kLogoMaxWidth = 70;

// "10:00 - 10:30 PM". The start keeps AM or PM only when it is not the same as the end.
std::string timeRange(int64_t start, int64_t end)
{
    std::string from = style::clockTime(start);
    std::string to = style::clockTime(end);
    size_t space = from.rfind(' ');
    if (space != std::string::npos && to.size() > from.size() - space &&
        to.compare(to.size() - (from.size() - space), std::string::npos, from, space) == 0) {
        from.erase(space);
    }
    return from + " \u2013 " + to;
}

}  // namespace

OnNowGrid::OnNowGrid(GuideView* guide) : guide(guide)
{
    this->setFocusable(true);
    this->setHideHighlight(true);
    this->setGrow(1);

    this->registerAction("", brls::BUTTON_NAV_UP, [this](brls::View*) { move(-columns); return true; }, true, true);
    this->registerAction("", brls::BUTTON_NAV_DOWN, [this](brls::View*) { move(columns); return true; }, true, true);
    this->registerAction("", brls::BUTTON_NAV_LEFT, [this](brls::View*) { move(-1); return true; }, true, true);
    this->registerAction("", brls::BUTTON_NAV_RIGHT, [this](brls::View*) { move(1); return true; }, true, true);
    this->registerAction("main/guide/page_up"_i18n, brls::BUTTON_LT, [this](brls::View*) {
        move(-columns * visibleRows);
        return true;
    }, true, true);
    this->registerAction("main/guide/page_down"_i18n, brls::BUTTON_RT, [this](brls::View*) {
        move(columns * visibleRows);
        return true;
    }, true, true);
    this->registerAction("main/guide/watch"_i18n, brls::BUTTON_A, [this](brls::View*) {
        if (focus < this->guide->shownRows().size()) {
            this->guide->watch(focus);
        }
        return true;
    });
    // + shows the program on now. A channel with no program on now opens the channel screen.
    this->registerAction("main/on_now/details"_i18n, brls::BUTTON_START, [this](brls::View*) {
        if (focus >= this->guide->shownRows().size()) {
            return true;
        }
        if (const auto* airing = onNow(focus)) {
            this->guide->showDetails(focus, *airing);
        } else {
            this->guide->showChannel(focus);
        }
        return true;
    });

    // A new filter or a new guide changes the tiles. The focus stays at the same index when it can.
    rowsChanged = guide->rowsChanged()->subscribe([this]() {
        size_t count = this->guide->shownRows().size();
        focus = count == 0 ? 0 : std::min(focus, count - 1);
        topRow = std::min(topRow, (size_t)(focus / std::max(1, columns)));
        updateActions();
    });
    updateActions();

    auto* gesture = touch::add(this);
    gesture->onTap = [this](brls::Point point) {
        int tile = tileAt(point);
        if (tile >= 0) {
            brls::Application::giveFocus(this);
            focus = (size_t)tile;
            touch::press(this, brls::BUTTON_A);
        }
    };
    gesture->onLongPress = [this](brls::Point point) {
        int tile = tileAt(point);
        if (tile >= 0) {
            brls::Application::giveFocus(this);
            focus = (size_t)tile;
            touch::press(this, brls::BUTTON_START);
        }
    };
    gesture->onDrag = [this](const touch::Drag& drag, bool) {
        if (!drag.horizontal) {
            dragRows(drag);
        }
    };
}

int OnNowGrid::tileAt(brls::Point point) const
{
    size_t count = guide->shownRows().size();
    if (count == 0 || tileWidth <= 0 || point.x < drawX || point.y < drawY) {
        return -1;
    }
    int column = (int)((point.x - drawX) / (tileWidth + kGap));
    int row = (int)((point.y - drawY) / (tileHeight + kGap));
    if (column >= columns || row >= visibleRows) {
        return -1;
    }
    size_t index = (topRow + row) * columns + column;
    return index < count ? (int)index : -1;
}

void OnNowGrid::dragRows(const touch::Drag& drag)
{
    size_t count = guide->shownRows().size();
    if (count == 0 || tileHeight <= 0) {
        return;
    }
    if (drag.first) {
        dragTopRow = topRow;
    }
    int rowCount = (int)((count + columns - 1) / columns);
    int lastTop = std::max(0, rowCount - visibleRows);
    int moved = (int)std::lround(drag.dy() / (tileHeight + kGap));
    size_t top = (size_t)std::clamp((int)dragTopRow - moved, 0, lastTop);
    if (top == topRow) {
        return;
    }
    topRow = top;
    // The focus stays on the screen: it goes to the same column of the nearest row that shows.
    size_t row = std::clamp(focus / columns, topRow, topRow + visibleRows - 1);
    focus = std::min(row * columns + focus % columns, count - 1);
}

OnNowGrid::~OnNowGrid() { guide->rowsChanged()->unsubscribe(rowsChanged); }

const twinlead::Airing* OnNowGrid::onNow(size_t index) const
{
    const auto& rows = guide->shownRows();
    if (index >= rows.size()) {
        return nullptr;
    }
    int64_t now = (int64_t)std::time(nullptr);
    for (const auto& airing : rows[index].airings()) {
        if (airing.is_on_at(now)) {
            return &airing;
        }
    }
    return nullptr;
}

void OnNowGrid::updateActions()
{
    bool any = !guide->shownRows().empty();
    this->setActionAvailable(brls::BUTTON_A, any);
    this->setActionAvailable(brls::BUTTON_START, any);
    brls::Application::getGlobalHintsUpdateEvent()->fire();
}

void OnNowGrid::move(int delta)
{
    const auto& rows = guide->shownRows();
    if (rows.empty()) {
        return;
    }
    int count = (int)rows.size();
    int target = (int)focus + delta;
    // Left and right stay in the row. Up and down stop at the first and the last row. A page
    // stops at the first or the last tile.
    bool sideways = delta == 1 || delta == -1;
    if (sideways && (target < 0 || target >= count || target / columns != (int)focus / columns)) {
        this->shakeHighlight(delta < 0 ? brls::FocusDirection::LEFT : brls::FocusDirection::RIGHT);
        return;
    }
    if (!sideways) {
        if (target < 0 || target >= count) {
            int last = std::abs(delta) > columns ? (delta < 0 ? 0 : count - 1) : -1;
            // Down from a row above a short last row goes to the last tile.
            if (delta == columns && (int)focus / columns < (count - 1) / columns) {
                last = count - 1;
            }
            if (last < 0 || last == (int)focus) {
                this->shakeHighlight(delta < 0 ? brls::FocusDirection::UP : brls::FocusDirection::DOWN);
                return;
            }
            target = last;
        }
    }
    focus = (size_t)target;
    size_t row = focus / columns;
    if (row < topRow) {
        topRow = row;
    } else if (row >= topRow + visibleRows) {
        topRow = row - visibleRows + 1;
    }
    brls::Application::getAudioPlayer()->play(brls::SOUND_FOCUS_CHANGE);
}

void OnNowGrid::draw(NVGcontext* vg, float x, float y, float width, float height, brls::Style style,
                     brls::FrameContext* ctx)
{
    style::AlphaScope fade(vg, getAlpha());
    nvgFontFaceId(vg, brls::Application::getFont(brls::FONT_REGULAR));
    const auto& rows = guide->shownRows();

    if (rows.empty()) {
        // Loading, an error, or a filter with no channels.
        const std::string& text = guide->messageText();
        nvgFontSize(vg, 22);
        nvgFillColor(vg, style::text());
        nvgTextAlign(vg, NVG_ALIGN_CENTER | NVG_ALIGN_TOP);
        nvgTextLineHeight(vg, 1.4f);
        float bounds[4];
        nvgTextBoxBounds(vg, x, 0, width, text.c_str(), nullptr, bounds);
        nvgTextBox(vg, x, y + (height - (bounds[3] - bounds[1])) / 2, width, text.c_str(), nullptr);
        nvgTextLineHeight(vg, 1.0f);
        return;
    }

    columns = std::max(1, (int)((width + kGap) / (kMinTileWidth + kGap)));
    tileWidth = (width - kGap * (columns - 1)) / columns;
    float imageHeight = tileWidth * 9 / 16;
    tileHeight = imageHeight + kTextHeight;
    drawX = x;
    drawY = y;
    visibleRows = std::max(1, (int)((height + kGap) / (tileHeight + kGap)));
    if (focus >= rows.size()) {
        focus = rows.size() - 1;
    }
    size_t focusRow = focus / columns;
    if (focusRow < topRow) {
        topRow = focusRow;
    } else if (focusRow >= topRow + visibleRows) {
        topRow = focusRow - visibleRows + 1;
    }

    int64_t now = (int64_t)std::time(nullptr);
    bool hasFocus = this->isFocused();
    size_t first = topRow * columns;
    size_t last = std::min(rows.size(), first + (size_t)(columns * visibleRows));
    for (size_t i = first; i < last; i++) {
        const auto& channel = rows[i].channel;
        const twinlead::Airing* airing = onNow(i);
        float tileX = x + (i % columns) * (tileWidth + kGap);
        float tileY = y + ((i / columns) - topRow) * (tileHeight + kGap);
        bool focused = hasFocus && i == focus;

        // The tile: the image on top, and the text below it. The focused tile has the focus fill of
        // the guide.
        if (focused) {
            drawFocusedRow(vg, tileX, tileY, tileWidth, tileHeight);
        } else {
            nvgBeginPath(vg);
            nvgRoundedRect(vg, tileX, tileY, tileWidth, tileHeight, kRadius);
            nvgFillColor(vg, style::programLater());
            nvgFill(vg);
        }

        std::string imageUrl = airing && !airing->image.empty() ? airing->image : channel.image;
        int image = imageUrl.empty() ? 0
                                     : ImageCache::instance().texture(ImageCache::sized(imageUrl, 320, 180));
        nvgBeginPath(vg);
        nvgRoundedRect(vg, tileX, tileY, tileWidth, imageHeight, kRadius);
        nvgFillColor(vg, style::background());
        nvgFill(vg);
        if (image && imageUrl == channel.image) {
            // A channel logo is not a picture. It goes in the middle, at its own shape.
            drawImageContain(vg, image, tileX + tileWidth * 0.2f, tileY + imageHeight * 0.2f, tileWidth * 0.6f,
                             imageHeight * 0.6f);
        } else if (image) {
            drawImageCover(vg, image, tileX, tileY, tileWidth, imageHeight, kRadius);
        }

        // The channel logo on a dark plate in the top left corner.
        int logo = channel.image.empty() || imageUrl == channel.image
                       ? 0
                       : ImageCache::instance().texture(ImageCache::sized(channel.image, 160, 120));
        if (logo) {
            nvgBeginPath(vg);
            nvgRoundedRect(vg, tileX + 6, tileY + 6, kLogoMaxWidth + 8, kLogoHeight + 8, kRadius);
            nvgFillColor(vg, nvgRGBA(0, 0, 0, 0x99));
            nvgFill(vg);
            drawImageContain(vg, logo, tileX + 10, tileY + 10, kLogoMaxWidth, kLogoHeight);
        }

        // The part of the program that has played.
        if (airing && airing->duration > 0) {
            float done = std::clamp((float)(now - airing->time) / (float)airing->duration, 0.0f, 1.0f);
            nvgBeginPath(vg);
            nvgRect(vg, tileX, tileY + imageHeight - kProgressHeight, tileWidth * done, kProgressHeight);
            nvgFillColor(vg, style::progress());
            nvgFill(vg);
        }

        // The title, and the channel number and the times.
        float textX = tileX + 10;
        float textWidth = tileWidth - 20;
        nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);
        nvgFontSize(vg, 20);
        nvgFillColor(vg, focused ? style::textOnFocused() : style::text());
        style::drawFittedText(vg, textX, tileY + imageHeight + 20, textWidth,
                              airing ? style::displayTitle(*airing) : channel.name);
        std::string line = channel.number;
        if (airing) {
            line += "  ·  " + timeRange(airing->time, airing->ends_at());
        }
        nvgFontSize(vg, 16);
        nvgFillColor(vg, focused ? style::secondaryTextOnFocused() : style::secondaryText());
        style::drawFittedText(vg, textX, tileY + imageHeight + 44, textWidth, line);

        if (focused) {
            nvgBeginPath(vg);
            nvgRoundedRect(vg, tileX - 2, tileY - 2, tileWidth + 4, tileHeight + 4, kRadius + 2);
            nvgStrokeWidth(vg, 4);
            nvgStrokeColor(vg, focusRingColor());
            nvgStroke(vg);
        }
    }
}

OnNowView::OnNowView(GuideView* guide) : guide(guide)
{
    this->setAxis(brls::Axis::COLUMN);
    this->setPadding(26, 40, 0, 40);
    this->setGrow(1);

    // A theme with tabs shows the header. Other themes show a title.
    if (style::layout().header == twinlead::theme::HeaderStyle::Tabs) {
        auto* header = new GuideHeader();
        header->setHeight(56);
        header->setMarginBottom(6);
        header->setCurrent(GuideHeader::Tab::OnNow);
        this->addView(header);
        addServerLostStrip(header);
    } else {
        auto* title = new brls::Label();
        title->setText("main/on_now/title"_i18n);
        title->setFontSize(32);
        title->setTextColor(style::text());
        title->setMarginLeft(0);
        title->setMarginBottom(6);
        this->addView(title);
        addServerLostStrip(title);
    }

    // The name of the channel filter, as above the channels of the guide.
    filter = new brls::Label();
    filter->setFontSize(20);
    filter->setTextColor(style::secondaryText());
    filter->setMarginBottom(14);
    filter->setText(guide->filterName());
    this->addView(filter);

    auto* grid = new OnNowGrid(guide);
    grid->setMarginBottom(14);
    this->addView(grid);

    // Y opens the filter of the guide. The guide shows the new filter too.
    this->registerAction("main/filter/title"_i18n, brls::BUTTON_Y, [this](brls::View*) {
        this->guide->showFilters();
        return true;
    });
    // R goes back to the guide, the tab on the right of this one.
    this->registerAction("main/guide/title"_i18n, brls::BUTTON_RB, [](brls::View*) {
        style::popScreen();
        return true;
    });

    rowsChanged = guide->rowsChanged()->subscribe([this]() { filter->setText(this->guide->filterName()); });
}

OnNowView::~OnNowView() { guide->rowsChanged()->unsubscribe(rowsChanged); }

brls::View* OnNowActivity::createContentView()
{
    // B goes back to the guide. Its hint is hidden, as on the other tabs.
    auto* frame = style::screenFrame(new OnNowView(guide), false);
    frame->registerAction("", brls::BUTTON_B, [](brls::View*) {
        style::popScreen();
        return true;
    }, true);
    return frame;
}

}  // namespace twinlead
