// The Jellyfin screens.
//
// JellyfinServerView lists the Jellyfin servers that the discovery finds, and has an item to type
// an address. When the person selects a server and it answers, JellyfinSignInView opens. It shows
// a Quick Connect code and has an item for the sign-in with a password. After the sign-in, the app
// checks that live TV is on for the user, then uses the server.
//
// "Choose a Server" opens these screens. The app saves nothing until the sign-in is complete.

#pragma once

#include <borealis.hpp>
#include <memory>
#include <vector>

#include "twinlead/jellyfin/client.hpp"

namespace twinlead {

class JellyfinServerView : public brls::Box {
public:
    JellyfinServerView();
    ~JellyfinServerView() override;

private:
    void search();
    void showServers(const std::vector<twinlead::jellyfin::DiscoveredServer>& servers);
    void enterAddress();
    // Asks the server for its public information. When it is a Jellyfin server, opens the
    // sign-in screen.
    void check(const std::string& url, const std::string& name);
    void setStatus(const std::string& text);
    brls::DetailCell* addCell(const std::string& title, const std::string& detail, std::function<void()> action);

    bool busy = false;
    // False after the view is deleted. The callbacks of the background threads read it.
    std::shared_ptr<bool> alive = std::make_shared<bool>(true);
    brls::Label* status = nullptr;
    brls::Box* list = nullptr;
    brls::DetailCell* enterCell = nullptr;
};

class JellyfinServerActivity : public brls::Activity {
public:
    brls::View* createContentView() override;
};

class JellyfinSignInView : public brls::Box {
public:
    JellyfinSignInView(std::string url, std::string name);
    ~JellyfinSignInView() override;

private:
    // Gets a new Quick Connect code, then checks it each 3 seconds.
    void newCode();
    void scheduleCheck();
    void checkCode();
    // Asks for the user name, then the password.
    void enterPassword();
    void signInWithPassword(const std::string& user, const std::string& password);
    // Checks that live TV is on for the user, then uses the server.
    void finish(const twinlead::jellyfin::Session& session);
    void setStatus(const std::string& text);
    twinlead::jellyfin::Client anonymousClient() const;

    std::string url;
    std::string name;
    twinlead::jellyfin::ClientInfo info;
    twinlead::jellyfin::QuickConnect request;
    bool quickConnect = false;
    bool busy = false;
    size_t checkTask = 0;
    bool checkScheduled = false;
    std::shared_ptr<bool> alive = std::make_shared<bool>(true);

    brls::Label* intro = nullptr;
    brls::Label* code = nullptr;
    brls::Label* status = nullptr;
};

class JellyfinSignInActivity : public brls::Activity {
public:
    JellyfinSignInActivity(std::string url, std::string name) : url(std::move(url)), name(std::move(name)) {}
    brls::View* createContentView() override;

private:
    std::string url;
    std::string name;
};

}  // namespace twinlead
