#include "view/recordings_list.hpp"

#include <algorithm>
#include <cmath>
#include <ctime>

#include "ui/image_cache.hpp"
#include "ui/style.hpp"
#include "view/guide_grid.hpp"

using namespace brls::literals;

namespace twinlead {
namespace {

constexpr float kRowHeight = 62;
constexpr float kRowGap = 6;
constexpr float kShowWidth = 420;
constexpr float kColumnGap = 16;
constexpr float kRadius = 4;
constexpr float kImageWidth = 96;

void fillRow(NVGcontext* vg, float x, float y, float width, NVGcolor color)
{
    nvgBeginPath(vg);
    nvgRoundedRect(vg, x, y, width, kRowHeight, kRadius);
    nvgFillColor(vg, color);
    nvgFill(vg);
}

// The relative luminance of a color (WCAG 2).
float luminance(NVGcolor color)
{
    auto channel = [](float c) { return c <= 0.03928f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f); };
    return 0.2126f * channel(color.r) + 0.7152f * channel(color.g) + 0.0722f * channel(color.b);
}

// The contrast ratio of two colors (WCAG 2), from 1 to 21.
float contrast(NVGcolor a, NVGcolor b)
{
    float la = luminance(a);
    float lb = luminance(b);
    return (std::max(la, lb) + 0.05f) / (std::min(la, lb) + 0.05f);
}

// True when a mark in the accent color does not show on a focused row, because the fill of the
// focused row is near the accent (the Light theme).
bool accentHidden(bool focused)
{
    return focused && contrast(style::progress(), style::programFocused()) < 1.5f;
}

// The color of a mark on a row: the badge of a show and the dot of an unwatched episode. When the
// accent does not show, the mark has the text color of the focused row.
NVGcolor markColor(bool focused)
{
    return accentHidden(focused) ? style::textOnFocused() : style::progress();
}

}  // namespace

double watchedFraction(const twinlead::Episode& episode)
{
    if (episode.watched || episode.playback_time <= 0 || episode.duration <= 0) {
        return 0;
    }
    return std::clamp(episode.playback_time / episode.duration, 0.0, 1.0);
}

bool resumesPlay(const twinlead::Episode& episode)
{
    // Do not continue a recording that is this near to its end. Start it again.
    constexpr double kResumeEndMarginSeconds = 60;
    return watchedFraction(episode) > 0 && episode.playback_time < episode.duration - kResumeEndMarginSeconds;
}

std::string shortSeasonEpisode(const twinlead::Episode& episode)
{
    std::string text;
    if (episode.season_number) {
        text = "S" + std::to_string(*episode.season_number);
    }
    if (episode.episode_number) {
        text += (text.empty() ? "E" : " E") + std::to_string(*episode.episode_number);
    }
    return text;
}

std::string recordedDate(const twinlead::Episode& episode)
{
    std::time_t time = (std::time_t)(episode.created_at_ms / 1000);
    std::tm local{};
    localtime_r(&time, &local);
    char month[16];
    std::strftime(month, sizeof(month), "%b", &local);
    return std::string(month) + " " + std::to_string(local.tm_mday);
}

