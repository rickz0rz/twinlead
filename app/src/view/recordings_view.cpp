#include "view/recordings_view.hpp"

#include <algorithm>
#include <ctime>
#include <unordered_map>

#include "activity/player_activity.hpp"
#include "activity/program_activity.hpp"
#include "app_config.hpp"
#include "catalog_store.hpp"
#include "player/playback_session.hpp"
#include "ui/style.hpp"
#include "view/search_view.hpp"
#include "view/settings_view.hpp"

using namespace brls::literals;

namespace twinlead {
namespace {

constexpr size_t kMaxSummary = 260;

std::string shortSummary(const std::string& text)
{
    if (text.size() <= kMaxSummary) {
        return text;
    }
    size_t cut = text.rfind(' ', kMaxSummary);
    return text.substr(0, cut == std::string::npos ? kMaxSummary : cut) + "...";
}

std::vector<RecordedShow> makeShows(std::vector<twinlead::Show> shows, std::vector<twinlead::Episode> episodes)
{
    std::unordered_map<std::string, size_t> byId;
    std::vector<RecordedShow> result;
    for (auto& show : shows) {
        byId[show.id] = result.size();
        result.push_back({std::move(show), {}});
    }
    for (auto& episode : episodes) {
        if (episode.corrupted) {
            continue;
        }
        auto found = byId.find(episode.show_id);
        if (found != byId.end()) {
            result[found->second].episodes.push_back(std::move(episode));
        }
    }
    result.erase(std::remove_if(result.begin(), result.end(), [](const RecordedShow& s) { return s.episodes.empty(); }),
                 result.end());
    for (auto& show : result) {
        std::sort(show.episodes.begin(), show.episodes.end(), [](const twinlead::Episode& a, const twinlead::Episode& b) {
            return a.created_at_ms > b.created_at_ms;
        });
    }
    // The show with the newest recording comes first.
    std::stable_sort(result.begin(), result.end(), [](const RecordedShow& a, const RecordedShow& b) {
        return a.episodes.front().created_at_ms > b.episodes.front().created_at_ms;
    });
    return result;
}

// The "Continue Watching" entry: the episodes that Play continues, the newest first. Empty when
// there are none. The episodes also stay in their shows.
std::vector<RecordedShow> makeContinueWatching(const std::vector<RecordedShow>& shows)
{
    RecordedShow entry;
    for (const auto& show : shows) {
        for (const auto& episode : show.episodes) {
            if (resumesPlay(episode)) {
                entry.episodes.push_back(episode);
            }
        }
    }
    if (entry.episodes.empty()) {
        return {};
    }
    std::sort(entry.episodes.begin(), entry.episodes.end(), [](const twinlead::Episode& a, const twinlead::Episode& b) {
        return a.created_at_ms > b.created_at_ms;
    });
    entry.continueWatching = true;
    entry.show.id = "continue-watching";
    entry.show.name = "main/recordings/continue_watching"_i18n;
    // The image of the show of the newest episode.
    for (const auto& show : shows) {
        if (show.show.id == entry.episodes.front().show_id) {
            entry.show.image_url = show.show.image_url;
            break;
        }
    }
    std::vector<RecordedShow> result;
    result.push_back(std::move(entry));
    return result;
}

// The "Upcoming" entry: the jobs of airings that have not ended, the earliest first. Empty when
// there are none.
std::vector<RecordedShow> makeUpcoming(std::vector<twinlead::RecordingJob> jobs)
{
    int64_t now = (int64_t)std::time(nullptr);
    jobs.erase(std::remove_if(jobs.begin(), jobs.end(),
                              [now](const twinlead::RecordingJob& job) {
                                  return !job.airing || job.airing->ends_at() <= now;
                              }),
               jobs.end());
    if (jobs.empty()) {
        return {};
    }
    std::sort(jobs.begin(), jobs.end(), [](const twinlead::RecordingJob& a, const twinlead::RecordingJob& b) {
        return a.airing->time < b.airing->time;
    });
    RecordedShow entry;
    entry.upcoming = true;
    entry.show.id = "upcoming";
    entry.show.name = "main/recordings/upcoming"_i18n;
    entry.show.number_unwatched =
        (int)std::count_if(jobs.begin(), jobs.end(), [](const twinlead::RecordingJob& job) { return !job.skipped; });
    entry.jobs = std::move(jobs);
    std::vector<RecordedShow> result;
    result.push_back(std::move(entry));
    return result;
}

PlayItem makeItem(const std::shared_ptr<twinlead::Recordings>& recordings, const twinlead::Episode& episode,
                  const std::string& logo)
{
    PlayItem item;
    item.logo = logo;
    item.title = episode.title;
    std::string numbers = shortSeasonEpisode(episode);
    std::vector<std::string> parts;
    parts.push_back(episode.channel);
    if (!episode.episode_title.empty()) parts.push_back(episode.episode_title);
    if (!numbers.empty()) parts.push_back(numbers);
    parts.push_back(recordedDate(episode));
    for (size_t i = 0; i < parts.size(); i++) {
        if (!parts[i].empty()) item.subtitle += (item.subtitle.empty() ? "" : "      ") + parts[i];
    }
    // The player opens the stream in the format of the attempt. A server can start a conversion.
    item.open = [recordings, episode](twinlead::StreamFormat format) { return recordings->open(episode, format); };
    item.durationSeconds = episode.duration;
    item.live = false;
    if (resumesPlay(episode)) {
        item.startSeconds = episode.playback_time;
    }
    item.image = episode.image_url.empty() ? episode.thumbnail_url : ImageCache::sized(episode.image_url, 480, 270);
    item.summary = episode.summary;
    item.commercials = episode.commercial_breaks();
    if (recordings->loads_commercials()) {
        item.loadCommercials = [recordings, episode]() { return recordings->commercial_breaks(episode); };
    }
    item.fileId = episode.id;
    return item;
}

}  // namespace

RecordingsView::RecordingsView(std::string targetShow, std::string targetEpisode)
{
    this->inflateFromXMLRes("xml/views/recordings.xml");

    list->onFocusChange = [this]() { updateHeader(); };
    list->onPlay = [this](size_t show, size_t episode, bool fromStart) { play(show, episode, fromStart); };
    list->onJob = [this](const twinlead::RecordingJob& job) { showJob(job); };
    bool page = !targetShow.empty();
    if (page) {
        list->setTarget(std::move(targetShow), std::move(targetEpisode));
    }

    this->registerAction("main/recordings/refresh"_i18n, brls::BUTTON_Y, [this](brls::View*) {
        this->load();
        return true;
    });
    this->registerAction("main/guide/options"_i18n, brls::BUTTON_START, [this](brls::View*) {
        showOptions();
        return true;
    });
    // L goes to the guide tab, the tab on the left of this one. B does the same. R goes to the
    // search tab. A page from the search has no tabs: only B goes back.
    if (!page) {
        this->registerAction("main/guide/title"_i18n, brls::BUTTON_LB, [](brls::View*) {
            style::popScreen();
            return true;
        });
        this->registerAction("main/search/title"_i18n, brls::BUTTON_RB, [](brls::View*) {
            style::pushScreen(new SearchActivity());
            return true;
        });
    }
    if (style::layout().header == twinlead::theme::HeaderStyle::Tabs && !page) {
        header->setCurrent(GuideHeader::Tab::Recordings);
        header->setVisibility(brls::Visibility::VISIBLE);
    }
    if (!page) {
        addServerLostStrip(header);
    }

    serverChanged = twinlead::server_changed()->subscribe([this]() {
        channelsByNumber.clear();
        recordedShows.clear();
        upcomingShows.clear();
        recordingsLoaded = false;
        // A load for the old server is ignored. The load for the new server must not wait for it.
        catalogLoading = catalogAgain = jobsLoading = jobsAgain = false;
        list->setShows({});
        this->load();
    });
    // A change of the schedule gets only the jobs. A change of the recordings gets the recordings.
    scheduleChanged = twinlead::schedule_changed()->subscribe([this]() { this->loadJobs(); });
    recordingsChanged = twinlead::recordings_changed()->subscribe([this]() { this->load(true); });
    load();
}

RecordingsView::~RecordingsView()
{
    twinlead::server_changed()->unsubscribe(serverChanged);
    twinlead::schedule_changed()->unsubscribe(scheduleChanged);
    twinlead::recordings_changed()->unsubscribe(recordingsChanged);
}

void RecordingsView::showMessage(const std::string& text)
{
    status->setText(text);
    status->setVisibility(brls::Visibility::VISIBLE);
}

void RecordingsView::load(bool live)
{
    auto recordings = twinlead::recordings();
    if (!recordings) {
        // For example a Jellyfin server: it has no recordings in the app yet.
        showMessage(twinlead::backend() ? "main/recordings/not_supported"_i18n : "main/guide/no_server"_i18n);
        return;
    }
    // A change during a load gets one more load after it, so the last state shows.
    if (catalogLoading) {
        catalogAgain = true;
        return;
    }
    catalogLoading = true;
    // Only a Channels DVR server has the channel list.
    auto client = twinlead::client();
    if (list->getShows().empty()) {
        showMessage("main/recordings/loading"_i18n);
    }
    if (!live) {
        // The first load also gets the jobs. A live update of the recordings does not change them.
        loadJobs();
    }

    ASYNC_RETAIN
    bool needNames = channelsByNumber.empty();
    int generation = twinlead::server_generation();
    unsigned revision = catalog_revision();
    brls::async([ASYNC_TOKEN, recordings, client, needNames, live, generation, revision]() {
        std::vector<RecordedShow> shows;
        std::unordered_map<std::string, twinlead::Channel> names;
        std::shared_ptr<const twinlead::RecordingList> catalog;
        std::string error;
        try {
            catalog = std::make_shared<const twinlead::RecordingList>(recordings->list());
            shows = makeShows(catalog->shows, catalog->episodes);
            auto unfinished = makeContinueWatching(shows);
            shows.insert(shows.begin(), std::make_move_iterator(unfinished.begin()),
                         std::make_move_iterator(unfinished.end()));
        } catch (const std::exception& e) {
            error = e.what();
        }
        // The recordings work without the channel names.
        if (error.empty() && needNames && client) {
            try {
                for (const auto& channel : client->channels()) {
                    names.emplace(channel.number, channel);
                }
            } catch (const std::exception& e) {
                brls::Logger::warning("Cannot get the channels: {}", e.what());
            }
        }
        brls::sync([ASYNC_TOKEN, shows = std::move(shows), names = std::move(names), catalog, error, live,
                    generation, revision]() mutable {
            ASYNC_RELEASE
            if (generation != twinlead::server_generation()) {
                // The recordings of an old server. The load for the new server is on the way.
                return;
            }
            this->catalogLoading = false;
            if (this->catalogAgain) {
                this->catalogAgain = false;
                this->load(true);
                return;
            }
            if (!error.empty() && live && !this->recordedShows.empty()) {
                brls::Logger::warning("Cannot get the recordings: {}", error);
                return;
            }
            if (!error.empty()) {
                brls::Logger::error("Cannot get the recordings: {}", error);
                this->showMessage("main/recordings/error"_i18n + "\n" + error);
                return;
            }
            // The search uses the same list.
            if (revision == catalog_revision()) twinlead::set_recording_catalog(catalog);
            brls::Logger::info("Recordings: {} shows", shows.size());
            if (!names.empty()) {
                this->channelsByNumber = std::move(names);
            }
            this->recordedShows = std::move(shows);
            this->recordingsLoaded = true;
            this->showLists(live);
        });
    });
}

void RecordingsView::loadJobs()
{
    auto backend = twinlead::backend();
    if (!backend) {
        return;
    }
    if (jobsLoading) {
        jobsAgain = true;
        return;
    }
    jobsLoading = true;
    ASYNC_RETAIN
    int generation = twinlead::server_generation();
    brls::async([ASYNC_TOKEN, backend, generation]() {
        std::vector<RecordedShow> upcoming;
        bool ok = true;
        try {
            upcoming = makeUpcoming(backend->scheduled_recordings());
        } catch (const std::exception& e) {
            // The recordings work without the jobs.
            brls::Logger::warning("Cannot get the recording jobs: {}", e.what());
            ok = false;
        }
        brls::sync([ASYNC_TOKEN, upcoming = std::move(upcoming), ok, generation]() mutable {
            ASYNC_RELEASE
            if (generation != twinlead::server_generation()) {
                return;
            }
            this->jobsLoading = false;
            if (this->jobsAgain) {
                this->jobsAgain = false;
                this->loadJobs();
            }
            if (!ok) {
                return;
            }
            this->upcomingShows = std::move(upcoming);
            // Before the recordings come, the list waits for them.
            if (this->recordingsLoaded) {
                this->showLists(true);
            }
        });
    });
}

void RecordingsView::showLists(bool live)
{
    // Continue Watching, then Upcoming, then the shows.
    std::vector<RecordedShow> shows;
    size_t rest = 0;
    if (!recordedShows.empty() && recordedShows.front().continueWatching) {
        shows.push_back(recordedShows.front());
        rest = 1;
    }
    shows.insert(shows.end(), upcomingShows.begin(), upcomingShows.end());
    shows.insert(shows.end(), recordedShows.begin() + rest, recordedShows.end());
    if (shows.empty()) {
        // For example after a delete of the last recording: remove the old list and the details
        // of its recording.
        this->list->setShows({});
        this->image->setUrl("");
        this->title->setText("");
        this->subtitle->setText("");
        this->chips->clearViews();
        style::setOptionalText(this->summary, "");
        this->showMessage("main/recordings/empty"_i18n);
        return;
    }
    this->status->setVisibility(brls::Visibility::GONE);
    this->list->setShows(std::move(shows));

    auto stack = brls::Application::getActivitiesStack();
    if (!live && !stack.empty() && stack.back() == this->getParentActivity()) {
        brls::Application::giveFocus(this->list);
    }
}

void RecordingsView::updateHeader()
{
    const auto& shows = list->getShows();
    if (shows.empty()) {
        return;
    }
    const auto& entry = shows[list->focusedShowIndex()];
    const twinlead::Episode* episode = list->focusedEpisode();
    chips->clearViews();

    if (entry.upcoming) {
        const twinlead::RecordingJob* job = list->focusedJob();
        if (!job) {
            image->setUrl("");
            title->setText(entry.show.name);
            subtitle->setText(brls::getStr("main/recordings/upcoming_count", entry.show.number_unwatched));
            style::setOptionalText(summary, style::serverText("main/recordings/upcoming_hint"));
            return;
        }
        const twinlead::Airing& airing = *job->airing;
        image->setUrl(ImageCache::sized(airing.image, 480, 270));
        title->setText(style::displayTitle(airing));
        std::string line = airing.episode_title;
        std::string numbers = style::seasonEpisode(airing);
        if (!numbers.empty()) line += (line.empty() ? "" : "   ") + numbers;
        std::string when = style::clockTime(airing.time) + " \u2013 " + style::clockTime(airing.ends_at()) + "   " + airing.channel;
        if (!job->channel_name.empty()) when += " " + job->channel_name;
        subtitle->setText(line.empty() ? when : line + "      " + when);
        style::addChip(chips, job->skipped ? "main/program/chip_skipped"_i18n : "main/program/chip_record"_i18n,
                       style::recording(), style::textOnAccent());
        if (!airing.content_rating.empty()) {
            style::addChip(chips, airing.content_rating, style::chipRating(), style::textOnFocused());
        }
        style::setOptionalText(summary, shortSummary(airing.summary));
        return;
    }

    if (episode == nullptr) {
        image->setUrl(ImageCache::sized(entry.show.image_url, 480, 360));
        title->setText(entry.show.name);
        size_t episodes = entry.episodes.size();
        std::string line = brls::getStr(style::countKey("main/recordings/episodes", episodes), episodes);
        if (entry.show.number_unwatched > 0) {
            line += "   " + brls::getStr("main/recordings/unwatched", entry.show.number_unwatched);
        }
        subtitle->setText(line);
        for (size_t i = 0; i < entry.show.genres.size() && i < 4; i++) {
            style::addChip(chips, entry.show.genres[i], style::chip(), style::text());
        }
        style::setOptionalText(summary, shortSummary(entry.show.summary));
        return;
    }

    image->setUrl(episode->image_url.empty() ? episode->thumbnail_url
                                             : ImageCache::sized(episode->image_url, 480, 270));
    title->setText(episode->episode_title.empty() ? episode->title : episode->episode_title);
    std::string line = episode->title;
    std::string numbers = shortSeasonEpisode(*episode);
    if (!numbers.empty()) line += "   " + numbers;
    line += "   " + "main/recordings/recorded"_i18n + " " + recordedDate(*episode) + "   " + episode->channel;
    subtitle->setText(line);

    for (const auto& tag : episode->tags) {
        bool isNew = tag == "New" || tag.find("Premiere") != std::string::npos;
        style::addChip(chips, tag, isNew ? style::chipNew() : style::chip(), style::text());
    }
    if (!episode->content_rating.empty()) {
        style::addChip(chips, episode->content_rating, style::chipRating(), style::textOnFocused());
    }
    style::setOptionalText(summary, shortSummary(episode->summary));
}

void RecordingsView::play(size_t showIndex, size_t episodeIndex, bool fromStart)
{
    auto recordings = twinlead::recordings();
    const auto& shows = list->getShows();
    if (!recordings || showIndex >= shows.size()) {
        return;
    }
    const auto& episodes = shows[showIndex].episodes;
    if (episodeIndex >= episodes.size()) {
        return;
    }
    // The queue has only this recording. Up and down do not change the recording, because a
    // press by accident is too easy.
    const auto& episode = episodes[episodeIndex];
    auto known = channelsByNumber.find(episode.channel);
    PlayQueue queue;
    queue.items.push_back(makeItem(recordings, episode, known != channelsByNumber.end() ? known->second.logo_url : ""));
    if (fromStart) {
        queue.items[0].startSeconds = 0;
    }
    brls::Logger::info("Play the recording {} from {} at {:.0f} s", episode.id, shows[showIndex].show.id,
                       queue.items[0].startSeconds);
    // Show the new watch positions after the player closes. The save can end after this view
    // closes, so check that the view still exists.
    queue.onClose = [this, alive = std::weak_ptr<bool>(alive)]() {
        if (!alive.expired()) {
            this->load();
        }
    };
    brls::Application::pushActivity(new PlayerActivity(std::move(queue)), brls::TransitionAnimation::NONE);
}

void RecordingsView::showJob(const twinlead::RecordingJob& job)
{
    if (!job.airing) {
        return;
    }
    twinlead::GuideChannelInfo channel;
    channel.number = job.airing->channel;
    // Plex and Jellyfin give the channel with the job. The player opens it with the backend.
    channel.id = job.channel_id;
    channel.name = job.channel_name;
    auto known = channelsByNumber.find(channel.number);
    if (known != channelsByNumber.end()) {
        channel.name = known->second.name;
        channel.image = known->second.logo_url;
    }
    auto onWatch = [channel]() {
        auto client = twinlead::client();
        if (!client && channel.id.empty()) return;
        PlayQueue queue;
        PlayItem item;
        item.title = channel.name.empty() ? channel.number : channel.number + "  " + channel.name;
        item.channelLabel = item.title;
        item.logo = channel.image;
        // The player opens the channel with the backend, in the format of the attempt.
        item.channel = channel;
        item.live = true;
        queue.items.push_back(std::move(item));
        brls::Application::pushActivity(new PlayerActivity(std::move(queue)), brls::TransitionAnimation::NONE);
    };
    auto onJobsChanged = [this, alive = std::weak_ptr<bool>(alive)]() {
        if (!alive.expired()) {
            this->load();
        }
    };
    style::pushScreen(new ProgramActivity(channel, *job.airing, job, onWatch, onJobsChanged));
}

void RecordingsView::showOptions()
{
    const auto& shows = list->getShows();
    if (shows.empty()) {
        return;
    }
    const auto& entry = shows[list->focusedShowIndex()];
    if (entry.upcoming) {
        // Change a job in its program details.
        return;
    }
    const twinlead::Episode* episode = list->focusedEpisode();
    auto recordings = twinlead::recordings();
    bool canDelete = recordings && recordings->can_delete();

    if (!episode) {
        if (!canDelete || entry.continueWatching) {
            // The only action for a show is a delete.
            return;
        }
        // The show column has the focus: actions for the whole show.
        std::vector<std::string> watchedIds;
        for (const auto& item : entry.episodes) {
            if (item.watched) {
                watchedIds.push_back(item.id);
            }
        }
        if (watchedIds.empty()) {
            brls::Application::notify("main/recordings/no_watched"_i18n);
            return;
        }
        std::string name = entry.show.name;
        std::vector<std::string> items = {style::serverText("main/recordings/delete_watched", watchedIds.size())};
        auto* dropdown = new brls::Dropdown("main/guide/options"_i18n, items, [this, watchedIds, name](int selected) {
            if (selected != 0) return;
            std::string question = style::serverText(
                style::countKey("main/recordings/confirm_delete_watched", watchedIds.size()), watchedIds.size(), name);
            brls::sync([this, watchedIds, question]() { confirmDelete(question, watchedIds); });
        });
        brls::Application::pushActivity(new brls::Activity(dropdown));
        return;
    }

    bool watched = episode->watched;
    std::string fileId = episode->id;
    std::string name = entry.continueWatching ? episode->title : entry.show.name;
    std::string numbers = shortSeasonEpisode(*episode);
    if (!episode->episode_title.empty()) {
        name += " - " + episode->episode_title;
    } else if (!numbers.empty()) {
        name += " " + numbers;
    }
    std::vector<std::string> items = {
        watched ? "main/recordings/mark_unwatched"_i18n : "main/recordings/mark_watched"_i18n,
    };
    if (canDelete) {
        items.push_back(style::serverText("main/recordings/delete"));
    }
    auto* dropdown = new brls::Dropdown("main/guide/options"_i18n, items, [this, fileId, watched, name](int selected) {
        if (selected == 0) {
            setWatched(fileId, !watched);
        } else if (selected == 1) {
            std::string question = style::serverText("main/recordings/confirm_delete", name);
            // Open the dialog after this menu closes.
            brls::sync([this, fileId, question]() { confirmDelete(question, {fileId}); });
        }
    });
    brls::Application::pushActivity(new brls::Activity(dropdown));
}

void RecordingsView::confirmDelete(const std::string& question, std::vector<std::string> fileIds)
{
    auto* dialog = new brls::Dialog(question + "\n\n" + style::serverText("main/recordings/trash_note"));
    // Cancel is the first button, so it has the focus.
    dialog->addButton("main/recordings/cancel"_i18n, []() {});
    dialog->addButton(style::serverText("main/recordings/delete"), [this, fileIds]() { deleteRecordings(fileIds); });
    dialog->open();
}

void RecordingsView::deleteRecordings(std::vector<std::string> fileIds)
{
    auto recordings = twinlead::recordings();
    if (!recordings) {
        return;
    }
    for (const auto& id : fileIds) {
        PlaybackSession::forgetWatchUpdate(id);
    }
    int generation = twinlead::server_generation();
    ASYNC_RETAIN
    brls::async([ASYNC_TOKEN, recordings, fileIds, generation]() {
        std::string error;
        size_t deleted = 0;
        for (const auto& id : fileIds) {
            try {
                recordings->delete_recording(id);
                brls::Logger::info("Recording {}: deleted", id);
                deleted++;
            } catch (const std::exception& e) {
                error = e.what();
                brls::Logger::error("Cannot delete recording {}: {}", id, error);
            }
        }
        brls::sync([ASYNC_TOKEN, deleted, error, generation]() {
            ASYNC_RELEASE
            if (generation != twinlead::server_generation()) {
                // The words and the list belong to another server now.
                return;
            }
            if (deleted) invalidate_recording_catalog();
            if (!error.empty()) {
                brls::Application::notify("main/recordings/change_error"_i18n);
            } else {
                brls::Application::notify(style::serverText("main/recordings/deleted", deleted));
            }
            this->load();
        });
    });
}

void RecordingsView::setWatched(const std::string& fileId, bool watched)
{
    auto recordings = twinlead::recordings();
    if (!recordings) {
        return;
    }
    // A retry of a position from the player must not undo this change.
    PlaybackSession::forgetWatchUpdate(fileId);
    int generation = twinlead::server_generation();
    ASYNC_RETAIN
    brls::async([ASYNC_TOKEN, recordings, fileId, watched, generation]() {
        std::string error;
        try {
            // "Not watched" also starts the recording again from the start.
            recordings->set_watched(fileId, watched);
        } catch (const std::exception& e) {
            error = e.what();
        }
        brls::sync([ASYNC_TOKEN, fileId, watched, error, generation]() {
            ASYNC_RELEASE
            if (generation != twinlead::server_generation()) {
                return;
            }
            if (!error.empty()) {
                brls::Logger::error("Cannot change the watch state of recording {}: {}", fileId, error);
                brls::Application::notify("main/recordings/change_error"_i18n);
                return;
            }
            invalidate_recording_catalog();
            brls::Logger::info("Recording {}: {}", fileId, watched ? "watched" : "not watched");
            this->load();
        });
    });
}

brls::View* RecordingsActivity::createContentView()
{
    // L also goes back to the guide, and its hint shows. With a B hint too, the hints do not fit.
    // A page from the search has no L, so it shows the B hint.
    bool page = !targetShow.empty();
    return style::screenFrame(new RecordingsView(targetShow, targetEpisode), page);
}

}  // namespace twinlead
