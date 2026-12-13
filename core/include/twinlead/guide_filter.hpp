// The channel filters of the guide.
//
// HD, SD and Favorites use fields of the channel. The categories (Movies, Sports, News, Kids and
// Drama) use the airing that is on now, as the guide filters of the web UI of the server do. Channel collections use channel_collections() of the client.

#pragma once

#include <optional>
#include <string>

#include "channels/models.hpp"

namespace channels {

enum class GuideFilter { All, HD, SD, Favorites, Movies, Sports, News, Kids, Drama };

// The filters in the order that a menu shows them.
inline constexpr GuideFilter kGuideFilters[] = {
    GuideFilter::All,    GuideFilter::HD,   GuideFilter::SD,   GuideFilter::Favorites, GuideFilter::Movies,
    GuideFilter::Sports, GuideFilter::News, GuideFilter::Kids, GuideFilter::Drama,
};

// True for the filters that use the airing that is on now.
bool is_category(GuideFilter filter);

// True when the airing is in the category of the filter. For a filter that is not a category,
// the result is true.
bool airing_in_category(const Airing& airing, GuideFilter filter);

// True when the filter shows the channel. on_now is the airing of the channel that is on now, or
// null when the guide has none.
bool filter_shows(GuideFilter filter, const GuideChannelInfo& channel, const Airing* on_now);

// A name for the settings file, for example "hd". filter_from_id reads it.
std::string filter_id(GuideFilter filter);
std::optional<GuideFilter> filter_from_id(const std::string& id);

}  // namespace channels