RecordingsList::RecordingsList()
{
    this->setFocusable(true);
    this->setHideHighlight(true);
    this->setHideClickAnimation(true);

    this->registerAction("", brls::BUTTON_NAV_UP, [this](brls::View*) { move(-1); return true; }, true, true);
    this->registerAction("", brls::BUTTON_NAV_DOWN, [this](brls::View*) { move(1); return true; }, true, true);
    this->registerAction("", brls::BUTTON_NAV_LEFT, [this](brls::View*) {
        if (episodeColumn) {
            setColumn(false);
        } else {
            this->shakeHighlight(brls::FocusDirection::LEFT);
        }
        return true;
    }, true, true);
    this->registerAction("", brls::BUTTON_NAV_RIGHT, [this](brls::View*) {
        if (!episodeColumn && !shows.empty() && shows[showIndex].itemCount() > 0) {
            setColumn(true);
        } else {
            this->shakeHighlight(brls::FocusDirection::RIGHT);
        }
        return true;
    }, true, true);
    this->registerAction("main/guide/page_up"_i18n, brls::BUTTON_LT, [this](brls::View*) {
        move(-visibleRows());
        return true;
    }, true, true);
    this->registerAction("main/guide/page_down"_i18n, brls::BUTTON_RT, [this](brls::View*) {
        move(visibleRows());
        return true;
    }, true, true);
    this->registerAction("main/recordings/play"_i18n, brls::BUTTON_A, [this](brls::View*) {
        if (shows.empty()) {
            return true;
        }
        if (!episodeColumn) {
            setColumn(true);
        } else if (const auto* job = focusedJob()) {
            if (onJob) onJob(*job);
        } else if (onPlay && focusedEpisode()) {
            onPlay(showIndex, episodeIndex, false);
        }
        return true;
    });
    this->registerAction("main/recordings/from_start"_i18n, brls::BUTTON_X, [this](brls::View*) {
        const auto* episode = focusedEpisode();
        if (episodeColumn && onPlay && episode && resumesPlay(*episode)) {
            onPlay(showIndex, episodeIndex, true);
        }
        return true;
    });

    auto* gesture = touch::add(this);
    gesture->onTap = [this](brls::Point point) {
        auto hit = hitAt(point);
        if (!hit) {
            return;
        }
        focusHit(*hit);
        if (hit->episodes) {
            touch::press(this, brls::BUTTON_A);
        }
    };
    gesture->onLongPress = [this](brls::Point point) {
        if (auto hit = hitAt(point)) {
            focusHit(*hit);
            touch::press(this, brls::BUTTON_START);
        }
    };
    gesture->onDrag = [this](const touch::Drag& drag, bool) {
        if (!drag.horizontal) {
            dragColumn(drag);
        }
    };
}

std::optional<RecordingsList::Hit> RecordingsList::hitAt(brls::Point point) const
{
    if (shows.empty() || point.y < drawY) {
        return std::nullopt;
    }
    int row = (int)((point.y - drawY) / (kRowHeight + kRowGap));
    // const_cast: visibleRows reads only the height.
    if (row >= const_cast<RecordingsList*>(this)->visibleRows()) {
        return std::nullopt;
    }
    Hit hit;
    if (point.x >= drawX && point.x < drawX + kShowWidth) {
        hit.index = showTop + row;
        if (hit.index >= shows.size()) return std::nullopt;
    } else if (point.x >= drawX + kShowWidth + kColumnGap && point.x < drawX + drawWidth) {
        hit.episodes = true;
        hit.index = episodeTop + row;
        if (hit.index >= shows[showIndex].itemCount()) return std::nullopt;
    } else {
        return std::nullopt;
    }
    return hit;
}

void RecordingsList::focusHit(const Hit& hit)
{
    brls::Application::giveFocus(this);
    if (hit.episodes) {
        episodeIndex = hit.index;
    } else if (hit.index != showIndex) {
        showIndex = hit.index;
        episodeIndex = 0;
        episodeTop = 0;
    }
    episodeColumn = hit.episodes;
    focusChanged();
}

void RecordingsList::dragColumn(const touch::Drag& drag)
{
    if (shows.empty()) {
        return;
    }
    if (drag.first) {
        dragEpisodes = drag.start.x >= drawX + kShowWidth;
        dragTop = dragEpisodes ? episodeTop : showTop;
    }
    size_t& top = dragEpisodes ? episodeTop : showTop;
    size_t& index = dragEpisodes ? episodeIndex : showIndex;
    size_t count = dragEpisodes ? shows[showIndex].itemCount() : shows.size();
    int visible = visibleRows();
    int lastTop = std::max(0, (int)count - visible);
    int moved = (int)std::lround(drag.dy() / (kRowHeight + kRowGap));
    size_t newTop = (size_t)std::clamp((int)dragTop - moved, 0, lastTop);
    if (newTop == top) {
        return;
    }
    top = newTop;
    // The focus stays on the screen: it goes to the nearest row that shows.
    size_t row = std::clamp(index, top, top + visible - 1);
    if (row == index) {
        return;
    }
    index = row;
    if (!dragEpisodes) {
        // Another show: its episodes start at the top, and the focus goes to the show column.
        episodeIndex = 0;
        episodeTop = 0;
        episodeColumn = false;
    }
    focusChanged();
}

