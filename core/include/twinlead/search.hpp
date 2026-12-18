#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "twinlead/backend.hpp"
#include "twinlead/models.hpp"

namespace twinlead {

// The search text, trimmed. Shorter text gives no search.
constexpr size_t kMinSearchLength = 2;

// The most episodes that match_recordings() gives.
constexpr size_t kMaxSearchEpisodes = 40;

// True when text contains part, with no difference between upper and lower case (ASCII only).
bool contains_text(const std::string& text, const std::string& part);

// The text without spaces at the start and at the end.
std::string trim_search_text(const std::string& text);

// The recordings that match the search text. A show matches by its name, and then all its
// episodes are in the result. Other episodes match by title, episode title or summary. The
// episodes are newest first, and there are kMaxSearchEpisodes at most. The shows are those of the
// episodes in the result, in the order of the list.
RecordingList match_recordings(const RecordingList& list, const std::string& text);

// Makes the result of a guide search ready to show: removes the airings that ended at now
// (Unix seconds), keeps one airing for each title, episode title and start time (the first one
// found), and sorts the airings by start time.
std::vector<GuideSearchResult> finish_guide_search(std::vector<GuideSearchResult> results, int64_t now);

}  // namespace twinlead
