// The list of recordings: the shows in the left column, and the episodes of the focused show in
// the right column. An "Upcoming" entry can come first. Its right column has the recording jobs.
//
// The list draws itself with NanoVG and moves its own focus. Borealis sees one focusable view.

#pragma once

#include <borealis.hpp>
#include <functional>
#include <vector>

#include "channels/models.hpp"

namespace twinlead {

struct RecordedShow {
    channels::Show show;
    std::vector<channels::Episode> episodes;  // The newest first.
    // The "Upcoming" entry has jobs and no episodes. The earliest job first.
    bool upcoming = false;
    std::vector<channels::RecordingJob> jobs;

    size_t itemCount() const { return upcoming ? jobs.size() : episodes.size(); }
    const std::string& itemId(size_t i) const { return upcoming ? jobs[i].id : episodes[i].id; }
};

class RecordingsList : public brls::View {
public:
    RecordingsList();
    static brls::View* create() { return new RecordingsList(); }

    void setShows(std::vector<RecordedShow> shows);
    const std::vector<RecordedShow>& getShows() const { return shows; }

    size_t focusedShowIndex() const { return showIndex; }
    // The focused episode, or null when the show column has the focus.
    const channels::Episode* focusedEpisode() const;
    // The focused job of the "Upcoming" entry, or null.
    const channels::RecordingJob* focusedJob() const;

    std::function<void()> onFocusChange;
    // Called to play an episode. fromStart is false to continue at the saved position.
    std::function<void(size_t show, size_t episode, bool fromStart)> onPlay;
    // Called when A is pressed on a job of the "Upcoming" entry.
    std::function<void(const channels::RecordingJob& job)> onJob;

    void draw(NVGcontext* vg, float x, float y, float width, float height, brls::Style style,
              brls::FrameContext* ctx) override;

private:
    void move(int delta);
    void setColumn(bool episodes);
    void focusChanged();
    int visibleRows();
    void drawShow(NVGcontext* vg, size_t index, float x, float y, float width);
    void drawEpisode(NVGcontext* vg, const channels::Episode& episode, bool focused, float x, float y, float width);
    void drawJob(NVGcontext* vg, const channels::RecordingJob& job, bool focused, float x, float y, float width);

    std::vector<RecordedShow> shows;
    size_t showIndex = 0;
    size_t episodeIndex = 0;
    bool episodeColumn = false;
    size_t showTop = 0;
    size_t episodeTop = 0;
};

// The fraction of the episode that was watched, from 0 to 1. 0 when there is no saved position.
double watchedFraction(const channels::Episode& episode);
// "S2 E5", "E5" or "".
std::string shortSeasonEpisode(const channels::Episode& episode);
// "Dec 4" from the recording time.
std::string recordedDate(const channels::Episode& episode);

}  // namespace twinlead
