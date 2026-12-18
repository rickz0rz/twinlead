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
    // Shows the results of both lists at the same time, so that the focus moves only one time.
    void showResults(const std::string& text, const twinlead::RecordingList& recordings,
                     const std::vector<twinlead::GuideSearchResult>& airings,
                     const std::vector<twinlead::RecordingJob>& jobs, const std::string& error);
    void clearResults();
    // The state of the search, and a second line with the error of the server, or nothing.
    void setStatus(const std::string& text, const std::string& detail = "");
    // Opens the program page of an airing: watch, record, record the series.
    void openAiring(const twinlead::GuideSearchResult& result, std::optional<twinlead::RecordingJob> job);
    // Gets the jobs again after a change on the program page, for the red dots.
    void reloadJobs();

    // Expires when the view is deleted. Callbacks that come later check it.
    std::shared_ptr<bool> alive = std::make_shared<bool>(true);
    brls::VoidEvent::Subscription serverChanged;
    brls::VoidEvent::Subscription recordingsChanged;
    // The number of the newest search. The results of an older search are not shown.
    int version = 0;
    // The text of the search in progress, or empty.
    std::string running;
    std::string text;
    // The recording list of the server. The view gets it at the first search and keeps it.
    std::shared_ptr<twinlead::RecordingList> recordingList;
    std::vector<twinlead::GuideSearchResult> airings;

    GuideHeader* header = nullptr;
    brls::DetailCell* box = nullptr;
    brls::Label* status = nullptr;
    brls::Label* statusDetail = nullptr;
    brls::ScrollingFrame* scroll = nullptr;
    brls::Box* results = nullptr;
};

class SearchActivity : public brls::Activity {
public:
    brls::View* createContentView() override;
};

}  // namespace twinlead
