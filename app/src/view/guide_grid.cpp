#include "view/guide_grid.hpp"

#include <algorithm>
#include <cstdlib>
#include <ctime>
#include <unordered_map>

#include "ui/image_cache.hpp"
#include "ui/style.hpp"

using namespace brls::literals;

namespace twinlead {
namespace {

constexpr float kRulerHeight = 40;
// The width of the vertical filter tab, with "filter": "side".
constexpr float kSideTabWidth = 48;
constexpr int64_t kVisibleSeconds = 90 * 60;
constexpr int64_t kStepSeconds = 30 * 60;
// Ask for more of the guide when the focus comes this near to its end.
constexpr int64_t kPrefetchSeconds = 90 * 60;

int64_t now() { return (int64_t)std::time(nullptr); }

int64_t floorToStep(int64_t time) { return time - (time % kStepSeconds); }

// Draws a guide cell with the fill color, and its border when the theme has one.
void drawCell(NVGcontext* vg, float x, float y, float width, float height, NVGcolor fill)
{
    const auto& sizes = style::guideSizes();
    nvgBeginPath(vg);
    nvgRoundedRect(vg, x, y, width, height, sizes.corner_radius);
    nvgFillColor(vg, fill);
    nvgFill(vg);
    NVGcolor border = style::palette().cellBorder;
    if (sizes.border_width > 0 && border.a > 0) {
        // Keep the line inside the cell.
        float inset = sizes.border_width / 2;
        nvgBeginPath(vg);
        nvgRoundedRect(vg, x + inset, y + inset, width - sizes.border_width, height - sizes.border_width,
                       std::max(0.0f, sizes.corner_radius - inset));
        nvgStrokeColor(vg, border);
        nvgStrokeWidth(vg, sizes.border_width);
        nvgStroke(vg);
    }
}

// Draws the focused cell. The glossy style adds a sheen and an edge to the fill color: a light
// wash on the left part of the cell, a band at the top, and a brighter oval near the top left.
void drawFocusedCell(NVGcontext* vg, float x, float y, float width, float height, NVGcolor fill)
{
    if (style::layout().focus != twinlead::theme::FocusStyle::Glossy) {
        drawCell(vg, x, y, width, height, fill);
        return;
    }
    const auto& sizes = style::guideSizes();
    float radius = std::max(sizes.corner_radius, 3.0f);
    auto shape = [&]() {
        nvgBeginPath(vg);
        nvgRoundedRect(vg, x, y, width, height, radius);
    };
    shape();
    nvgFillColor(vg, fill);
    nvgFill(vg);

    // The sheen has the size that it has on a cell 4.5 times as wide as it is high. On a wider cell,
    // it stays at the left, and does not stretch.
    float sheenWidth = std::min(width, height * 4.5f);
    // A wash of 10% white on the left third, which fades out at 80% of the sheen width.
    shape();
    nvgFillPaint(vg, nvgLinearGradient(vg, x + sheenWidth * 0.3f, y, x + sheenWidth * 0.8f, y,
                                       nvgRGBA(255, 255, 255, 26), nvgRGBA(255, 255, 255, 0)));
    nvgFill(vg);
    // A band at the top, which fades out at 40% of the height.
    shape();
    nvgFillPaint(vg, nvgLinearGradient(vg, x, y, x, y + height * 0.4f, nvgRGBA(255, 255, 255, 26),
                                       nvgRGBA(255, 255, 255, 0)));
    nvgFill(vg);
    // An oval highlight at the top, a quarter of the width from the left. Scale the radial
    // gradient to make the oval.
    float ovalX = x + sheenWidth * 0.25f;
    float ovalWidth = sheenWidth * 0.6f;
    float ovalHeight = height * 0.45f;
    nvgSave(vg);
    nvgTranslate(vg, ovalX, y);
    nvgScale(vg, 1, ovalHeight / ovalWidth);
    nvgBeginPath(vg);
    nvgRect(vg, x - ovalX, 0, width, height * ovalWidth / ovalHeight);
    nvgFillPaint(vg, nvgRadialGradient(vg, 0, 0, 0, ovalWidth, nvgRGBA(255, 255, 255, 68),
                                       nvgRGBA(255, 255, 255, 0)));
    nvgFill(vg);
    nvgRestore(vg);

    NVGcolor edge = style::palette().focusBorder;
    if (edge.a > 0) {
        nvgBeginPath(vg);
        nvgRoundedRect(vg, x + 1, y + 1, width - 2, height - 2, radius - 1);
        nvgStrokeColor(vg, edge);
        nvgStrokeWidth(vg, 2);
        nvgStroke(vg);
    }
}

// Draws a small arrow that points left or right, centered on (x, y).
void drawChevron(NVGcontext* vg, float x, float y, bool right, NVGcolor color)
{
    float w = right ? 5 : -5;
    nvgBeginPath(vg);
    nvgMoveTo(vg, x - w, y - 9);
    nvgLineTo(vg, x + w, y);
    nvgLineTo(vg, x - w, y + 9);
    nvgStrokeColor(vg, color);
    nvgStrokeWidth(vg, 2);
    nvgLineCap(vg, NVG_ROUND);
    nvgLineJoin(vg, NVG_ROUND);
    nvgStroke(vg);
}

}  // namespace

bool channelNumberLess(const std::string& a, const std::string& b)
{
    // Read each part as a number: "4.10" comes after "4.9". A part that is not a number counts as 0.
    size_t i = 0, j = 0;
    while (i < a.size() || j < b.size()) {
        long x = std::strtol(a.c_str() + i, nullptr, 10);
        long y = std::strtol(b.c_str() + j, nullptr, 10);
        if (x != y) {
            return x < y;
        }
        i = a.find('.', i);
        j = b.find('.', j);
        if (i == std::string::npos || j == std::string::npos) {
            return i == std::string::npos && j != std::string::npos;
        }
        i++;
        j++;
    }
    return false;
}

GuideGrid::GuideGrid()
{
    this->setFocusable(true);
    this->setHideHighlight(true);
    this->setHideClickAnimation(true);

    this->registerAction("", brls::BUTTON_NAV_UP, [this](brls::View*) { moveRow(-1); return true; }, true, true);
    this->registerAction("", brls::BUTTON_NAV_DOWN, [this](brls::View*) { moveRow(1); return true; }, true, true);
    this->registerAction("", brls::BUTTON_NAV_LEFT, [this](brls::View*) { moveColumn(-1); return true; }, true, true);
    this->registerAction("", brls::BUTTON_NAV_RIGHT, [this](brls::View*) { moveColumn(1); return true; }, true, true);
    this->registerAction("main/guide/page_up"_i18n, brls::BUTTON_LB, [this](brls::View*) {
        moveRow(-visibleRows());
        return true;
    }, true, true);
    this->registerAction("main/guide/page_down"_i18n, brls::BUTTON_RB, [this](brls::View*) {
        moveRow(visibleRows());
        return true;
    }, true, true);
    this->registerAction("main/guide/details"_i18n, brls::BUTTON_A, [this](brls::View*) {
        if (rows.empty()) {
            return true;
        }
        const auto* airing = focusedAiring();
        if (airing == nullptr) {
            if (onChannel) onChannel(focusRow);
        } else if (onDetails) {
            onDetails(focusRow, *airing);
        }
        return true;
    });
    this->registerAction("main/guide/watch"_i18n, brls::BUTTON_X, [this](brls::View*) {
        if (!rows.empty() && onWatch) {
            onWatch(focusRow);
        }
        return true;
    });
}

void GuideGrid::setRows(std::vector<GuideRow> newRows, int64_t start, int64_t until, bool resetFocus)
{
    bool firstLoad = rows.empty() || resetFocus;
    if (resetFocus) {
        focusRow = topRow = 0;
        cursorTime = now();
    }
    rows = std::move(newRows);
    guideStart = start;
    loadedUntil = until;
    windowStart = std::max(windowStart, guideStart);
    if (cursorTime < guideStart) {
        cursorTime = now();
    }
    if (rows.empty()) {
        focusRow = topRow = 0;
        focusColumn = -1;
    } else {
        focusRow = std::min(focusRow, rows.size() - 1);
        topRow = std::min(topRow, focusRow);
        // At the first load, the focus goes to the program that is on now, as in other guides.
        if (firstLoad || focusColumn >= 0) {
            focusColumn = airingIndexAt(rows[focusRow], cursorTime);
        }
    }
    // Without rows, the actions on a channel or a program have nothing to act on.
    for (auto button : {brls::BUTTON_A, brls::BUTTON_X, brls::BUTTON_LB, brls::BUTTON_RB}) {
        this->setActionAvailable(button, !rows.empty());
    }
    brls::Application::getGlobalHintsUpdateEvent()->fire();
    focusChanged();
}

void GuideGrid::addAirings(const std::vector<twinlead::GuideChannel>& more, int64_t until)
{
    addAiringsToRows(rows, more);
    loadedUntil = std::max(loadedUntil, until);
}

void GuideGrid::setCornerText(const std::string& text, bool highlight)
{
    cornerText = text;
    cornerHighlight = highlight;
}

void GuideGrid::setEmptyText(const std::string& text) { emptyText = text; }

void addAiringsToRows(std::vector<GuideRow>& rows, const std::vector<twinlead::GuideChannel>& more)
{
    std::unordered_map<std::string, size_t> indexByNumber;
    for (size_t i = 0; i < rows.size(); i++) {
        indexByNumber[rows[i].channel.number] = i;
    }
    for (const auto& entry : more) {
        auto it = indexByNumber.find(entry.channel.number);
        if (it == indexByNumber.end()) {
            continue;
        }
        auto& airings = rows[it->second].airings;
        int64_t lastEnd = airings.empty() ? 0 : airings.back().ends_at();
        for (const auto& airing : entry.airings) {
            // The new request starts inside an airing of the old one. Skip what the row has.
            if (airing.time >= lastEnd) {
                airings.push_back(airing);
                lastEnd = airing.ends_at();
            }
        }
    }
}

const twinlead::Airing* GuideGrid::focusedAiring() const
{
    if (rows.empty() || focusColumn < 0) {
        return nullptr;
    }
    const auto& airings = rows[focusRow].airings;
    return focusColumn < (int)airings.size() ? &airings[focusColumn] : nullptr;
}

const twinlead::Airing* GuideGrid::airingOnNow(size_t row) const
{
    if (row >= rows.size()) {
        return nullptr;
    }
    int64_t t = now();
    for (const auto& airing : rows[row].airings) {
        if (airing.is_on_at(t)) {
            return &airing;
        }
    }
    return nullptr;
}

int GuideGrid::airingIndexAt(const GuideRow& row, int64_t time) const
{
    const auto& airings = row.airings;
    if (airings.empty()) {
        return -1;
    }
    for (size_t i = 0; i < airings.size(); i++) {
        if (airings[i].ends_at() > time) {
            return (int)i;
        }
    }
    return (int)airings.size() - 1;
}

int GuideGrid::visibleRows()
{
    const auto& sizes = style::guideSizes();
    float area = getHeight() - kRulerHeight;
    return std::max(1, (int)(area / (sizes.row_height + sizes.row_gap)));
}

void GuideGrid::moveRow(int delta)
{
    if (rows.empty()) {
        return;
    }
    int target = std::clamp((int)focusRow + delta, 0, (int)rows.size() - 1);
    if (target == (int)focusRow) {
        this->shakeHighlight(delta < 0 ? brls::FocusDirection::UP : brls::FocusDirection::DOWN);
        return;
    }
    focusRow = (size_t)target;
    if (focusColumn >= 0) {
        focusColumn = airingIndexAt(rows[focusRow], std::max(cursorTime, windowStart));
    }

    int visible = visibleRows();
    if (focusRow < topRow) {
        topRow = focusRow;
    } else if (focusRow >= topRow + visible) {
        topRow = focusRow - visible + 1;
    }
    focusChanged();
}

void GuideGrid::moveColumn(int delta)
{
    if (rows.empty()) {
        return;
    }
    const auto& airings = rows[focusRow].airings;

    if (delta > 0) {
        if (focusColumn < 0) {
            focusColumn = airingIndexAt(rows[focusRow], std::max(windowStart, now()));
        } else if (focusColumn + 1 < (int)airings.size()) {
            focusColumn++;
        } else {
            this->shakeHighlight(brls::FocusDirection::RIGHT);
            return;
        }
    } else {
        if (focusColumn < 0) {
            this->shakeHighlight(brls::FocusDirection::LEFT);
            return;
        }
        // Before the first airing of the guide, the focus goes to the channel cell.
        if (focusColumn > 0 && airings[focusColumn - 1].ends_at() > guideStart) {
            focusColumn--;
        } else {
            focusColumn = -1;
            windowStart = guideStart;
        }
    }

    if (focusColumn < 0 || focusColumn >= (int)airings.size()) {
        focusChanged();
        return;
    }

    const auto& airing = airings[focusColumn];
    cursorTime = std::max(airing.time, guideStart);
    // Move the time line in steps of 30 minutes, so the start of the airing is on the screen.
    while (airing.time >= windowStart + kVisibleSeconds - kStepSeconds / 2) {
        windowStart += kStepSeconds;
    }
    while (airing.time < windowStart && windowStart > guideStart) {
        windowStart = std::max(guideStart, windowStart - kStepSeconds);
    }
    if (onNeedMore && airing.ends_at() + kPrefetchSeconds >= loadedUntil) {
        onNeedMore(loadedUntil);
    }
    focusChanged();
}

void GuideGrid::focusChanged()
{
    if (onFocusChange) {
        onFocusChange();
    }
}

void GuideGrid::setJobs(const std::vector<twinlead::RecordingJob>& jobs)
{
    marks.clear();
    for (const auto& job : jobs) {
        if (!job.airing) {
            continue;
        }
        for (const auto& channel : job.channels) {
            marks[channel + "@" + std::to_string(job.airing->time)] = job.skipped;
        }
    }
}

void GuideGrid::draw(NVGcontext* vg, float x, float y, float width, float height, brls::Style style,
                     brls::FrameContext* ctx)
{
    style::AlphaScope fade(vg, getAlpha());
    nvgFontFaceId(vg, brls::Application::getFont(brls::FONT_REGULAR));
    const auto& sizes = style::guideSizes();
    // With the side filter tab, the channels and the programs start to the right of the tab.
    bool sideTab = style::layout().filter == twinlead::theme::FilterPosition::Side;
    float gridX = sideTab ? x + kSideTabWidth + sizes.cell_gap : x;
    float gridWidth = width - (gridX - x);
    if (style::layout().details == twinlead::theme::DetailsPosition::Bottom) {
        // The details are below the grid. Put the space that no full row fits in above the times,
        // so that the details are directly below the last row.
        float pitch = sizes.row_height + sizes.row_gap;
        float area = height - kRulerHeight + sizes.row_gap;
        float unused = area - pitch * std::max(1, (int)(area / pitch));
        if (unused > 0) {
            y += unused;
            height -= unused;
        }
    }
    drawRuler(vg, gridX, y, gridWidth);

    if (rows.empty() && !emptyText.empty()) {
        float areaY = y + kRulerHeight;
        float areaHeight = height - kRulerHeight;
        nvgFontSize(vg, 22);
        nvgFillColor(vg, style::text());
        nvgTextAlign(vg, NVG_ALIGN_CENTER | NVG_ALIGN_TOP);
        nvgTextLineHeight(vg, 1.4f);
        float bounds[4];
        nvgTextBoxBounds(vg, x, 0, width, emptyText.c_str(), nullptr, bounds);
        float textHeight = bounds[3] - bounds[1];
        nvgTextBox(vg, x, areaY + (areaHeight - textHeight) / 2, width, emptyText.c_str(), nullptr);
        nvgTextLineHeight(vg, 1.0f);
        return;
    }

    float rowY = y + kRulerHeight;
    for (size_t i = topRow; i < rows.size(); i++) {
        if (rowY + sizes.row_height > y + height) {
            break;
        }
        drawRow(vg, i, gridX, rowY, gridWidth);
        rowY += sizes.row_height + sizes.row_gap;
    }
    drawPendingFocus(vg);
    if (sideTab && rowY > y + kRulerHeight) {
        drawSideTab(vg, x, y + kRulerHeight, rowY - sizes.row_gap - (y + kRulerHeight));
    }
}

void GuideGrid::drawRuler(NVGcontext* vg, float x, float y, float width)
{
    const auto& sizes = style::guideSizes();
    float programX = x + sizes.channel_width + sizes.cell_gap;
    float programWidth = width - sizes.channel_width - sizes.cell_gap;
    float scale = programWidth / kVisibleSeconds;

    nvgFontSize(vg, sizes.time_size);
    nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);
    if (style::layout().filter == twinlead::theme::FilterPosition::Side) {
        // The filter name is in the side tab. The corner shows the date of the time line.
        nvgFillColor(vg, style::text());
        style::drawFittedText(vg, x + 4, y + kRulerHeight / 2 - 4, sizes.channel_width - 8,
                              style::shortDate(windowStart));
    } else if (!cornerText.empty()) {
        nvgFillColor(vg, cornerHighlight ? style::text() : style::secondaryText());
        style::drawFittedText(vg, x + 4, y + kRulerHeight / 2 - 4, sizes.channel_width - 8, cornerText);
    }
    nvgFillColor(vg, style::palette().timeText);
    for (int64_t t = windowStart; t < windowStart + kVisibleSeconds; t += kStepSeconds) {
        float labelX = programX + (t - windowStart) * scale;
        nvgText(vg, labelX + 4, y + kRulerHeight / 2 - 4, style::clockTime(t).c_str(), nullptr);
    }

