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
#include "platform/profile.hpp"
#include "schedule_store.hpp"
#include "ui/style.hpp"
#include "ui/touch.hpp"
#include "view/guide_header.hpp"
#include "view/on_now_view.hpp"
#include "view/recordings_view.hpp"
#include "view/search_view.hpp"
#include "view/settings_view.hpp"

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

// The rows of the guide. The airings of each row are the list of its channel in the schedule.
std::vector<GuideRow> makeRows(const std::vector<twinlead::GuideChannel>& guide)
{
    std::vector<GuideRow> rows;
    rows.reserve(guide.size());
    for (const auto& entry : guide) {
        if (entry.channel.hidden) {
            continue;
        }
        rows.push_back({entry.channel, twinlead::schedule().airings(entry.channel)});
    }
    std::stable_sort(rows.begin(), rows.end(), [](const GuideRow& a, const GuideRow& b) {
        return channelNumberLess(a.channel.number, b.channel.number);
    });
    return rows;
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
        // The player shares the airings with the guide.
        item.airings = row.schedule;
        queue.items.push_back(std::move(item));
    }
    return queue;
}

GuideView::GuideView()
{
    this->inflateFromXMLRes("xml/views/guide.xml");
    addServerLostStrip(header.getView());
    applyLayout();

    grid->onFocusChange = [this]() { updateHeader(); };
    grid->onWatch = [this](size_t row) { watch(row); };
    grid->onChannel = [this](size_t row) { showChannel(row); };
    grid->onDetails = [this](size_t row, const twinlead::Airing& airing) { showDetails(row, airing); };
    grid->onNeedMore = [this](int64_t gapStart, int64_t needed, int64_t gapEnd) { loadMore(gapStart, needed, gapEnd); };
    grid->onFilters = [this]() { showFilters(); };

    this->registerAction("main/filter/title"_i18n, brls::BUTTON_Y, [this](brls::View*) {
        showFilters();
        return true;
    });
    // L goes to the On Now tab, the tab on the left of this one.
    this->registerAction("main/on_now/title"_i18n, brls::BUTTON_LB, [this](brls::View*) {
        style::pushScreen(new OnNowActivity(this));
        return true;
    });
    // R goes to the recordings tab, the tab on the right of this one. The - button does the same
    // (updatePreview).
    this->registerAction("main/recordings/title"_i18n, brls::BUTTON_RB, [](brls::View*) {
        style::pushScreen(new RecordingsActivity());
        return true;
    });
    // + goes to the settings tab, the last tab. The library and the search open below the settings,
    // so that L and B on the settings go to the same screens as after R three times.
    this->registerAction("main/settings/title"_i18n, brls::BUTTON_START, [](brls::View*) {
        brls::Application::pushActivity(new RecordingsActivity(), brls::TransitionAnimation::NONE);
        brls::Application::pushActivity(new SearchActivity(), brls::TransitionAnimation::NONE);
        style::pushScreen(new SettingsActivity());
        return true;
    });
    // B on the guide goes to the other screens, so that a remote without L and R can reach them.
    // With a tab header, B moves the focus to the tabs. Without one, B opens a menu with the
    // screens and Exit. B on the tabs, or Exit in the menu, closes the app. The hint is hidden, as
    // in the Xbox and Windows app, so that the hints of the guide fit next to the clock.
    auto* tabs = dynamic_cast<GuideHeader*>(header.getView());
    bool hasTabs = style::layout().header == twinlead::theme::HeaderStyle::Tabs && tabs;
    if (hasTabs) {
        tabs->enableFocus(grid, []() { askExit(); });
        grid->onTopEdge = [tabs]() { tabs->focus(); };
    }
    // The number keys go to a channel. A sends the typed number at once, and B clears it.
    channelNumber = std::make_unique<ChannelNumberInput>(this, [this](const std::string& typed) { goToChannel(typed); });
    grid->onConfirm = [this]() { return channelNumber->submit(); };
    this->registerAction("hints/back"_i18n, brls::BUTTON_B, [this, hasTabs, tabs](brls::View*) {
        if (channelNumber->cancel()) {
            return true;
        }
        if (hasTabs) {
            tabs->focus();
        } else {
            showScreens();
        }
        return true;
    }, true);

    // A new server has other channels: load the guide again.
    refreshRequested = twinlead::guide_refresh_requested()->subscribe([this]() { this->load(); });
    serverChanged = twinlead::server_changed()->subscribe([this]() {
        allRows.clear();
        collections.clear();
        jobs.clear();
        twinlead::schedule().clear();
        grid->setRows({});
        this->load();
    });
    // New airings, from the guide or from the player, and removed old airings.
    scheduleUpdated = twinlead::schedule_updated()->subscribe([this]() {
        if (this->allRows.empty()) {
            return;
        }
        this->grid->scheduleChanged();
        this->refreshCategory();
        this->rowsChangedEvent.fire();
    });
    // The red dots follow the schedule of the server.
    scheduleChanged = twinlead::schedule_changed()->subscribe([this]() { this->loadJobs(); });
    playerClosed = twinlead::player_closed()->subscribe([this]() { this->focusPlayedChannel(); });
    // When the server is back, a guide that did not load loads again. A guide that loaded stays.
    serverLost = twinlead::server_lost_changed()->subscribe([this]() {
        if (!twinlead::server_lost() && this->allRows.empty() && twinlead::backend()) {
            this->load();
        }
    });

    preview->onTap = [this]() { watchPreview(); };
    previewChanged = PlaybackSession::changed()->subscribe([this]() { this->updatePreview(); });
    updatePreview();

    load();
}

