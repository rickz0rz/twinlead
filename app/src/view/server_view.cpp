#include "view/server_view.hpp"

#include <functional>
#include <memory>

#include "app_config.hpp"
#include "ui/style.hpp"
#include "view/jellyfin_view.hpp"
#include "view/plex_view.hpp"

using namespace brls::literals;

namespace twinlead {
namespace {

// The time that the search waits for responses.
constexpr int kSearchMilliseconds = 3000;

brls::Label* makeLabel(const std::string& text, float size, NVGcolor color)
{
    auto* label = new brls::Label();
    label->setText(text);
    label->setFontSize(size);
    label->setTextColor(color);
    return label;
}

}  // namespace

ServerView::ServerView(bool firstRun)
{
    this->setAxis(brls::Axis::COLUMN);
    this->setPadding(40, 80, 30, 80);
    this->setGrow(1);

    this->addView(makeLabel("main/server/title"_i18n, 32, style::text()));
    auto* intro = makeLabel("main/server/intro"_i18n, 20, style::secondaryText());
    intro->setMarginTop(10);
    intro->setMarginBottom(14);
    this->addView(intro);

    // The saved servers and the server types scroll together, because the list can be long.
    auto* scroll = new brls::ScrollingFrame();
    scroll->setGrow(1);
    auto* content = new brls::Box(brls::Axis::COLUMN);
    saved = new brls::Box(brls::Axis::COLUMN);
    content->addView(saved);
    types = new brls::Box(brls::Axis::COLUMN);
    content->addView(types);
    scroll->setContentView(content);
    this->addView(scroll);

    // The detail text of the type of the current server shows its name.
    const auto& config = twinlead::config();
    std::string current;
    if (!config.server_url.empty()) {
        current = "main/server/current"_i18n + ": " + (config.server_name.empty() ? config.server_url : config.server_name);
    }
    bool plexCurrent = config.server_type == "plex";
    bool channelsCurrent = config.server_type.empty() || config.server_type == "channels";

    auto* channels = new brls::DetailCell();
    channels->setText("main/server/channels"_i18n);
    channels->setDetailText(!current.empty() && channelsCurrent ? current : "main/server/channels_detail"_i18n);
    channels->registerClickAction([](brls::View*) {
        style::pushScreen(new ChannelsServerActivity());
        return true;
    });
    auto* plex = new brls::DetailCell();
    plex->setText("main/server/plex"_i18n);
    plex->setDetailText(!current.empty() && plexCurrent ? current : "main/server/plex_detail"_i18n);
    plex->registerClickAction([](brls::View*) {
        style::pushScreen(new PlexSignInActivity());
        return true;
    });
    auto* jellyfin = new brls::DetailCell();
    jellyfin->setText("main/server/jellyfin"_i18n);
    jellyfin->setDetailText(!current.empty() && config.server_type == "jellyfin" ? current
                                                                                : "main/server/jellyfin_detail"_i18n);
    jellyfin->registerClickAction([](brls::View*) {
        style::pushScreen(new JellyfinServerActivity());
        return true;
    });
    types->addView(channels);
    types->addView(jellyfin);
    types->addView(plex);
    fillSaved(-1);

    if (firstRun) {
        // There is no screen to go back to, so + closes the app. ServerActivity disables B.
        this->registerAction("main/server/exit"_i18n, brls::BUTTON_START, [](brls::View*) {
            brls::Application::quit();
            return true;
        });
    }
}

namespace {

std::string typeName(const std::string& type)
{
    if (type == "plex") return "main/server/plex"_i18n;
    if (type == "jellyfin") return "main/server/jellyfin"_i18n;
    return "main/server/channels"_i18n;
}

std::string serverTitle(const twinlead::SavedServer& server) { return server.name.empty() ? server.url : server.name; }

}  // namespace

void ServerView::fillSaved(int focusIndex)
{
    saved->clearViews();
    const auto& servers = twinlead::config().servers;
    if (servers.empty()) {
        types->setMarginTop(0);
        if (focusIndex >= 0) {
            // The last saved server is gone.
            brls::Application::giveFocus(types->getChildren().front());
        }
        return;
    }
    auto* title = makeLabel("main/servers/saved"_i18n, 24, style::text());
    title->setMarginBottom(8);
    saved->addView(title);
    auto current = twinlead::current_server();
    for (size_t i = 0; i < servers.size(); i++) {
        const auto& server = servers[i];
        bool isCurrent = !current.url.empty() && twinlead::same_server(server, current);
        auto* cell = new brls::DetailCell();
        cell->setText(serverTitle(server));
        cell->setDetailText(isCurrent ? "main/server/current"_i18n + "  \u00b7  " + typeName(server.type)
                                      : typeName(server.type));
        cell->title->setShrink(1);
        cell->title->setSingleLine(true);
        cell->detail->setMaxWidth(500);
        cell->detail->setShrink(0);
        cell->registerAction("main/guide/details"_i18n, brls::BUTTON_A, [this, server](brls::View*) {
            openSaved(server);
            return true;
        }, false, false, brls::SOUND_CLICK);
        cell->registerAction("main/servers/forget"_i18n, brls::BUTTON_X, [this, i](brls::View*) {
            askForget(i);
            return true;
        });
        saved->addView(cell);
        if ((int)i == focusIndex) {
            brls::Application::giveFocus(cell);
        }
    }
    types->setMarginTop(24);
    if (focusIndex >= (int)servers.size()) {
        brls::Application::giveFocus(saved->getChildren().back());
    }
}

void ServerView::openSaved(const twinlead::SavedServer& server)
{
    auto current = twinlead::current_server();
    if (!current.url.empty() && twinlead::same_server(server, current)) {
        // The current server: go back to the screen that opened this one.
        twinlead::closeServerScreens();
        return;
    }
    // A Plex or Jellyfin server needs a token. Without one, the sign-in opens.
    if (server.token.empty() && server.type == "plex") {
        style::pushScreen(new PlexSignInActivity());
        return;
    }
    if (server.token.empty() && server.type == "jellyfin") {
        style::pushScreen(new JellyfinSignInActivity(server.url, server.name));
        return;
    }
    if (!twinlead::use_saved_server(server)) {
        brls::Application::notify(brls::getStr("main/server/save_error", twinlead::config().config_path));
    }
    twinlead::closeServerScreens();
}

void ServerView::askForget(size_t index)
{
    const auto& servers = twinlead::config().servers;
    if (index >= servers.size()) {
        return;
    }
    auto server = servers[index];
    auto* dialog = new brls::Dialog(brls::getStr("main/servers/forget_confirm", serverTitle(server)));
    dialog->addButton("hints/cancel"_i18n, []() {});
    dialog->addButton("main/servers/forget"_i18n, [this, server, index]() {
        if (!twinlead::forget_saved_server(server)) {
            brls::Application::notify(brls::getStr("main/server/save_error", twinlead::config().config_path));
        }
        // Wait until the dialog has closed, then move the focus to the next row.
        brls::sync([this, index]() { fillSaved((int)index); });
    });
    dialog->open();
}

brls::View* ServerActivity::createContentView()
{
    auto* frame = style::screenFrame(new ServerView(firstRun));
    if (firstRun) {
        // Replace the Back action of the frame: without a server, there is no screen to go back to.
        frame->registerAction("", brls::BUTTON_B, [](brls::View*) { return true; }, true);
    }
    return frame;
}

void closeServerScreens()
{
    // Do it on the next frame: a view must not delete itself during its own action.
    brls::sync([]() {
        auto stack = brls::Application::getActivitiesStack();
        size_t count = 0;
        for (size_t i = 0; i < stack.size(); i++) {
            if (dynamic_cast<ServerActivity*>(stack[i])) {
                count = stack.size() - i;
                break;
            }
        }
        auto pop = std::make_shared<std::function<void(size_t)>>();
        *pop = [pop](size_t remaining) {
            if (remaining == 0) {
                return;
            }
            brls::Application::popActivity(brls::TransitionAnimation::NONE, [pop, remaining]() { (*pop)(remaining - 1); });
        };
        (*pop)(count);
    });
}

ChannelsServerView::ChannelsServerView()
{
    this->setAxis(brls::Axis::COLUMN);
    this->setPadding(40, 80, 30, 80);
    this->setGrow(1);

    this->addView(makeLabel("main/server/channels"_i18n, 32, style::text()));
    auto* intro = makeLabel("main/server/channels_intro"_i18n, 20, style::secondaryText());
    intro->setMarginTop(10);
    this->addView(intro);
    status = makeLabel("", 20, style::text());
    status->setMarginTop(24);
    status->setMarginBottom(12);
    this->addView(status);

    auto* scroll = new brls::ScrollingFrame();
    scroll->setGrow(1);
    auto* content = new brls::Box(brls::Axis::COLUMN);
    list = new brls::Box(brls::Axis::COLUMN);
    content->addView(list);
    // These items stay. Only the list of servers above them changes.
    enterCell = addCell("main/server/enter"_i18n, "", [this]() { enterAddress(); });
    content->addView(enterCell);
    content->addView(addCell("main/server/search"_i18n, "", [this]() { search(); }));
    scroll->setContentView(content);
    this->addView(scroll);

    this->registerAction("main/server/search"_i18n, brls::BUTTON_Y, [this](brls::View*) {
        search();
        return true;
    });

    search();
}

brls::DetailCell* ChannelsServerView::addCell(const std::string& title, const std::string& detail, std::function<void()> action)
{
    auto* cell = new brls::DetailCell();
    cell->setText(title);
    cell->setDetailText(detail);
    cell->registerClickAction([this, action](brls::View*) {
        if (!busy) {
            action();
        }
        return true;
    });
    return cell;
}

void ChannelsServerView::setStatus(const std::string& text) { status->setText(text); }

void ChannelsServerView::search()
{
    if (busy) {
        return;
    }
    busy = true;
    setStatus("main/server/searching"_i18n);

    ASYNC_RETAIN
    brls::async([ASYNC_TOKEN]() {
        std::vector<twinlead::channelsdvr::DiscoveredServer> servers;
        std::string error;
        try {
            servers = twinlead::channelsdvr::discover_servers(kSearchMilliseconds);
        } catch (const std::exception& e) {
            error = e.what();
        }
        brls::sync([ASYNC_TOKEN, servers = std::move(servers), error]() {
            ASYNC_RELEASE
            this->busy = false;
            if (!error.empty()) {
                brls::Logger::error("Cannot search for servers: {}", error);
            }
            brls::Logger::info("Search: {} servers", servers.size());
            for (const auto& server : servers) {
                brls::Logger::info("Server \"{}\" at {} ({})", server.name, server.url(), server.version);
            }
            this->showServers(servers);
        });
    });
}

void ChannelsServerView::showServers(const std::vector<twinlead::channelsdvr::DiscoveredServer>& servers)
{
    // The focus can be on a server cell only when the search started from Y. Move it first.
    brls::View* focus = brls::Application::getCurrentFocus();
    bool focusOnEnter = focus == enterCell;
    bool focusInList = false;
    for (brls::View* view = focus; view; view = view->getParent()) {
        if (view == list) {
            focusInList = true;
        }
    }
    if (focusInList) {
        brls::Application::giveFocus(enterCell);
    }
    list->clearViews();

    const std::string& current = twinlead::config().server_url;
    for (const auto& server : servers) {
        std::string url = server.url();
        std::string detail = server.address + ":" + std::to_string(server.port);
        if (url == current) {
            detail = "main/server/current"_i18n + "   " + detail;
        }
        list->addView(addCell(server.name, detail, [this, url, name = server.name]() { connect(url, name); }));
    }

    if (servers.empty()) {
        setStatus("main/server/none"_i18n);
    } else {
        setStatus("main/server/found"_i18n);
    }
    // When the person did not move the focus, put it on the first server.
    if (!servers.empty() && (focusOnEnter || focusInList)) {
        brls::Application::giveFocus(list->getChildren().front());
    }
}

void ChannelsServerView::enterAddress()
{
    std::string initial = twinlead::config().server_url;
    brls::Application::getImeManager()->openForText(
        [this](std::string text) {
            std::string url = twinlead::channelsdvr::normalize_server_url(text);
            if (url.empty()) {
                return;
            }
            connect(url, "");
        },
        "main/server/enter"_i18n, "main/server/enter_hint"_i18n, 128, initial);
}

void ChannelsServerView::connect(const std::string& url, const std::string& name)
{
    if (busy) {
        return;
    }
    busy = true;
    setStatus(brls::getStr("main/server/connecting", url));

    ASYNC_RETAIN
    brls::async([ASYNC_TOKEN, url, name]() {
        std::string error;
        try {
            twinlead::channelsdvr::Client client(url);
            auto status = client.server_status();
            brls::Logger::info("Server {} answers: {} {}", url, status.name, status.version);
        } catch (const std::exception& e) {
            error = e.what();
        }
        brls::sync([ASYNC_TOKEN, url, name, error]() {
            ASYNC_RELEASE
            this->busy = false;
            if (!error.empty()) {
                brls::Logger::error("Server {} does not answer: {}", url, error);
                this->setStatus(brls::getStr("main/server/error", url) + "\n" + error);
                return;
            }
            if (!twinlead::use_server(url, name)) {
                brls::Application::notify(brls::getStr("main/server/save_error", twinlead::config().config_path));
            }
            closeServerScreens();
        });
    });
}

brls::View* ChannelsServerActivity::createContentView() { return style::screenFrame(new ChannelsServerView()); }

}  // namespace twinlead
