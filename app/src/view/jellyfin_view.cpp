#include "view/jellyfin_view.hpp"

#include "app_config.hpp"
#include "ui/style.hpp"
#include "view/server_view.hpp"

using namespace brls::literals;

namespace twinlead {
namespace {

// The time that the search waits for responses.
constexpr int kSearchMilliseconds = 3000;
// The time between two checks of the Quick Connect code.
constexpr long kCheckMilliseconds = 3000;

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
    // A server that does not answer must not stop the screen for a long time.
    auto transport = std::make_shared<twinlead::CurlTransport>();
    transport->connect_timeout_seconds = 4;
    transport->timeout_seconds = 15;
    return transport;
}

}  // namespace

// The server list.

JellyfinServerView::JellyfinServerView()
{
    this->setAxis(brls::Axis::COLUMN);
    this->setPadding(40, 80, 30, 80);
    this->setGrow(1);

    this->addView(makeLabel("main/jellyfin/title"_i18n, 32, style::text()));
    auto* intro = makeLabel("main/jellyfin/intro"_i18n, 20, style::secondaryText());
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

JellyfinServerView::~JellyfinServerView() { *alive = false; }

brls::DetailCell* JellyfinServerView::addCell(const std::string& title, const std::string& detail,
                                              std::function<void()> action)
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

void JellyfinServerView::setStatus(const std::string& text) { status->setText(text); }

void JellyfinServerView::search()
{
    if (busy) {
        return;
    }
    busy = true;
    setStatus("main/server/searching"_i18n);

    auto viewAlive = alive;
    brls::async([this, viewAlive]() {
        std::vector<twinlead::jellyfin::DiscoveredServer> servers;
        std::string error;
        try {
            servers = twinlead::jellyfin::discover_servers(kSearchMilliseconds);
        } catch (const std::exception& e) {
            error = e.what();
        }
        brls::sync([this, viewAlive, servers, error]() {
            if (!*viewAlive) {
                return;
            }
            this->busy = false;
            if (!error.empty()) {
                brls::Logger::error("Cannot search for Jellyfin servers: {}", error);
            }
            brls::Logger::info("Jellyfin search: {} servers", servers.size());
            for (const auto& server : servers) {
                brls::Logger::info("Jellyfin server \"{}\" at {}", server.name, server.url);
            }
            this->showServers(servers);
        });
    });
}

void JellyfinServerView::showServers(const std::vector<twinlead::jellyfin::DiscoveredServer>& servers)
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

    const auto& config = twinlead::config();
    for (const auto& server : servers) {
        std::string detail = server.url;
        if (config.server_type == "jellyfin" && server.url == config.server_url) {
            detail = "main/server/current"_i18n + "   " + detail;
        }
        list->addView(addCell(server.name, detail, [this, server]() { check(server.url, server.name); }));
    }

    setStatus(servers.empty() ? "main/jellyfin/none"_i18n : "main/server/found"_i18n);
    if (!servers.empty() && (focusOnEnter || focusInList)) {
        brls::Application::giveFocus(list->getChildren().front());
    }
}

void JellyfinServerView::enterAddress()
{
    const auto& config = twinlead::config();
    std::string initial = config.server_type == "jellyfin" ? config.server_url : "";
    brls::Application::getImeManager()->openForText(
        [this](std::string text) {
            std::string url = twinlead::jellyfin::normalize_server_url(text);
            if (!url.empty()) {
                check(url, "");
            }
        },
        "main/server/enter"_i18n, "main/jellyfin/enter_hint"_i18n, 128, initial);
}

void JellyfinServerView::check(const std::string& url, const std::string& name)
{
    if (busy) {
        return;
    }
    busy = true;
    setStatus(brls::getStr("main/server/connecting", url));

    auto viewAlive = alive;
    auto info = twinlead::jellyfin_client_info();
    brls::async([this, viewAlive, info, url, name]() {
        twinlead::jellyfin::ServerInfo server;
        std::string error;
        try {
            server = twinlead::jellyfin::Client(url, info, "", "", quickTransport()).public_info();
        } catch (const std::exception& e) {
            error = e.what();
        }
        brls::sync([this, viewAlive, url, name, server, error]() {
            if (!*viewAlive) {
                return;
            }
            this->busy = false;
            if (!error.empty()) {
                brls::Logger::error("Jellyfin server {} does not answer: {}", url, error);
                this->setStatus(brls::getStr("main/jellyfin/error", url) + "\n" + error);
                return;
            }
            if (!server.is_jellyfin()) {
                brls::Logger::error("{} is not a Jellyfin server: {}", url, server.product);
                this->setStatus(brls::getStr("main/jellyfin/not_jellyfin", url));
                return;
            }
            brls::Logger::info("Jellyfin server \"{}\" {} at {}", server.name, server.version, url);
            this->setStatus("main/server/found"_i18n);
            style::pushScreen(new JellyfinSignInActivity(url, name.empty() ? server.name : name));
        });
    });
}

