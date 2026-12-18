#include "twinlead/search.hpp"

#include <algorithm>
#include <cctype>
#include <set>
#include <tuple>

namespace twinlead {

namespace {

std::string lower(const std::string& text)
{
    std::string result;
    result.reserve(text.size());
    for (unsigned char c : text) {
        result += (char)std::tolower(c);
    }
    return result;
}

}  // namespace

bool contains_text(const std::string& text, const std::string& part)
{
    if (part.empty()) {
        return true;
    }
    return lower(text).find(lower(part)) != std::string::npos;
}

std::string trim_search_text(const std::string& text)
{
    size_t start = 0;
    size_t end = text.size();
    while (start < end && std::isspace((unsigned char)text[start])) {
        start++;
    }
    while (end > start && std::isspace((unsigned char)text[end - 1])) {
        end--;
    }
    return text.substr(start, end - start);
}

RecordingList match_recordings(const RecordingList& list, const std::string& text)
{
    RecordingList result;
    auto needle = trim_search_text(text);
    if (needle.size() < kMinSearchLength) {
        return result;
    }
    std::set<std::string> matched_shows;
    for (const auto& show : list.shows) {
        if (contains_text(show.name, needle)) {
            matched_shows.insert(show.id);
        }
    }
    std::vector<Episode> episodes;
    for (const auto& episode : list.episodes) {
        if (matched_shows.count(episode.show_id) || contains_text(episode.title, needle) ||
            contains_text(episode.episode_title, needle) || contains_text(episode.summary, needle)) {
            episodes.push_back(episode);
        }
    }
    std::stable_sort(episodes.begin(), episodes.end(),
                     [](const Episode& a, const Episode& b) { return a.created_at_ms > b.created_at_ms; });
    if (episodes.size() > kMaxSearchEpisodes) {
        episodes.resize(kMaxSearchEpisodes);
    }
    std::set<std::string> shows;
    for (const auto& episode : episodes) {
        shows.insert(episode.show_id);
    }
    for (const auto& show : list.shows) {
        if (shows.count(show.id)) {
            result.shows.push_back(show);
        }
    }
    result.episodes = std::move(episodes);
    return result;
}

std::vector<GuideSearchResult> finish_guide_search(std::vector<GuideSearchResult> results, int64_t now)
{
    std::vector<GuideSearchResult> kept;
    std::set<std::tuple<std::string, std::string, int64_t>> seen;
    for (auto& result : results) {
        if (result.airing.ends_at() <= now) {
            continue;
        }
        if (!seen.emplace(result.airing.title, result.airing.episode_title, result.airing.time).second) {
            continue;
        }
        kept.push_back(std::move(result));
    }
    std::stable_sort(kept.begin(), kept.end(), [](const GuideSearchResult& a, const GuideSearchResult& b) {
        return a.airing.time < b.airing.time;
    });
    return kept;
}

}  // namespace twinlead
