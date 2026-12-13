// The Plex sign-in screen. The app gets a code from plex.tv and shows it. The user enters the code
// at plex.tv/link on a phone or a computer. The app then lists the Plex Media Servers of the
// account. When the user selects a server, the app finds an address of the server that answers,
// and uses the server.
//
// The server screen opens this screen. The app saves nothing until a server answers.

#pragma once

#include <borealis.hpp>
#include <memory>
#include <vector>

#include "twinlead/plex/client.hpp"

namespace twinlead {

class PlexSignInView : public brls::Box {
public:
    PlexSignInView();
    ~PlexSignInView() override;

private:
    // Gets a new code from plex.tv, then checks it each 2 seconds.
    void newCode();
    void scheduleCheck();
    void checkCode();
    // Gets the servers of the account, then shows them.
    void loadServers();
    void showServers(const std::vector<twinlead::plex::Server>& servers);
    // Tries the addresses of the server. When one answers and has Live TV, uses the server.
    void connect(const twinlead::plex::Server& server);
    void setStatus(const std::string& text);

    twinlead::plex::ClientInfo info;
    twinlead::plex::Pin pin;
    std::string token;
    bool busy = false;
    size_t checkTask = 0;
    bool checkScheduled = false;
    // False after the view is deleted. The callbacks of the background threads read it.
    std::shared_ptr<bool> alive = std::make_shared<bool>(true);

    brls::Label* intro = nullptr;
    brls::Label* code = nullptr;
    brls::Label* status = nullptr;
    brls::Box* list = nullptr;
};

class PlexSignInActivity : public brls::Activity {
public:
    brls::View* createContentView() override;
};

}  // namespace twinlead
