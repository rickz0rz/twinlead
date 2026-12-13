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
constexpr float kRowHeight = 62;
constexpr float kRowGap = 6;
constexpr float kChannelWidth = 200;
constexpr float kCellGap = 6;
constexpr float kRadius = 4;
constexpr int64_t kVisibleSeconds = 90 * 60;
constexpr int64_t kStepSeconds = 30 * 60;
// Ask for more of the guide when the focus comes this near to its end.
constexpr int64_t kPrefetchSeconds = 90 * 60;

int64_t now() { return (int64_t)std::time(nullptr); }

int64_t floorToStep(int64_t time) { return time - (time % kStepSeconds); }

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
    float area = getHeight() - kRulerHeight;
    return std::max(1, (int)(area / (kRowHeight + kRowGap)));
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
    drawRuler(vg, x, y, width);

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
        if (rowY + kRowHeight > y + height) {
            break;
        }
        drawRow(vg, i, x, rowY, width);
        rowY += kRowHeight + kRowGap;
    }
}

void GuideGrid::drawRuler(NVGcontext* vg, float x, float y, float width)
{
    float programX = x + kChannelWidth + kCellGap;
    float programWidth = width - kChannelWidth - kCellGap;
    float scale = programWidth / kVisibleSeconds;

    nvgFontSize(vg, 20);
    nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);
    if (!cornerText.empty()) {
        nvgFillColor(vg, cornerHighlight ? style::text() : style::secondaryText());
        style::drawFittedText(vg, x + 4, y + kRulerHeight / 2 - 4, kChannelWidth - 8, cornerText);
    }
    nvgFillColor(vg, style::secondaryText());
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

void GuideGrid::drawRow(NVGcontext* vg, size_t index, float x, float y, float width)
{
    const auto& row = rows[index];
    bool rowFocused = index == focusRow && this->isFocused();

    // The channel cell.
    bool channelFocused = rowFocused && focusColumn < 0;
    nvgBeginPath(vg);
    nvgRoundedRect(vg, x, y, kChannelWidth, kRowHeight, kRadius);
    nvgFillColor(vg, channelFocused ? style::channelCellFocused() : style::channelCell());
    nvgFill(vg);

    NVGcolor channelText = channelFocused ? style::textOnFocused() : style::text();
    int logo = ImageCache::instance().texture(ImageCache::sized(row.channel.image, 160, 120));
    if (logo) {
        drawImageContain(vg, logo, x + 10, y + 6, 110, kRowHeight - 12);
    } else {
        nvgFontSize(vg, 18);
        nvgFillColor(vg, channelText);
        nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);
        style::drawFittedText(vg, x + 12, y + kRowHeight / 2, 112, row.channel.name);
    }
    nvgFontSize(vg, 22);
    nvgFillColor(vg, channelText);
    nvgTextAlign(vg, NVG_ALIGN_RIGHT | NVG_ALIGN_MIDDLE);
    nvgText(vg, x + kChannelWidth - 12, y + kRowHeight / 2, row.channel.number.c_str(), nullptr);

    // The programs.
    float programX = x + kChannelWidth + kCellGap;
    float programWidth = width - kChannelWidth - kCellGap;
    float scale = programWidth / kVisibleSeconds;
    int64_t windowEnd = windowStart + kVisibleSeconds;
    int64_t t = now();

    nvgSave(vg);
    nvgIntersectScissor(vg, programX, y, programWidth, kRowHeight);

    if (row.airings.empty()) {
        nvgBeginPath(vg);
        nvgRoundedRect(vg, programX, y, programWidth, kRowHeight, kRadius);
        nvgFillColor(vg, style::programLater());
        nvgFill(vg);
        nvgFontSize(vg, 20);
        nvgFillColor(vg, style::secondaryText());
        nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);
        nvgText(vg, programX + 12, y + kRowHeight / 2, "main/guide/no_data"_i18n.c_str(), nullptr);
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
        float cellWidth = right - left - (airing.ends_at() < windowEnd ? kCellGap : 0);
        if (cellWidth < 2) {
            continue;
        }

        bool focused = rowFocused && (int)i == focusColumn;
        bool onNow = airing.is_on_at(t);
        nvgBeginPath(vg);
        nvgRoundedRect(vg, left, y, cellWidth, kRowHeight, kRadius);
        nvgFillColor(vg, focused ? style::programFocused() : onNow ? style::programNow() : style::programLater());
        nvgFill(vg);

        if (onNow && airing.duration > 0) {
            // A line at the bottom shows how much of the airing has passed.
            float nowX = programX + (t - windowStart) * scale;
            nvgBeginPath(vg);
            nvgRect(vg, left, y + kRowHeight - 3, std::min(nowX, left + cellWidth) - left, 3);
            nvgFillColor(vg, style::progress());
            nvgFill(vg);
        }

        float textX = left + 12;
        auto mark = marks.find(airing.channel + "@" + std::to_string(airing.time));
        if (mark != marks.end() && cellWidth > 40) {
            nvgBeginPath(vg);
            nvgCircle(vg, left + 18, y + kRowHeight / 2, 6);
            if (mark->second) {
                nvgStrokeColor(vg, style::recording());
                nvgStrokeWidth(vg, 2);
                nvgStroke(vg);
            } else {
                nvgFillColor(vg, style::recording());
                nvgFill(vg);
            }
            textX = left + 32;
        }

        nvgFontSize(vg, 21);
        nvgFillColor(vg, focused ? style::textOnFocused() : style::text());
        nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);
        style::drawFittedText(vg, textX, y + kRowHeight / 2, cellWidth - 8 - (textX - left),
                              style::displayTitle(airing));
    }

    nvgRestore(vg);
}

}  // namespace twinlead