    int64_t t = now();
    if (t >= windowStart && t < windowStart + kVisibleSeconds) {
        float nowX = programX + (t - windowStart) * scale;
        nvgBeginPath(vg);
        nvgCircle(vg, nowX, y + kRulerHeight - 6, 3);
        nvgFillColor(vg, style::progress());
        nvgFill(vg);
    }
}

void GuideGrid::drawSideTab(NVGcontext* vg, float x, float y, float height)
{
    drawCell(vg, x, y, kSideTabWidth, height, style::channelCell());
    NVGcolor color = cornerHighlight ? style::text() : style::palette().channelNumberText;
    drawChevron(vg, x + kSideTabWidth / 2, y + 22, false, color);

    // The filter name reads from the top to the bottom, in capital letters.
    std::string label = cornerText;
    for (auto& c : label) {
        if (c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A');
    }
    nvgSave(vg);
    nvgTranslate(vg, x + kSideTabWidth / 2, y + 44);
    nvgRotate(vg, NVG_PI / 2);
    nvgFontSize(vg, 20);
    nvgFillColor(vg, color);
    nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);
    style::drawFittedText(vg, 0, 0, height - 56, label);
    nvgRestore(vg);
}

void GuideGrid::drawAiring(NVGcontext* vg, const twinlead::Airing& airing, float left, float y, float cellWidth,
                           float programX, float scale, bool focused, float grow)
{
    const auto& sizes = style::guideSizes();
    const float rowHeight = sizes.row_height;
    int64_t windowEnd = windowStart + kVisibleSeconds;
    int64_t t = now();

    bool onNow = airing.is_on_at(t);
    if (focused) {
        drawFocusedCell(vg, left - grow, y - grow, cellWidth + grow * 2, rowHeight + grow * 2,
                        style::programFocused());
    } else {
        drawCell(vg, left, y, cellWidth, rowHeight, onNow ? style::programNow() : style::programLater());
    }

    if (onNow && airing.duration > 0 && style::layout().progress_bars) {
        // A line at the bottom shows how much of the airing has passed.
        float nowX = programX + (t - windowStart) * scale;
        nvgBeginPath(vg);
        nvgRect(vg, left, y + rowHeight - 3, std::min(nowX, left + cellWidth) - left, 3);
        nvgFillColor(vg, style::progress());
        nvgFill(vg);
    }

    NVGcolor titleColor = focused ? style::textOnFocused() : onNow ? style::text() : style::palette().textLater;
    // Arrows show that the airing starts before or ends after the time on the screen.
    float inner = left;
    float textRight = left + cellWidth - 8;
    if (style::layout().edge_arrows && cellWidth > 60) {
        NVGcolor arrowColor = nvgTransRGBAf(titleColor, 0.8f);
        if (airing.time < windowStart) {
            drawChevron(vg, left + 14, y + rowHeight / 2, false, arrowColor);
            inner += 18;
        }
        if (airing.ends_at() > windowEnd) {
            drawChevron(vg, left + cellWidth - 16, y + rowHeight / 2, true, arrowColor);
            textRight -= 22;
        }
    }
    float textX = inner + 12;
    auto mark = marks.find(airing.channel + "@" + std::to_string(airing.time));
    if (mark != marks.end() && cellWidth > 40) {
        nvgBeginPath(vg);
        nvgCircle(vg, inner + 18, y + rowHeight / 2, 6);
        if (mark->second) {
            nvgStrokeColor(vg, style::recording());
            nvgStrokeWidth(vg, 2);
            nvgStroke(vg);
        } else {
            nvgFillColor(vg, style::recording());
            nvgFill(vg);
        }
        textX = inner + 32;
    }

    nvgFontSize(vg, sizes.title_size);
    nvgFillColor(vg, titleColor);
    nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);
    style::drawFittedText(vg, textX, y + rowHeight / 2, textRight - textX, style::displayTitle(airing));
}

