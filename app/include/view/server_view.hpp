// The server screens.
//
// "Choose a Server" lists the server types. Each type has its own screen: ChannelsServerView finds
// Channels DVR servers with Bonjour or takes an address, JellyfinServerView finds Jellyfin servers,
// and PlexSignInView signs in to Plex.
//
// The app shows "Choose a Server" at start when no server is chosen. The Options menu of the guide (+)
// also opens it. The app saves nothing until the person selects a server and the server answers.

#pragma once

#include <borealis.hpp>
#include <vector>

#include "twinlead/channelsdvr/discovery.hpp"

namespace twinlead {

// The first server screen: one item for each server type.
class ServerView : public brls::Box {
public:
    // firstRun is true when no server is chosen. Then B does not close the screen.
    explicit ServerView(bool firstRun);
};

class ServerActivity : public brls::Activity {
public:
    explicit ServerActivity(bool firstRun) : firstRun(firstRun) {}
    brls::View* createContentView() override;

private:
    bool firstRun;
};

// The Channels DVR screen: the servers that Bonjour finds, and an item to type an address.
class ChannelsServerView : public brls::Box {
public:
    ChannelsServerView();

private:
    // Searches the network on a background thread, then shows the servers.
    void search();
    void showServers(const std::vector<twinlead::channelsdvr::DiscoveredServer>& servers);
    void enterAddress();
    // Asks the server for its status. When it answers, uses it and closes the server screens.
    void connect(const std::string& url, const std::string& name);
    void setStatus(const std::string& text);
    brls::DetailCell* addCell(const std::string& title, const std::string& detail, std::function<void()> action);

    bool busy = false;
    brls::Label* status = nullptr;
    brls::Box* list = nullptr;
    brls::DetailCell* enterCell = nullptr;
};

class ChannelsServerActivity : public brls::Activity {
public:
    brls::View* createContentView() override;
};

// Closes "Choose a Server" and all the screens above it. Call it after the app saves a new server.
void closeServerScreens();

}  // namespace twinlead
