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
    intro->setMarginBottom(24);
    this->addView(intro);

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
    this->addView(channels);
    this->addView(jellyfin);
    this->addView(plex);

    if (firstRun) {
        // There is no screen to go back to, so + closes the app. ServerActivity disables B.
        this->registerAction("main/server/exit"_i18n, brls::BUTTON_START, [](brls::View*) {
            brls::Application::quit();
            return true;
        });
    }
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