brls::View* JellyfinServerActivity::createContentView() { return style::screenFrame(new JellyfinServerView()); }

// The sign-in.

JellyfinSignInView::JellyfinSignInView(std::string url, std::string name) : url(std::move(url)), name(std::move(name))
{
    this->setAxis(brls::Axis::COLUMN);
    this->setPadding(40, 80, 30, 80);
    this->setGrow(1);

    info = twinlead::jellyfin_client_info();

    this->addView(makeLabel(brls::getStr("main/jellyfin/sign_in_title", this->name), 32, style::text()));
    intro = makeLabel("main/jellyfin/quick_connect_intro"_i18n, 20, style::secondaryText());
    intro->setMarginTop(10);
    intro->setVisibility(brls::Visibility::GONE);
    this->addView(intro);
    code = makeLabel("", 64, style::text());
    code->setMarginTop(16);
    code->setVisibility(brls::Visibility::GONE);
    this->addView(code);
    status = makeLabel("", 20, style::text());
    status->setMarginTop(16);
    status->setMarginBottom(12);
    this->addView(status);

    auto* password = new brls::DetailCell();
    password->setText("main/jellyfin/password"_i18n);
    password->registerClickAction([this](brls::View*) {
        if (!busy) {
            enterPassword();
        }
        return true;
    });
    this->addView(password);

    auto* spacer = new brls::Box();
    spacer->setGrow(1);
    this->addView(spacer);
    auto* notice = makeLabel("main/jellyfin/notice"_i18n, 16, style::secondaryText());
    notice->setMarginTop(12);
    this->addView(notice);

    this->registerAction("main/jellyfin/new_code"_i18n, brls::BUTTON_Y, [this](brls::View*) {
        if (quickConnect && !busy) {
            newCode();
        }
        return true;
    });

    // Quick Connect is optional on the server. Without it, only the password item stays.
    busy = true;
    setStatus("main/jellyfin/getting_code"_i18n);
    auto viewAlive = alive;
    auto client = anonymousClient();
    brls::async([this, viewAlive, client]() {
        bool enabled = false;
        std::string error;
        try {
            enabled = client.quick_connect_enabled();
        } catch (const std::exception& e) {
            error = e.what();
        }
        brls::sync([this, viewAlive, enabled, error]() {
            if (!*viewAlive) {
                return;
            }
            this->busy = false;
            if (!error.empty()) {
                brls::Logger::error("Cannot read the Quick Connect setting: {}", error);
            }
            this->quickConnect = enabled;
            if (!enabled) {
                this->setStatus("main/jellyfin/no_quick_connect"_i18n);
                return;
            }
            this->newCode();
        });
    });
}

JellyfinSignInView::~JellyfinSignInView()
{
    *alive = false;
    if (checkScheduled) {
        brls::cancelDelay(checkTask);
    }
}

twinlead::jellyfin::Client JellyfinSignInView::anonymousClient() const
{
    return twinlead::jellyfin::Client(url, info, "", "", quickTransport());
}

void JellyfinSignInView::setStatus(const std::string& text) { status->setText(text); }

void JellyfinSignInView::newCode()
{
    busy = true;
    if (checkScheduled) {
        brls::cancelDelay(checkTask);
        checkScheduled = false;
    }
    code->setText("");
    setStatus("main/jellyfin/getting_code"_i18n);

    auto viewAlive = alive;
    auto client = anonymousClient();
    brls::async([this, viewAlive, client]() {
        twinlead::jellyfin::QuickConnect result;
        std::string error;
        try {
            result = client.initiate_quick_connect();
        } catch (const std::exception& e) {
            error = e.what();
        }
        brls::sync([this, viewAlive, result, error]() {
            if (!*viewAlive) {
                return;
            }
            this->busy = false;
            if (!error.empty()) {
                brls::Logger::error("Cannot get a Quick Connect code: {}", error);
                this->setStatus("main/jellyfin/code_error"_i18n + "\n" + error);
                return;
            }
            brls::Logger::info("Jellyfin Quick Connect code {}", result.code);
            this->request = result;
            this->intro->setVisibility(brls::Visibility::VISIBLE);
            this->code->setVisibility(brls::Visibility::VISIBLE);
            this->code->setText(result.code);
            this->setStatus("main/jellyfin/waiting"_i18n);
            this->scheduleCheck();
        });
    });
}

void JellyfinSignInView::scheduleCheck()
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