void GuideView::updatePreview()
{
    const auto& layout = style::layout();
    bool shows = layout.preview == twinlead::theme::PreviewPosition::Corner && PlaybackSession::previewPlays();
    preview->setVisibility(shows ? brls::Visibility::VISIBLE : brls::Visibility::GONE);
    image->setVisibility(layout.details_image && !shows ? brls::Visibility::VISIBLE : brls::Visibility::GONE);
    brls::View* text = title->getParent()->getParent();
    text->setMarginLeft(shows && !layout.details_image ? 28 : detailsTextMargin);
    // While the preview shows, the - button stops it. Otherwise it goes to the recordings. Only R
    // has a hint then, so that the hints do not show "Recordings" two times.
    if (shows) {
        // Wait until the action ends: the stop replaces this action.
        this->registerAction("main/guide/stop_preview"_i18n, brls::BUTTON_BACK, [](brls::View*) {
            brls::sync([]() {
                if (PlaybackSession::previewPlays()) {
                    PlaybackSession::instance().stop();
                }
            });
            return true;
        });
        // A press of the right stick shows the preview at full size from any place in the guide.
        // The label on the preview shows the button, so the hint bar does not show it.
        this->registerAction("main/guide/full_screen"_i18n, brls::BUTTON_RSB, [this](brls::View*) {
            brls::sync([this]() { this->watchPreview(); });
            return true;
        }, true);
    } else {
        this->setActionAvailable(brls::BUTTON_RSB, false);
        this->registerAction("main/recordings/title"_i18n, brls::BUTTON_BACK, [](brls::View*) {
            style::pushScreen(new RecordingsActivity());
            return true;
        }, true);
    }
    brls::Application::getGlobalHintsUpdateEvent()->fire();
}

// Shows the channel of the preview at full size. The session keeps its stream.
void GuideView::watchPreview()
{
    if (!PlaybackSession::previewPlays()) {
        return;
    }
    const auto channel = PlaybackSession::instance().item().channel;
    const auto& rows = grid->getRows();
    for (size_t i = 0; i < rows.size(); i++) {
        if (channel_key(rows[i].channel) == channel_key(channel)) {
            watch(i);
            return;
        }
    }
    // The filter does not show the channel now.
    brls::Application::pushActivity(new PlayerActivity(PlaybackSession::instance().queue()),
                                    brls::TransitionAnimation::NONE);
}

