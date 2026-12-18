// The settings tab: the settings in a column on the left, and the About text on the right. It is
// the last tab, after On Now, the guide and the library. L goes back to the library, and B goes back to
// the guide.

#pragma once

#include <borealis.hpp>
#include <string>

#include "view/guide_header.hpp"

namespace twinlead {

class SettingsView : public brls::Box {
public:
    SettingsView();
    ~SettingsView() override;

private:
    // Shows the current values in the detail text of the rows.
    void updateRows();

    brls::VoidEvent::Subscription serverChanged;
    GuideHeader* header = nullptr;
    brls::DetailCell* server = nullptr;
    brls::DetailCell* theme = nullptr;
    brls::DetailCell* channelNumbers = nullptr;
    brls::DetailCell* logos = nullptr;
    brls::DetailCell* streamFormat = nullptr;
    brls::DetailCell* skipCommercials = nullptr;
    brls::Label* aboutServer = nullptr;
    brls::Label* aboutServerType = nullptr;
    brls::Label* aboutServerUrl = nullptr;
    // The default padding and the free space of the server.
    brls::Label* aboutRecording = nullptr;
    void loadRecordingSettings();
};

class SettingsActivity : public brls::Activity {
public:
    brls::View* createContentView() override;
};

// The theme menu. A new theme makes all open screens again, because Borealis views keep the colors
// that they got when they were made. The current theme also makes them again, so a person who
// edits a theme file can see the changes without a restart.
void showThemes();

}  // namespace twinlead
