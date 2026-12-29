#include "view/guide_grid.hpp"

#include "schedule_store.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <ctime>
#include <unordered_map>

#include "app_config.hpp"
#include "ui/image_cache.hpp"
#include "ui/style.hpp"

using namespace brls::literals;

namespace twinlead {
namespace {

constexpr float kRulerHeight = 40;
// The width of the vertical filter tab, with "filter": "side".
constexpr float kSideTabWidth = 48;
// The time range on the screen in a 16:9 window. A wider window shows more, in steps of 30
// minutes.
constexpr int64_t kVisibleSeconds = 90 * 60;
constexpr float kBaseWidth = 1280;
constexpr int64_t kStepSeconds = 30 * 60;
// Ask for more of the guide when the focus comes this near to its end.
constexpr int64_t kPrefetchSeconds = 90 * 60;

int64_t now() { return (int64_t)std::time(nullptr); }

int64_t floorToStep(int64_t time) { return time - (time % kStepSeconds); }

namespace th = twinlead::theme;

// The look of a cell: a fill, or a gradient when "end" is not clear.
struct CellFill {
    NVGcolor start;
    NVGcolor end = nvgRGBA(0, 0, 0, 0);
    bool horizontal = false;  // The gradient goes from the left to the right.
    bool highlight = false;   // The cell_highlight line at the top.
    bool border = true;       // The cell_border of the theme.
};

void fillShape(NVGcontext* vg, float x, float y, float width, float height, const CellFill& fill)
{
    if (fill.end.a > 0) {
        nvgFillPaint(vg, fill.horizontal ? nvgLinearGradient(vg, x, y, x + width, y, fill.start, fill.end)
                                         : nvgLinearGradient(vg, x, y, x, y + height, fill.start, fill.end));
    } else {
        nvgFillColor(vg, fill.start);
    }
    nvgFill(vg);
}

// A line of light at the top of a cell: the color at the top, half of it at 5% of the height, and
// clear at 8%.
void drawHighlight(NVGcontext* vg, float x, float y, float width, float height)
{
    NVGcolor color = style::toNvg(style::themeColors().cell_highlight);
    if (color.a <= 0) {
        return;
    }
    NVGcolor half = nvgTransRGBAf(color, color.a / 2);
    NVGcolor clear = nvgTransRGBAf(color, 0);
    float a = height * 0.05f;
    float b = height * 0.08f;
    nvgBeginPath(vg);
    nvgRect(vg, x, y, width, a);
    nvgFillPaint(vg, nvgLinearGradient(vg, x, y, x, y + a, color, half));
    nvgFill(vg);
    nvgBeginPath(vg);
    nvgRect(vg, x, y + a, width, b - a);
    nvgFillPaint(vg, nvgLinearGradient(vg, x, y + a, x, y + b, half, clear));
    nvgFill(vg);
}

// Draws a guide cell with its fill, and its border when the theme has one.
void drawCell(NVGcontext* vg, float x, float y, float width, float height, const CellFill& fill)
{
    const auto& sizes = style::guideSizes();
    nvgBeginPath(vg);
    nvgRoundedRect(vg, x, y, width, height, sizes.corner_radius);
    fillShape(vg, x, y, width, height, fill);
    if (fill.highlight) {
        drawHighlight(vg, x, y, width, height);
    }
    NVGcolor border = style::palette().cellBorder;
    if (fill.border && sizes.border_width > 0 && border.a > 0) {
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

void drawCell(NVGcontext* vg, float x, float y, float width, float height, NVGcolor fill)
{
    drawCell(vg, x, y, width, height, CellFill{fill});
}

CellFill channelFill(bool focused)
{
    if (focused) {
        return CellFill{style::channelCellFocused()};
    }
    CellFill fill{style::channelCell(), style::toNvg(style::themeColors().channel_cell_end), true};
    fill.border = style::layout().channel_cell_border;
    return fill;
}

CellFill airingFill(bool onNow)
{
    const auto& colors = style::themeColors();
    if (onNow) {
        return CellFill{style::programNow(), style::toNvg(colors.program_now_end), false, true};
    }
    return CellFill{style::programLater(), style::toNvg(colors.program_later_end), false, true};
}

// The focus with the fill style. With a focus_rim color, the cell has a rim and an inner edge
// in place of the cell border.
void drawFilledFocus(NVGcontext* vg, float x, float y, float width, float height, NVGcolor fill, bool airing)
{
    const auto& colors = style::themeColors();
    NVGcolor rim = style::toNvg(colors.focus_rim);
    CellFill look{fill, airing ? style::toNvg(colors.program_focused_end) : nvgRGBA(0, 0, 0, 0)};
    if (rim.a <= 0) {
        drawCell(vg, x, y, width, height, look);
        return;
    }
    const auto& sizes = style::guideSizes();
    float radius = sizes.focus_radius >= 0 ? sizes.focus_radius : sizes.corner_radius;
    nvgBeginPath(vg);
    nvgRoundedRect(vg, x, y, width, height, radius);
    fillShape(vg, x, y, width, height, look);
    constexpr float kRim = 2.67f;
    constexpr float kInner = 4;
    NVGcolor inner = style::toNvg(colors.focus_inner_edge);
    if (inner.a > 0) {
        float inset = kRim + kInner / 2;
        nvgBeginPath(vg);
        nvgRoundedRect(vg, x + inset, y + inset, width - inset * 2, height - inset * 2,
                       std::max(0.0f, std::min(3.0f, radius - kRim)));
        nvgStrokeColor(vg, inner);
        nvgStrokeWidth(vg, kInner);
        nvgStroke(vg);
    }
    nvgBeginPath(vg);
    nvgRoundedRect(vg, x + kRim / 2, y + kRim / 2, width - kRim, height - kRim, std::max(0.0f, radius - kRim / 2));
    nvgStrokeColor(vg, rim);
    nvgStrokeWidth(vg, kRim);
    nvgStroke(vg);
}

// Draws the focused cell. The glossy style adds a sheen and an edge to the fill color: a light
// wash on the left part of the cell, a band at the top, and a brighter oval near the top left.
void drawFocusedCell(NVGcontext* vg, float x, float y, float width, float height, NVGcolor fill,
                     bool airing)
{
    if (style::layout().focus != twinlead::theme::FocusStyle::Glossy) {
        drawFilledFocus(vg, x, y, width, height, fill, airing);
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
    this->registerAction("main/guide/page_up"_i18n, brls::BUTTON_LT, [this](brls::View*) {
        moveRow(-visibleRows());
        return true;
    }, true, true);
    this->registerAction("main/guide/page_down"_i18n, brls::BUTTON_RT, [this](brls::View*) {
        moveRow(visibleRows());
        return true;
    }, true, true);
    this->registerAction("main/guide/details"_i18n, brls::BUTTON_A, [this](brls::View*) {
        if (onConfirm && onConfirm()) {
            return true;
        }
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

    auto* gesture = touch::add(this);
    gesture->onTap = [this](brls::Point point) { tapAt(point); };
    gesture->onDrag = [this](const touch::Drag& drag, bool ended) {
        if (drag.horizontal) {
            dragTime(drag, ended);
        } else {
            dragRows(drag, ended);
        }
    };
}

void GuideGrid::setRows(std::vector<GuideRow> newRows, bool resetFocus)
{
    bool firstLoad = rows.empty() || resetFocus;
    if (resetFocus || newRows.empty()) {
        jumpPending = false;
        cancel_pending_guide_range();
        // Move the time line back to now. It can be on a later day after a jump of 24 hours.
        cursorTime = now();
        windowStart = floorToStep(cursorTime);
    }
    if (resetFocus) {
        focusRow = topRow = 0;
    }
    rows = std::move(newRows);
    guideStart = twinlead::schedule().start();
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

void GuideGrid::focusRowAt(size_t row)
{
    if (row >= rows.size()) {
        return;
    }
    jumpPending = false;
    cancel_pending_guide_range();
    focusRow = row;
    cursorTime = now();
    windowStart = std::max(guideStart, floorToStep(cursorTime));
    focusColumn = airingIndexAt(rows[focusRow], cursorTime);
    size_t visible = (size_t)visibleRows();
    if (focusRow < topRow || focusRow >= topRow + visible) {
        topRow = focusRow;
    }
    // Do not leave empty space below the last row.
    topRow = std::min(topRow, rows.size() > visible ? rows.size() - visible : 0);
    focusChanged();
}

void GuideGrid::moveToRow(size_t row)
{
    if (row < rows.size() && row != focusRow) {
        moveRow((int)row - (int)focusRow);
    }
}

void GuideGrid::scheduleChanged()
{
    guideStart = twinlead::schedule().start();
    windowStart = std::max(windowStart, guideStart);
    cursorTime = std::max(cursorTime, guideStart);
    if (rows.empty()) {
        return;
    }
    // New airings before the focused airing, or removed old airings, move it in the list. Find it
    // again by its time.
    if (focusAiringTime >= 0) {
        const auto& airings = rows[focusRow].airings();
        focusColumn = -1;
        for (size_t i = 0; i < airings.size(); i++) {
            if (airings[i].time == focusAiringTime) {
                focusColumn = (int)i;
                break;
            }
        }
        if (focusColumn < 0) {
            // The airing ended long ago. Focus the airing at the time of the cursor.
            focusColumn = airingIndexAt(rows[focusRow], cursorTime);
            focusChanged();
        }
    }
    if (jumpPending && isLoaded(cursorTime)) {
        jumpPending = false;
        focusCursorTime();
        focusChanged();
    }
}

void GuideGrid::jumpTo(int64_t time)
{
    cancel_pending_guide_range();
    cursorTime = std::max(time, guideStart);
    windowStart = std::max(guideStart, floorToStep(cursorTime));
    jumpPending = !isLoaded(cursorTime);
    focusCursorTime();
    checkNeedMore(windowStart, windowStart + visibleSeconds);
    focusChanged();
}

void GuideGrid::focusCursorTime()
{
    if (rows.empty()) {
        return;
    }
    focusColumn = isLoaded(cursorTime) ? airingIndexAt(rows[focusRow], cursorTime) : -1;
    // A channel with no airing at the time keeps the focus on the channel cell.
    if (focusColumn >= 0) {
        const auto& airing = rows[focusRow].airings()[focusColumn];
        if (airing.ends_at() <= windowStart || airing.time >= windowStart + visibleSeconds) {
            focusColumn = -1;
        }
    }
}

int64_t GuideGrid::firstUnloaded(int64_t from, int64_t until) const
{
    return twinlead::schedule().first_unloaded(from, until);
}

int64_t GuideGrid::lastUnloaded(int64_t from, int64_t until) const
{
    return twinlead::schedule().last_unloaded(from, until);
}

bool GuideGrid::isLoaded(int64_t time) const { return twinlead::schedule().is_loaded(time); }

void GuideGrid::setCornerText(const std::string& text, bool highlight)
{
    cornerText = text;
    cornerHighlight = highlight;
}

void GuideGrid::setEmptyText(const std::string& text) { emptyText = text; }

const std::vector<twinlead::Airing>& GuideRow::airings() const
{
    static const std::vector<twinlead::Airing> kNone;
    return schedule ? *schedule : kNone;
}

const twinlead::Airing* GuideGrid::focusedAiring() const
{
    if (rows.empty() || focusColumn < 0) {
        return nullptr;
    }
    const auto& airings = rows[focusRow].airings();
    return focusColumn < (int)airings.size() ? &airings[focusColumn] : nullptr;
}

const twinlead::Airing* GuideGrid::airingOnNow(size_t row) const
{
    if (row >= rows.size()) {
        return nullptr;
    }
    int64_t t = now();
    for (const auto& airing : rows[row].airings()) {
        if (airing.is_on_at(t)) {
            return &airing;
        }
    }
    return nullptr;
}

int GuideGrid::airingIndexAt(const GuideRow& row, int64_t time) const
{
    const auto& airings = row.airings();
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
        if (delta < 0 && onTopEdge) {
            onTopEdge();
            return;
        }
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
    const auto& airings = rows[focusRow].airings();

    if (jumpPending) {
        // Keep the requested time. The last airing in memory can be on another day.
        if (!schedule_request_open()) checkNeedMore(windowStart, windowStart + visibleSeconds);
        return;
    }
    if (delta > 0) {
        if (focusColumn < 0) {
            focusColumn = airingIndexAt(rows[focusRow], std::max(windowStart, now()));
        } else if (int64_t gap = focusColumn + 1 < (int)airings.size()
                                     ? firstUnloaded(airings[focusColumn].ends_at(), airings[focusColumn + 1].time)
                                     : -1;
                   gap >= 0) {
            // The guide does not have the time after this airing yet, for example before a jump
            // of 24 hours. Get it, and do not jump over it.
            checkNeedMore(gap, gap);
            this->shakeHighlight(brls::FocusDirection::RIGHT);
            return;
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
        // The guide does not have the time before this airing yet, for example after a jump of 24
        // hours. Get it, and do not jump over it.
        if (int64_t gap = focusColumn > 0 ? lastUnloaded(airings[focusColumn - 1].ends_at(), airings[focusColumn].time) : -1;
            gap >= 0) {
            checkNeedMore(gap, gap);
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
    while (airing.time >= windowStart + visibleSeconds - kStepSeconds / 2) {
        windowStart += kStepSeconds;
    }
    while (airing.time < windowStart && windowStart > guideStart) {
        windowStart = std::max(guideStart, windowStart - kStepSeconds);
    }
    checkNeedMore(airing.time, airing.ends_at());
    focusChanged();
}

void GuideGrid::checkNeedMore(int64_t from, int64_t until)
{
    if (!onNeedMore) {
        return;
    }
    // The first time from "from" that the schedule does not have, and the gap around it.
    int64_t needed = firstUnloaded(std::max(from, guideStart), until + kPrefetchSeconds);
    if (needed >= 0) {
        twinlead::ScheduleGap gap = twinlead::schedule().gap_at(needed);
        onNeedMore(gap.start, needed, gap.end);
    }
}

void GuideGrid::tapAt(brls::Point point)
{
    brls::Application::giveFocus(this);
    // The filter name: in the side tab, or in the corner above the channels.
    bool sideTab = layout.gridX > layout.x;
    if ((sideTab && point.x < layout.gridX) || (point.y < layout.rowsY && point.x < layout.programX)) {
        if (onFilters) onFilters();
        return;
    }
    if (rows.empty() || point.y < layout.rowsY) {
        return;
    }
    const auto& sizes = style::guideSizes();
    size_t offset = (size_t)((point.y - layout.rowsY) / (sizes.row_height + sizes.row_gap));
    if (offset >= layout.rowCount || topRow + offset >= rows.size()) {
        return;
    }
    size_t row = topRow + offset;
    int column = -1;
    if (point.x >= layout.programX) {
        int64_t time = windowStart + (int64_t)((point.x - layout.programX) / layout.scale);
        const auto& airings = rows[row].airings();
        for (size_t i = 0; i < airings.size(); i++) {
            if (airings[i].time <= time && airings[i].ends_at() > time) {
                column = (int)i;
                break;
            }
        }
        if (column < 0) {
            return;  // A tap between the airings, or in a row without the guide data.
        }
        cursorTime = std::max(airings[column].time, guideStart);
        checkNeedMore(airings[column].time, airings[column].ends_at());
    }
    focusRow = row;
    focusColumn = column;
    focusChanged();
    // As A does: open the channel or the details of the airing.
    if (column < 0) {
        if (onChannel) onChannel(focusRow);
    } else if (onDetails) {
        onDetails(focusRow, rows[focusRow].airings()[column]);
    }
}

void GuideGrid::keepFocusVisible()
{
    size_t visible = (size_t)visibleRows();
    size_t row = std::clamp(focusRow, topRow, topRow + visible - 1);
    row = std::min(row, rows.size() - 1);
    if (row == focusRow) {
        return;
    }
    focusRow = row;
    if (focusColumn >= 0) {
        focusColumn = airingIndexAt(rows[focusRow], std::max(cursorTime, windowStart));
    }
    focusChanged();
}

void GuideGrid::dragRows(const touch::Drag& drag, bool ended)
{
    if (rows.empty()) {
        return;
    }
    // The rows follow the finger: one row for each row height.
    const auto& sizes = style::guideSizes();
    if (drag.first) {
        dragTopRow = topRow;
    }
    int visible = visibleRows();
    int lastTop = std::max(0, (int)rows.size() - visible);
    int moved = (int)std::lround(drag.dy() / (sizes.row_height + sizes.row_gap));
    size_t top = (size_t)std::clamp((int)dragTopRow - moved, 0, lastTop);
    if (top != topRow) {
        topRow = top;
        keepFocusVisible();
    }
    (void)ended;
}

void GuideGrid::dragTime(const touch::Drag& drag, bool ended)
{
    // Nothing moves during the drag. When the finger comes up, the time line moves one step of
    // 30 minutes for each step width of the drag. A drag to the left shows later times.
    if (!ended || rows.empty()) {
        return;
    }
    int steps = (int)std::lround(-drag.dx() / (kStepSeconds * layout.scale));
    if (steps == 0) {
        return;
    }
    int64_t loadedEnd = std::max(guideStart, twinlead::schedule().end());
    int64_t lastStart = std::max(guideStart, floorToStep(loadedEnd) - kStepSeconds);
    int64_t start = std::clamp(windowStart + steps * kStepSeconds, guideStart, lastStart);
    if (start == windowStart) {
        this->shakeHighlight(steps < 0 ? brls::FocusDirection::LEFT : brls::FocusDirection::RIGHT);
        return;
    }
    windowStart = start;
    cancel_pending_guide_range();
    jumpPending = !isLoaded(start);
    if (jumpPending) {
        cursorTime = start;
        focusColumn = -1;
    }
    // A focused airing that is not on the screen now gives the focus to the airing at the left edge.
    if (focusColumn >= 0) {
        const auto* airing = focusedAiring();
        if (!airing || airing->ends_at() <= windowStart || airing->time >= windowStart + visibleSeconds) {
            cursorTime = windowStart;
            focusColumn = airingIndexAt(rows[focusRow], windowStart);
        }
    }
    checkNeedMore(windowStart, windowStart + visibleSeconds);
    focusChanged();
}

void GuideGrid::focusChanged()
{
    const auto* airing = focusedAiring();
    focusAiringTime = airing ? airing->time : -1;
    if (onFocusChange) {
        onFocusChange();
    }
}

void GuideGrid::setJobs(const std::vector<twinlead::RecordingJob>& jobs)
{
    marksById.clear();
    marksByNumber.clear();
    for (const auto& job : jobs) {
        if (!job.airing) {
            continue;
        }
        const auto& keys = job.channel_ids.empty() ? job.channels : job.channel_ids;
        auto& marks = job.channel_ids.empty() ? marksByNumber : marksById;
        for (const auto& key : keys) marks[key][job.airing->time] = job.skipped;
    }
}

void GuideGrid::draw(NVGcontext* vg, float x, float y, float width, float height, brls::Style style,
                     brls::FrameContext* ctx)
{
    // Keep the width of 30 minutes approximately the same in a wide window.
    float ratio = brls::Application::contentWidth / kBaseWidth;
    int64_t steps = std::lround(kVisibleSeconds * ratio / kStepSeconds);
    visibleSeconds = std::max<int64_t>(kVisibleSeconds, steps * kStepSeconds);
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
    layout.x = x;
    layout.gridX = gridX;
    layout.rulerY = y;
    layout.rowsY = y + kRulerHeight;
    layout.programX = gridX + sizes.channel_width + sizes.cell_gap;
    layout.scale = (gridWidth - sizes.channel_width - sizes.cell_gap) / visibleSeconds;
    layout.rowCount = 0;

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
        // The tolerance keeps a row that fits, when sizes like 2.7 give a rounding error.
        if (rowY + sizes.row_height > y + height + 0.5f) {
            break;
        }
        drawRow(vg, i, gridX, rowY, gridWidth);
        rowY += sizes.row_height + sizes.row_gap;
        layout.rowCount++;
    }
    drawPendingFocus(vg);
    if (jumpPending && !rows.empty()) {
        auto message = schedule_request_open() ? "main/guide/loading"_i18n : "main/guide/jump_failed"_i18n;
        nvgFontSize(vg, 22);
        nvgFillColor(vg, style::text());
        nvgTextAlign(vg, NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE);
        nvgText(vg, (layout.programX + x + width) / 2, y + height / 2, message.c_str(), nullptr);
    }
    if (sideTab && rowY > y + kRulerHeight) {
        drawSideTab(vg, x, y + kRulerHeight, rowY - sizes.row_gap - (y + kRulerHeight));
    }
}

void GuideGrid::drawRuler(NVGcontext* vg, float x, float y, float width)
{
    const auto& sizes = style::guideSizes();
    float programX = x + sizes.channel_width + sizes.cell_gap;
    float programWidth = width - sizes.channel_width - sizes.cell_gap;
    float scale = programWidth / visibleSeconds;

    nvgFontSize(vg, sizes.time_size);
    nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);
    if (style::layout().filter == twinlead::theme::FilterPosition::Side) {
        // The filter name is in the side tab. The corner shows the date of the time line.
        nvgFillColor(vg, style::text());
        style::drawFittedText(vg, x + 4, y + kRulerHeight / 2 - 4, sizes.channel_width - 8,
                              style::shortDate(windowStart));
    } else if ((style::layout().corner_date && !cornerHighlight) ||
               style::shortDate(windowStart) != style::shortDate(now())) {
        // No filter is on, or the time line is on another day, for example after +24 Hours. The
        // corner shows the date of the time line.
        nvgFontSize(vg, 21);
        style::TextLook look{style::text()};
        look.shadow = true;
        style::drawText(vg, x + 4, y + kRulerHeight / 2 - 4, sizes.channel_width - 8, style::shortDate(windowStart),
                        look);
        nvgFontSize(vg, sizes.time_size);
    } else if (!cornerText.empty()) {
        style::TextLook look{cornerHighlight ? style::text() : style::secondaryText()};
        look.shadow = true;
        style::drawText(vg, x + 4, y + kRulerHeight / 2 - 4, sizes.channel_width - 8, cornerText, look);
    }
    nvgFillColor(vg, style::palette().timeText);
    for (int64_t t = windowStart; t < windowStart + visibleSeconds; t += kStepSeconds) {
        float labelX = programX + (t - windowStart) * scale;
        nvgText(vg, labelX + 4, y + kRulerHeight / 2 - 4, style::clockTime(t).c_str(), nullptr);
    }

    int64_t t = now();
    if (t >= windowStart && t < windowStart + visibleSeconds) {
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

void GuideGrid::drawAiring(NVGcontext* vg, const std::string& channelId, const twinlead::Airing& airing,
                    float left, float y, float cellWidth,
                           float programX, float scale, bool focused, float grow)
{
    const auto& sizes = style::guideSizes();
    const float rowHeight = sizes.row_height;
    int64_t windowEnd = windowStart + visibleSeconds;
    int64_t t = now();

    bool onNow = airing.is_on_at(t);
    if (focused) {
        drawFocusedCell(vg, left - grow, y - grow, cellWidth + grow * 2, rowHeight + grow * 2,
                        style::programFocused(), true);
    } else {
        drawCell(vg, left, y, cellWidth, rowHeight, airingFill(onNow));
    }

    const auto& layout = style::layout();
    bool startsBefore = airing.time < windowStart;
    bool endsAfter = airing.ends_at() > windowEnd;

    // Points: the end of the cell becomes an arrow, with a light area next to it.
    constexpr float kPointDepth = 25;
    constexpr float kPointInset = 5;
    bool points = layout.edge_marks == th::EdgeMarks::Points && cellWidth > 40;
    if (points) {
        NVGcolor tint = style::toNvg(style::themeColors().edge_point_tint);
        float top = y - grow;
        float h = rowHeight + grow * 2;
        auto drawPoint = [&](float edge, float direction) {
            nvgBeginPath(vg);
            nvgMoveTo(vg, edge, top);
            nvgLineTo(vg, edge + direction * (kPointInset + kPointDepth), top);
            nvgLineTo(vg, edge + direction * kPointInset, top + h / 2);
            nvgLineTo(vg, edge + direction * (kPointInset + kPointDepth), top + h);
            nvgLineTo(vg, edge, top + h);
            nvgClosePath(vg);
            nvgFillColor(vg, tint);
            nvgFill(vg);
        };
        if (tint.a > 0 && startsBefore) {
            drawPoint(left - grow, 1);
        }
        if (tint.a > 0 && endsAfter) {
            drawPoint(left + cellWidth + grow, -1);
        }
    }

    float progressLeft = points && startsBefore ? left + kPointInset + kPointDepth : left;
    if (onNow && airing.duration > 0 && layout.progress_bars) {
        // A line at the bottom shows how much of the airing has passed.
        float nowX = programX + (t - windowStart) * scale;
        float end = std::min(nowX, left + cellWidth);
        if (end > progressLeft) {
            nvgBeginPath(vg);
            nvgRect(vg, progressLeft, y + rowHeight - 3, end - progressLeft, 3);
            nvgFillColor(vg, style::progress());
            nvgFill(vg);
        }
    }

    NVGcolor titleColor = focused ? style::textOnFocused() : onNow ? style::text() : style::palette().textLater;
    // Marks show that the airing starts before or ends after the time on the screen.
    float inner = left;
    float textRight = left + cellWidth - 8;
    bool glyphAtRight = false;
    if (points) {
        if (startsBefore) {
            inner += kPointInset + kPointDepth - 1;
        }
        if (endsAfter) {
            textRight = left + cellWidth - (kPointInset + kPointDepth + 11);
        }
    } else if (layout.edge_marks == th::EdgeMarks::Glyphs && cellWidth > 60) {
        NVGcolor arrowColor = nvgTransRGBAf(titleColor, 0.8f);
        if (startsBefore) {
            drawChevron(vg, left + 14, y + rowHeight / 2, false, arrowColor);
            inner += 18;
        }
        if (endsAfter) {
            drawChevron(vg, left + cellWidth - 16, y + rowHeight / 2, true, arrowColor);
            textRight -= 22;
            glyphAtRight = true;
        }
    }
    float textX = inner + 12;
    auto lookup = [&](const Marks& marks, const std::string& key) -> std::optional<bool> {
        auto row = marks.find(key);
        if (row == marks.end()) return std::nullopt;
        auto job = row->second.find(airing.time);
        if (job == row->second.end()) return std::nullopt;
        return job->second;
    };
    auto skipped = lookup(marksById, channelId);
    if (!skipped) skipped = lookup(marksByNumber, airing.channel);
    if (skipped && cellWidth > 40) {
        nvgBeginPath(vg);
        nvgCircle(vg, inner + 18, y + rowHeight / 2, 6);
        if (*skipped) {
            nvgStrokeColor(vg, style::recording());
            nvgStrokeWidth(vg, 2);
            nvgStroke(vg);
        } else {
            nvgFillColor(vg, style::recording());
            nvgFill(vg);
        }
        textX = inner + 32;
    }

    // An "HD" badge at the right end of the cell.
    if (layout.hd_badges && cellWidth > 147 &&
        std::any_of(airing.tags.begin(), airing.tags.end(), [](const std::string& tag) { return tag.rfind("HD", 0) == 0; })) {
        const auto& colors = style::themeColors();
        nvgFontSize(vg, 15);
        nvgFontDilate(vg, 0.6f);
        float bounds[4];
        float textWidth = nvgTextBounds(vg, 0, 0, "HD", nullptr, bounds);
        float plateWidth = textWidth + 8;
        float plateHeight = 19;
        float plateRight = (points && endsAfter) ? textRight + 11 : left + cellWidth - (glyphAtRight ? 32 : 11);
        float plateX = plateRight - plateWidth;
        nvgBeginPath(vg);
        nvgRoundedRect(vg, plateX, y + (rowHeight - plateHeight) / 2, plateWidth, plateHeight, 3);
        nvgFillColor(vg, style::toNvg(colors.hd_badge));
        nvgFill(vg);
        nvgFillColor(vg, style::toNvg(colors.hd_badge_text));
        nvgTextAlign(vg, NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE);
        nvgText(vg, plateX + plateWidth / 2, y + rowHeight / 2 + 0.5f, "HD", nullptr);
        nvgFontDilate(vg, 0);
        textRight = plateX - 8;
    }

    nvgFontSize(vg, sizes.title_size);
    std::string title = style::displayTitle(airing);
    float maxWidth = textRight - textX;
    float bounds[4];
    if (layout.title_align == th::TitleAlign::Center &&
        nvgTextBounds(vg, 0, 0, title.c_str(), nullptr, bounds) <= maxWidth) {
        nvgTextAlign(vg, NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE);
        textX += maxWidth / 2;
    } else {
        nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);
    }
    style::TextLook look{titleColor};
    look.shadow = true;
    look.bold = focused || layout.strong_titles;
    look.fade = layout.fade_titles;
    style::drawText(vg, textX, y + rowHeight / 2, maxWidth, title, look);
}

void GuideGrid::drawPendingFocus(NVGcontext* vg)
{
    if (!pendingFocus) {
        return;
    }
    PendingFocus focus = *pendingFocus;
    pendingFocus.reset();
    if (focus.row >= rows.size() || focus.airing >= rows[focus.row].airings().size()) {
        return;
    }
    // The cell grows past its neighbors, but not past the program area at the left and the right.
    constexpr float kGrow = 2;
    nvgSave(vg);
    nvgIntersectScissor(vg, focus.programX - kGrow, focus.y - kGrow, focus.programWidth + kGrow * 2,
                        style::guideSizes().row_height + kGrow * 2);
    drawAiring(vg, rows[focus.row].channel.id, rows[focus.row].airings()[focus.airing], focus.left, focus.y, focus.cellWidth, focus.programX,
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
        drawFocusedCell(vg, x, y, sizes.channel_width, rowHeight, style::channelCellFocused(), false);
    } else {
        drawCell(vg, x, y, sizes.channel_width, rowHeight, channelFill(false));
    }

    NVGcolor numberText = channelFocused ? style::textOnFocused() : style::palette().channelNumberText;
    NVGcolor channelText = channelFocused ? style::textOnFocused() : style::palette().channelNameText;
    // With the "Always Show Channel Logos" setting, a theme that shows names shows the logo on the right
    // in place of the name. A channel without a logo still shows its name.
    bool names = style::layout().channel_cell == th::ChannelCellStyle::NumberName;
    int nameLogo = 0;
    if (names && twinlead::config().always_show_logos) {
        nameLogo = ImageCache::instance().texture(ImageCache::sized(row.channel.image, 160, 120));
    }
    if (nameLogo) {
        nvgFontSize(vg, sizes.channel_number_size);
        nvgFillColor(vg, numberText);
        nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);
        nvgText(vg, x + 14, y + rowHeight / 2, row.channel.number.c_str(), nullptr);
        constexpr float kLogoWidth = 76;
        drawImageContain(vg, nameLogo, x + sizes.channel_width - 12 - kLogoWidth, y + 5, kLogoWidth, rowHeight - 10);
    } else if (names && style::layout().channel_name_column) {
        // The number on the left, and the name in a column after it.
        constexpr float kPadding = 11;
        constexpr float kColumn = 69;
        nvgFontSize(vg, sizes.channel_number_size);
        nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);
        style::TextLook number{numberText, true, true};
        style::drawText(vg, x + kPadding, y + rowHeight / 2, kColumn - 4, row.channel.number, number);
        nvgFontSize(vg, 24);
        style::TextLook name{channelText, true, true};
        style::drawText(vg, x + kPadding + kColumn, y + rowHeight / 2, sizes.channel_width - kPadding * 2 - kColumn,
                        row.channel.name, name);
    } else if (names) {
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
    float scale = programWidth / visibleSeconds;
    int64_t windowEnd = windowStart + visibleSeconds;

    nvgSave(vg);
    nvgIntersectScissor(vg, programX, y, programWidth, rowHeight);

    if (row.airings().empty()) {
        drawCell(vg, programX, y, programWidth, rowHeight, style::programLater());
        nvgFontSize(vg, 20);
        nvgFillColor(vg, style::secondaryText());
        nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);
        nvgText(vg, programX + 12, y + rowHeight / 2, "main/guide/no_data"_i18n.c_str(), nullptr);
    }

    for (size_t i = 0; i < row.airings().size(); i++) {
        const auto& airing = row.airings()[i];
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
        drawAiring(vg, row.channel.id, airing, left, y, cellWidth, programX, scale, focused, 0);
    }

    nvgRestore(vg);
}

void drawFocusedRow(NVGcontext* vg, float x, float y, float width, float height)
{
    drawFocusedCell(vg, x, y, width, height, style::programFocused(), true);
}

NVGcolor focusRingColor()
{
    if (style::layout().focus != twinlead::theme::FocusStyle::Glossy) {
        return style::programFocused();
    }
    NVGcolor edge = style::palette().focusBorder;
    return edge.a > 0 ? edge : nvgRGBA(255, 255, 255, 0xDD);
}

}  // namespace twinlead
