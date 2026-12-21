#include "view/search_view.hpp"

#include <algorithm>
#include <map>

#include "activity/player_activity.hpp"
#include "activity/program_activity.hpp"
#include "app_config.hpp"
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
    if (client) {
        item.url = client->channel_stream_url(channel.number, client->stream_format());
    } else {
        item.channel = channel;
    }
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
        version++;
        running.clear();
        recordingList.reset();
        clearResults();
        setStatus("");
    });
    // The next search gets the recordings again. The results on the screen stay.
    recordingsChanged = twinlead::recordings_changed()->subscribe([this]() { recordingList.reset(); });
}

SearchView::~SearchView()
{
    *alive = false;
    twinlead::server_changed()->unsubscribe(serverChanged);
    twinlead::recordings_changed()->unsubscribe(recordingsChanged);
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
    if (brls::Application::getCurrentFocus() && brls::Application::getCurrentFocus()->getParent() == results) {
        brls::Application::giveFocus(box);
    }
    results->clearViews();
    airings.clear();
}

void SearchView::search(const std::string& value)
{
    std::string query = twinlead::trim_search_text(value);
    text = query;
    box->setText(query.empty() ? "main/search/hint"_i18n : query);
    box->title->setTextColor(query.empty() ? style::secondaryText() : style::text());
    if (query.size() < twinlead::kMinSearchLength) {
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
    setStatus("main/program/wait"_i18n);
    auto recordings = twinlead::recordings();
    auto cached = recordingList;
    auto viewAlive = alive;
    int generation = twinlead::server_generation();
    brls::async([this, backend, recordings, cached, query, number, viewAlive, generation]() {
        std::shared_ptr<twinlead::RecordingList> list = cached;
        std::vector<twinlead::GuideSearchResult> found;
        std::vector<twinlead::RecordingJob> jobs;
        std::string error;
        // The library works without the guide, and the guide without the library.
        if (!list && recordings) {
            try {
                list = std::make_shared<twinlead::RecordingList>(recordings->list());
            } catch (const std::exception& e) {
                brls::Logger::warning("Search: cannot get the recordings: {}", e.what());
            }
        }
        try {
            found = backend->search_guide(query);
        } catch (const std::exception& e) {
            brls::Logger::error("Search: cannot search the guide: {}", e.what());
            error = e.what();
        }
        try {
            jobs = backend->scheduled_recordings();
        } catch (const std::exception& e) {
            brls::Logger::warning("Search: cannot get the recording jobs: {}", e.what());
        }
        twinlead::RecordingList matched = list ? twinlead::match_recordings(*list, query) : twinlead::RecordingList{};
        brls::sync([this, list, matched = std::move(matched), found = std::move(found), jobs = std::move(jobs), error,
                    query, number, viewAlive, generation]() {
            // Results of an old server must not fill the cache of the new server.
            if (!*viewAlive || generation != twinlead::server_generation()) {
                return;
            }
            if (number != version) {
                // A newer search started. Its results show instead.
                return;
            }
            if (list) {
                recordingList = list;
            }
            running.clear();
            brls::Logger::info("Search: {} recordings, {} airings", matched.episodes.size(), found.size());
            showResults(query, matched, found, jobs, error);
        });
    });
}

void SearchView::showResults(const std::string& query, const twinlead::RecordingList& recordings,
                             const std::vector<twinlead::GuideSearchResult>& found,
                             const std::vector<twinlead::RecordingJob>& jobs, const std::string& error)
{
    clearResults();
    airings = found;
    brls::View* first = nullptr;

    if (!recordings.shows.empty()) {
        addLabel(results, "main/recordings/title"_i18n, 24, style::text(), 6)->setMarginBottom(10);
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
            auto* cell = addCell(results, show.name, detail, [showId, episodeId]() {
                style::pushScreen(new RecordingsActivity(showId, episodeId));
            });
            if (!first) first = cell;
        }
    }

    if (!found.empty()) {
        addLabel(results, "main/recordings/upcoming"_i18n, 24, style::text(), 20)->setMarginBottom(10);
        for (size_t i = 0; i < found.size(); i++) {
            std::optional<twinlead::RecordingJob> job;
            for (const auto& candidate : jobs) {
                if (candidate.records(found[i].airing)) {
                    job = candidate;
                    break;
                }
            }
            auto* cell = addCell(results, airingTitle(found[i].airing), airingDetail(found[i]),
                                 [this, i, job]() { openAiring(airings[i], job); });
            if (job && !job->skipped) {
                // The red dot of a recording, as in the guide.
                auto* dot = new brls::Label();
                dot->setText("\u25cf");
                dot->setFontSize(20);
                dot->setTextColor(style::recording());
                dot->setMarginRight(10);
                cell->addView(dot, 0);
            }
            if (!first) first = cell;
        }
    }

    if (!first) {
        setStatus(error.empty() ? brls::getStr("main/search/none", query) : "main/search/error"_i18n, error);
        return;
    }
    setStatus(error.empty() ? "" : "main/search/error"_i18n, error);
    scroll->setContentOffsetY(0, false);
    // Enter moves the focus to the first result, when this screen is on top.
    auto stack = brls::Application::getActivitiesStack();
    if (!stack.empty() && stack.back() == this->getParentActivity()) {
        brls::Application::giveFocus(first);
        // The focus scrolls the list to the first result. Show the title of the list too.
        auto viewAlive = alive;
        brls::sync([this, viewAlive]() {
            if (*viewAlive) scroll->setContentOffsetY(0, false);
        });
    }
}

void SearchView::openAiring(const twinlead::GuideSearchResult& result, std::optional<twinlead::RecordingJob> job)
{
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
    // Search again with the same text, so that the red dots show the new jobs.
    std::string again = text;
    running.clear();
    search(again);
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
