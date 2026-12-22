#include "view/mini_guide.hpp"

#include <algorithm>

#include "ui/keys.hpp"
#include "ui/style.hpp"

using namespace brls::literals;

namespace twinlead {

namespace {

constexpr size_t kMaxRows = 5;
constexpr float kRowHeight = 58;
constexpr float kMargin = 40;
constexpr float kPadding = 12;
constexpr float kHintHeight = 44;
// The guide closes after this time without a button.
constexpr brls::Time kIdleTimeUs = 15 * 1000 * 1000;

// The airing on at the time, and the airing after it.
std::pair<const Airing*, const Airing*> nowAndNext(const SharedAirings& airings, int64_t time)
{
    if (!airings) {
        return {nullptr, nullptr};
    }
    const Airing* now = nullptr;
    const Airing* next = nullptr;
    for (const auto& airing : *airings) {
        if (airing.is_on_at(time)) {
            now = &airing;
        } else if (airing.time > time && (!next || airing.time < next->time)) {
            next = &airing;
        }
    }
    // The next airing starts at the end of the airing on now, when the guide has no gap.
    if (now && next && next->time < now->time + now->duration) {
        next = nullptr;
    }
    return {now, next};
}

}  // namespace

void MiniGuide::open(size_t playing)
{
    open_ = true;
    selected_ = playing;
    touch();
}

void MiniGuide::move(int delta, size_t count)
{
    if (count == 0) {
        return;
    }
    int n = (int)count;
    selected_ = (size_t)((((int)selected_ + delta) % n + n) % n);
    touch();
}

void MiniGuide::touch() { hideTime_ = brls::getCPUTimeUsec() + kIdleTimeUs; }

bool MiniGuide::closeWhenIdle()
{
    if (open_ && brls::getCPUTimeUsec() >= hideTime_) {
        open_ = false;
        return true;
    }
    return false;
}

void MiniGuide::draw(NVGcontext* vg, float x, float y, float width, float height, const PlayQueue& queue,
                     size_t playing, int64_t now)
{
    rows_.clear();
    size_t count = queue.items.size();
    if (!open_ || count == 0) {
        return;
    }
    selected_ = std::min(selected_, count - 1);
    // The selected row is in the middle when the list has enough channels.
    size_t shown = std::min(kMaxRows, count);
    size_t first = count <= kMaxRows ? 0 : (selected_ + count - shown / 2) % count;

    float panelWidth = width - 2 * kMargin;
    float panelHeight = shown * kRowHeight + 2 * kPadding + kHintHeight;
    float panelX = x + kMargin;
    float panelY = y + height - kMargin / 2 - panelHeight;
    panel_ = brls::Rect(panelX, panelY, panelWidth, panelHeight);

    nvgSave(vg);
    nvgBeginPath(vg);
    nvgRoundedRect(vg, panelX, panelY, panelWidth, panelHeight, 10);
    nvgFillColor(vg, nvgRGBA(0, 0, 0, 215));
    nvgFill(vg);

    // The columns: the number, the name, the program on now and the next program.
    float numberX = panelX + 28;
    float nameX = numberX + 100;
    float nowX = nameX + 190;
    float nextX = panelX + panelWidth * 0.66f;
    float right = panelX + panelWidth - 20;
    float minuteWidth = 120;

    for (size_t r = 0; r < shown; r++) {
        size_t index = (first + r) % count;
        const auto& item = queue.items[index];
        float rowY = panelY + kPadding + r * kRowHeight;
        float middle = rowY + kRowHeight / 2;
        rows_.push_back(Row{brls::Rect(panelX, rowY, panelWidth, kRowHeight), index});

        if (index == selected_) {
            nvgBeginPath(vg);
            nvgRoundedRect(vg, panelX + 8, rowY + 3, panelWidth - 16, kRowHeight - 6, 6);
            nvgFillColor(vg, nvgRGBA(255, 255, 255, 40));
            nvgFill(vg);
            nvgStrokeColor(vg, style::progress());
            nvgStrokeWidth(vg, 2);
            nvgStroke(vg);
        }
        // A bar in front of the channel that plays.
        if (index == playing) {
            nvgBeginPath(vg);
            nvgRoundedRect(vg, panelX + 14, rowY + 14, 4, kRowHeight - 28, 2);
            nvgFillColor(vg, style::progress());
            nvgFill(vg);
        }

        nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);
        nvgFontFaceId(vg, brls::Application::getFont(brls::FONT_REGULAR));
        nvgFontSize(vg, 24);
        nvgFillColor(vg, style::osdText());
        style::drawFittedText(vg, numberX, middle, nameX - numberX - 12, item.channel.number);

        std::string name = item.channel.name.empty() ? item.channel.call_sign : item.channel.name;
        nvgFontSize(vg, 19);
        nvgFillColor(vg, nvgRGBA(255, 255, 255, 170));
        style::drawFittedText(vg, nameX, middle, nowX - nameX - 16, name);

        auto [onNow, next] = nowAndNext(item.airings, now);
        if (!onNow) {
            nvgFontSize(vg, 21);
            nvgFillColor(vg, nvgRGBA(255, 255, 255, 170));
            style::drawFittedText(vg, nowX, middle, nextX - nowX - 20, "main/guide/no_data"_i18n);
        } else {
            // The title, and the minutes that remain on the right of the column.
            int64_t left = std::max<int64_t>(0, (onNow->time + onNow->duration - now + 59) / 60);
            std::string minutes = std::to_string(left) + " " + "main/recordings/minutes_left"_i18n;
            nvgFontSize(vg, 19);
            nvgFillColor(vg, nvgRGBA(255, 255, 255, 170));
            nvgTextAlign(vg, NVG_ALIGN_RIGHT | NVG_ALIGN_MIDDLE);
            nvgText(vg, nextX - 24, middle, minutes.c_str(), nullptr);
            nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);
            nvgFontSize(vg, 22);
            nvgFillColor(vg, style::osdText());
            style::drawFittedText(vg, nowX, middle, nextX - nowX - minuteWidth - 36, style::displayTitle(*onNow));
        }
        if (next) {
            nvgFontSize(vg, 19);
            nvgFillColor(vg, nvgRGBA(255, 255, 255, 170));
            style::drawFittedText(vg, nextX, middle, right - nextX,
                                  style::clockTime(next->time) + "   " + style::displayTitle(*next));
        }
    }

    // The buttons of the guide, below the rows.
    std::string hints = keys::text("main/player/hints_mini_guide"_i18n);
    nvgFontFaceId(vg, brls::Application::getFont(brls::FONT_REGULAR));
    nvgFontSize(vg, 20);
    nvgFillColor(vg, nvgRGBA(255, 255, 255, 200));
    nvgTextAlign(vg, NVG_ALIGN_RIGHT | NVG_ALIGN_MIDDLE);
    nvgText(vg, right, panelY + panelHeight - kHintHeight / 2 - 4, hints.c_str(), nullptr);
    nvgRestore(vg);
}

std::optional<size_t> MiniGuide::itemAt(brls::Point point) const
{
    for (const auto& row : rows_) {
        brls::Rect rect = row.rect;  // pointInside() is not const.
        if (rect.pointInside(point)) {
            return row.item;
        }
    }
    return std::nullopt;
}

bool MiniGuide::contains(brls::Point point) const
{
    brls::Rect rect = panel_;
    return open_ && rect.pointInside(point);
}

}  // namespace twinlead
