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

    // The words of series recordings follow each server type: for example, "Series Pass" is
    // the name of Channels DVR. style::serverText() picks them.
    auto backend = twinlead::backend();
    std::string state;
    if (job) {
        if (job->skipped) {
            state = style::serverText("main/program/state_skipped");
        } else if (started) {
            state = "main/program/state_recording"_i18n;
        } else if (!job->rule_id.empty()) {
            state = style::serverText("main/program/state_pass");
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
        label = job->skipped ? "main/program/record"_i18n : style::serverText("main/program/skip");
    } else {
        label = started ? "main/program/stop"_i18n : "main/program/cancel"_i18n;
    }
    record->setText(label);
    // A program that has ended cannot be recorded or changed. A job of a series needs a server
    // that can skip one airing. Plex cannot.
    bool canRecord = backend && backend->can_record() && (!job || job->rule_id.empty() || backend->can_skip());
    record->setVisibility(ended || !canRecord ? brls::Visibility::GONE : brls::Visibility::VISIBLE);

    if (pass) {
        std::string passState = style::serverText(pass->new_only ? "main/program/pass_new" : "main/program/pass_all");
        if (pass->paused) passState += " " + "main/program/pass_paused"_i18n;
        recordState->setText(state.empty() ? passState : state + "\n" + passState);
        recordState->setVisibility(brls::Visibility::VISIBLE);
    }
    passButton->setText(!passLoaded || busy ? "main/program/wait"_i18n
                        : pass          ? style::serverText("main/program/remove_pass")
                                        : style::serverText("main/program/add_pass"));
    // A series recording needs a program of a series. A program that has ended can still
    // show the button: the series continues.
    bool series = backend && backend->can_record_series(airing);
    passButton->setVisibility(series ? brls::Visibility::VISIBLE : brls::Visibility::GONE);
}

void ProgramView::loadPass()
{
    auto backend = twinlead::backend();
    if (!backend || !backend->can_record_series(airing)) {
        return;
    }
    twinlead::Airing value = airing;
    int generation = twinlead::server_generation();
    ASYNC_RETAIN
    brls::async([ASYNC_TOKEN, backend, value, generation]() {
        std::optional<twinlead::RecordingRule> found;
        std::string error;
        try {
            found = backend->series_recording(value);
        } catch (const std::exception& e) {
            error = e.what();
        }
        brls::sync([ASYNC_TOKEN, found, error, generation]() {
            ASYNC_RELEASE
            if (generation != twinlead::server_generation()) {
                return;
            }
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
    auto backend = twinlead::backend();
    if (busy || !passLoaded || !backend) {
        return;
    }
    if (pass) {
        twinlead::RecordingRule rule = *pass;
        auto remove = [this, backend, rule]() {
            changePass(
                backend,
                [backend, rule]() {
                    backend->cancel_series(rule);
                    return std::optional<twinlead::RecordingRule>();
                },
                style::serverText("main/program/pass_removed"));
        };
        auto* dialog = new brls::Dialog(style::serverText("main/program/confirm_remove_pass", pass->name));
        dialog->addButton(style::serverText("main/program/keep_pass"), []() {});
        dialog->addButton(style::serverText("main/program/remove"), remove);
        dialog->open();
        return;
    }
    std::vector<std::string> items = {style::serverText("main/program/pass_new_option"),
                                      style::serverText("main/program/pass_all_option")};
    twinlead::Airing value = airing;
    twinlead::GuideChannelInfo where = channel;
    auto* dropdown = new brls::Dropdown(style::serverText("main/program/pass_options"), items,
                                        [this, backend, value, where](int selected) {
        if (selected < 0) return;
        bool newOnly = selected == 0;
        changePass(
            backend,
            [backend, value, where, newOnly]() {
                return std::optional<twinlead::RecordingRule>(backend->record_series(value, where, newOnly));
            },
            style::serverText("main/program/pass_added"));
    });
    brls::Application::pushActivity(new brls::Activity(dropdown));
}

void ProgramView::changePass(std::shared_ptr<twinlead::Backend> backend,
                             std::function<std::optional<twinlead::RecordingRule>()> change, std::string doneText)
{
    busy = true;
    updateRecordState();
    twinlead::Airing value = airing;
    ASYNC_RETAIN
    brls::async([ASYNC_TOKEN, backend, change, doneText, value, channelId = channel.id]() {
        std::optional<twinlead::RecordingRule> result;
        std::optional<twinlead::RecordingJob> newJob;
        std::string error;
        try {
            result = change();
            // Use the backend of the change. The UI thread can replace the global backend now.
            for (auto& item : backend->scheduled_recordings()) {
                if (item.records(value, channelId)) {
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
    if (!job->rule_id.empty()) {
        if (!backend->can_skip()) {
            return;
        }
        twinlead::RecordingJob current = *job;
        bool skip = !job->skipped;
        changeJob([backend, current, skip]() {
            return std::optional<twinlead::RecordingJob>(backend->set_skipped(current, skip));
        }, skip ? style::serverText("main/program/skipped") : "main/program/scheduled"_i18n);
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
