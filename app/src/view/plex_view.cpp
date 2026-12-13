#include "view/plex_view.hpp"

#include <algorithm>

#include "app_config.hpp"
#include "ui/style.hpp"

using namespace brls::literals;

namespace twinlead {
namespace {

// plex.tv permits one check of a code each second. Two seconds is sufficient for a person.
constexpr long kCheckMilliseconds = 2000;

brls::Label* makeLabel(const std::string& text, float size, NVGcolor color)
{
    auto* label = new brls::Label();
    label->setText(text);
    label->setFontSize(size);
    label->setTextColor(color);
    return label;
}

std::shared_ptr<twinlead::CurlTransport> quickTransport()
{
    // An address that does not answer must not stop the search for a long time.
    auto transport = std::make_shared<twinlead::CurlTransport>();
    transport->connect_timeout_seconds = 4;
    transport->timeout_seconds = 15;
    return transport;
}

// The addresses to try, in the order of the server list: local, then remote, then the relay. A
// local https address has a plex.direct name. Some routers do not resolve such names to local
// addresses, so the plain http address follows it.
std::vector<std::string> addresses(const twinlead::plex::Server& server)
{
    std::vector<std::string> result;
    auto add = [&result](const std::string& url) {
        if (!url.empty() && std::find(result.begin(), result.end(), url) == result.end()) {
            result.push_back(url);
        }
    };
    for (const auto& connection : server.connections) {
        add(connection.uri);
        if (connection.local && connection.protocol == "https" && !connection.address.empty() && connection.port > 0) {
            add("http://" + connection.address + ":" + std::to_string(connection.port));
        }
    }
    return result;
}

struct ConnectResult {
    std::string url;
    std::string error;
    bool noDvr = false;
};

ConnectResult findAddress(const twinlead::plex::Server& server, const twinlead::plex::ClientInfo& info)
{
    ConnectResult result;
    for (const auto& url : addresses(server)) {
        try {
            twinlead::plex::Client client(url, server.access_token, info, quickTransport());
            auto dvrs = client.dvrs();
            brls::Logger::info("Plex server \"{}\" answers at {}: {} DVRs", server.name, url, dvrs.size());
            if (dvrs.empty()) {
                result.noDvr = true;
                return result;
            }
            result.url = url;
            return result;
        } catch (const std::exception& e) {
            brls::Logger::warning("Plex server \"{}\" does not answer at {}: {}", server.name, url, e.what());
            result.error = e.what();
        }
    }
    return result;
}

}  // namespace

PlexSignInView::PlexSignInView()
{
    this->setAxis(brls::Axis::COLUMN);
    this->setPadding(40, 80, 30, 80);
    this->setGrow(1);
    // The frame needs a focusable view for its Back action while no server shows.
    this->setFocusable(true);
    this->setHideHighlight(true);

    info = twinlead::plex_client_info();

    this->addView(makeLabel("main/plex/title"_i18n, 32, style::text()));
    intro = makeLabel("main/plex/intro"_i18n, 20, style::secondaryText());
    intro->setMarginTop(10);
    this->addView(intro);
    code = makeLabel("", 64, style::text());
    code->setMarginTop(16);
    this->addView(code);
    status = makeLabel("", 20, style::text());
    status->setMarginTop(16);
    status->setMarginBottom(12);
    this->addView(status);

    auto* scroll = new brls::ScrollingFrame();
    scroll->setGrow(1);
    list = new brls::Box(brls::Axis::COLUMN);
    scroll->setContentView(list);
    this->addView(scroll);

    auto* notice = makeLabel("main/plex/notice"_i18n, 16, style::secondaryText());
    notice->setMarginTop(12);
    this->addView(notice);

    this->registerAction("main/plex/new_code"_i18n, brls::BUTTON_Y, [this](brls::View*) {
        if (token.empty()) {
            newCode();
        }
        return true;
    });

    newCode();
}

PlexSignInView::~PlexSignInView()
{
    *alive = false;
    if (checkScheduled) {
        brls::cancelDelay(checkTask);
    }
}

void PlexSignInView::setStatus(const std::string& text) { status->setText(text); }

void PlexSignInView::newCode()
{
    if (busy) {
        return;
    }
    busy = true;
    if (checkScheduled) {
        brls::cancelDelay(checkTask);
        checkScheduled = false;
    }
    code->setText("");
    setStatus("main/plex/getting_code"_i18n);

    auto viewAlive = alive;
    auto clientInfo = info;
    brls::async([this, viewAlive, clientInfo]() {
        twinlead::plex::Pin result;
        std::string error;
        try {
            result = twinlead::plex::Account(clientInfo, quickTransport()).create_pin();
        } catch (const std::exception& e) {
            error = e.what();
        }
        brls::sync([this, viewAlive, result, error]() {
            if (!*viewAlive) {
                return;
            }
            this->busy = false;
            if (!error.empty()) {
                brls::Logger::error("Cannot get a Plex code: {}", error);
                this->setStatus("main/plex/code_error"_i18n + "\n" + error);
                return;
            }
            brls::Logger::info("Plex code {} (PIN {})", result.code, result.id);
            this->pin = result;
            this->code->setText(result.code);
            this->setStatus("main/plex/waiting"_i18n);
            this->scheduleCheck();
        });
    });
}

void PlexSignInView::scheduleCheck()
{
    checkScheduled = true;
    auto viewAlive = alive;
    checkTask = brls::delay(kCheckMilliseconds, [this, viewAlive]() {
        if (*viewAlive) {
            this->checkScheduled = false;
            this->checkCode();
        }
    });
}

void PlexSignInView::checkCode()
{
    auto viewAlive = alive;
    auto clientInfo = info;
    int64_t pinId = pin.id;
    brls::async([this, viewAlive, clientInfo, pinId]() {
        twinlead::plex::Pin result;
        bool expired = false;
        std::string error;
        try {
            result = twinlead::plex::Account(clientInfo, quickTransport()).check_pin(pinId);
        } catch (const twinlead::ApiError& e) {
            // plex.tv deletes a code when it expires.
            expired = e.status() == 404;
            error = e.what();
        } catch (const std::exception& e) {
            error = e.what();
        }
        brls::sync([this, viewAlive, result, expired, error, pinId]() {
            if (!*viewAlive || pinId != this->pin.id) {
                return;
            }
            if (expired) {
                brls::Logger::info("The Plex code expired. Get a new code.");
                this->newCode();
                return;
            }
            if (!error.empty()) {
                // A network problem can go away. Try again.
                brls::Logger::warning("Cannot check the Plex code: {}", error);
                this->scheduleCheck();
                return;
            }
            if (!result.claimed()) {
                this->scheduleCheck();
                return;
            }
            brls::Logger::info("Signed in to Plex");
            this->token = result.auth_token;
            this->code->setText("");
            this->code->setVisibility(brls::Visibility::GONE);
            this->intro->setVisibility(brls::Visibility::GONE);
            this->loadServers();
        });
    });
}

void PlexSignInView::loadServers()
{
    busy = true;
    setStatus("main/plex/loading_servers"_i18n);
    auto viewAlive = alive;
    auto clientInfo = info;
    std::string accountToken = token;
    brls::async([this, viewAlive, clientInfo, accountToken]() {
        std::vector<twinlead::plex::Server> servers;
        std::string error;
        try {
            servers = twinlead::plex::Account(clientInfo, quickTransport()).servers(accountToken);
        } catch (const std::exception& e) {
            error = e.what();
        }
        brls::sync([this, viewAlive, servers, error]() {
            if (!*viewAlive) {
                return;
            }
            this->busy = false;
            if (!error.empty()) {
                brls::Logger::error("Cannot get the Plex servers: {}", error);
                this->setStatus("main/plex/servers_error"_i18n + "\n" + error);
                return;
            }
            brls::Logger::info("Plex servers: {}", servers.size());
            this->showServers(servers);
        });
    });
}

void PlexSignInView::showServers(const std::vector<twinlead::plex::Server>& servers)
{
    list->clearViews();
    if (servers.empty()) {
        setStatus("main/plex/no_servers"_i18n);
        return;
    }
    setStatus("main/plex/servers"_i18n);
    for (const auto& server : servers) {
        auto* cell = new brls::DetailCell();
        cell->setText(server.name);
        cell->setDetailText(server.owned ? "main/plex/owned"_i18n : "main/plex/shared"_i18n);
        cell->registerClickAction([this, server](brls::View*) {
            if (!busy) {
                connect(server);
            }
            return true;
        });
        list->addView(cell);
    }
    brls::Application::giveFocus(list->getChildren().front());
}

void PlexSignInView::connect(const twinlead::plex::Server& server)
{
    busy = true;
    setStatus(brls::getStr("main/plex/connecting", server.name));
    auto viewAlive = alive;
    auto clientInfo = info;
    brls::async([this, viewAlive, clientInfo, server]() {
        ConnectResult result = findAddress(server, clientInfo);
        brls::sync([this, viewAlive, result, server]() {
            if (!*viewAlive) {
                return;
            }
            this->busy = false;
            if (result.noDvr) {
                this->setStatus(brls::getStr("main/plex/no_dvr", server.name));
                return;
            }
            if (result.url.empty()) {
                this->setStatus(brls::getStr("main/plex/connect_error", server.name) + "\n" + result.error);
                return;
            }
            if (!twinlead::use_plex_server(result.url, server.name, server.access_token)) {
                brls::Application::notify(brls::getStr("main/server/save_error", twinlead::config().config_path));
            }
            // Close this screen and the server screen. Do it on the next frame: the view must not
            // delete itself during its own action.
            brls::sync([]() {
                brls::Application::popActivity(brls::TransitionAnimation::NONE, []() {
                    brls::Application::popActivity(brls::TransitionAnimation::NONE);
                });
            });
        });
    });
}

brls::View* PlexSignInActivity::createContentView() { return style::screenFrame(new PlexSignInView()); }

}  // namespace twinlead
