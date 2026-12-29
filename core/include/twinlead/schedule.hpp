// The guide data that the guide, On Now and the player share.
//
// The schedule keeps one list of airings for each channel and the time ranges that it has. The
// views keep pointers to the lists. They do not keep copies. A list changes when new guide data
// comes and when old airings are removed, so a view must not keep an index or a pointer to an
// airing after such a change.

#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <map>
#include <utility>
#include <vector>

#include "twinlead/models.hpp"

namespace twinlead {

// A time range of the guide data: from the first value until the second, in Unix seconds.
using TimeRange = std::pair<int64_t, int64_t>;

// The airings of one channel, in time order.
using SharedAirings = std::shared_ptr<std::vector<Airing>>;

// A part of the schedule that is not loaded. end is INT64_MAX after the last loaded range.
struct ScheduleGap {
    int64_t start = 0;
    int64_t end = 0;
};

class Schedule {
public:
    // Removes all channels and ranges. The lists that views still have do not change, but the
    // schedule does not use them again.
    void clear();

    // The airings of the channel. The schedule makes an empty list for a new channel. The list
    // stays the list of the channel until clear().
    SharedAirings airings(const GuideChannelInfo& channel);
    // The airings of the channel, or null when the schedule does not have the channel.
    SharedAirings find(const GuideChannelInfo& channel) const;
    // Jobs can give only a channel ID or a number. Use the first matching source of the lineup.
    void resolve(GuideChannelInfo& channel) const;

    // Adds the airings of a guide request for from..until, and marks the range as loaded. A
    // range with no airings is loaded too. Returns the number of added airings.
    size_t add(const std::vector<GuideChannel>& guide, int64_t from, int64_t until);

    const std::vector<TimeRange>& loaded() const { return loaded_; }
    // The earliest time that the schedule can have. 0 before the first add().
    int64_t start() const { return start_; }
    // The end of the last loaded range. 0 when nothing is loaded.
    int64_t end() const { return loaded_.empty() ? 0 : loaded_.back().second; }
    bool is_loaded(int64_t time) const;
    // The first and the last time from..until that is not loaded, or -1.
    int64_t first_unloaded(int64_t from, int64_t until) const;
    int64_t last_unloaded(int64_t from, int64_t until) const;
    // The gap that has the time. The time must not be loaded.
    ScheduleGap gap_at(int64_t time) const;

    // Removes the airings that end at or before the time, and the loaded time before it. The
    // schedule then starts at the time. Returns the number of removed airings.
    size_t remove_before(int64_t time);

private:
    ChannelKey resolve_key(const GuideChannelInfo& channel) const;
    std::map<ChannelKey, SharedAirings> channels_;
    std::map<std::string, ChannelKey> by_id_;
    std::map<std::string, ChannelKey> by_number_;
    std::vector<TimeRange> loaded_;
    int64_t start_ = 0;
};

// Adds the range to the list and joins the ranges that touch or overlap. The list stays in order.
void add_time_range(std::vector<TimeRange>& ranges, TimeRange range);

}  // namespace twinlead
