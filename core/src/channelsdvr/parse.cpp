#include "twinlead/channelsdvr/parse.hpp"

#include <algorithm>
#include <nlohmann/json.hpp>
#include <optional>
#include <stdexcept>

namespace twinlead::channelsdvr::parse {
namespace {

using nlohmann::json;

// Gets a value, or the fallback when the key is missing or null.
template <typename T>
T get(const json& object, const char* key, T fallback = T{})
{
    auto it = object.find(key);
    if (it == object.end() || it->is_null()) {
        return fallback;
    }
    return it->get<T>();
}

// Gets an optional number. Missing and null give no value.
template <typename T>
std::optional<T> optional(const json& object, const char* key)
{
    auto it = object.find(key);
    if (it == object.end() || it->is_null()) {
        return std::nullopt;
    }
    return it->get<T>();
}

using Strings = std::vector<std::string>;

json parse_json(std::string_view text) { return json::parse(text.begin(), text.end()); }

template <typename T, typename Reader>
std::vector<T> read_array(std::string_view text, Reader read)
{
    auto root = parse_json(text);
    std::vector<T> items;
    if (!root.is_array()) {
        return items;
    }
    items.reserve(root.size());
    for (const auto& item : root) {
        items.push_back(read(item));
    }
    return items;
}

Channel read_channel(const json& j)
{
    Channel c;
    c.id = get<std::string>(j, "id");
    c.number = get<std::string>(j, "number");
    c.name = get<std::string>(j, "name");
    c.logo_url = get<std::string>(j, "logo_url");
    c.source_name = get<std::string>(j, "source_name");
    c.station_id = get<std::string>(j, "station_id");
    c.hd = get<bool>(j, "hd");
    c.hidden = get<bool>(j, "hidden");
    return c;
}

Show read_show(const json& j)
{
    Show s;
    s.id = get<std::string>(j, "id");
    s.name = get<std::string>(j, "name");
    s.summary = get<std::string>(j, "summary");
    s.image_url = get<std::string>(j, "image_url");
    s.release_year = optional<int>(j, "release_year");
    s.genres = get<Strings>(j, "genres");
    s.categories = get<Strings>(j, "categories");
    s.cast = get<Strings>(j, "cast");
    s.episode_count = get<int>(j, "episode_count");
    s.number_unwatched = get<int>(j, "number_unwatched");
    s.favorited = get<bool>(j, "favorited");
    s.last_recorded_at_ms = get<int64_t>(j, "last_recorded_at");
    s.created_at_ms = get<int64_t>(j, "created_at");
    return s;
}

Episode read_episode(const json& j)
{
    Episode e;
    e.id = get<std::string>(j, "id");
    e.show_id = get<std::string>(j, "show_id");
    e.program_id = get<std::string>(j, "program_id");
    e.channel = get<std::string>(j, "channel");
    e.title = get<std::string>(j, "title");
    e.episode_title = get<std::string>(j, "episode_title");
    e.event_title = get<std::string>(j, "event_title");
    e.season_number = optional<int>(j, "season_number");
    e.episode_number = optional<int>(j, "episode_number");
    e.summary = get<std::string>(j, "summary");
    e.full_summary = get<std::string>(j, "full_summary");
    e.content_rating = get<std::string>(j, "content_rating");
    e.image_url = get<std::string>(j, "image_url");
    e.thumbnail_url = get<std::string>(j, "thumbnail_url");
    e.duration = get<double>(j, "duration");
    e.playback_time = get<double>(j, "playback_time");
    e.original_air_date = get<std::string>(j, "original_air_date");
    e.genres = get<Strings>(j, "genres");
    e.tags = get<Strings>(j, "tags");
    e.categories = get<Strings>(j, "categories");
    e.cast = get<Strings>(j, "cast");
    e.directors = get<Strings>(j, "directors");
    e.commercials = get<std::vector<double>>(j, "commercials");
    e.watched = get<bool>(j, "watched");
    e.favorited = get<bool>(j, "favorited");
    e.completed = get<bool>(j, "completed");
    e.processed = get<bool>(j, "processed");
    e.corrupted = get<bool>(j, "corrupted");
    e.created_at_ms = get<int64_t>(j, "created_at");
    return e;
}

Airing read_airing(const json& j)
{
    Airing a;
    a.source = get<std::string>(j, "Source");
    a.channel = get<std::string>(j, "Channel");
    a.time = get<int64_t>(j, "Time");
    a.duration = get<int>(j, "Duration");
    a.title = get<std::string>(j, "Title");
    a.episode_title = get<std::string>(j, "EpisodeTitle");
    a.event_title = get<std::string>(j, "EventTitle");
    a.summary = get<std::string>(j, "Summary");
    a.original_date = get<std::string>(j, "OriginalDate");
    a.image = get<std::string>(j, "Image");
    a.series_id = get<std::string>(j, "SeriesID");
    a.program_id = get<std::string>(j, "ProgramID");
    a.movie_id = get<std::string>(j, "MovieID");
    a.season_number = optional<int>(j, "SeasonNumber");
    a.episode_number = optional<int>(j, "EpisodeNumber");
    a.release_year = optional<int>(j, "ReleaseYear");
    a.content_rating = get<std::string>(j, "ContentRating");
    a.categories = get<Strings>(j, "Categories");
    a.genres = get<Strings>(j, "Genres");
    a.tags = get<Strings>(j, "Tags");
    a.cast = get<Strings>(j, "Cast");
    return a;
}

GuideChannel read_guide_channel(const json& j)
{
    GuideChannel g;
    auto it = j.find("Channel");
    if (it != j.end() && it->is_object()) {
        const auto& c = *it;
        g.channel.id = get<std::string>(c, "ChannelID");
        g.channel.device_id = get<std::string>(c, "DeviceID");
        g.channel.number = get<std::string>(c, "Number");
        g.channel.name = get<std::string>(c, "Name");
        g.channel.call_sign = get<std::string>(c, "CallSign");
        g.channel.title = get<std::string>(c, "Title");
        g.channel.image = get<std::string>(c, "Image");
        g.channel.station = get<std::string>(c, "Station");
        g.channel.hd = get<bool>(c, "HD");
        g.channel.hidden = get<bool>(c, "Hidden");
        g.channel.favorite = get<bool>(c, "Favorite");
    }
    auto airings = j.find("Airings");
    if (airings != j.end() && airings->is_array()) {
        g.airings.reserve(airings->size());
        for (const auto& a : *airings) {
            g.airings.push_back(read_airing(a));
        }
    }
    return g;
}

RecordingJob read_job(const json& j)
{
    RecordingJob r;
    r.id = get<std::string>(j, "ID");
    r.name = get<std::string>(j, "Name");
    r.time = get<int64_t>(j, "Time");
    r.duration = get<int>(j, "Duration");
    r.channels = get<Strings>(j, "Channels");
    r.rule_id = get<std::string>(j, "RuleID");
    r.file_id = get<std::string>(j, "FileID");
    r.skipped = get<bool>(j, "Skipped");
    r.failed = get<bool>(j, "Failed");
    r.error = get<std::string>(j, "Error");
    auto airing = j.find("Airing");
    if (airing != j.end() && airing->is_object()) {
        r.airing = read_airing(*airing);
    }
    return r;
}

}  // namespace

ServerStatus server_status(std::string_view text)
{
    auto j = parse_json(text);
    ServerStatus s;
    s.name = get<std::string>(j, "name");
    s.version = get<std::string>(j, "version");
    s.os = get<std::string>(j, "os");
    s.arch = get<std::string>(j, "arch");
    s.subscription = get<std::string>(j, "subscription");
    s.local_port = get<int>(j, "local_port");
    s.features = get<std::map<std::string, bool>>(j, "features");
    return s;
}

DvrStatus dvr_status(std::string_view text)
{
    auto j = parse_json(text);
    DvrStatus d;
    d.enabled = get<bool>(j, "enabled");
    d.status = get<std::string>(j, "status");
    d.busy = get<bool>(j, "busy");
    d.clients = get<int>(j, "clients");
    d.activity = get<std::map<std::string, std::string>>(j, "activity");
    auto stats = j.find("stats");
    if (stats != j.end() && stats->is_object()) {
        d.files = get<int>(*stats, "files");
        d.jobs = get<int>(*stats, "jobs");
    }
    return d;
}

std::vector<Channel> channels(std::string_view text) { return read_array<Channel>(text, read_channel); }
std::vector<Show> shows(std::string_view text) { return read_array<Show>(text, read_show); }
Show show(std::string_view text) { return read_show(parse_json(text)); }
std::vector<Episode> episodes(std::string_view text) { return read_array<Episode>(text, read_episode); }
Episode episode(std::string_view text) { return read_episode(parse_json(text)); }
std::vector<GuideChannel> guide(std::string_view text)
{
    // Each airing has a "Raw" object with the source data. It is more than half of the guide, and the
    // client does not use it. The parser discards it, so that it does not use memory.
    json::parser_callback_t skipRaw = [](int, json::parse_event_t event, json& parsed) {
        return !(event == json::parse_event_t::key && parsed == "Raw");
    };
    json root = json::parse(text.begin(), text.end(), skipRaw);
    std::vector<GuideChannel> items;
    if (!root.is_array()) {
        return items;
    }
    items.reserve(root.size());
    for (const auto& item : root) {
        items.push_back(read_guide_channel(item));
    }
    return items;
}
std::vector<GuideSearchGroup> guide_search_groups(std::string_view text)
{
    auto root = parse_json(text);
    std::vector<GuideSearchGroup> groups;
    if (!root.is_array()) {
        return groups;
    }
    for (const auto& item : root) {
        if (!item.is_object()) {
            continue;
        }
        GuideSearchGroup group;
        group.id = get<std::string>(item, "ID");
        group.name = get<std::string>(item, "Name");
        if (!group.id.empty()) {
            groups.push_back(std::move(group));
        }
    }
    return groups;
}

std::vector<GroupAiring> group_airings(std::string_view text)
{
    json::parser_callback_t skipRaw = [](int, json::parse_event_t event, json& parsed) {
        return !(event == json::parse_event_t::key && parsed == "Raw");
    };
    json root = json::parse(text.begin(), text.end(), skipRaw);
    std::vector<GroupAiring> result;
    auto airings = root.is_object() ? root.find("airings") : root.end();
    if (!root.is_object() || airings == root.end() || !airings->is_array()) {
        return result;
    }
    for (const auto& item : *airings) {
        if (!item.is_object()) {
            continue;
        }
        GroupAiring entry;
        entry.airing = read_airing(item);
        if (!entry.airing.channel.empty()) {
            entry.channels.push_back(entry.airing.channel);
        }
        for (const auto& number : get<Strings>(item, "Channels")) {
            if (std::find(entry.channels.begin(), entry.channels.end(), number) == entry.channels.end()) {
                entry.channels.push_back(number);
            }
        }
        result.push_back(std::move(entry));
    }
    return result;
}

std::vector<RecordingJob> recording_jobs(std::string_view text) { return read_array<RecordingJob>(text, read_job); }

RecordingJob recording_job(std::string_view text) { return read_job(json::parse(text)); }

namespace {

RecordingRule read_rule(const json& j)
{
    RecordingRule r;
    r.id = get<std::string>(j, "ID");
    r.name = get<std::string>(j, "Name");
    r.image = get<std::string>(j, "Image");
    r.paused = get<bool>(j, "Paused");
    r.num_jobs = get<int>(j, "NumJobs");
    auto eq = j.find("EQ");
    if (eq != j.end() && eq->is_object()) {
        r.series_id = get<std::string>(*eq, "SeriesID");
        r.new_only = get<std::string>(*eq, "Tags") == "New";
    }
    return r;
}

ChannelCollection read_collection(const json& j)
{
    ChannelCollection c;
    c.slug = get<std::string>(j, "slug");
    c.name = get<std::string>(j, "name");
    auto items = j.find("items");
    if (items != j.end() && items->is_array()) {
        for (const auto& item : *items) {
            if (item.is_string()) {
                c.channel_ids.push_back(item.get<std::string>());
            }
        }
    }
    return c;
}

}  // namespace

bool channel_favorite(std::string_view text)
{
    auto j = json::parse(text);
    if (!j.is_object()) {
        return false;
    }
    // The channels of a source have the number 1 or 0, not true or false.
    auto value = j.find("Favorite");
    if (value == j.end()) return false;
    if (value->is_boolean()) return value->get<bool>();
    if (value->is_number()) return value->get<double>() != 0;
    return false;
}

std::vector<ChannelCollection> channel_collections(std::string_view text)
{
    return read_array<ChannelCollection>(text, read_collection);
}

ChannelCollection channel_collection(std::string_view text) { return read_collection(json::parse(text)); }

std::string collection_with_channel(std::string_view text, const std::string& channel_id, bool include)
{
    auto j = json::parse(text);
    if (!j.is_object()) {
        throw std::runtime_error("The channel collection is not a JSON object");
    }
    json items = json::array();
    auto old = j.find("items");
    if (old != j.end() && old->is_array()) {
        for (const auto& item : *old) {
            if (!(item.is_string() && item.get<std::string>() == channel_id)) {
                items.push_back(item);
            }
        }
    }
    if (include) {
        items.push_back(channel_id);
    }
    j["items"] = std::move(items);
    return j.dump();
}

std::vector<RecordingRule> recording_rules(std::string_view text) { return read_array<RecordingRule>(text, read_rule); }

RecordingRule recording_rule(std::string_view text) { return read_rule(json::parse(text)); }

namespace {

// A number that the server sends as text or as a number. Empty text and other values give
// nothing.
std::optional<int64_t> number_value(const json& object, const char* key)
{
    auto found = object.find(key);
    if (found == object.end()) return std::nullopt;
    if (found->is_number_integer()) return found->get<int64_t>();
    if (found->is_number()) return (int64_t)found->get<double>();
    if (found->is_string()) {
        try {
            size_t used = 0;
            auto text = found->get<std::string>();
            int64_t value = std::stoll(text, &used);
            if (used == text.size()) return value;
        } catch (const std::exception&) {
        }
    }
    return std::nullopt;
}

}  // namespace

RecordingSettings dvr_settings(std::string_view text)
{
    json dvr = json::parse(text);
    RecordingSettings settings;
    if (!dvr.is_object()) return settings;
    auto padding = dvr.find("padding");
    if (padding != dvr.end() && padding->is_object()) {
        settings.padding = RecordingPadding{(int)number_value(*padding, "start").value_or(0),
                                            (int)number_value(*padding, "end").value_or(0)};
    }
    auto disk = dvr.find("disk");
    if (disk != dvr.end() && disk->is_object()) {
        auto free = number_value(*disk, "free");
        auto total = number_value(*disk, "total");
        if (free && total && *total > 0) {
            settings.disk = DiskSpace{*free, *total};
        }
    }
    return settings;
}

std::string new_pass_request(const Airing& airing, bool new_only, const RecordingPadding& padding)
{
    json eq = {{"SeriesID", airing.series_id}};
    if (new_only) {
        eq["Tags"] = "New";
    }
    json body = {{"Name", airing.title},
                 {"EQ", eq},
                 {"PaddingStart", std::max(0, padding.start_seconds)},
                 {"PaddingEnd", std::max(0, padding.end_seconds)}};
    if (!airing.image.empty()) {
        body["Image"] = airing.image;
    }
    return body.dump();
}

std::string new_job_request(std::string_view guide_json, const Airing& airing, const RecordingPadding& padding,
                            int64_t now)
{
    int start = airing.time > now ? std::max(0, padding.start_seconds) : 0;
    int end = std::max(0, padding.end_seconds);
    json guide = json::parse(guide_json);
    if (!guide.is_array()) {
        return "";
    }
    for (const auto& channel : guide) {
        auto airings = channel.find("Airings");
        if (airings == channel.end() || !airings->is_array()) {
            continue;
        }
        for (const auto& item : *airings) {
            if (get<std::string>(item, "Channel") != airing.channel || get<int64_t>(item, "Time") != airing.time) {
                continue;
            }
            json body = {
                {"Name", get<std::string>(item, "Title")},
                {"Time", airing.time - start},
                {"Duration", get<int>(item, "Duration") + start + end},
                {"Channels", json::array({airing.channel})},
                {"Airing", item},
            };
            return body.dump();
        }
    }
    return "";
}

}  // namespace twinlead::channelsdvr::parse
