// The guide screen: details of the focused program, and the guide grid. The theme puts the
// details above or below the grid.

#pragma once

#include <borealis.hpp>

#include "ui/image_cache.hpp"
#include "view/guide_grid.hpp"

namespace twinlead {

class GuideView : public brls::Box {
public:
    GuideView();
    ~GuideView() override;
    static brls::View* create() { return new GuideView(); }

private:
    // The Options menu (+): get the guide again, change the server or the theme, or show the
    // About screen.
    void showOptions();
    // Opens the channel screen of a row. It can change the favorites and the collections.
    void showChannel(size_t row);
    // The Filter menu (Y): the channel filters and the channel collections of the server.
    void showFilters();
    // Shows the rows of allRows that the saved filter selects. With resetFocus, the focus goes to
    // the first row.
    void applyFilter(bool resetFocus);
    // The name of the saved filter, for example "HD Channels".
    std::string filterName() const;

    // Gets the guide on a background thread, then shows it.
    void load();
    void loadMore(int64_t from);
    // Gets the recording jobs on a background thread, then shows their marks.
    void loadJobs();
    // The job that records the airing, or null.
    const twinlead::RecordingJob* jobFor(const twinlead::Airing& airing) const;
    void showMessage(const std::string& text);
    void updateHeader();
    // Moves the details and hides the image, as the theme tells.
    void applyLayout();
    void watch(size_t row);
    void showDetails(size_t row, const twinlead::Airing& airing);

    bool loadingMore = false;
    // All channels of the guide. The grid shows the channels of the filter.
    std::vector<GuideRow> allRows;
    std::vector<twinlead::ChannelCollection> collections;
    int64_t guideStart = 0;
    int64_t loadedUntil = 0;
    std::vector<twinlead::RecordingJob> jobs;
    brls::VoidEvent::Subscription serverChanged;

    void applyClassicDetails();

    BRLS_BIND(brls::View, header, "guide/header");
    BRLS_BIND(brls::Box, details, "guide/details");
    BRLS_BIND(RemoteImage, image, "guide/image");
    BRLS_BIND(brls::Label, title, "guide/title");
    BRLS_BIND(brls::Label, subtitle, "guide/subtitle");
    BRLS_BIND(brls::Box, chips, "guide/chips");
    BRLS_BIND(brls::Label, summary, "guide/summary");
    BRLS_BIND(brls::Label, status, "guide/status");
    BRLS_BIND(GuideGrid, grid, "guide/grid");
};

// Makes the play queue for live TV: all channels of the guide, so up and down change the channel.
struct PlayQueue;
PlayQueue makeLiveQueue(const std::vector<GuideRow>& rows, size_t index);

}  // namespace twinlead
