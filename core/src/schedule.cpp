#include "twinlead/schedule.hpp"

#include <algorithm>
#include <climits>

namespace twinlead {

void Schedule::clear()
{
    channels_.clear();
    by_id_.clear();
    by_number_.clear();
    loaded_.clear();
    start_ = 0;
}

SharedAirings Schedule::airings(const GuideChannelInfo& channel)
{
    auto key = channel_key(channel);
    auto& list = channels_[key];
    if (!list) {
        list = std::make_shared<std::vector<Airing>>();
        if (!channel.id.empty()) by_id_.try_emplace(channel.id, key);
        if (!channel.number.empty()) by_number_.try_emplace(channel.number, key);
    }
    return list;
}

SharedAirings Schedule::find(const GuideChannelInfo& channel) const
{
    auto found = channels_.find(resolve_key(channel));
    return found == channels_.end() ? nullptr : found->second;
}

ChannelKey Schedule::resolve_key(const GuideChannelInfo& channel) const
{
    if (channel.device_id.empty()) {
        const auto& index = channel.id.empty() ? by_number_ : by_id_;
        auto found = index.find(channel.id.empty() ? channel.number : channel.id);
        if (found != index.end()) return found->second;
    }
    return channel_key(channel);
}

void Schedule::resolve(GuideChannelInfo& channel) const
{
    if (!channel.device_id.empty()) return;
    auto key = resolve_key(channel);
    channel.device_id = std::get<0>(key);
    channel.id = std::get<1>(key);
}

size_t Schedule::add(const std::vector<GuideChannel>& guide, int64_t from, int64_t until)
{
    size_t added = 0;
    for (const auto& entry : guide) {
        if (entry.channel.number.empty() && entry.channel.id.empty()) {
            continue;
        }
        added += merge_airings(*airings(entry.channel), entry.airings);
    }
    if (loaded_.empty() || from < start_) {
        start_ = from;
    }
    add_time_range(loaded_, {from, until});
    return added;
}

bool Schedule::is_loaded(int64_t time) const
{
    for (const auto& range : loaded_) {
        if (range.first <= time && time < range.second) {
            return true;
        }
    }
    return false;
}

int64_t Schedule::first_unloaded(int64_t from, int64_t until) const
{
    int64_t t = from;
    for (const auto& range : loaded_) {
        if (t >= until) {
            return -1;
        }
        if (range.second <= t) {
            continue;
        }
        if (range.first > t) {
            return t;
        }
        t = range.second;
    }
    return t < until ? t : -1;
}

int64_t Schedule::last_unloaded(int64_t from, int64_t until) const
{
    int64_t t = until - 1;
    for (auto range = loaded_.rbegin(); range != loaded_.rend(); ++range) {
        if (t < from) {
            return -1;
        }
        if (range->first > t) {
            continue;
        }
        if (range->second <= t) {
            return t;
        }
        t = range->first - 1;
    }
    return t >= from ? t : -1;
}

ScheduleGap Schedule::gap_at(int64_t time) const
{
    ScheduleGap gap{start_, INT64_MAX};
    for (const auto& range : loaded_) {
        if (range.second <= time) {
            gap.start = range.second;
        } else if (range.first > time) {
            gap.end = range.first;
            break;
        }
    }
    return gap;
}

size_t Schedule::remove_before(int64_t time)
{
    if (time <= start_) {
        return 0;
    }
    size_t removed = 0;
    for (auto& [key, list] : channels_) {
        auto keep = std::find_if(list->begin(), list->end(), [time](const Airing& a) { return a.ends_at() > time; });
        removed += (size_t)(keep - list->begin());
        list->erase(list->begin(), keep);
    }
    std::vector<TimeRange> kept;
    for (auto range : loaded_) {
        if (range.second <= time) {
            continue;
        }
        range.first = std::max(range.first, time);
        kept.push_back(range);
    }
    loaded_ = std::move(kept);
    start_ = time;
    return removed;
}

void add_time_range(std::vector<TimeRange>& ranges, TimeRange range)
{
    ranges.push_back(range);
    std::sort(ranges.begin(), ranges.end());
    std::vector<TimeRange> joined;
    for (const auto& r : ranges) {
        if (!joined.empty() && r.first <= joined.back().second) {
            joined.back().second = std::max(joined.back().second, r.second);
        } else {
            joined.push_back(r);
        }
    }
    ranges = std::move(joined);
}

}  // namespace twinlead
