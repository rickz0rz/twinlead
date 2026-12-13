// The server screen: the Channels DVR servers that Bonjour finds, and an item to type an address.
//
// The app shows this screen at start when no server is chosen. The Options menu of the guide (+)
// also opens it. The app saves nothing until the person selects a server and the server answers.

#pragma once

#include <borealis.hpp>
#include <vector>

#include "twinlead/channelsdvr/discovery.hpp"

namespace twinlead {

class ServerView : public brls::Box {
public:
    // firstRun is true when no server is chosen. Then B does not close the screen.
    explicit ServerView(bool firstRun);

private:
    // Searches the network on a background thread, then shows the servers.
    void search();
    void showServers(const std::vector<twinlead::channelsdvr::DiscoveredServer>& servers);
    void enterAddress();
    // Asks the server for its status. When it answers, uses it and closes the screen.
    void connect(const std::string& url, const std::string& name);
    void setStatus(const std::string& text);
    brls::DetailCell* addCell(const std::string& title, const std::string& detail, std::function<void()> action);

    bool firstRun;
    bool busy = false;
    brls::Label* status = nullptr;
    brls::Box* list = nullptr;
    brls::DetailCell* enterCell = nullptr;
};

class ServerActivity : public brls::Activity {
public:
    explicit ServerActivity(bool firstRun) : firstRun(firstRun) {}
    brls::View* createContentView() override;

private:
    bool firstRun;
};

}  // namespace twinlead
