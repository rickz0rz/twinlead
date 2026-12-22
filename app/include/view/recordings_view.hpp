// The recordings screen: details of the focused show or episode at the top, and the list below.

#pragma once

#include <borealis.hpp>
#include <memory>
#include <unordered_map>

#include "ui/image_cache.hpp"
#include "view/guide_header.hpp"
#include "view/recordings_list.hpp"

namespace twinlead {

class RecordingsView : public brls::Box {
public:
    // With a target show, the list focuses it after the load, and the screen is a page of its
    // own: no tabs, and B goes back to the screen below. Search uses this.
    explicit RecordingsView(std::string targetShow = "", std::string targetEpisode = "");
    ~RecordingsView() override;
    static brls::View* create() { return new RecordingsView(); }

private:
    // Gets the shows and the episodes on a background thread, then shows them.
    // live is true for a live update: the focus stays where it is, and an error keeps the list.
    void load(bool live = false);
    // Gets the scheduled recordings for the "Upcoming" entry. The recordings do not change.
    void loadJobs();
    // Shows Continue Watching, Upcoming and the shows. The focus stays on its show and episode.
    void showLists(bool live);
    void showMessage(const std::string& text);
    void updateHeader();
    void play(size_t show, size_t episode, bool fromStart);
    // Opens the program details of a job, with the buttons to cancel or skip it.
    void showJob(const twinlead::RecordingJob& job);
    // The Options menu (+): for an episode, watch state and Delete. For a show, "Delete watched
    // episodes".
    void showOptions();
    // Asks before a delete. Cancel has the focus.
    void confirmDelete(const std::string& question, std::vector<std::string> fileIds);
    // Moves the recordings to the trash of the server, then loads the list again.
    void deleteRecordings(std::vector<std::string> fileIds);
    // Sends the watch state to the server, then loads the list again.
    void setWatched(const std::string& fileId, bool watched);

    // Expires when the view is deleted. Callbacks that can come later check it.
    std::shared_ptr<bool> alive = std::make_shared<bool>(true);
    // The settings tab can change the server while this screen is open below it.
    brls::VoidEvent::Subscription serverChanged;
    brls::VoidEvent::Subscription scheduleChanged;
    brls::VoidEvent::Subscription recordingsChanged;
    // The channels by number: the names for the program details of a job, and the logos for
    // the player.
    std::unordered_map<std::string, twinlead::Channel> channelsByNumber;
    // The entries of the last loads: Continue Watching and the shows, and Upcoming.
    std::vector<RecordedShow> recordedShows;
    std::vector<RecordedShow> upcomingShows;
    bool recordingsLoaded = false;
    // One load of each kind at a time. A change during a load gets one more load after it.
    bool catalogLoading = false;
    bool catalogAgain = false;
    bool jobsLoading = false;
    bool jobsAgain = false;

    BRLS_BIND(GuideHeader, header, "recordings/header");
    BRLS_BIND(RemoteImage, image, "recordings/image");
    BRLS_BIND(brls::Label, title, "recordings/title");
    BRLS_BIND(brls::Label, subtitle, "recordings/subtitle");
    BRLS_BIND(brls::Box, chips, "recordings/chips");
    BRLS_BIND(brls::Label, summary, "recordings/summary");
    BRLS_BIND(brls::Label, status, "recordings/status");
    BRLS_BIND(RecordingsList, list, "recordings/list");
};

class RecordingsActivity : public brls::Activity {
public:
    RecordingsActivity() = default;
    RecordingsActivity(std::string targetShow, std::string targetEpisode)
        : targetShow(std::move(targetShow)), targetEpisode(std::move(targetEpisode))
    {
    }
    brls::View* createContentView() override;

private:
    std::string targetShow;
    std::string targetEpisode;
};

}  // namespace twinlead