void RecordingsList::setShows(std::vector<RecordedShow> newShows)
{
    // Keep the focus on the same show and episode when they are still in the list.
    std::string showId, episodeId;
    if (showIndex < shows.size()) {
        showId = shows[showIndex].show.id;
        if (episodeIndex < shows[showIndex].itemCount()) {
            episodeId = shows[showIndex].itemId(episodeIndex);
        }
    }
    if (!targetShow.empty()) {
        showId = targetShow;
        episodeId = targetEpisode;
        episodeColumn = !targetEpisode.empty();
        targetShow.clear();
        targetEpisode.clear();
    }
    shows = std::move(newShows);

    size_t newShow = std::min(showIndex, shows.empty() ? 0 : shows.size() - 1);
    // When the episode is gone (for example after a delete), the focus goes to the episode that
    // is now at the same place.
    size_t newEpisode = episodeIndex;
    for (size_t i = 0; i < shows.size(); i++) {
        if (shows[i].show.id != showId) continue;
        newShow = i;
        for (size_t j = 0; j < shows[i].itemCount(); j++) {
            if (shows[i].itemId(j) == episodeId) newEpisode = j;
        }
    }
    if (newShow < shows.size()) {
        size_t count = shows[newShow].itemCount();
        newEpisode = std::min(newEpisode, count == 0 ? 0 : count - 1);
    }
    bool sameShow = newShow < shows.size() && shows[newShow].show.id == showId;
    showIndex = newShow;
    episodeIndex = sameShow ? newEpisode : 0;
    int visible = visibleRows();
    showTop = std::min(showTop, showIndex);
    if (showIndex >= showTop + visible) showTop = showIndex - visible + 1;
    episodeTop = sameShow ? std::min(episodeTop, episodeIndex) : 0;
    if (episodeIndex >= episodeTop + visible) episodeTop = episodeIndex - visible + 1;
    episodeColumn = episodeColumn && !shows.empty();
    focusChanged();
}

void RecordingsList::setTarget(std::string showId, std::string episodeId)
{
    targetShow = std::move(showId);
    targetEpisode = std::move(episodeId);
}

const twinlead::Episode* RecordingsList::focusedEpisode() const
{
    if (!episodeColumn || showIndex >= shows.size()) {
        return nullptr;
    }
    const auto& episodes = shows[showIndex].episodes;
    return episodeIndex < episodes.size() ? &episodes[episodeIndex] : nullptr;
}

const twinlead::RecordingJob* RecordingsList::focusedJob() const
{
    if (!episodeColumn || showIndex >= shows.size()) {
        return nullptr;
    }
    const auto& jobs = shows[showIndex].jobs;
    return episodeIndex < jobs.size() ? &jobs[episodeIndex] : nullptr;
}

int RecordingsList::visibleRows() { return std::max(1, (int)((getHeight() + kRowGap) / (kRowHeight + kRowGap))); }

void RecordingsList::setColumn(bool episodes)
{
    if (episodes == episodeColumn) {
        return;
    }
    episodeColumn = episodes;
    focusChanged();
}

void RecordingsList::move(int delta)
{
    if (shows.empty()) {
        return;
    }
    size_t& index = episodeColumn ? episodeIndex : showIndex;
    size_t& top = episodeColumn ? episodeTop : showTop;
    size_t count = episodeColumn ? shows[showIndex].itemCount() : shows.size();
    if (count == 0) {
        return;
    }
    int target = std::clamp((int)index + delta, 0, (int)count - 1);
    if (target == (int)index) {
        this->shakeHighlight(delta < 0 ? brls::FocusDirection::UP : brls::FocusDirection::DOWN);
        return;
    }
    index = (size_t)target;
    int visible = visibleRows();
    if (index < top) {
        top = index;
    } else if (index >= top + visible) {
        top = index - visible + 1;
    }
    if (!episodeColumn) {
        // Another show: its episodes start at the top.
        episodeIndex = 0;
        episodeTop = 0;
    }
    focusChanged();
}

void RecordingsList::focusChanged()
{
    // In "Upcoming", A opens the details of a job. X is available only on an episode that Play
    // continues from its saved position.
    bool upcoming = showIndex < shows.size() && shows[showIndex].upcoming;
    this->updateActionHint(brls::BUTTON_A, upcoming ? "main/recordings/details"_i18n : "main/recordings/play"_i18n);
    const auto* episode = focusedEpisode();
    this->setActionAvailable(brls::BUTTON_X, !upcoming && episode && resumesPlay(*episode));
    brls::Application::getGlobalHintsUpdateEvent()->fire();
    if (onFocusChange) {
        onFocusChange();
    }
}

