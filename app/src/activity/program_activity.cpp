#include "activity/program_activity.hpp"

#include <ctime>

#include "app_config.hpp"
#include "ui/style.hpp"

using namespace brls::literals;

namespace twinlead {
namespace {

std::string join(const std::vector<std::string>& items, const std::string& separator, size_t limit)
{
    std::string result;
    for (size_t i = 0; i < items.size() && i < limit; i++) {
        result += (i ? separator : "") + items[i];
    }
    return result;
}

}  // namespace

ProgramView::ProgramView(const twinlead::GuideChannelInfo& channel, const twinlead::Airing& airingValue,
                         std::optional<twinlead::RecordingJob> jobValue, std::function<void()> onWatchCallback,
                         std::function<void()> onJobsChangedCallback)
    : channel(channel)
    , airing(airingValue)
    , job(std::move(jobValue))
    , onWatch(std::move(onWatchCallback))
    , onJobsChanged(std::move(onJobsChangedCallback))
{
    this->inflateFromXMLRes("xml/views/program.xml");

    image->setUrl(ImageCache::sized(airing.image, 720, 405));
    title->setText(style::displayTitle(airing));

    std::string line = airing.episode_title;
    std::string numbers = style::seasonEpisode(airing);
    if (!numbers.empty()) {
        line += (line.empty() ? "" : "   ") + numbers;
    }
    subtitle->setText(line);
    subtitle->setVisibility(line.empty() ? brls::Visibility::GONE : brls::Visibility::VISIBLE);

    std::time_t start = (std::time_t)airing.time;
    std::tm local{};
    localtime_r(&start, &local);
    char day[32];
    std::strftime(day, sizeof(day), "%A, %B", &local);
    when->setText(std::string(day) + " " + std::to_string(local.tm_mday) + "   " + style::clockTime(airing.time) + " \u2013 " +
                  style::clockTime(airing.ends_at()) + "   " + channel.number + " " + channel.name);

    summary->setText(airing.summary);

    std::vector<std::string> facts;
    if (!airing.genres.empty()) {
        facts.push_back(join(airing.genres, ", ", 4));
    }
    if (!airing.original_date.empty()) {
        facts.push_back("main/program/first_aired"_i18n + " " + style::longDate(airing.original_date));
    } else if (airing.release_year) {
        facts.push_back(std::to_string(*airing.release_year));
    }
    if (!airing.content_rating.empty()) {
        facts.push_back(airing.content_rating);
    }
    if (!airing.tags.empty()) {
        facts.push_back(join(airing.tags, ", ", 8));
    }
    std::string text = join(facts, "   |   ", facts.size());
    if (!airing.cast.empty()) {
        text += (text.empty() ? "" : "\n") + "main/program/cast"_i18n + " " + join(airing.cast, ", ", 6);
    }
    details->setText(text);

    bool onNow = airing.is_on_at((int64_t)std::time(nullptr));
    watch->setText(onNow ? "main/program/watch_now"_i18n : "main/program/watch_channel"_i18n);
    watch->registerClickAction([this](brls::View*) {
        auto callback = onWatch;
        // Close the details first, so that B in the player goes back to the guide. Do it on the
        // next frame: the view must not delete itself during its own action.
        brls::sync([callback]() {
            brls::Application::popActivity(brls::TransitionAnimation::NONE, [callback]() {
                if (callback) callback();
            });
        });
        return true;
    });

    record->registerClickAction([this](brls::View*) {
        onRecordPressed();
        return true;
    });
    passButton->registerClickAction([this](brls::View*) {
        onPassPressed();
        return true;
    });
    updateRecordState();
    loadPass();
}

void ProgramView::updateRecordState()
{
    int64_t t = (int64_t)std::time(nullptr);
    bool ended = airing.ends_at() <= t;
    bool started = airing.time <= t;

    // "Series Pass" is the name of Channels DVR. The other servers get plain words.
    bool channels = twinlead::client() != nullptr;
    std::string state;
    if (job) {
        if (job->skipped) {
            state = channels ? "main/program/state_skipped"_i18n : "main/program/state_series_skipped"_i18n;
        } else if (started) {
            state = "main/program/state_recording"_i18n;
        } else if (!job->rule_id.empty()) {
            state = channels ? "main/program/state_pass"_i18n : "main/program/state_series"_i18n;
        } else {
            state = "main/program/state_scheduled"_i18n;
        }
    }
    recordState->setText(state);
    recordState->setVisibility(state.empty() ? brls::Visibility::GONE : brls::Visibility::VISIBLE);

    std::string label;
    if (busy) {
        label = "main/program/wait"_i18n;
    } else if (!job) {
        label = "main/program/record"_i18n;
    } else if (!job->rule_id.empty()) {
        // For a job of a pass, skip the airing. The web UI also does this. A delete can affect the pass.
        label = job->skipped ? "main/program/record"_i18n : "main/program/skip"_i18n;
    } else {
        label = started ? "main/program/stop"_i18n : "main/program/cancel"_i18n;
    }
    record->setText(label);
    // A program that has ended cannot be recorded or changed. On Plex and Jellyfin, the app
    // cannot change a job of a series yet.
    auto backend = twinlead::backend();
    bool canRecord = backend && backend->can_record() && (channels || !job || job->rule_id.empty());
    record->setVisibility(ended || !canRecord ? brls::Visibility::GONE : brls::Visibility::VISIBLE);

    if (pass) {
        std::string passState = pass->new_only ? "main/program/pass_new"_i18n : "main/program/pass_all"_i18n;
        if (pass->paused) passState += " " + "main/program/pass_paused"_i18n;
        recordState->setText(state.empty() ? passState : state + "\n" + passState);
        recordState->setVisibility(brls::Visibility::VISIBLE);
    }
    passButton->setText(!passLoaded || busy ? "main/program/wait"_i18n
                        : pass          ? "main/program/remove_pass"_i18n
                                        : "main/program/add_pass"_i18n);
    // A pass needs the series of the program. Only Channels DVR has passes in the app now.
    passButton->setVisibility(airing.series_id.empty() || !channels ? brls::Visibility::GONE
                                                                     : brls::Visibility::VISIBLE);
}

void ProgramView::loadPass()
{
    auto client = twinlead::client();
    if (!client || airing.series_id.empty()) {
        return;
    }
    std::string seriesId = airing.series_id;
    ASYNC_RETAIN
    brls::async([ASYNC_TOKEN, client, seriesId]() {
        std::optional<twinlead::RecordingRule> found;
        std::string error;
        try {
            for (auto& rule : client->recording_rules()) {
                if (rule.series_id == seriesId) {
                    found = std::move(rule);
                    break;
                }
            }
        } catch (const std::exception& e) {
            error = e.what();
        }
        brls::sync([ASYNC_TOKEN, found, error]() {
            ASYNC_RELEASE
            if (!error.empty()) {
                brls::Logger::warning("Cannot get the recording rules: {}", error);
                return;
            }
            this->pass = found;
            this->passLoaded = true;
            this->updateRecordState();
        });
    });
}

void ProgramView::onPassPressed()
{
    auto client = twinlead::client();
    if (busy || !passLoaded || !client) {
        return;
    }
    if (pass) {
        std::string id = pass->id;
        auto remove = [this, client, id]() {
            changePass(
                [client, id]() {
                    client->delete_rule(id);
                    return std::optional<twinlead::RecordingRule>();
                },
                "main/program/pass_removed"_i18n);
        };
        auto* dialog = new brls::Dialog(brls::getStr("main/program/confirm_remove_pass", pass->name));
        dialog->addButton("main/recordings/cancel"_i18n, []() {});
        dialog->addButton("main/program/remove"_i18n, remove);
        dialog->open();
        return;
    }
    std::vector<std::string> items = {"main/program/pass_new_option"_i18n, "main/program/pass_all_option"_i18n};
    twinlead::Airing value = airing;
    auto* dropdown = new brls::Dropdown("main/program/add_pass"_i18n, items, [this, client, value](int selected) {
        if (selected < 0) return;
        bool newOnly = selected == 0;
        changePass([client, value, newOnly]() { return std::optional<twinlead::RecordingRule>(
                                                    client->create_series_pass(value, newOnly)); },
                   "main/program/pass_added"_i18n);
    });
    brls::Application::pushActivity(new brls::Activity(dropdown));
}

void ProgramView::changePass(std::function<std::optional<twinlead::RecordingRule>()> change, std::string doneText)
{
    busy = true;
    updateRecordState();
    twinlead::Airing value = airing;
    ASYNC_RETAIN
    brls::async([ASYNC_TOKEN, change, doneText, value]() {
        std::optional<twinlead::RecordingRule> result;
        std::optional<twinlead::RecordingJob> newJob;
        std::string error;
        try {
            result = change();
            for (auto& item : twinlead::client()->recording_jobs()) {
                if (item.records(value)) {
                    newJob = std::move(item);
                    break;
                }
            }
        } catch (const std::exception& e) {
            error = e.what();
        }
        brls::sync([ASYNC_TOKEN, result, newJob, error, doneText]() {
            ASYNC_RELEASE
            this->busy = false;
            if (!error.empty()) {
                brls::Logger::error("Cannot change the pass of \"{}\": {}", this->airing.title, error);
                brls::Application::notify("main/recordings/change_error"_i18n);
            } else {
                brls::Logger::info("Pass of \"{}\": {}", this->airing.title,
                                   result ? "rule " + result->id : std::string("removed"));
                this->pass = result;
                this->job = newJob;
                brls::Application::notify(doneText);
                if (this->onJobsChanged) {
                    this->onJobsChanged();
                }
            }
            this->updateRecordState();
        });
    });
}

void ProgramView::onRecordPressed()
{
    auto backend = twinlead::backend();
    auto client = twinlead::client();
    if (busy || !backend || !backend->can_record()) {
        return;
    }
    if (!job) {
        twinlead::Airing value = airing;
        twinlead::GuideChannelInfo where = channel;
        changeJob([backend, value, where]() {
            return std::optional<twinlead::RecordingJob>(backend->record_airing(value, where));
        }, "main/program/scheduled"_i18n);
        return;
    }
    std::string id = job->id;
    if (!job->rule_id.empty()) {
        // Only Channels DVR can skip an airing of a series in the app now.
        if (!client) {
            return;
        }
        bool skip = !job->skipped;
        changeJob([client, id, skip]() { return std::optional<twinlead::RecordingJob>(client->set_job_skipped(id, skip)); },
                  skip ? "main/program/skipped"_i18n : "main/program/scheduled"_i18n);
        return;
    }
    twinlead::RecordingJob current = *job;
    auto cancel = [this, backend, current]() {
        changeJob(
            [backend, current]() {
                backend->cancel_recording(current);
                return std::optional<twinlead::RecordingJob>();
            },
            "main/program/cancelled"_i18n);
    };
    if (airing.time > (int64_t)std::time(nullptr)) {
        cancel();
        return;
    }
    // The recording has started. Ask first.
    auto* dialog = new brls::Dialog(brls::getStr("main/program/confirm_stop", style::displayTitle(airing)));
    dialog->addButton("main/recordings/cancel"_i18n, []() {});
    dialog->addButton("main/program/stop"_i18n, cancel);
    dialog->open();
}

void ProgramView::changeJob(std::function<std::optional<twinlead::RecordingJob>()> change, std::string doneText)
{
    busy = true;
    updateRecordState();
    ASYNC_RETAIN
    brls::async([ASYNC_TOKEN, change, doneText]() {
        std::optional<twinlead::RecordingJob> result;
        std::string error;
        try {
            result = change();
        } catch (const std::exception& e) {
            error = e.what();
        }
        brls::sync([ASYNC_TOKEN, result, error, doneText]() mutable {
            ASYNC_RELEASE
            this->busy = false;
            if (!error.empty()) {
                brls::Logger::error("Cannot change the recording of \"{}\": {}", this->airing.title, error);
                brls::Application::notify("main/recordings/change_error"_i18n);
            } else {
                // The response to a new job can have an empty Airing. Keep the airing of the guide.
                if (result && !result->airing) {
                    result->airing = this->airing;
                }
                this->job = result;
                brls::Logger::info("Recording of \"{}\": {}", this->airing.title,
                                   result ? (result->skipped ? "skipped" : "job " + result->id) : "cancelled");
                brls::Application::notify(doneText);
                if (this->onJobsChanged) {
                    this->onJobsChanged();
                }
            }
            this->updateRecordState();
        });
    });
}

ProgramActivity::ProgramActivity(twinlead::GuideChannelInfo channel, twinlead::Airing airing,
                                 std::optional<twinlead::RecordingJob> job, std::function<void()> onWatch,
                                 std::function<void()> onJobsChanged)
    : channel(std::move(channel))
    , airing(std::move(airing))
    , job(std::move(job))
    , onWatch(std::move(onWatch))
    , onJobsChanged(std::move(onJobsChanged))
{
}

brls::View* ProgramActivity::createContentView()
{
    return style::screenFrame(new ProgramView(channel, airing, job, onWatch, onJobsChanged));
}

}  // namespace twinlead
