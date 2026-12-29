#include "view/settings_view.hpp"

#include "app_config.hpp"
#include "twinlead/text_format.hpp"
#include "ui/disk_cache.hpp"
#include "ui/style.hpp"
#include "view/recordings_view.hpp"
#include "view/search_view.hpp"
#include "view/server_view.hpp"

using namespace brls::literals;

namespace twinlead {
namespace {

constexpr const char* kProjectUrl = "github.com/rickz0rz/twinlead";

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

brls::DetailCell* addRow(brls::Box* box, const std::string& title, std::function<void()> action)
{
    auto* cell = new brls::DetailCell();
    cell->setText(title);
    // A long value, such as a server address, must not cut the title.
    // The value becomes shorter and ends with an ellipsis.
    cell->title->setShrink(0);
    cell->detail->setShrink(1);
    cell->detail->setSingleLine(true);
    // The hint says "Select", as on the guide and in the Xbox and Windows app.
    cell->registerAction("main/guide/details"_i18n, brls::BUTTON_A, [action](brls::View*) {
        action();
        return true;
    }, false, false, brls::SOUND_CLICK);
    box->addView(cell);
    return cell;
}

std::string serverText()
{
    const auto& config = twinlead::config();
    if (config.server_url.empty()) {
        return "main/about/no_server"_i18n;
    }
    return config.server_name.empty() ? config.server_url : config.server_name;
}

// Closes the given number of screens without a fade, then calls done.
void closeScreens(size_t count, std::function<void()> done)
{
    if (count == 0) {
        done();
        return;
    }
    brls::Application::popActivity(brls::TransitionAnimation::NONE,
                                   [count, done]() { closeScreens(count - 1, done); });
}

// Makes the screens again with the new theme. Borealis keeps the focused view of each screen
// below the top screen, so it is not safe to make those screens again in place. Thus the library
// and the settings close, the guide is made again, and then the library and the settings open
// again. Wait until the theme menu has closed: Borealis gives the focus back to the screen below
// when a menu closes.
void rebuildWithTheme(const std::string& id, size_t screens, int tries = 0)
{
    auto stack = brls::Application::getActivitiesStack();
    if (stack.size() > screens && tries < 600) {
        brls::sync([id, screens, tries]() { rebuildWithTheme(id, screens, tries + 1); });
        return;
    }
    if (stack.empty()) {
        return;
    }
    size_t above = stack.size() - 1;
    closeScreens(above, [id, above]() {
        std::string error = style::applyTheme(id);
        if (!error.empty()) {
            brls::Application::notify(brls::getStr("main/theme/error", id, error));
        }
        brls::Activity* root = brls::Application::getActivitiesStack().front();
        brls::View* content = root->createContentView();
        // Move the focus to the new screen before the old screen is deleted. giveFocus() calls
        // the view that has the focus.
        brls::Application::giveFocus(content);
        root->setContentView(content);
        content->willAppear(true);
        // The theme menu opens only from the settings, which are above the library and the search.
        if (above >= 1) {
            brls::Application::pushActivity(new RecordingsActivity(), brls::TransitionAnimation::NONE);
        }
        if (above >= 2) {
            brls::Application::pushActivity(new SearchActivity(), brls::TransitionAnimation::NONE);
        }
        if (above >= 3) {
            brls::Application::pushActivity(new SettingsActivity(), brls::TransitionAnimation::NONE);
        }
    });
}

}  // namespace

void showThemes()
{
    auto list = style::themes();
    std::vector<std::string> items;
    size_t current = 0;
    std::string configured = twinlead::config().theme.empty() ? "dark" : twinlead::config().theme;
    for (size_t i = 0; i < list.size(); i++) {
        items.push_back(list[i].error.empty() ? list[i].label : brls::getStr("main/theme/broken", list[i].label));
        if (list[i].id == configured) {
            current = i;
        }
    }
    size_t screens = brls::Application::getActivitiesStack().size();
    auto* dropdown = new brls::Dropdown(
        "main/theme/title"_i18n, items,
        [list, screens](int selected) {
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
            brls::sync([id, screens]() { rebuildWithTheme(id, screens); });
        },
        (int)current);
    brls::Application::pushActivity(new brls::Activity(dropdown));
}

SettingsView::SettingsView()
{
    this->setAxis(brls::Axis::COLUMN);
    this->setPadding(26, 40, 0, 40);
    this->setGrow(1);

    // A theme with tabs shows the header. Other themes show a title.
    if (style::layout().header == twinlead::theme::HeaderStyle::Tabs) {
        header = new GuideHeader();
        header->setHeight(56);
        header->setMarginBottom(14);
        header->setCurrent(GuideHeader::Tab::Settings);
        this->addView(header);
        addServerLostStrip(header);
    } else {
        auto* title = addLabel(this, "main/settings/title"_i18n, 32, style::text(), 14);
        addServerLostStrip(title);
    }

    auto* columns = new brls::Box(brls::Axis::ROW);
    columns->setGrow(1);
    this->addView(columns);

    // The settings on the left.
    auto* rows = new brls::Box(brls::Axis::COLUMN);
    rows->setWidth(500);
    rows->setMarginTop(10);
    columns->addView(rows);
    server = addRow(rows, "main/guide/change_server"_i18n, []() { style::pushScreen(new ServerActivity(false)); });
    theme = addRow(rows, "main/theme/title"_i18n, []() { showThemes(); });
    addRow(rows, "main/guide/refresh"_i18n, []() {
        // Go back to the guide, so that the person sees it load.
        twinlead::guide_refresh_requested()->fire();
        brls::sync([]() { style::popScreens(3); });
    })->detail->setVisibility(brls::Visibility::GONE);
    auto notifySaveError = []() {
        brls::Application::notify(brls::getStr("main/server/save_error", twinlead::config().config_path));
    };
    if (style::layout().channel_cell == twinlead::theme::ChannelCellStyle::NumberName) {
        // Only a theme that shows channel names has this row.
        logos = addRow(rows, "main/settings/always_logos"_i18n, [this, notifySaveError]() {
            if (!twinlead::save_always_show_logos(!twinlead::config().always_show_logos)) {
                notifySaveError();
            }
            updateRows();
        });
    }
    // Plex lineups can have numbers such as "002". The row shows the current format. It is for a
    // Plex server only.
    channelNumbers = addRow(rows, "main/guide/channel_numbers"_i18n, [this, notifySaveError]() {
        if (!twinlead::save_plex_channel_zeros(!twinlead::config().plex_channel_zeros)) {
            notifySaveError();
        }
        updateRows();
    });
    // These rows are for a Channels DVR server only. updateRows() shows them.
    streamFormat = addRow(rows, "main/settings/stream_format"_i18n, [this, notifySaveError]() {
        std::vector<std::string> items = {
            "main/settings/stream_original"_i18n + ": " + "main/settings/stream_original_hint"_i18n,
            "main/settings/stream_transcoded"_i18n + ": " + "main/settings/stream_transcoded_hint"_i18n,
        };
        int selected = twinlead::config().stream_format == "hls" ? 1 : 0;
        auto* dropdown = new brls::Dropdown(
            "main/settings/stream_format"_i18n, items,
            [this, notifySaveError](int index) {
                if (index < 0 || index > 1) return;
                if (!twinlead::save_stream_format(index == 1 ? "hls" : "")) {
                    notifySaveError();
                }
                updateRows();
            },
            selected);
        brls::Application::pushActivity(new brls::Activity(dropdown));
    });
    skipCommercials = addRow(rows, "main/settings/skip_commercials"_i18n, [this, notifySaveError]() {
        if (!twinlead::save_skip_commercials(!twinlead::config().skip_commercials)) {
            notifySaveError();
        }
        updateRows();
    });
    auto* cache = addRow(rows, "main/guide/clear_cache"_i18n, []() {
        // Deleting many files on the SD card takes time. A thread deletes them.
        brls::async([]() {
            DiskCache::instance().clear();
            brls::sync([]() { brls::Application::notify("main/guide/cache_cleared"_i18n); });
        });
    });
    // The row has no value. Without this, the empty value takes space from the title.
    cache->detail->setVisibility(brls::Visibility::GONE);

    // The About text on the right.
    auto* about = new brls::Box(brls::Axis::COLUMN);
    about->setGrow(1);
    about->setMarginLeft(50);
    about->setMarginTop(14);
    columns->addView(about);
    // The same order and text as in the Xbox and Windows app.
    addLabel(about, "main/about/title"_i18n, 26, style::text(), 0);
    addLabel(about, std::string("twinlead  \u00b7  ") + brls::getStr("main/about/version", APP_VERSION), 18,
             style::secondaryText(), 4);
    addLabel(about, "main/about/tagline"_i18n, 17, style::text(), 4);
    aboutServerType = addLabel(about, "", 18, style::secondaryText(), 20);
    aboutServer = addLabel(about, "", 17, style::text(), 4);
    aboutServerUrl = addLabel(about, "", 17, style::text(), 0);
    aboutRecording = addLabel(about, "", 17, style::text(), 8);
    aboutRecording->setVisibility(brls::Visibility::GONE);
    addLabel(about, "main/about/unofficial"_i18n, 17, style::text(), 20);
    addLabel(about, "main/about/project"_i18n + ": " + kProjectUrl, 17, style::text(), 8);
    addLabel(about, "main/about/libraries"_i18n, 17, style::text(), 8);

    // L goes to the search tab, the tab on the left of this one. B and + go to the guide.
    this->registerAction("main/search/title"_i18n, brls::BUTTON_LB, [](brls::View*) {
        style::popScreen();
        return true;
    });
    this->registerAction("main/guide/title"_i18n, brls::BUTTON_START, [](brls::View*) {
        style::popScreens(3);
        return true;
    });

    // A change of the server closes the server screens and comes back here.
    serverChanged = twinlead::server_changed()->subscribe([this]() { updateRows(); });
    updateRows();
}

SettingsView::~SettingsView() { twinlead::server_changed()->unsubscribe(serverChanged); }

void SettingsView::loadRecordingSettings()
{
    aboutRecording->setVisibility(brls::Visibility::GONE);
    auto backend = twinlead::backend();
    if (!backend) {
        return;
    }
    ASYNC_RETAIN
    brls::async([ASYNC_TOKEN, backend]() {
        twinlead::RecordingSettings settings;
        try {
            settings = backend->recording_settings();
        } catch (const std::exception& e) {
            // The rest of the About text does not need it.
            brls::Logger::warning("Cannot get the recording settings: {}", e.what());
        }
        brls::sync([ASYNC_TOKEN, backend, settings]() {
            ASYNC_RELEASE
            if (backend != twinlead::backend()) {
                return;
            }
            std::string text;
            if (settings.padding) {
                const auto& padding = *settings.padding;
                std::string value = padding.start_seconds <= 0 && padding.end_seconds <= 0
                                        ? "main/settings/padding_none"_i18n
                                        : brls::getStr("main/settings/padding_value",
                                                       twinlead::format_minutes(padding.start_seconds),
                                                       twinlead::format_minutes(padding.end_seconds));
                text += "main/settings/padding"_i18n + ": " + value;
            }
            if (settings.disk) {
                text += (text.empty() ? "" : "\n") + "main/settings/free_space"_i18n + ": " +
                        brls::getStr("main/settings/free_space_value", twinlead::format_bytes(settings.disk->free),
                                     twinlead::format_bytes(settings.disk->total));
            }
            this->aboutRecording->setText(text);
            this->aboutRecording->setVisibility(text.empty() ? brls::Visibility::GONE : brls::Visibility::VISIBLE);
        });
    });
}

void SettingsView::updateRows()
{
    const auto& config = twinlead::config();
    // An address without "http://" fits in the row. The About text shows the full address.
    std::string serverName = serverText();
    if (serverName.rfind("http://", 0) == 0) {
        serverName.erase(0, 7);
    }
    server->setDetailText(serverName);
    theme->setDetailText(style::themeLabel(config.theme));
    // A change of the server can change the rows of the server type.
    bool plex = !config.server_url.empty() && config.server_type == "plex";
    channelNumbers->setVisibility(plex ? brls::Visibility::VISIBLE : brls::Visibility::GONE);
    streamFormat->setVisibility(config.server_url.empty() ? brls::Visibility::GONE : brls::Visibility::VISIBLE);
    skipCommercials->setVisibility(config.server_url.empty() ? brls::Visibility::GONE : brls::Visibility::VISIBLE);
    channelNumbers->setDetailText(config.plex_channel_zeros ? "002" : "2");
    if (logos) {
        logos->setDetailText(config.always_show_logos ? "main/player/on"_i18n : "main/player/off"_i18n);
    }
    streamFormat->setDetailText(config.stream_format == "hls" ? "main/settings/stream_transcoded"_i18n
                                                                     : "main/settings/stream_original"_i18n);
    skipCommercials->setDetailText(config.skip_commercials ? "main/player/on"_i18n : "main/player/off"_i18n);
    std::string name = config.server_url.empty()    ? "main/about/no_server"_i18n
                       : config.server_name.empty() ? config.server_url
                                                    : config.server_name;
    aboutServer->setText(name);
    bool showUrl = !config.server_url.empty() && !config.server_name.empty();
    aboutServerUrl->setText(showUrl ? config.server_url : "");
    aboutServerUrl->setVisibility(showUrl ? brls::Visibility::VISIBLE : brls::Visibility::GONE);
    loadRecordingSettings();
    // For a Channels DVR server, show the version of the server after its name, as the Xbox and Windows app does.
    auto client = twinlead::client();
    if (client && !config.server_name.empty()) {
        std::string url = config.server_url;
        ASYNC_RETAIN
        brls::async([ASYNC_TOKEN, client, url]() {
            std::string version;
            try {
                version = client->server_status().version;
            } catch (const std::exception& e) {
                brls::Logger::error("Cannot get the server version: {}", e.what());
            }
            brls::sync([ASYNC_TOKEN, url, version]() {
                ASYNC_RELEASE
                const auto& config = twinlead::config();
                // Ignore the result if the server changed while the request ran.
                if (version.empty() || config.server_url != url) {
                    return;
                }
                this->aboutServer->setText(config.server_name + "  \u00b7  " + version);
            });
        });
    }
    // The heading is the type of the server, with the names of the server screen.
    std::string type = "main/about/server"_i18n;
    if (!config.server_url.empty()) {
        type = config.server_type == "plex"       ? "main/server/plex"_i18n
               : config.server_type == "jellyfin" ? "main/server/jellyfin"_i18n
                                                  : "main/server/channels"_i18n;
    }
    aboutServerType->setText(type);
}

brls::View* SettingsActivity::createContentView()
{
    // B goes to the guide, under the library and the search. Its hint is hidden, as on the library.
    auto* frame = style::screenFrame(new SettingsView(), false);
    frame->registerAction("", brls::BUTTON_B, [](brls::View*) {
        style::popScreens(3);
        return true;
    }, true);
    return frame;
}

}  // namespace twinlead