void RecordingsList::draw(NVGcontext* vg, float x, float y, float width, float height, brls::Style style,
                          brls::FrameContext* ctx)
{
    style::AlphaScope fade(vg, getAlpha());
    if (shows.empty()) {
        return;
    }
    nvgFontFaceId(vg, brls::Application::getFont(brls::FONT_REGULAR));
    int visible = visibleRows();
    drawX = x;
    drawY = y;
    drawWidth = width;

    for (size_t i = showTop; i < shows.size() && i < showTop + visible; i++) {
        drawShow(vg, i, x, y + (i - showTop) * (kRowHeight + kRowGap), kShowWidth);
    }

    float episodeX = x + kShowWidth + kColumnGap;
    float episodeWidth = width - kShowWidth - kColumnGap;
    const auto& entry = shows[showIndex];
    for (size_t i = episodeTop; i < entry.itemCount() && i < episodeTop + visible; i++) {
        bool focused = episodeColumn && i == episodeIndex && this->isFocused();
        float rowY = y + (i - episodeTop) * (kRowHeight + kRowGap);
        if (entry.upcoming) {
            drawJob(vg, entry.jobs[i], focused, episodeX, rowY, episodeWidth);
        } else {
            drawEpisode(vg, entry.episodes[i], focused, episodeX, rowY, episodeWidth, entry.continueWatching);
        }
    }
}

void RecordingsList::drawShow(NVGcontext* vg, size_t index, float x, float y, float width)
{
    const auto& entry = shows[index];
    bool selected = index == showIndex;
    bool focused = selected && !episodeColumn && this->isFocused();
    // The selected show stays light purple while the episodes have the focus.
    if (focused) {
        drawFocusedRow(vg, x, y, width, kRowHeight);
    } else {
        fillRow(vg, x, y, width, selected ? style::channelCell() : style::programLater());
    }

    int texture = entry.upcoming ? 0 : ImageCache::instance().texture(ImageCache::sized(entry.show.image_url, 192, 144));
    if (entry.upcoming) {
        // A red record mark in place of the image.
        nvgBeginPath(vg);
        nvgRoundedRect(vg, x + 4, y + 4, kImageWidth, kRowHeight - 8, kRadius);
        nvgFillColor(vg, style::background());
        nvgFill(vg);
        nvgBeginPath(vg);
        nvgCircle(vg, x + 4 + kImageWidth / 2, y + kRowHeight / 2, 12);
        nvgFillColor(vg, style::recording());
        nvgFill(vg);
    } else if (texture) {
        drawImageCover(vg, texture, x + 4, y + 4, kImageWidth, kRowHeight - 8, kRadius);
    }

    NVGcolor textColor = focused ? style::textOnFocused() : style::text();
    float textX = x + kImageWidth + 16;
    float countWidth = 0;
    if (entry.show.number_unwatched > 0) {
        // The number of unwatched episodes, in a badge at the right.
        std::string count = std::to_string(entry.show.number_unwatched);
        nvgFontSize(vg, 17);
        float bounds[4];
        countWidth = nvgTextBounds(vg, 0, 0, count.c_str(), nullptr, bounds) + 16;
        float badgeX = x + width - 12 - countWidth;
        nvgBeginPath(vg);
        nvgRoundedRect(vg, badgeX, y + kRowHeight / 2 - 13, countWidth, 26, 13);
        nvgFillColor(vg, markColor(focused));
        nvgFill(vg);
        // A badge in the text color has its number in the color of the focused row.
        nvgFillColor(vg, accentHidden(focused) ? style::programFocused() : style::textOnAccent());
        nvgTextAlign(vg, NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE);
        nvgText(vg, badgeX + countWidth / 2, y + kRowHeight / 2, count.c_str(), nullptr);
    }

    nvgFontSize(vg, 21);
    nvgFillColor(vg, textColor);
    nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);
    style::drawFittedText(vg, textX, y + kRowHeight / 2, x + width - textX - countWidth - 24, entry.show.name);
}

