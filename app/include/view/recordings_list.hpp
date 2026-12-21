// The list of recordings: the shows in the left column, and the episodes of the focused show in
// the right column. An "Upcoming" entry can come first. Its right column has the recording jobs.
//
// The list draws itself with NanoVG and moves its own focus. Borealis sees one focusable view.

#pragma once

#include <borealis.hpp>
#include <functional>
#include <optional>
#include <vector>

#include "twinlead/models.hpp"
#include "ui/touch.hpp"

namespace twinlead {

struct RecordedShow {
    twinlead::Show show;
    std::vector<twinlead::Episode> episodes;  // The newest first.
    // The "Upcoming" entry has jobs and no episodes. The earliest job first.
    bool upcoming = false;
    // The "Continue Watching" entry: the episodes of all shows that Play continues.
    bool continueWatching = false;
    std::vector<twinlead::RecordingJob> jobs;

    size_t itemCount() const { return upcoming ? jobs.size() : episodes.size(); }
    const std::string& itemId(size_t i) const { return upcoming ? jobs[i].id : episodes[i].id; }
};

class RecordingsList : public brls::View {
public:
    RecordingsList();
    static brls::View* create() { return new RecordingsList(); }

    void setShows(std::vector<RecordedShow> shows);
    // The show and the episode that get the focus at the next setShows(). An empty episode
    // focuses the show.
    void setTarget(std::string showId, std::string episodeId);
    const std::vector<RecordedShow>& getShows() const { return shows; }

    size_t focusedShowIndex() const { return showIndex; }
    // The focused episode, or null when the show column has the focus.
    const twinlead::Episode* focusedEpisode() const;
    // The focused job of the "Upcoming" entry, or null.
    const twinlead::RecordingJob* focusedJob() const;

    std::function<void()> onFocusChange;
    // Called to play an episode. fromStart is false to continue at the saved position.
    std::function<void(size_t show, size_t episode, bool fromStart)> onPlay;
    // Called when A is pressed on a job of the "Upcoming" entry.
    std::function<void(const twinlead::RecordingJob& job)> onJob;

    void draw(NVGcontext* vg, float x, float y, float width, float height, brls::Style style,
              brls::FrameContext* ctx) override;

private:
    void move(int delta);
    // Touch: a tap on a show focuses it. A tap on an episode or a job focuses it and opens it,
    // as A does. A long press opens the options, as + does. A vertical drag scrolls a column.
    struct Hit {
        bool episodes = false;
        size_t index = 0;
    };
    std::optional<Hit> hitAt(brls::Point point) const;
    void focusHit(const Hit& hit);
    void dragColumn(const touch::Drag& drag);
    void setColumn(bool episodes);
    void focusChanged();
    int visibleRows();
    void drawShow(NVGcontext* vg, size_t index, float x, float y, float width);
    // withShow adds the name of the show, for an entry with episodes of more than one show.
    void drawEpisode(NVGcontext* vg, const twinlead::Episode& episode, bool focused, float x, float y, float width,
                     bool withShow = false);
    void drawJob(NVGcontext* vg, const twinlead::RecordingJob& job, bool focused, float x, float y, float width);

    std::vector<RecordedShow> shows;
    std::string targetShow;
    std::string targetEpisode;
    size_t showIndex = 0;
    size_t episodeIndex = 0;
    bool episodeColumn = false;
    size_t showTop = 0;
    size_t episodeTop = 0;
    // The places of the last draw, for touch.
    float drawX = 0;
    float drawY = 0;
    float drawWidth = 0;
    bool dragEpisodes = false;
    size_t dragTop = 0;
};

// The fraction of the episode that was watched, from 0 to 1. 0 when there is no saved position.
double watchedFraction(const twinlead::Episode& episode);
// True when Play continues the episode from its saved position. Play starts a recording again when
// the position is less than one minute from its end.
bool resumesPlay(const twinlead::Episode& episode);
// "S2 E5", "E5" or "".
std::string shortSeasonEpisode(const twinlead::Episode& episode);
// "Dec 4" from the recording time.
std::string recordedDate(const twinlead::Episode& episode);

}  // namespace twinlead