void GuideGrid::drawPendingFocus(NVGcontext* vg)
{
    if (!pendingFocus) {
        return;
    }
    PendingFocus focus = *pendingFocus;
    pendingFocus.reset();
    if (focus.row >= rows.size() || focus.airing >= rows[focus.row].airings.size()) {
        return;
    }
    // The cell grows past its neighbors, but not past the program area at the left and the right.
    constexpr float kGrow = 2;
    nvgSave(vg);
    nvgIntersectScissor(vg, focus.programX - kGrow, focus.y - kGrow, focus.programWidth + kGrow * 2,
                        style::guideSizes().row_height + kGrow * 2);
    drawAiring(vg, rows[focus.row].airings[focus.airing], focus.left, focus.y, focus.cellWidth, focus.programX,
               focus.scale, true, kGrow);
    nvgRestore(vg);
}

void GuideGrid::drawRow(NVGcontext* vg, size_t index, float x, float y, float width)
{
    const auto& row = rows[index];
    const auto& sizes = style::guideSizes();
    const float rowHeight = sizes.row_height;
    const float cellGap = sizes.cell_gap;
    bool rowFocused = index == focusRow && this->isFocused();

    // The channel cell. The logo or the name is on the left, and the number is on the right.
    bool channelFocused = rowFocused && focusColumn < 0;
    if (channelFocused) {
        drawFocusedCell(vg, x, y, sizes.channel_width, rowHeight, style::channelCellFocused());
    } else {
        drawCell(vg, x, y, sizes.channel_width, rowHeight, style::channelCell());
    }

    NVGcolor numberText = channelFocused ? style::textOnFocused() : style::palette().channelNumberText;
    NVGcolor channelText = channelFocused ? style::textOnFocused() : style::palette().channelNameText;
    if (style::layout().channel_cell == twinlead::theme::ChannelCellStyle::NumberName) {
        // The number on the left and the name on the right, without the logo.
        nvgFontSize(vg, sizes.channel_number_size);
        nvgFillColor(vg, numberText);
        nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);
        float bounds[4];
        float numberWidth = nvgTextBounds(vg, 0, 0, row.channel.number.c_str(), nullptr, bounds);
        nvgText(vg, x + 14, y + rowHeight / 2, row.channel.number.c_str(), nullptr);
        nvgFillColor(vg, channelText);
        nvgFontSize(vg, sizes.channel_number_size * 0.85f);
        nvgTextAlign(vg, NVG_ALIGN_RIGHT | NVG_ALIGN_MIDDLE);
        float nameWidth = sizes.channel_width - numberWidth - 40;
        float nameBounds[4];
        float textWidth = nvgTextBounds(vg, 0, 0, row.channel.name.c_str(), nullptr, nameBounds);
        if (textWidth <= nameWidth) {
            nvgText(vg, x + sizes.channel_width - 12, y + rowHeight / 2, row.channel.name.c_str(), nullptr);
        } else {
            // drawFittedText draws from the left, so start where the cut text ends at the right.
            nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);
            style::drawFittedText(vg, x + sizes.channel_width - 12 - nameWidth, y + rowHeight / 2, nameWidth,
                                  row.channel.name);
        }
    } else {
        float logoWidth = std::min(110.0f, sizes.channel_width - 90);
        int logo = ImageCache::instance().texture(ImageCache::sized(row.channel.image, 160, 120));
        if (logo) {
            drawImageContain(vg, logo, x + 10, y + 6, logoWidth, rowHeight - 12);
        } else {
            nvgFontSize(vg, 18);
            nvgFillColor(vg, channelText);
            nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);
            style::drawFittedText(vg, x + 12, y + rowHeight / 2, logoWidth + 2, row.channel.name);
        }
        nvgFontSize(vg, sizes.channel_number_size);
        nvgFillColor(vg, numberText);
        nvgTextAlign(vg, NVG_ALIGN_RIGHT | NVG_ALIGN_MIDDLE);
        nvgText(vg, x + sizes.channel_width - 12, y + rowHeight / 2, row.channel.number.c_str(), nullptr);
    }

    // The programs.
    float programX = x + sizes.channel_width + cellGap;
    float programWidth = width - sizes.channel_width - cellGap;
    float scale = programWidth / kVisibleSeconds;
    int64_t windowEnd = windowStart + kVisibleSeconds;

    nvgSave(vg);
    nvgIntersectScissor(vg, programX, y, programWidth, rowHeight);

    if (row.airings.empty()) {
        drawCell(vg, programX, y, programWidth, rowHeight, style::programLater());
        nvgFontSize(vg, 20);
        nvgFillColor(vg, style::secondaryText());
        nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);
        nvgText(vg, programX + 12, y + rowHeight / 2, "main/guide/no_data"_i18n.c_str(), nullptr);
    }

    for (size_t i = 0; i < row.airings.size(); i++) {
        const auto& airing = row.airings[i];
        if (airing.ends_at() <= windowStart) {
            continue;
        }
        if (airing.time >= windowEnd) {
            break;
        }
        float left = programX + (std::max(airing.time, windowStart) - windowStart) * scale;
        float right = programX + (std::min(airing.ends_at(), windowEnd) - windowStart) * scale;
        // A gap goes after each airing, except at the right edge of the screen.
        float cellWidth = right - left - (airing.ends_at() < windowEnd ? cellGap : 0);
        if (cellWidth < 2) {
            continue;
        }

        bool focused = rowFocused && (int)i == focusColumn;
        if (focused && style::layout().focus == twinlead::theme::FocusStyle::Glossy) {
            // The glossy focus is larger than the cell. Draw it after all rows, on top of them.
            pendingFocus = PendingFocus{index, i, left, y, cellWidth, programX, programWidth, scale};
            continue;
        }
        drawAiring(vg, airing, left, y, cellWidth, programX, scale, focused, 0);
    }

    nvgRestore(vg);
}

}  // namespace twinlead