void GuideView::applyLayout()
{
    const auto& layout = style::layout();
    if (layout.header == twinlead::theme::HeaderStyle::Tabs) {
        header->setVisibility(brls::Visibility::VISIBLE);
    }
    if (layout.details_image) {
        // The preview replaces the image, at the same size.
        preview->setWidth(320);
        preview->setHeight(180);
    } else {
        detailsTextMargin = 0;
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
            // The classic details are 4 units nearer to the grid. With the sizes of
            // MCXP, a fifth row then fits.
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
    preview->setWidth(kPictureWidth);
    preview->setHeight(kPictureHeight);
    preview->setMarginLeft(-kPictureOutset);
    image->setCornerRadius(0);
    image->setFrame(style::toNvg(style::themeColors().details_frame), 5);
    auto* column = dynamic_cast<brls::Box*>(title->getParent()->getParent());
    if (!column) {
        return;
    }
    detailsTextMargin = sizes.channel_width + 12 - (kPictureWidth - kPictureOutset);
    column->setMarginLeft(detailsTextMargin);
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

const std::vector<GuideRow>& GuideView::shownRows() { return grid->getRows(); }

void GuideView::draw(NVGcontext* vg, float x, float y, float width, float height, brls::Style style,
                     brls::FrameContext* ctx)
{
    brls::Box::draw(vg, x, y, width, height, style, ctx);
    channelNumber->draw(vg, grid->getX() + grid->getWidth(), grid->getY());
}

namespace {

std::vector<std::string> channelNumbers(const std::vector<GuideRow>& rows)
{
    std::vector<std::string> numbers;
    numbers.reserve(rows.size());
    for (const auto& row : rows) {
        numbers.push_back(row.channel.number);
    }
    return numbers;
}

}  // namespace

const GuideRow* GuideView::findChannel(const std::string& typed)
{
    const auto& shown = grid->getRows();
    if (auto index = twinlead::ChannelEntry::find(channelNumbers(shown), typed)) {
        return &shown[*index];
    }
    if (auto index = twinlead::ChannelEntry::find(channelNumbers(allRows), typed)) {
        return &allRows[*index];
    }
    return nullptr;
}

void GuideView::goToChannel(const std::string& typed)
{
    if (auto index = twinlead::ChannelEntry::find(channelNumbers(grid->getRows()), typed)) {
        grid->moveToRow(*index);
        return;
    }
    // The filter keeps its value. The message names the filter that hides the channel.
    if (auto index = twinlead::ChannelEntry::find(channelNumbers(allRows), typed)) {
        brls::Application::notify(
            brls::getStr("main/guide/channel_not_in_filter", allRows[*index].channel.number, filterName()));
        return;
    }
    brls::Application::notify(brls::getStr("main/guide/channel_not_found", typed));
}

GuideView::~GuideView()
{
    twinlead::server_changed()->unsubscribe(serverChanged);
    twinlead::schedule_updated()->unsubscribe(scheduleUpdated);
    twinlead::schedule_changed()->unsubscribe(scheduleChanged);
    twinlead::player_closed()->unsubscribe(playerClosed);
    PlaybackSession::changed()->unsubscribe(previewChanged);
    twinlead::server_lost_changed()->unsubscribe(serverLost);
    twinlead::guide_refresh_requested()->unsubscribe(refreshRequested);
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

void GuideView::askExit()
{
    auto* dialog = new brls::Dialog("hints/exit_hint"_i18n);
    dialog->addButton("hints/cancel"_i18n, []() {});
    dialog->addButton("hints/exit"_i18n, []() { brls::Application::quit(); });
    dialog->open();
}

// The menu of B on a guide without tabs. Each item does what the button of the screen does.
void GuideView::showScreens()
{
    std::vector<std::string> items = {"main/on_now/title"_i18n, "main/recordings/title"_i18n,
                                      "main/search/title"_i18n, "main/settings/title"_i18n, "hints/exit"_i18n};
    static const brls::ControllerButton kButtons[] = {brls::BUTTON_LB, brls::BUTTON_RB, brls::BUTTON_RB,
                                                      brls::BUTTON_START};
    auto* dropdown = new brls::Dropdown(
        platform::text("title"), items,
        [this](int index) {
            if (index < 0 || index > 4) return;
            // Wait until the menu has closed, so that the button goes to the guide.
            brls::sync([this, index]() {
                if (index == 4) {
                    brls::Application::quit();
                    return;
                }
                if (index == 2) {
                    // The search opens above the library, so that L on it goes to the library.
                    brls::Application::pushActivity(new RecordingsActivity(), brls::TransitionAnimation::NONE);
                    style::pushScreen(new SearchActivity());
                    return;
                }
                touch::press(grid, kButtons[index]);
            });
        },
        -1);
    brls::Application::pushActivity(new brls::Activity(dropdown));
}

void GuideView::showFilters()
{
    const std::string& current = twinlead::config().guide_filter;
    // The first items move the time line. The filters follow.
    std::vector<std::string> items = {"main/filter/now"_i18n, "main/filter/plus_24_hours"_i18n};
    constexpr int kTimeItems = 2;
    std::vector<std::string> ids;
    for (twinlead::GuideFilter filter : twinlead::kGuideFilters) {
        items.push_back(filterLabel(filter));
        ids.push_back(twinlead::filter_id(filter));
    }
    for (const auto& collection : collections) {
        items.push_back(collection.name);
        ids.push_back(kCollectionPrefix + collection.slug);
    }
    int selected = kTimeItems;
    for (size_t i = 0; i < ids.size(); i++) {
        if (ids[i] == current) {
            selected = kTimeItems + (int)i;
        }
    }
    // The guide is the first screen, so it exists while the menu is open.
    auto* dropdown = new brls::Dropdown(
        "main/filter/title"_i18n, items,
        [this, ids](int index) {
            if (index == 0) {
                grid->jumpTo((int64_t)std::time(nullptr));
                return;
            }
            if (index == 1) {
                // The same channel, 24 hours later than the focus.
                grid->jumpTo(grid->focusTime() + 24 * 60 * 60);
                return;
            }
            index -= kTimeItems;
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
            for (const auto& airing : row.airings()) {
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
        message = text + "\n" + "main/filter/change_hint"_i18n;
    } else {
        message.clear();
    }
    grid->setEmptyText(message);
    status->setVisibility(brls::Visibility::GONE);
    // The focus stays on its channel when the channel is still in the list.
    std::optional<ChannelKey> focusedChannel;
    if (!resetFocus && !grid->getRows().empty()) {
        focusedChannel = channel_key(grid->getRows()[grid->focusedRowIndex()].channel);
    }
    grid->setRows(std::move(rows), resetFocus);
    if (focusedChannel) {
        const auto& shown = grid->getRows();
        for (size_t i = 0; i < shown.size(); i++) {
            if (channel_key(shown[i].channel) == *focusedChannel) {
                grid->moveToRow(i);
                break;
            }
        }
    }
    if (!grid->getRows().empty()) {
        auto stack = brls::Application::getActivitiesStack();
        if (!stack.empty() && stack.back() == this->getParentActivity()) {
            brls::Application::giveFocus(this->grid);
        }
    }
    updateHeader();
    rowsChangedEvent.fire();
}

void GuideView::focusPlayedChannel()
{
    // The guide takes the channel when it has rows, so that a guide that loads later can use it.
    if (allRows.empty()) {
        return;
    }
    auto channel = twinlead::take_played_channel();
    if (channel.number.empty()) {
        return;
    }
    const auto& rows = grid->getRows();
    for (size_t i = 0; i < rows.size(); i++) {
        // Old settings have only the display number.
        if (channel_key(rows[i].channel) == channel_key(channel) ||
            (channel.id.empty() && channel.device_id.empty() && rows[i].channel.number == channel.number)) {
            grid->focusRowAt(i);
            return;
        }
    }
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
    callbacks.onWatch = [this, key = channel_key(rows[row].channel)]() {
        const auto& current = this->grid->getRows();
        for (size_t i = 0; i < current.size(); i++) {
            if (channel_key(current[i].channel) == key) {
                this->watch(i);
                return;
            }
        }
        // The filter does not show the channel now. Play it alone.
        for (size_t i = 0; i < this->allRows.size(); i++) {
            if (channel_key(this->allRows[i].channel) == key) {
                brls::Application::pushActivity(new PlayerActivity(makeLiveQueue({this->allRows[i]}, 0)),
                                                brls::TransitionAnimation::NONE);
                return;
            }
        }
    };
    callbacks.onFavoriteChanged = [this](const twinlead::GuideChannelInfo& channel, bool favorite) {
        for (auto& item : this->allRows) {
            if (channel_key(item.channel) == channel_key(channel)) {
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
    message = text;
    rowsChangedEvent.fire();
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

    int generation = twinlead::server_generation();
    ASYNC_RETAIN
    brls::async([ASYNC_TOKEN, client, start, generation]() {
        std::vector<twinlead::GuideChannel> guide;
        std::vector<twinlead::ChannelCollection> collections;
        std::string error;
        try {
            guide = client->guide(start, kChunkSeconds);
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
        brls::sync([ASYNC_TOKEN, guide = std::move(guide), collections = std::move(collections), error, start,
                    generation]() mutable {
            ASYNC_RELEASE
            if (generation != twinlead::server_generation()) {
                // The guide of an old server. The load for the new server is on the way.
                brls::Logger::info("Guide: ignore the result from the previous server");
                return;
            }
            if (!error.empty()) {
                brls::Logger::error("Cannot get the guide: {}", error);
                this->showMessage("main/guide/error"_i18n + "\n" + error);
                return;
            }
            // A new schedule. The lists of the old one stay with the player until it plays
            // another queue.
            twinlead::schedule().clear();
            twinlead::schedule().add(guide, start, start + kChunkSeconds);
            std::vector<GuideRow> rows = makeRows(guide);
            if (rows.empty()) {
                this->showMessage("main/guide/empty"_i18n);
                return;
            }
            brls::Logger::info("Guide: {} channels, {} channel collections", rows.size(), collections.size());
            this->loadJobs();
            this->allRows = std::move(rows);
            this->collections = std::move(collections);
            // The focus goes to the grid only when this screen is on top. The player can be open.
            this->applyFilter(false);
            // The new schedule starts now. The time line can be on a later day, which has no
            // programs in the new schedule.
            this->grid->jumpTo((int64_t)std::time(nullptr));
            this->focusPlayedChannel();
        });
    });
}

void GuideView::loadMore(int64_t gapStart, int64_t needed, int64_t gapEnd)
{
    // Get one chunk at the needed time. When the gap ends near it, the chunk ends at the end of
    // the gap, so a scroll back after a jump gets the time before the loaded data.
    int64_t from = needed;
    if (gapEnd != INT64_MAX) {
        from = std::max(gapStart, std::min(needed, gapEnd - kChunkSeconds));
    }
    from -= from % kStepSeconds;
    // The schedule_updated() event tells the grid about the new airings.
    twinlead::request_guide_range(from, kChunkSeconds, needed);
}

void GuideView::refreshCategory()
{
    // Only the categories use the programs on now. A channel collection has its own list.
    const std::string& id = twinlead::config().guide_filter;
    auto filter = twinlead::filter_from_id(id);
    if (!filter || !twinlead::is_category(*filter)) {
        return;
    }
    int64_t t = (int64_t)std::time(nullptr);
    std::vector<ChannelKey> keys;
    for (const auto& row : allRows) {
        const twinlead::Airing* onNow = nullptr;
        for (const auto& airing : row.airings()) {
            if (airing.is_on_at(t)) {
                onNow = &airing;
                break;
            }
        }
        if (twinlead::filter_shows(*filter, row.channel, onNow)) keys.push_back(channel_key(row.channel));
    }
    const auto& shown = grid->getRows();
    bool same = keys.size() == shown.size();
    for (size_t i = 0; same && i < keys.size(); i++) {
        same = keys[i] == channel_key(shown[i].channel);
    }
    if (!same) {
        applyFilter(false);
        const auto& rows = grid->getRows();
        brls::Logger::info("Guide: the programs on now changed the channels of the filter: {} channels. Focus: {}",
                           rows.size(), rows.empty() ? "-" : rows[grid->focusedRowIndex()].channel.number);
    }
}

void GuideView::loadJobs()
{
    auto backend = twinlead::backend();
    if (!backend) {
        return;
    }
    int generation = twinlead::server_generation();
    ASYNC_RETAIN
    brls::async([ASYNC_TOKEN, backend, generation]() {
        std::vector<twinlead::RecordingJob> result;
        std::string error;
        try {
            result = backend->scheduled_recordings();
        } catch (const std::exception& e) {
            error = e.what();
        }
        brls::sync([ASYNC_TOKEN, result = std::move(result), error, generation]() mutable {
            ASYNC_RELEASE
            if (generation != twinlead::server_generation()) {
                return;
            }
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

const twinlead::RecordingJob* GuideView::jobFor(const twinlead::Airing& airing, const std::string& channelId) const
{
    for (const auto& job : jobs) {
        if (job.records(airing, channelId)) {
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
    std::string when = style::clockTime(airing->time) + " \u2013 " + style::clockTime(airing->ends_at()) + "   " +
                       channel.number + " " + channel.name;
    subtitle->setText(line.empty() ? when : line + "      " + when);

    if (const auto* job = jobFor(*airing, channel.id)) {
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
    PlayQueue queue = makeLiveQueue(rows, row);
    // A typed number that the shown channels do not have can come from all channels. The guide
    // is the first screen, so it exists while the player is open.
    queue.findChannel = [this](const std::string& typed, const GuideChannelInfo* exact) -> std::optional<PlayItem> {
        if (exact) {
            for (const auto& row : allRows) {
                if (channel_key(row.channel) == channel_key(*exact)) return makeLiveQueue({row}, 0).items.front();
            }
            return std::nullopt;
        }
        const GuideRow* found = findChannel(typed);
        if (!found) {
            return std::nullopt;
        }
        return makeLiveQueue({*found}, 0).items.front();
    };
    brls::Application::pushActivity(new PlayerActivity(std::move(queue)), brls::TransitionAnimation::NONE);
}

void GuideView::showDetails(size_t row, const twinlead::Airing& airing)
{
    const auto& rows = grid->getRows();
    if (row >= rows.size()) {
        return;
    }
    auto onWatch = [this, row]() { this->watch(row); };
    const twinlead::RecordingJob* job = jobFor(airing, rows[row].channel.id);
    std::optional<twinlead::RecordingJob> current = job ? std::optional<twinlead::RecordingJob>(*job) : std::nullopt;
    auto onJobsChanged = [this]() { this->loadJobs(); };
    style::pushScreen(new ProgramActivity(rows[row].channel, airing, current, onWatch, onJobsChanged));
}

}  // namespace twinlead
