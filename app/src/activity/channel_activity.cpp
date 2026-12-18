#include "activity/channel_activity.hpp"

#include <algorithm>

#include "app_config.hpp"
#include "ui/style.hpp"

using namespace brls::literals;

namespace twinlead {
namespace {

std::string channelName(const twinlead::GuideChannelInfo& channel) { return channel.number + " " + channel.name; }

bool contains(const twinlead::ChannelCollection& collection, const std::string& channelId)
{
    const auto& ids = collection.channel_ids;
    return std::find(ids.begin(), ids.end(), channelId) != ids.end();
}

}  // namespace

ChannelView::ChannelView(const twinlead::GuideChannelInfo& channelValue,
                         std::vector<twinlead::ChannelCollection> collectionsValue, ChannelCallbacks callbacksValue)
    : channel(channelValue)
    , collections(std::move(collectionsValue))
    , callbacks(std::move(callbacksValue))
{
    this->inflateFromXMLRes("xml/views/channel.xml");

    logo->setUrl(ImageCache::sized(channel.image, 360, 270));
    title->setText(channel.number + "  " + channel.name);

    // The other names of the channel, when they are not the same as the short name.
    std::vector<std::string> names;
    for (const auto& name : {channel.title, channel.call_sign}) {
        if (!name.empty() && name != channel.name && std::find(names.begin(), names.end(), name) == names.end()) {
            names.push_back(name);
        }
    }
    if (channel.hd) {
        names.push_back("HD");
    }
    std::string line;
    for (const auto& name : names) {
        line += (line.empty() ? "" : "   |   ") + name;
    }
    subtitle->setText(line);
    subtitle->setVisibility(line.empty() ? brls::Visibility::GONE : brls::Visibility::VISIBLE);

    watch->registerClickAction([this](brls::View*) {
        auto callback = callbacks.onWatch;
        // Close this screen first, so that B in the player goes back to the guide. Do it on the
        // next frame: the view must not delete itself during its own action.
        brls::sync([callback]() {
            brls::Application::popActivity(brls::TransitionAnimation::NONE, [callback]() {
                if (callback) callback();
            });
        });
        return true;
    });
    favorite->registerClickAction([this](brls::View*) {
        onFavoritePressed();
        return true;
    });
    collectionsButton->registerClickAction([this](brls::View*) {
        onCollectionsPressed();
        return true;
    });
    // A favorite of a Channels DVR server needs the source of the channel.
    auto backend = twinlead::backend();
    bool canFavorite = backend && backend->can_favorite() &&
                       !(backend->channels_dvr() ? channel.device_id.empty() : channel.id.empty());
    favorite->setVisibility(canFavorite ? brls::Visibility::VISIBLE : brls::Visibility::GONE);
    // Collections are made in the web UI of the server. Without one, the button has no use.
    collectionsButton->setVisibility(collections.empty() || channel.id.empty() ? brls::Visibility::GONE
                                                                               : brls::Visibility::VISIBLE);
    updateState();
}

void ChannelView::updateState()
{
    std::vector<std::string> lines;
    if (channel.favorite) {
        lines.push_back("main/channel/is_favorite"_i18n);
    }
    std::string names;
    for (const auto& collection : collections) {
        if (contains(collection, channel.id)) {
            names += (names.empty() ? "" : ", ") + collection.name;
        }
    }
    if (!names.empty()) {
        lines.push_back(brls::getStr("main/channel/in_collections", names));
    }
    std::string text;
    for (const auto& line : lines) {
        text += (text.empty() ? "" : "\n") + line;
    }
    state->setText(text);
    state->setVisibility(text.empty() ? brls::Visibility::GONE : brls::Visibility::VISIBLE);

    favorite->setText(busy                ? "main/program/wait"_i18n
                      : channel.favorite ? "main/channel/remove_favorite"_i18n
                                         : "main/channel/add_favorite"_i18n);
}

void ChannelView::onFavoritePressed()
{
    auto backend = twinlead::backend();
    if (busy || !backend || !backend->can_favorite()) {
        return;
    }
    busy = true;
    updateState();
    twinlead::GuideChannelInfo value = channel;
    ASYNC_RETAIN
    brls::async([ASYNC_TOKEN, backend, value]() {
        bool favorite = false;
        std::string error;
        try {
            favorite = backend->set_favorite(value, !value.favorite);
        } catch (const std::exception& e) {
            error = e.what();
        }
        brls::sync([ASYNC_TOKEN, value, favorite, error]() {
            ASYNC_RELEASE
            this->busy = false;
            std::string name = channelName(value);
            if (!error.empty()) {
                brls::Logger::error("Cannot change the favorite of {}: {}", name, error);
                brls::Application::notify("main/guide/favorite_error"_i18n);
            } else {
                brls::Logger::info("Favorite of {}: {}", name, favorite);
                this->channel.favorite = favorite;
                if (this->callbacks.onFavoriteChanged) {
                    this->callbacks.onFavoriteChanged(value, favorite);
                }
                brls::Application::notify(
                    brls::getStr(favorite ? "main/guide/favorite_added" : "main/guide/favorite_removed", name));
            }
            this->updateState();
        });
    });
}

void ChannelView::onCollectionsPressed()
{
    if (busy || collections.empty()) {
        return;
    }
    std::vector<std::string> items;
    for (const auto& collection : collections) {
        items.push_back(brls::getStr(contains(collection, channel.id) ? "main/channel/remove_from" : "main/channel/add_to",
                                     collection.name));
    }
    auto* dropdown = new brls::Dropdown("main/channel/collections"_i18n, items, [this](int selected) {
        if (selected < 0 || selected >= (int)collections.size()) return;
        changeCollection((size_t)selected, !contains(collections[selected], channel.id));
    });
    brls::Application::pushActivity(new brls::Activity(dropdown));
}

void ChannelView::changeCollection(size_t index, bool include)
{
    auto client = twinlead::client();
    if (!client) {
        return;
    }
    busy = true;
    updateState();
    std::string slug = collections[index].slug;
    std::string collectionName = collections[index].name;
    std::string channelId = channel.id;
    std::string name = channelName(channel);
    ASYNC_RETAIN
    brls::async([ASYNC_TOKEN, client, slug, collectionName, channelId, name, include]() {
        twinlead::ChannelCollection result;
        std::string error;
        try {
            result = client->set_collection_channel(slug, channelId, include);
        } catch (const std::exception& e) {
            error = e.what();
        }
        brls::sync([ASYNC_TOKEN, result, error, slug, collectionName, name, include]() {
            ASYNC_RELEASE
            this->busy = false;
            if (!error.empty()) {
                brls::Logger::error("Cannot change the channel collection {}: {}", slug, error);
                brls::Application::notify("main/channel/collection_error"_i18n);
            } else {
                brls::Logger::info("Channel collection {}: {} {}", slug, include ? "added" : "removed", name);
                for (auto& collection : this->collections) {
                    if (collection.slug == slug) collection = result;
                }
                if (this->callbacks.onCollectionChanged) {
                    this->callbacks.onCollectionChanged(result);
                }
                brls::Application::notify(brls::getStr(
                    include ? "main/channel/added_to" : "main/channel/removed_from", name, collectionName));
            }
            this->updateState();
        });
    });
}

ChannelActivity::ChannelActivity(twinlead::GuideChannelInfo channel,
                                 std::vector<twinlead::ChannelCollection> collections, ChannelCallbacks callbacks)
    : channel(std::move(channel))
    , collections(std::move(collections))
    , callbacks(std::move(callbacks))
{
}

brls::View* ChannelActivity::createContentView()
{
    return style::screenFrame(new ChannelView(channel, collections, callbacks));
}

}  // namespace twinlead
