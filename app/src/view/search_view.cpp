#include "view/search_view.hpp"

#include <algorithm>
#include <map>

#include "activity/player_activity.hpp"
#include "activity/program_activity.hpp"
#include "app_config.hpp"
#include "background.hpp"
#include "catalog_store.hpp"
#include "twinlead/search.hpp"
#include "ui/style.hpp"
#include "ui/test_text.hpp"
#include "view/recordings_view.hpp"
#include "view/settings_view.hpp"

using namespace brls::literals;

namespace twinlead {
namespace {

brls::Label* addLabel(brls::Box* box, const std::string& text, float size, NVGcolor color, float marginTop)
{
    auto* label = new brls::Label();
    label->setText(text);
    label->setFontSize(size);
    label->setTextColor(color);
    label->setMarginTop(marginTop);
    box->addView(label);
    return label;
}

brls::DetailCell* addCell(brls::Box* box, const std::string& title, const std::string& detail,
                          std::function<void()> action)
{
    auto* cell = new brls::DetailCell();
    cell->setText(title);
    cell->setDetailText(detail);
    // A long title becomes shorter and ends with an ellipsis, so that the time and the channel
    // stay visible.
    cell->title->setShrink(1);
    cell->title->setSingleLine(true);
    // The Borealis cell limits the detail to 300 points, and a longer detail runs over the title.
    cell->detail->setMaxWidth(720);
    cell->detail->setShrink(0);
    cell->detail->setSingleLine(true);
    cell->detail->setMarginLeft(20);
    cell->registerAction("main/guide/details"_i18n, brls::BUTTON_A, [action](brls::View*) {
        action();
        return true;
    }, false, false, brls::SOUND_CLICK);
    box->addView(cell);
    return cell;
}

// The text of an airing: the day, the start time and the channel.
std::string airingDetail(const twinlead::GuideSearchResult& result)
{
    std::string channel = result.channel.number;
    std::string name = result.channel.name.empty() ? result.channel.call_sign : result.channel.name;
    if (!name.empty()) {
        channel += " " + name;
    }
    return style::shortDate(result.airing.time) + "  \u00b7  " + style::clockTime(result.airing.time) + "  \u00b7  " +
           channel;
}

std::string airingTitle(const twinlead::Airing& airing)
{
    std::string title = style::displayTitle(airing);
    if (!airing.episode_title.empty()) {
        title += "  \u00b7  " + airing.episode_title;
    }
    return title;
}

// Plays the live channel of an airing.
void watchChannel(const twinlead::GuideChannelInfo& channel)
{
    auto client = twinlead::client();
    if (!client && !twinlead::backend()) {
        return;
    }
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
}

}  // namespace

SearchView::SearchView()
{
    this->setAxis(brls::Axis::COLUMN);
    this->setPadding(26, 40, 0, 40);
    this->setGrow(1);

    // A theme with tabs shows the header. Other themes show a title.
    if (style::layout().header == twinlead::theme::HeaderStyle::Tabs) {
        header = new GuideHeader();
        header->setHeight(56);
        header->setMarginBottom(14);
        header->setCurrent(GuideHeader::Tab::Search);
        this->addView(header);
        addServerLostStrip(header);
    } else {
        auto* title = addLabel(this, "main/search/title"_i18n, 32, style::text(), 14);
        addServerLostStrip(title);
    }

    // The text box, with the state of the search on its right.
    auto* top = new brls::Box(brls::Axis::ROW);
    top->setAlignItems(brls::AlignItems::CENTER);
    top->setMarginTop(10);
    top->setHeight(76);
    top->setShrink(0);
    this->addView(top);
    box = new brls::DetailCell();
    box->setWidth(640);
    box->setText("main/search/hint"_i18n);
    box->title->setTextColor(style::secondaryText());
    box->title->setSingleLine(true);
    box->registerAction("main/search/title"_i18n, brls::BUTTON_A, [this](brls::View*) {
        askText();
        return true;
    }, false, false, brls::SOUND_CLICK);
    top->addView(box);
    // The state of the search. After an error, a second line gives the error of the server, as
    // the guide does.
    auto* statusBox = new brls::Box(brls::Axis::COLUMN);
    statusBox->setMarginLeft(24);
    statusBox->setShrink(1);
    statusBox->setJustifyContent(brls::JustifyContent::CENTER);
    top->addView(statusBox);
    status = new brls::Label();
    status->setFontSize(20);
    status->setTextColor(style::secondaryText());
    status->setSingleLine(true);
    statusBox->addView(status);
    statusDetail = new brls::Label();
    statusDetail->setFontSize(16);
    statusDetail->setTextColor(style::secondaryText());
    statusDetail->setSingleLine(true);
    statusDetail->setMarginTop(4);
    statusDetail->setVisibility(brls::Visibility::GONE);
    statusBox->addView(statusDetail);

    scroll = new brls::ScrollingFrame();
    scroll->setGrow(1);
    scroll->setMarginTop(10);
    results = new brls::Box(brls::Axis::COLUMN);
    results->setPaddingBottom(30);
    scroll->setContentView(results);
    this->addView(scroll);

    // L goes to the library tab, the tab on the left of this one. R goes to the settings tab.
    this->registerAction("main/recordings/title"_i18n, brls::BUTTON_LB, [](brls::View*) {
        style::popScreen();
        return true;
    });
    this->registerAction("main/settings/title"_i18n, brls::BUTTON_RB, [](brls::View*) {
        style::pushScreen(new SettingsActivity());
        return true;
    });

    // Results of the old server are not valid.
    serverChanged = twinlead::server_changed()->subscribe([this]() {
        activeQuery.reset();
        version++;
        running.clear();
        clearResults();
        setStatus("");
    });
}

SearchView::~SearchView()
{
    *alive = false;
    twinlead::server_changed()->unsubscribe(serverChanged);
}

void SearchView::askText()
{
    if (auto value = twinlead::test_text::take()) {
        search(*value);
        return;
    }
    brls::Application::getImeManager()->openForText(
        [this](std::string value) { search(value); }, "main/search/title"_i18n, "main/search/hint"_i18n, 100, text);
}

void SearchView::setStatus(const std::string& value, const std::string& detail)
{
    status->setText(value);
    statusDetail->setText(detail);
    statusDetail->setVisibility(detail.empty() ? brls::Visibility::GONE : brls::Visibility::VISIBLE);
}

void SearchView::clearResults()
{
    // Move the focus out of the results before they are deleted.
    for (brls::View* view = brls::Application::getCurrentFocus(); view; view = view->getParent()) {
        if (view == results) {
            brls::Application::giveFocus(box);
            break;
        }
    }
    results->clearViews();
    recordingsBox = new brls::Box(brls::Axis::COLUMN);
    airingsBox = new brls::Box(brls::Axis::COLUMN);
    results->addView(recordingsBox);
    results->addView(airingsBox);
    airings.clear();
    airingJobs.clear();
    airingDots.clear();
    jobs.clear();
    jobsKnown = false;
    anyResult = false;
    searchError.clear();
}

void SearchView::search(const std::string& value)
{
    std::string query = twinlead::trim_search_text(value);
    text = query;
    box->setText(query.empty() ? "main/search/hint"_i18n : query);
    box->title->setTextColor(query.empty() ? style::secondaryText() : style::text());
    if (query.size() < twinlead::kMinSearchLength) {
        activeQuery.reset();
        version++;
        running.clear();
        clearResults();
        setStatus("");
        return;
    }
    // A second Enter for the same text waits for the search in progress.
    if (query == running) {
        return;
    }
    auto backend = twinlead::backend();
    if (!backend) {
        setStatus("main/guide/no_server"_i18n);
        return;
    }
    running = query;
    int number = ++version;
    activeQuery = std::make_shared<int>(number);
    clearResults();
    libraryPending = bool(twinlead::recordings());
    guidePending = true;
    pendingSources = libraryPending ? 3 : 2;
    showProgress();
    if (libraryPending) searchRecordings(query, true);
    std::weak_ptr<int> token = activeQuery;
    twinlead::run_search(activeQuery, [this, backend, query, token]() {
        std::vector<twinlead::GuideSearchResult> found;
        std::string error;
        try {
            found = backend->search_guide(query);
        } catch (const std::exception& e) {
            if (token.expired() || search_stopping()) return;
            brls::Logger::error("Search: cannot search the guide: {}", e.what());
            error = e.what();
        }
        brls::sync([this, found = std::move(found), error, token]() {
            if (token.expired()) return;
            if (!error.empty()) searchError = error;
            guidePending = false;
            showAirings(found);
        });
    });
    twinlead::run_search(activeQuery, [this, backend, token]() {
        std::vector<twinlead::RecordingJob> found;
        try {
            found = backend->scheduled_recordings();
        } catch (const std::exception& e) {
            if (token.expired() || search_stopping()) return;
            brls::Logger::warning("Search: cannot get the recording jobs: {}", e.what());
        }
        brls::sync([this, found = std::move(found), token]() {
            if (token.expired()) return;
            showJobs(found);
            finishSearch();
        });
    });
}

// Match even a cached list on a worker. A large library can delay the next frame.
void SearchView::searchRecordings(const std::string& query, bool retry)
{
    auto recordings = twinlead::recordings();
    auto catalog = twinlead::recording_catalog();
    unsigned revision = catalog_revision();
    std::weak_ptr<int> token = activeQuery;
    twinlead::run_search(token, [this, token, recordings, query, catalog, revision, retry]() {
        auto found = catalog;
        try {
            if (!found && recordings) found = std::make_shared<const RecordingList>(recordings->list());
        } catch (const std::exception& e) {
            if (token.expired() || search_stopping()) return;
            brls::Logger::warning("Search: cannot get the recordings: {}", e.what());
        }
        if (token.expired()) return;
        auto matched = found ? match_recordings(*found, query) : RecordingList{};
        brls::sync([this, token, found, matched = std::move(matched), query, revision, retry, cached = bool(catalog)]() {
            if (token.expired()) return;
            if (revision != catalog_revision()) {
                // A delete or a library refresh can finish before the old request.
                if (retry) {
                    searchRecordings(query, false);
                    return;
                }
                libraryPending = false;
                searchError = "main/recordings/error"_i18n;
                finishSearch();
                return;
            }
            libraryPending = false;
            if (!found) searchError = "main/recordings/error"_i18n;
            if (found && !cached) set_recording_catalog(found);
            showRecordings(query, matched);
        });
    });
}

void SearchView::showRecordings(const std::string& query, const twinlead::RecordingList& recordings)
{
    brls::Logger::info("Search: {} recordings", recordings.episodes.size());
    brls::View* first = nullptr;
    if (!recordings.shows.empty()) {
        addLabel(recordingsBox, "main/recordings/title"_i18n, 24, style::text(), 6)->setMarginBottom(10);
        for (const auto& show : recordings.shows) {
            std::vector<const twinlead::Episode*> episodes;
            for (const auto& episode : recordings.episodes) {
                if (episode.show_id == show.id) {
                    episodes.push_back(&episode);
                }
            }
            if (episodes.empty()) {
                continue;
            }
            // A show that matches by its name opens on the show. Else the newest episode that
            // matches gets the focus.
            bool byName = twinlead::contains_text(show.name, query);
            std::string detail;
            if (episodes.size() == 1) {
                const auto& episode = *episodes.front();
                detail = episode.episode_title.empty() ? episode.title : episode.episode_title;
            } else {
                detail = brls::getStr("main/recordings/episodes", episodes.size());
            }
            std::string showId = show.id;
            std::string episodeId = byName ? "" : episodes.front()->id;
            auto* cell = addCell(recordingsBox, show.name, detail, [showId, episodeId]() {
                brls::Logger::info("Search: open the show {}", showId);
                style::pushScreen(new RecordingsActivity(showId, episodeId));
            });
            if (!first) first = cell;
        }
    }
    focusFirstResult(first);
    finishSearch();
}

void SearchView::showAirings(const std::vector<twinlead::GuideSearchResult>& found)
{
    brls::Logger::info("Search: {} airings", found.size());
    airings = found;
    airingJobs.assign(found.size(), std::nullopt);
    airingDots.assign(found.size(), nullptr);
    brls::View* first = nullptr;
    if (!found.empty()) {
        addLabel(airingsBox, "main/recordings/upcoming"_i18n, 24, style::text(), 20)->setMarginBottom(10);
        for (size_t i = 0; i < found.size(); i++) {
            // The job comes with the jobs, before or after the airings.
            auto* cell = addCell(airingsBox, airingTitle(found[i].airing), airingDetail(found[i]),
                                 [this, i]() { openAiring(airings[i], airingJobs[i]); });
            // The red dot of a recording, as in the guide. It shows when the jobs come.
            auto* dot = new brls::Label();
            dot->setText("\u25cf");
            dot->setFontSize(20);
            dot->setTextColor(style::recording());
            dot->setMarginRight(10);
            dot->setVisibility(brls::Visibility::GONE);
            cell->addView(dot, 0);
            airingDots[i] = dot;
            if (!first) first = cell;
        }
    }
    if (jobsKnown) {
        showJobs(jobs);
    }
    focusFirstResult(first);
    finishSearch();
}

void SearchView::showJobs(const std::vector<twinlead::RecordingJob>& found)
{
    jobs = found;
    jobsKnown = true;
    for (size_t i = 0; i < airings.size(); i++) {
        std::optional<twinlead::RecordingJob> job;
        for (const auto& candidate : jobs) {
            if (candidate.records(airings[i].airing, airings[i].channel.id)) {
                job = candidate;
                break;
            }
        }
        airingJobs[i] = job;
        if (airingDots[i]) {
            airingDots[i]->setVisibility(job && !job->skipped ? brls::Visibility::VISIBLE : brls::Visibility::GONE);
        }
    }
}

void SearchView::focusFirstResult(brls::View* first)
{
    if (!first || anyResult) {
        return;
    }
    anyResult = true;
    auto stack = brls::Application::getActivitiesStack();
    if (stack.empty() || stack.back() != this->getParentActivity()) {
        return;
    }
    // Enter moves the focus to the first result. A list that comes later does not move it.
    brls::Application::giveFocus(first);
    // The focus scrolls the list to the result. Show the title of the list too.
    auto viewAlive = alive;
    brls::sync([this, viewAlive]() {
        if (*viewAlive) scroll->setContentOffsetY(0, false);
    });
}

void SearchView::showProgress()
{
    if (libraryPending && guidePending) setStatus("main/program/wait"_i18n);
    else if (libraryPending) setStatus("main/recordings/loading"_i18n);
    else if (guidePending) setStatus("main/search/guide_pending"_i18n);
    else setStatus("main/search/jobs_pending"_i18n);
}

void SearchView::finishSearch()
{
    if (--pendingSources > 0) {
        showProgress();
        return;
    }
    running.clear();
    if (!anyResult) {
        setStatus(searchError.empty() ? brls::getStr("main/search/none", text) : "main/search/error"_i18n,
                  searchError);
        return;
    }
    setStatus(searchError.empty() ? "" : "main/search/error"_i18n, searchError);
}

void SearchView::openAiring(const twinlead::GuideSearchResult& result, std::optional<twinlead::RecordingJob> job)
{
    brls::Logger::info("Search: open the airing \"{}\" on {}", result.airing.title, result.channel.number);
    auto channel = result.channel;
    auto onWatch = [channel]() { watchChannel(channel); };
    auto viewAlive = std::weak_ptr<bool>(alive);
    auto onJobsChanged = [this, viewAlive]() {
        if (!viewAlive.expired()) {
            this->reloadJobs();
        }
    };
    style::pushScreen(new ProgramActivity(result.channel, result.airing, job, onWatch, onJobsChanged));
}

void SearchView::reloadJobs()
{
    auto backend = twinlead::backend();
    if (!backend || airings.empty()) {
        return;
    }
    auto viewAlive = alive;
    int generation = twinlead::server_generation();
    int number = version;
    brls::async([this, backend, viewAlive, generation, number]() {
        std::vector<twinlead::RecordingJob> found;
        try {
            found = backend->scheduled_recordings();
        } catch (const std::exception& e) {
            brls::Logger::warning("Search: cannot get the recording jobs: {}", e.what());
            return;
        }
        brls::sync([this, found = std::move(found), viewAlive, generation, number]() {
            if (!*viewAlive || generation != twinlead::server_generation() || number != version) return;
            showJobs(found);
        });
    });
}

brls::View* SearchActivity::createContentView()
{
    // B goes to the guide, under the library. Its hint is hidden, as on the library.
    auto* frame = style::screenFrame(new SearchView(), false);
    frame->registerAction("", brls::BUTTON_B, [](brls::View*) {
        style::popScreens(2);
        return true;
    }, true);
    return frame;
}

}  // namespace twinlead