void JellyfinSignInView::checkCode()
{
    auto viewAlive = alive;
    auto client = anonymousClient();
    std::string secret = request.secret;
    brls::async([this, viewAlive, client, secret]() {
        twinlead::jellyfin::Session session;
        bool ready = false;
        bool expired = false;
        std::string error;
        try {
            ready = client.quick_connect_ready(secret);
            if (ready) {
                session = client.authenticate_quick_connect(secret);
            }
        } catch (const twinlead::ApiError& e) {
            // The server forgets a request after some minutes.
            expired = e.status() == 404 || e.status() == 401;
            error = e.what();
        } catch (const std::exception& e) {
            error = e.what();
        }
        brls::sync([this, viewAlive, secret, session, ready, expired, error]() {
            if (!*viewAlive || secret != this->request.secret || this->busy) {
                return;
            }
            if (expired) {
                brls::Logger::info("The Quick Connect code expired. Get a new code.");
                this->newCode();
                return;
            }
            if (!error.empty()) {
                // A network problem can go away. Try again.
                brls::Logger::warning("Cannot check the Quick Connect code: {}", error);
                this->scheduleCheck();
                return;
            }
            if (!ready) {
                this->scheduleCheck();
                return;
            }
            brls::Logger::info("Signed in to Jellyfin with Quick Connect as {}", session.user_name);
            this->finish(session);
        });
    });
}

void JellyfinSignInView::enterPassword()
{
    brls::Application::getImeManager()->openForText(
        [this](std::string user) {
            if (user.empty()) {
                return;
            }
            // The second dialog opens after the first one closes.
            brls::sync([this, user]() {
                brls::Application::getImeManager()->openForText(
                    [this, user](std::string password) { signInWithPassword(user, password); },
                    "main/jellyfin/password_title"_i18n, brls::getStr("main/jellyfin/password_hint", user), 128, "");
            });
        },
        "main/jellyfin/user_title"_i18n, "", 64, "");
}

void JellyfinSignInView::signInWithPassword(const std::string& user, const std::string& password)
{
    if (busy) {
        return;
    }
    busy = true;
    if (checkScheduled) {
        brls::cancelDelay(checkTask);
        checkScheduled = false;
    }
    setStatus("main/jellyfin/signing_in"_i18n);
    auto viewAlive = alive;
    auto client = anonymousClient();
    brls::async([this, viewAlive, client, user, password]() {
        twinlead::jellyfin::Session session;
        bool refused = false;
        std::string error;
        try {
            session = client.authenticate(user, password);
        } catch (const twinlead::ApiError& e) {
            refused = e.status() == 401;
            error = e.what();
        } catch (const std::exception& e) {
            error = e.what();
        }
        brls::sync([this, viewAlive, session, refused, error]() {
            if (!*viewAlive) {
                return;
            }
            this->busy = false;
            if (!error.empty()) {
                brls::Logger::error("Jellyfin sign-in failed: {}", error);
                this->setStatus(refused ? "main/jellyfin/wrong_password"_i18n
                                        : "main/jellyfin/sign_in_error"_i18n + "\n" + error);
                if (this->quickConnect) {
                    this->scheduleCheck();
                }
                return;
            }
            brls::Logger::info("Signed in to Jellyfin with a password as {}", session.user_name);
            this->finish(session);
        });
    });
}

void JellyfinSignInView::finish(const twinlead::jellyfin::Session& session)
{
    busy = true;
    if (checkScheduled) {
        brls::cancelDelay(checkTask);
        checkScheduled = false;
    }
    intro->setVisibility(brls::Visibility::GONE);
    code->setVisibility(brls::Visibility::GONE);
    setStatus("main/jellyfin/checking"_i18n);
    auto viewAlive = alive;
    twinlead::jellyfin::Client client(url, info, session.token, session.user_id, quickTransport());
    brls::async([this, viewAlive, client, session]() {
        bool liveTv = false;
        std::string error;
        try {
            liveTv = client.live_tv_enabled();
        } catch (const std::exception& e) {
            error = e.what();
        }
        brls::sync([this, viewAlive, session, liveTv, error]() {
            if (!*viewAlive) {
                return;
            }
            this->busy = false;
            if (!error.empty()) {
                brls::Logger::error("Cannot read the live TV setting: {}", error);
                this->setStatus("main/jellyfin/sign_in_error"_i18n + "\n" + error);
                return;
            }
            if (!liveTv) {
                this->setStatus("main/jellyfin/no_live_tv"_i18n);
                return;
            }
            if (!twinlead::use_jellyfin_server(this->url, this->name, session.token, session.user_id)) {
                brls::Application::notify(brls::getStr("main/server/save_error", twinlead::config().config_path));
            }
            twinlead::closeServerScreens();
        });
    });
}

brls::View* JellyfinSignInActivity::createContentView()
{
    return style::screenFrame(new JellyfinSignInView(url, name));
}

}  // namespace twinlead