void RecordingsList::drawEpisode(NVGcontext* vg, const twinlead::Episode& episode, bool focused, float x, float y,
                                 float width, bool withShow)
{
    if (focused) {
        drawFocusedRow(vg, x, y, width, kRowHeight);
    } else {
        fillRow(vg, x, y, width, style::programNow());
    }

    // A dot marks an episode that is not watched.
    float textX = x + 16;
    if (!episode.watched && episode.playback_time <= 0) {
        nvgBeginPath(vg);
        nvgCircle(vg, x + 16, y + kRowHeight / 2, 5);
        nvgFillColor(vg, focused ? markColor(true) : style::secondaryText());
        nvgFill(vg);
    }
    textX += 16;

    std::string numbers = shortSeasonEpisode(episode);
    std::string name = episode.episode_title.empty() ? episode.title : episode.episode_title;
    std::string line = numbers.empty() ? name : numbers + "   " + name;
    if (withShow && !episode.episode_title.empty()) {
        line = episode.title + "   " + line;
    }

    std::string details = recordedDate(episode);
    if (episode.duration > 0) {
        details += "   " + std::to_string((int)std::lround(episode.duration / 60)) + " " + "main/recordings/minutes"_i18n;
    }
    if (!episode.completed) {
        details += "   " + "main/recordings/recording"_i18n;
    } else if (watchedFraction(episode) > 0) {
        int left = (int)std::lround((episode.duration - episode.playback_time) / 60);
        details += "   " + std::to_string(std::max(left, 1)) + " " + "main/recordings/minutes_left"_i18n;
    }

    nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);
    nvgFontSize(vg, 20);
    nvgFillColor(vg, focused ? style::textOnFocused() : style::text());
    style::drawFittedText(vg, textX, y + 22, width - (textX - x) - 16, line);
    nvgFontSize(vg, 16);
    nvgFillColor(vg, focused ? style::secondaryTextOnFocused() : style::secondaryText());
    style::drawFittedText(vg, textX, y + 45, width - (textX - x) - 16, details);

    double fraction = watchedFraction(episode);
    if (fraction > 0) {
        nvgSave(vg);
        nvgIntersectScissor(vg, x, y, width, kRowHeight);
        nvgBeginPath(vg);
        nvgRect(vg, x, y + kRowHeight - 4, width * (float)fraction, 4);
        nvgFillColor(vg, markColor(focused));
        nvgFill(vg);
        nvgRestore(vg);
    }
}

void RecordingsList::drawJob(NVGcontext* vg, const twinlead::RecordingJob& job, bool focused, float x, float y,
                             float width)
{
    if (focused) {
        drawFocusedRow(vg, x, y, width, kRowHeight);
    } else {
        fillRow(vg, x, y, width, style::programNow());
    }
    const twinlead::Airing& airing = *job.airing;

    // A red dot for a job that records. A red ring for a skipped job.
    nvgBeginPath(vg);
    nvgCircle(vg, x + 16, y + kRowHeight / 2, 6);
    if (job.skipped) {
        nvgStrokeColor(vg, style::recording());
        nvgStrokeWidth(vg, 2);
        nvgStroke(vg);
    } else {
        nvgFillColor(vg, style::recording());
        nvgFill(vg);
    }
    float textX = x + 34;

    std::string line = style::displayTitle(airing);
    std::string numbers;
    if (airing.season_number) numbers = "S" + std::to_string(*airing.season_number);
    if (airing.episode_number) numbers += (numbers.empty() ? "E" : " E") + std::to_string(*airing.episode_number);
    if (!numbers.empty()) line += "   " + numbers;
    if (!airing.episode_title.empty()) line += "   " + airing.episode_title;

    std::time_t start = (std::time_t)airing.time;
    std::tm local{};
    localtime_r(&start, &local);
    char day[32];
    std::strftime(day, sizeof(day), "%a %b ", &local);
    std::string details = std::string(day) + std::to_string(local.tm_mday) + "   " + style::clockTime(airing.time) +
                          "   " + airing.channel + "   " +
                          std::to_string(std::max(1, airing.duration / 60)) + " " + "main/recordings/minutes"_i18n;
    int64_t now = (int64_t)std::time(nullptr);
    // A recording that will not happen, or may not, says so.
    if (job.skipped) {
        details += "   " + "main/program/chip_skipped"_i18n;
    } else if (job.failed) {
        details += "   " + "main/recordings/failed"_i18n + (job.error.empty() ? "" : ": " + job.error);
    } else if (job.conflict) {
        details += "   " + "main/recordings/conflict"_i18n;
    } else if (airing.time <= now) {
        details += "   " + "main/recordings/recording"_i18n;
    }

    nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);
    nvgFontSize(vg, 20);
    nvgFillColor(vg, focused ? style::textOnFocused() : style::text());
    style::drawFittedText(vg, textX, y + 22, width - (textX - x) - 16, line);
    nvgFontSize(vg, 16);
    nvgFillColor(vg, focused ? style::secondaryTextOnFocused() : style::secondaryText());
    style::drawFittedText(vg, textX, y + 45, width - (textX - x) - 16, details);
}

}  // namespace twinlead
