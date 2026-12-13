#include "channels/guide_filter.hpp"

#include <algorithm>
#include <cctype>
#include <vector>

namespace channels {

namespace {

bool has(const std::vector<std::string>& values, const char* value)
{
    return std::find(values.begin(), values.end(), value) != values.end();
}

// True when a value starts with the prefix, for example "Sports non-event" with "Sports".
bool starts_with_any(const std::vector<std::string>& values, const char* prefix)
{
    for (const auto& value : values) {
        if (value.rfind(prefix, 0) == 0) {
            return true;
        }
    }
    return false;
}

// True when a value contains the word, with no difference between upper and lower case.
// "Crime drama" contains "drama".
bool contains_word(const std::vector<std::string>& values, const std::string& word)
{
    for (const auto& value : values) {
        std::string lower = value;
        std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) { return std::tolower(c); });
        if (lower.find(word) != std::string::npos) {
            return true;
        }
    }
    return false;
}

}  // namespace

bool is_category(GuideFilter filter)
{
    switch (filter) {
        case GuideFilter::Movies:
        case GuideFilter::Sports:
        case GuideFilter::News:
        case GuideFilter::Kids:
        case GuideFilter::Drama: return true;
        default: return false;
    }
}

bool airing_in_category(const Airing& airing, GuideFilter filter)
{
    switch (filter) {
        // The rules are the same as in the guide filters of the web UI of the server, except Drama.
        case GuideFilter::Movies: return has(airing.categories, "Movie");
        case GuideFilter::Sports: return starts_with_any(airing.categories, "Sports");
        case GuideFilter::News: return has(airing.genres, "News");
        case GuideFilter::Kids: return has(airing.genres, "Children");
        // The web UI uses only the category "Drama". Guide data often has drama only as a genre,
        // for example "Drama" or "Crime drama", so the genres also count.
        case GuideFilter::Drama: return has(airing.categories, "Drama") || contains_word(airing.genres, "drama");
        default: return true;
    }
}

bool filter_shows(GuideFilter filter, const GuideChannelInfo& channel, const Airing* on_now)
{
    switch (filter) {
        case GuideFilter::All: return true;
        case GuideFilter::HD: return channel.hd;
        case GuideFilter::SD: return !channel.hd;
        case GuideFilter::Favorites: return channel.favorite;
        default: return on_now && airing_in_category(*on_now, filter);
    }
}

std::string filter_id(GuideFilter filter)
{
    switch (filter) {
        case GuideFilter::All: return "all";
        case GuideFilter::HD: return "hd";
        case GuideFilter::SD: return "sd";
        case GuideFilter::Favorites: return "favorites";
        case GuideFilter::Movies: return "movies";
        case GuideFilter::Sports: return "sports";
        case GuideFilter::News: return "news";
        case GuideFilter::Kids: return "kids";
        case GuideFilter::Drama: return "drama";
    }
    return "all";
}

std::optional<GuideFilter> filter_from_id(const std::string& id)
{
    for (GuideFilter filter : kGuideFilters) {
        if (filter_id(filter) == id) {
            return filter;
        }
    }
    return std::nullopt;
}

}  // namespace channels
