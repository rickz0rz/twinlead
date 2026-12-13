// The details of one program of the guide, with a button to watch its channel, a button to
// record the program or to cancel its recording, and a button to add or remove a series pass.

#pragma once

#include <borealis.hpp>
#include <functional>
#include <optional>

#include "channels/models.hpp"
#include "ui/image_cache.hpp"

namespace twinlead {

class ProgramView : public brls::Box {
public:
    ProgramView(const channels::GuideChannelInfo& channel, const channels::Airing& airing,
                std::optional<channels::RecordingJob> job, std::function<void()> onWatch,
                std::function<void()> onJobsChanged);

private:
    // Shows the recording state and the label of the record button.
    void updateRecordState();
    void onRecordPressed();
    // Sends a change of the job on a background thread. change returns the new job, or nothing
    // when the job is gone.
    void changeJob(std::function<std::optional<channels::RecordingJob>()> change, std::string doneText);
    // Gets the pass of the series on a background thread.
    void loadPass();
    void onPassPressed();
    // Sends a change of the pass on a background thread. change returns the new pass, or nothing
    // when the pass is gone. Then the view gets the job of this airing again, because the server
    // schedules or cancels the jobs of the pass.
    void changePass(std::function<std::optional<channels::RecordingRule>()> change, std::string doneText);

    channels::Airing airing;
    std::optional<channels::RecordingJob> job;
    bool busy = false;
    bool passLoaded = false;
    std::optional<channels::RecordingRule> pass;
    std::function<void()> onWatch;
    std::function<void()> onJobsChanged;

    BRLS_BIND(RemoteImage, image, "program/image");
    BRLS_BIND(brls::Label, title, "program/title");
    BRLS_BIND(brls::Label, subtitle, "program/subtitle");
    BRLS_BIND(brls::Label, when, "program/when");
    BRLS_BIND(brls::Label, summary, "program/summary");
    BRLS_BIND(brls::Label, details, "program/details");
    BRLS_BIND(brls::Label, recordState, "program/record_state");
    BRLS_BIND(brls::Button, watch, "program/watch");
    BRLS_BIND(brls::Button, record, "program/record");
    BRLS_BIND(brls::Button, passButton, "program/pass");
};

class ProgramActivity : public brls::Activity {
public:
    ProgramActivity(channels::GuideChannelInfo channel, channels::Airing airing,
                    std::optional<channels::RecordingJob> job, std::function<void()> onWatch,
                    std::function<void()> onJobsChanged);
    brls::View* createContentView() override;

private:
    channels::GuideChannelInfo channel;
    channels::Airing airing;
    std::optional<channels::RecordingJob> job;
    std::function<void()> onWatch;
    std::function<void()> onJobsChanged;
};

}  // namespace twinlead
