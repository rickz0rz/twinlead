// The details of one channel of the guide: its logo and names, a button to watch it, a button to
// add it to the favorites or to remove it, and a button to change its channel collections.

#pragma once

#include <borealis.hpp>
#include <functional>
#include <vector>

#include "twinlead/models.hpp"
#include "ui/image_cache.hpp"

namespace twinlead {

struct ChannelCallbacks {
    std::function<void()> onWatch;
    // Called after the server changed the favorite value of the channel.
    std::function<void(const twinlead::GuideChannelInfo& channel, bool favorite)> onFavoriteChanged;
    // Called after the server changed a collection. The argument is the changed collection.
    std::function<void(const twinlead::ChannelCollection& collection)> onCollectionChanged;
};

class ChannelView : public brls::Box {
public:
    ChannelView(const twinlead::GuideChannelInfo& channel, std::vector<twinlead::ChannelCollection> collections,
                ChannelCallbacks callbacks);

private:
    // Shows the favorite value, the collections of the channel and the labels of the buttons.
    void updateState();
    void onFavoritePressed();
    void onCollectionsPressed();
    void changeCollection(size_t index, bool include);

    twinlead::GuideChannelInfo channel;
    std::vector<twinlead::ChannelCollection> collections;
    ChannelCallbacks callbacks;
    bool busy = false;

    BRLS_BIND(RemoteImage, logo, "channel/logo");
    BRLS_BIND(brls::Label, title, "channel/title");
    BRLS_BIND(brls::Label, subtitle, "channel/subtitle");
    BRLS_BIND(brls::Label, state, "channel/state");
    BRLS_BIND(brls::Button, watch, "channel/watch");
    BRLS_BIND(brls::Button, favorite, "channel/favorite");
    BRLS_BIND(brls::Button, collectionsButton, "channel/collections");
};

class ChannelActivity : public brls::Activity {
public:
    ChannelActivity(twinlead::GuideChannelInfo channel, std::vector<twinlead::ChannelCollection> collections,
                    ChannelCallbacks callbacks);
    brls::View* createContentView() override;

private:
    twinlead::GuideChannelInfo channel;
    std::vector<twinlead::ChannelCollection> collections;
    ChannelCallbacks callbacks;
};

}  // namespace twinlead
