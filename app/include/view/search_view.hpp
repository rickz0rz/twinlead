// The search tab: a text box at the top, then two lists of results. "Library" has the recordings
// that match, from the recording list of the server. "Upcoming" has the airings of the guide that
// the server finds, the soonest first. It is the tab between the library and the settings. L goes
// back to the library, R goes to the settings, and B goes back to the guide.
//
// The design is the same as in the Xbox and Windows app.

#pragma once

#include <borealis.hpp>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "twinlead/backend.hpp"
#include "twinlead/models.hpp"
#include "view/guide_header.hpp"

namespace twinlead {

class SearchView : public brls::Box {
public:
    SearchView();
    ~SearchView() override;

private:
    // Opens the keyboard. The search starts when it closes.
    void askText();
    // Starts a search, unless the same text is in progress. A search request is never stopped:
    // a Plex server answers the next search only after about 10 seconds when a client stops one.
    // A newer search hides the results of an older one.
    void search(const std::string& text);
    void searchRecordings(const std::string& query, bool retry);
    // Each list shows when its source answers. The first result gets the focus. A later list does
    // not move the focus.
    void showRecordings(const std::string& text, const twinlead::RecordingList& recordings);
    void showAirings(const std::vector<twinlead::GuideSearchResult>& airings);
    // Shows the red dots of the jobs on the airings. The list and the focus do not change.
    void showJobs(const std::vector<twinlead::RecordingJob>& jobs);
    // Gives the focus to the first result when no result has it and this screen is on top.
    void focusFirstResult(brls::View* first);
    // After the last source: the "no results" or error text.
    void finishSearch();
    void showProgress();
    void clearResults();
    // The state of the search, and a second line with the error of the server, or nothing.
    void setStatus(const std::string& text, const std::string& detail = "");
    // Opens the program page of an airing: watch, record, record the series.
    void openAiring(const twinlead::GuideSearchResult& result, std::optional<twinlead::RecordingJob> job);
    // Gets the jobs again after a change on the program page, for the red dots. The results and
    // the focus stay.
    void reloadJobs();

    // Expires when the view is deleted. Callbacks that come later check it.
    std::shared_ptr<bool> alive = std::make_shared<bool>(true);
    brls::VoidEvent::Subscription serverChanged;
    std::shared_ptr<int> activeQuery;
    // The number of the newest search. The results of an older search are not shown.
    int version = 0;
    // The text of the search in progress, or empty.
    std::string running;
    std::string text;
    std::vector<twinlead::GuideSearchResult> airings;
    // For each airing: its job, when the jobs have come, and its red dot.
    std::vector<std::optional<twinlead::RecordingJob>> airingJobs;
    std::vector<brls::Label*> airingDots;
    std::vector<twinlead::RecordingJob> jobs;
    bool jobsKnown = false;
    // The state of the search in progress.
    int pendingSources = 0;
    bool libraryPending = false;
    bool guidePending = false;
    bool anyResult = false;
    std::string searchError;

    GuideHeader* header = nullptr;
    brls::DetailCell* box = nullptr;
    brls::Label* status = nullptr;
    brls::Label* statusDetail = nullptr;
    brls::ScrollingFrame* scroll = nullptr;
    brls::Box* results = nullptr;
    // The two lists in the results. Each list fills when its source answers.
    brls::Box* recordingsBox = nullptr;
    brls::Box* airingsBox = nullptr;
};

class SearchActivity : public brls::Activity {
public:
    brls::View* createContentView() override;
};

}  // namespace twinlead
