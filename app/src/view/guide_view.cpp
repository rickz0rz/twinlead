#include "view/guide_view.hpp"

#include <algorithm>
#include <ctime>
#include <functional>
#include <unordered_map>

#include "twinlead/guide_filter.hpp"

#include "activity/channel_activity.hpp"
#include "activity/player_activity.hpp"
#include "activity/program_activity.hpp"
#include "app_config.hpp"
#include "ui/disk_cache.hpp"
#include "ui/style.hpp"
#include "view/recordings_view.hpp"
#include "view/about_view.hpp"
#include "view/server_view.hpp"

using namespace brls::literals;

namespace twinlead {
namespace {

constexpr int64_t kStepSeconds = 30 * 60;
// The first request gets 4 hours. A request for later hours gets 4 more.
constexpr int kChunkSeconds = 4 * 60 * 60;
constexpr size_t kMaxSummary = 260;

std::string shortSummary(const std::string& text)
{
    if (text.size() <= kMaxSummary) {
        return text;
    }
    size_t cut = text.rfind(' ', kMaxSummary);
    return text.substr(0, cut == std::string::npos ? kMaxSummary : cut) + "...";
}

std::vector<GuideRow> makeRows(std::vector<twinlead::GuideChannel> guide)
{
    std::vector<GuideRow> rows;
    rows.reserve(guide.size());
    for (auto& entry : guide) {
        if (entry.channel.hidden) {
            continue;
        }
        std::sort(entry.airings.begin(), entry.airings.end(),
                  [](const twinlead::Airing& a, const twinlead::Airing& b) { return a.time < b.time; });
        rows.push_back({std::move(entry.channel), std::move(entry.airings)});
    }
    std::stable_sort(rows.begin(), rows.end(), [](const GuideRow& a, const GuideRow& b) {
        return channelNumberLess(a.channel.number, b.channel.number);
    });
    return rows;
}

// Makes the guide screen again with the new theme. Wait until the menus have closed: Borealis
// gives the focus back to the old screen when a menu closes.
void rebuildWithTheme(const std::string& id, int tries = 0)
{
    auto stack = brls::Application::getActivitiesStack();
    if (stack.size() > 1 && tries < 600) {
        brls::sync([id, tries]() { rebuildWithTheme(id, tries + 1); });
        return;
    }
    if (stack.empty()) {
        return;
    }
    std::string error = style::applyTheme(id);
    if (!error.empty()) {
        brls::Application::notify(brls::getStr("main/theme/error", id, error));
    }
    brls::Activity* root = stack.front();
    brls::View* content = root->createContentView();
    // Move the focus to the new screen before the old screen is deleted. giveFocus() calls the
    // view that has the focus.
    brls::Application::giveFocus(content);
    root->setContentView(content);
    content->willAppear(true);
}

// The theme menu. A new theme rebuilds the screens, because Borealis views keep the colors that
// they got when they were made. The current theme also rebuilds them, so a person who edits a
// theme file can see the changes without a restart.
void showThemes()
{
    auto list = style::themes();
    std::vector<std::string> items;
    size_t current = 0;
    std::string configured = twinlead::config().theme.empty() ? "dark" : twinlead::config().theme;
    for (size_t i = 0; i < list.size(); i++) {
        items.push_back(list[i].error.empty() ? list[i].label
                                              : brls::getStr("main/theme/broken", list[i].label));
        if (list[i].id == configured) {
            current = i;
        }
    }
    auto* dropdown = new brls::Dropdown(
        "main/theme/title"_i18n, items,
        [list](int selected) {
            if (selected < 0 || selected >= (int)list.size()) return;
            const auto& theme = list[selected];
            if (!theme.error.empty()) {
                brls::Logger::error("Theme {}: {}", theme.id, theme.error);
                std::string message = brls::getStr("main/theme/error", theme.id, theme.error);
                brls::sync([message]() { brls::Application::notify(message); });
                return;
            }
            if (theme.id != twinlead::config().theme && !twinlead::save_theme(theme.id)) {
                std::string message = brls::getStr("main/server/save_error", twinlead::config().config_path);
                brls::sync([message]() { brls::Application::notify(message); });
            }
            brls::Logger::info("Theme: {}", theme.id);
            std::string id = theme.id;
            brls::sync([id]() { rebuildWithTheme(id); });
        },
        (int)current);
    brls::Application::pushActivity(new brls::Activity(dropdown));
}

}  // namespace

PlayQueue makeLiveQueue(const std::vector<GuideRow>& rows, size_t index)
{
    PlayQueue queue;
    queue.index = index;
    for (const auto& row : rows) {
        PlayItem item;
        item.title = row.channel.number + "  " + row.channel.name;
        item.channelLabel = item.title;
        // The player opens the channel with the backend.
        item.channel = row.channel;
        item.live = true;
        item.logo = row.channel.image;
        item.airings = row.airings;
        queue.items.push_back(std::move(item));
    }
    return queue;
}

GuideView::GuideView()
{
    this->inflateFromXMLRes("xml/views/guide.xml");
    applyLayout();

    grid->onFocusChange = [this]() { updateHeader(); };
    grid->onWatch = [this](size_t row) { watch(row); };
    grid->onChannel = [this](size_t row) { showChannel(row); };
    grid->onDetails = [this](size_t row, const twinlead::Airing& airing) { showDetails(row, airing); };
    grid->onNeedMore = [this](int64_t from) { loadMore(from); };

    this->registerAction("main/filter/title"_i18n, brls::BUTTON_Y, [this](brls::View*) {
        showFilters();
        return true;
    });
    // R goes to the recordings tab, the tab on the right of this one. The - button does the same.
    // Only R has a hint, so that the hints do not show "Recordings" two times.
    this->registerAction("main/recordings/title"_i18n, brls::BUTTON_BACK, [](brls::View*) {
        style::pushScreen(new RecordingsActivity());
        return true;
    }, true);
    this->registerAction("main/recordings/title"_i18n, brls::BUTTON_RB, [](brls::View*) {
        style::pushScreen(new RecordingsActivity());
        return true;
    });
    this->registerAction("main/guide/options"_i18n, brls::BUTTON_START, [this](brls::View*) {
        showOptions();
        return true;
    });
    // B on the guide exits the app. The app asks first. This replaces the dialog of Borealis, which
    // has an "OK" button.
    this->registerAction("hints/exit"_i18n, brls::BUTTON_B, [](brls::View*) {
        auto* dialog = new brls::Dialog("hints/exit_hint"_i18n);
        dialog->addButton("hints/cancel"_i18n, []() {});
        dialog->addButton("hints/exit"_i18n, []() { brls::Application::quit(); });
        dialog->open();
        return true;
    });

    // A new server has other channels: load the guide again.
    serverChanged = twinlead::server_changed()->subscribe([this]() {
        allRows.clear();
        collections.clear();
        grid->setRows({}, 0, 0);
        this->load();
    });

    load();
}

void GuideView::applyLayout()
{
    const auto& layout = style::layout();
    if (layout.header == twinlead::theme::HeaderStyle::Tabs) {
        header->setVisibility(brls::Visibility::VISIBLE);
    }
    if (!layout.details_image) {
        image->setVisibility(brls::Visibility::GONE);
        // The text column starts at the left edge without the image.
        for (auto* child : details->getChildren()) {
            if (child != image) {
                child->setMarginLeft(0);
            }
        }
    }
    if (layout.details_style == twinlead::theme::DetailsStyle::Classic && layout.details_image) {
        applyClassicDetails();
    }
    if (layout.details == twinlead::theme::DetailsPosition::Bottom) {
        // Move the details from the top of the screen to below the grid.
        auto* root = dynamic_cast<brls::Box*>(details->getParent());
        if (root) {
            root->removeView(details, false);
            root->addView(details);
            // The classic details are 4 units nearer to the grid. With the sizes of Media Center
            // XP, a fifth row then fits.
            bool classic = layout.details_style == twinlead::theme::DetailsStyle::Classic && layout.details_image;
            details->setMarginTop(classic ? 12 : 16);
            // Without the image, the text needs less height. The grid gets the rest.
            if (!layout.details_image || layout.details_style == twinlead::theme::DetailsStyle::Classic) {
                details->setHeight(160);
            }
        }
    }
}

// The classic details: a 4:3 picture with a frame, which starts in the margin of the screen. The
// text starts above the airings of the grid: the title, the description, then the time line.
void GuideView::applyClassicDetails()
{
    constexpr float kPictureWidth = 213;
    constexpr float kPictureHeight = 160;
    constexpr float kPictureOutset = 27;
    const auto& sizes = style::guideSizes();
    image->setWidth(kPictureWidth);
    image->setHeight(kPictureHeight);
    image->setMarginLeft(-kPictureOutset);
    image->setCornerRadius(0);
    image->setFrame(style::toNvg(style::themeColors().details_frame), 5);
    auto* column = dynamic_cast<brls::Box*>(title->getParent()->getParent());
    if (!column) {
        return;
    }
    column->setMarginLeft(sizes.channel_width + 12 - (kPictureWidth - kPictureOutset));
    column->setMarginTop(8);
    title->setFontSize(29);
    summary->setFontSize(21);
    summary->setLineHeight(29.0f / 21);
    summary->setMarginTop(3);
    subtitle->setFontSize(21);
    subtitle->setMarginTop(8);
    chips->setMarginTop(6);
    // The description goes after the title.
    column->removeView(summary, false);
    column->addView(summary, 1);
}

GuideView::~GuideView() { twinlead::server_changed()->unsubscribe(serverChanged); }

void GuideView::showOptions()
{
    const auto& config = twinlead::config();
    std::string server = "main/guide/change_server"_i18n;
    if (!config.server_url.empty()) {
        server += ": " + (config.server_name.empty() ? config.server_url : config.server_name);
    }
    std::string theme = "main/theme/title"_i18n + ": " + style::themeLabel(config.theme);
    std::vector<std::string> items;
    std::vector<std::function<void()>> actions;
    // The guide is the first screen, so it exists while the menu is open. A new screen opens after
    // this menu closes. B on the guide exits the app, so the menu has no Exit item.
    items.push_back("main/guide/refresh"_i18n);
    actions.push_back([this]() { this->load(); });
    items.push_back(server);
    actions.push_back([]() { brls::sync([]() { style::pushScreen(new ServerActivity(false)); }); });
    items.push_back(theme);
    actions.push_back([]() { brls::sync([]() { showThemes(); }); });
    if (config.server_type == "plex") {
        // Plex lineups can have numbers such as "002". The item shows the current format.
        items.push_back("main/guide/channel_numbers"_i18n + ": " + (config.plex_channel_zeros ? "002" : "2"));
        actions.push_back([]() {
            brls::sync([]() {
                if (!twinlead::save_plex_channel_zeros(!twinlead::config().plex_channel_zeros)) {
                    brls::Application::notify(
                        brls::getStr("main/server/save_error", twinlead::config().config_path));
                }
            });
        });
    }
    items.push_back("main/guide/clear_cache"_i18n);
    actions.push_back([]() {
        // Deleting many files on the SD card takes time. A thread deletes them.
        brls::async([]() {
            DiskCache::instance().clear();
            brls::sync([]() { brls::Application::notify("main/guide/cache_cleared"_i18n); });
        });
    });
    items.push_back("main/guide/about"_i18n);
    actions.push_back([]() { brls::sync([]() { style::pushScreen(new AboutActivity()); }); });

    auto* dropdown = new brls::Dropdown("main/guide/options"_i18n, items, [actions](int selected) {
        if (selected >= 0 && selected < (int)actions.size()) {
            actions[selected]();
        }
    });
    brls::Application::pushActivity(new brls::Activity(dropdown));
}

namespace {

constexpr const char* kCollectionPrefix = "collection:";

std::string filterLabel(twinlead::GuideFilter filter)
{
    return brls::getStr("main/filter/" + twinlead::filter_id(filter));
}

}  // namespace

std::string GuideView::filterName() const
{
    const std::string& id = twinlead::config().guide_filter;
    if (id.rfind(kCollectionPrefix, 0) == 0) {
        std::string slug = id.substr(std::string(kCollectionPrefix).size());
        for (const auto& collection : collections) {
            if (collection.slug == slug) {
                return collection.name;
            }
        }
    }
    return filterLabel(twinlead::filter_from_id(id).value_or(twinlead::GuideFilter::All));
}

void GuideView::showFilters()
{
    const std::string& current = twinlead::config().guide_filter;
    std::vector<std::string> items;
    std::vector<std::string> ids;
    for (twinlead::GuideFilter filter : twinlead::kGuideFilters) {
        items.push_back(filterLabel(filter));
        ids.push_back(twinlead::filter_id(filter));
    }
    for (const auto& collection : collections) {
        items.push_back(collection.name);
        ids.push_back(kCollectionPrefix + collection.slug);
    }
    int selected = 0;
    for (size_t i = 0; i < ids.size(); i++) {
        if (ids[i] == current) {
            selected = (int)i;
        }
    }
    // The guide is the first screen, so it exists while the menu is open.
    auto* dropdown = new brls::Dropdown(
        "main/filter/title"_i18n, items,
        [this, ids](int index) {
            if (index < 0 || index >= (int)ids.size()) return;
            save_guide_filter(ids[index]);
            applyFilter(true);
        },
        selected);
    brls::Application::pushActivity(new brls::Activity(dropdown));
}

void GuideView::applyFilter(bool resetFocus)
{
    if (allRows.empty()) {
        return;
    }
    const std::string& id = twinlead::config().guide_filter;
    std::vector<GuideRow> rows;
    const twinlead::ChannelCollection* collection = nullptr;
    if (id.rfind(kCollectionPrefix, 0) == 0) {
        std::string slug = id.substr(std::string(kCollectionPrefix).size());
        for (const auto& c : collections) {
            if (c.slug == slug) collection = &c;
        }
    }
    twinlead::GuideFilter filter = twinlead::filter_from_id(id).value_or(twinlead::GuideFilter::All);

    if (collection) {
        // A collection has its own channel order.
        std::unordered_map<std::string, size_t> indexById;
        for (size_t i = 0; i < allRows.size(); i++) {
            indexById[allRows[i].channel.id] = i;
        }
        for (const auto& channelId : collection->channel_ids) {
            auto it = indexById.find(channelId);
            if (it != indexById.end()) rows.push_back(allRows[it->second]);
        }
    } else {
        int64_t t = (int64_t)std::time(nullptr);
        for (const auto& row : allRows) {
            const twinlead::Airing* onNow = nullptr;
            for (const auto& airing : row.airings) {
                if (airing.is_on_at(t)) {
                    onNow = &airing;
                    break;
                }
            }
            if (twinlead::filter_shows(filter, row.channel, onNow)) rows.push_back(row);
        }
    }

    bool filtered = collection || filter != twinlead::GuideFilter::All;
    grid->setCornerText(filterName(), filtered);
    if (rows.empty()) {
        std::string text = filter == twinlead::GuideFilter::Favorites && !collection ? "main/filter/no_favorites"_i18n
                           : twinlead::is_category(filter) && !collection
                               ? brls::getStr("main/filter/no_category", filterName())
                               : brls::getStr("main/filter/empty", filterName());
        grid->setEmptyText(text + "\n" + "main/filter/change_hint"_i18n);
    } else {
        grid->setEmptyText("");
    }
    status->setVisibility(brls::Visibility::GONE);
    grid->setRows(std::move(rows), guideStart, loadedUntil, resetFocus);
    if (!grid->getRows().empty()) {
        auto stack = brls::Application::getActivitiesStack();
        if (!stack.empty() && stack.back() == this->getParentActivity()) {
            brls::Application::giveFocus(this->grid);
        }
    }
    updateHeader();
}

void GuideView::showChannel(size_t row)
{
    const auto& rows = grid->getRows();
    if (row >= rows.size()) {
        return;
    }
    // The guide is the first screen, so it exists while the channel screen is open.
    ChannelCallbacks callbacks;
    // A change of the favorites or the collections can change the rows. Find the row again.
    callbacks.onWatch = [this, number = rows[row].channel.number, device = rows[row].channel.device_id]() {
        const auto& current = this->grid->getRows();
        for (size_t i = 0; i < current.size(); i++) {
            if (current[i].channel.number == number && current[i].channel.device_id == device) {
                this->watch(i);
                return;
            }
        }
        // The filter does not show the channel now. Play it alone.
        for (size_t i = 0; i < this->allRows.size(); i++) {
            if (this->allRows[i].channel.number == number && this->allRows[i].channel.device_id == device) {
                brls::Application::pushActivity(new PlayerActivity(makeLiveQueue({this->allRows[i]}, 0)),
                                                brls::TransitionAnimation::NONE);
                return;
            }
        }
    };
    callbacks.onFavoriteChanged = [this](const twinlead::GuideChannelInfo& channel, bool favorite) {
        for (auto& item : this->allRows) {
            if (item.channel.device_id == channel.device_id && item.channel.number == channel.number) {
                item.channel.favorite = favorite;
            }
        }
        // On the Favorite Channels filter, a channel that is not a favorite goes away.
        this->applyFilter(false);
    };
    callbacks.onCollectionChanged = [this](const twinlead::ChannelCollection& changed) {
        for (auto& collection : this->collections) {
            if (collection.slug == changed.slug) collection = changed;
        }
        this->applyFilter(false);
    };
    style::pushScreen(new ChannelActivity(rows[row].channel, collections, std::move(callbacks)));
}

void GuideView::showMessage(const std::string& text)
{
    status->setText(text);
    status->setVisibility(brls::Visibility::VISIBLE);
}

void GuideView::load()
{
    auto client = twinlead::backend();
    if (!client) {
        showMessage("main/guide/no_server"_i18n);
        return;
    }
    if (grid->getRows().empty()) {
        showMessage("main/guide/loading"_i18n);
    }

    int64_t start = (int64_t)std::time(nullptr);
    start -= start % kStepSeconds;

    ASYNC_RETAIN
    brls::async([ASYNC_TOKEN, client, start]() {
        std::vector<GuideRow> rows;
        std::vector<twinlead::ChannelCollection> collections;
        std::string error;
        try {
            rows = makeRows(client->guide(start, kChunkSeconds));
        } catch (const std::exception& e) {
            error = e.what();
        }
        if (error.empty()) {
            try {
                collections = client->channel_collections();
            } catch (const std::exception& e) {
                // The guide works without the collections.
                brls::Logger::warning("Cannot get the channel collections: {}", e.what());
            }
        }
        brls::sync([ASYNC_TOKEN, rows = std::move(rows), collections = std::move(collections), error,
                    start]() mutable {
            ASYNC_RELEASE
            if (!error.empty()) {
                brls::Logger::error("Cannot get the guide: {}", error);
                this->showMessage("main/guide/error"_i18n + "\n" + error);
                return;
            }
            if (rows.empty()) {
                this->showMessage("main/guide/empty"_i18n);
                return;
            }
            brls::Logger::info("Guide: {} channels, {} channel collections", rows.size(), collections.size());
            this->loadJobs();
            this->loadingMore = false;
            this->allRows = std::move(rows);
            this->collections = std::move(collections);
            this->guideStart = start;
            this->loadedUntil = start + kChunkSeconds;
            // The focus goes to the grid only when this screen is on top. The player can be open.
            this->applyFilter(false);
        });
    });
}

void GuideView::loadMore(int64_t from)
{
    auto client = twinlead::backend();
    if (!client || loadingMore) {
        return;
    }
    loadingMore = true;
    ASYNC_RETAIN
    brls::async([ASYNC_TOKEN, client, from]() {
        std::vector<twinlead::GuideChannel> more;
        try {
            more = client->guide(from, kChunkSeconds);
        } catch (const std::exception& e) {
            brls::Logger::warning("Cannot get more of the guide: {}", e.what());
        }
        brls::sync([ASYNC_TOKEN, more = std::move(more), from]() {
            ASYNC_RELEASE
            this->loadingMore = false;
            if (!more.empty()) {
                addAiringsToRows(this->allRows, more);
                this->loadedUntil = std::max(this->loadedUntil, from + kChunkSeconds);
                this->grid->addAirings(more, from + kChunkSeconds);
            }
        });
    });
}

void GuideView::loadJobs()
{
    auto client = twinlead::client();
    if (!client) {
        return;
    }
    ASYNC_RETAIN
    brls::async([ASYNC_TOKEN, client]() {
        std::vector<twinlead::RecordingJob> result;
        std::string error;
        try {
            result = client->recording_jobs();
        } catch (const std::exception& e) {
            error = e.what();
        }
        brls::sync([ASYNC_TOKEN, result = std::move(result), error]() mutable {
            ASYNC_RELEASE
            if (!error.empty()) {
                // The guide works without the marks.
                brls::Logger::warning("Cannot get the recording jobs: {}", error);
                return;
            }
            brls::Logger::info("Recording jobs: {}", result.size());
            this->jobs = std::move(result);
            this->grid->setJobs(this->jobs);
            this->updateHeader();
        });
    });
}

const twinlead::RecordingJob* GuideView::jobFor(const twinlead::Airing& airing) const
{
    for (const auto& job : jobs) {
        if (job.records(airing)) {
            return &job;
        }
    }
    return nullptr;
}

void GuideView::updateHeader()
{
    const auto& rows = grid->getRows();
    if (rows.empty()) {
        // For example, a filter with no channels. The header shows nothing.
        image->setUrl("");
        title->setText("");
        subtitle->setText("");
        chips->clearViews();
        style::setOptionalText(summary, "");
        return;
    }
    size_t row = grid->focusedRowIndex();
    const auto& channel = rows[row].channel;
    const twinlead::Airing* airing = grid->focusedAiring();
    if (airing == nullptr) {
        airing = grid->airingOnNow(row);
    }

    chips->clearViews();
    if (style::layout().details_style == twinlead::theme::DetailsStyle::Classic) {
        // The picture shows the channel number.
        image->setBadge(channel.number, style::channelCell(), nvgRGB(255, 255, 255));
    }
    if (airing == nullptr) {
        image->setUrl("");
        title->setText(channel.name);
        subtitle->setText(channel.number);
        style::setOptionalText(summary, "");
        return;
    }

    // Do not download an image that the theme does not show.
    image->setUrl(style::layout().details_image ? ImageCache::sized(airing->image, 480, 270) : "");
    title->setText(style::displayTitle(*airing));

    std::string line = airing->episode_title;
    std::string numbers = style::seasonEpisode(*airing);
    if (!numbers.empty()) {
        line += (line.empty() ? "" : "   ") + numbers;
    }
    if (line.empty() && airing->release_year &&
        airing->title.find(std::to_string(*airing->release_year)) == std::string::npos) {
        line = std::to_string(*airing->release_year);
    }
    std::string when = style::clockTime(airing->time) + " - " + style::clockTime(airing->ends_at()) + "   " +
                       channel.number + " " + channel.name;
    subtitle->setText(line.empty() ? when : line + "      " + when);

    if (const auto* job = jobFor(*airing)) {
        style::addChip(chips, job->skipped ? "main/program/chip_skipped"_i18n : "main/program/chip_record"_i18n,
                       style::recording(), style::textOnAccent());
    }
    for (const auto& tag : airing->tags) {
        bool isNew = tag == "New" || tag.find("Premiere") != std::string::npos;
        style::addChip(chips, tag, isNew ? style::chipNew() : style::chip(), style::text());
    }
    if (!airing->content_rating.empty()) {
        style::addChip(chips, airing->content_rating, style::chipRating(), style::textOnFocused());
    }
    style::setOptionalText(summary, shortSummary(airing->summary));
}

void GuideView::watch(size_t row)
{
    const auto& rows = grid->getRows();
    if (row >= rows.size() || !twinlead::backend()) {
        return;
    }
    brls::Application::pushActivity(new PlayerActivity(makeLiveQueue(rows, row)), brls::TransitionAnimation::NONE);
}

void GuideView::showDetails(size_t row, const twinlead::Airing& airing)
{
    const auto& rows = grid->getRows();
    if (row >= rows.size()) {
        return;
    }
    auto onWatch = [this, row]() { this->watch(row); };
    const twinlead::RecordingJob* job = jobFor(airing);
    std::optional<twinlead::RecordingJob> current = job ? std::optional<twinlead::RecordingJob>(*job) : std::nullopt;
    auto onJobsChanged = [this]() { this->loadJobs(); };
    style::pushScreen(new ProgramActivity(rows[row].channel, airing, current, onWatch, onJobsChanged));
}

}  // namespace twinlead
