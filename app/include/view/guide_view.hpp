// The guide screen: details of the focused program, and the guide grid. The theme puts the
// details above or below the grid.

#pragma once

#include <borealis.hpp>

#include <memory>

#include "ui/channel_number.hpp"
#include "ui/image_cache.hpp"
#include "view/guide_grid.hpp"
#include "view/preview_view.hpp"

namespace twinlead {

class GuideView : public brls::Box {
public:
    GuideView();
    ~GuideView() override;
    static brls::View* create() { return new GuideView(); }

    // The On Now tab shows the channels of the guide. These give it the same channels, filter and
    // actions.
    // The channels of the current filter, in the order of the guide.
    const std::vector<GuideRow>& shownRows();
    // The text to show in place of the channels: loading, an error, or a filter with no channels.
    // It is empty when the guide has channels.
    const std::string& messageText() const { return message; }
    // Sent when the shown channels or the message change.
    brls::VoidEvent* rowsChanged() { return &rowsChangedEvent; }
    // The name of the saved filter, for example "HD Channels".
    std::string filterName() const;
    // Opens the channel screen of a row. It can change the favorites and the collections.
    void showChannel(size_t row);
    // The Filter menu (Y): the channel filters and the channel collections of the server.
    void showFilters();
    void showScreens();
    static void askExit();
    // Plays live TV, from the channel of the row. Up and down change to the other shown channels.
    void watch(size_t row);
    void showDetails(size_t row, const twinlead::Airing& airing);
    // Finds a typed channel number in the guide: the shown channels first, then all channels.
    // The player uses it for a channel that its list does not have. Null when no channel has it.
    const GuideRow* findChannel(const std::string& typed);

    void draw(NVGcontext* vg, float x, float y, float width, float height, brls::Style style,
              brls::FrameContext* ctx) override;

private:
    // Shows the rows of allRows that the saved filter selects. With resetFocus, the focus goes to
    // the first row.
    void applyFilter(bool resetFocus);
    // Focuses the row of the channel that played last, once. A filter that hides the channel
    // keeps the focus where it is.
    void focusPlayedChannel();
    // Moves the focus to the channel of a typed number, at the same time. A channel that the
    // filter hides, or no channel, gives a message.
    void goToChannel(const std::string& typed);
    // Gets the guide on a background thread, then shows it.
    void load();
    // Gets the guide for a time that the guide does not have. The arguments are those of
    // GuideGrid::onNeedMore.
    void loadMore(int64_t gapStart, int64_t needed, int64_t gapEnd);
    // Applies a category filter again when the programs on now change its channels.
    void refreshCategory();
    // Gets the recording jobs on a background thread, then shows their marks.
    void loadJobs();
    // The job that records the airing, or null.
    const twinlead::RecordingJob* jobFor(const twinlead::Airing& airing, const std::string& channelId) const;
    void showMessage(const std::string& text);
    void updateHeader();
    // Moves the details and hides the image, as the theme tells.
    void applyLayout();

    std::string message;
    brls::VoidEvent rowsChangedEvent;
    // All channels of the guide. The grid shows the channels of the filter.
    std::vector<GuideRow> allRows;
    std::vector<twinlead::ChannelCollection> collections;
    std::vector<twinlead::RecordingJob> jobs;
    brls::VoidEvent::Subscription serverChanged;
    brls::VoidEvent::Subscription scheduleUpdated;
    brls::VoidEvent::Subscription scheduleChanged;
    brls::VoidEvent::Subscription playerClosed;
    brls::VoidEvent::Subscription serverLost;
    brls::VoidEvent::Subscription refreshRequested;
    std::unique_ptr<ChannelNumberInput> channelNumber;

    void applyClassicDetails();
    // Shows the preview in place of the image, and the Stop button, while live TV continues in the guide.
    void updatePreview();
    void watchPreview();
    float detailsTextMargin = 28;  // The margin of the text without the preview.
    brls::VoidEvent::Subscription previewChanged;

    BRLS_BIND(brls::View, header, "guide/header");
    BRLS_BIND(brls::Box, details, "guide/details");
    BRLS_BIND(RemoteImage, image, "guide/image");
    BRLS_BIND(PreviewView, preview, "guide/preview");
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
