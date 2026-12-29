#include "twinlead/jellyfin/client.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <ctime>
#include <exception>
#include <optional>
#include <set>

#include <nlohmann/json.hpp>

namespace twinlead::jellyfin {
namespace {

using nlohmann::json;

// Jellyfin counts time in ticks of 100 nanoseconds.
constexpr int64_t kTicksPerMillisecond = 10000;
// A season number of this value or more is a year, for example season 2026, episode 1213.
constexpr int64_t kFirstYearSeason = 1900;

std::string text(const json& object, const char* key)
{
    auto item = object.find(key);
    if (item == object.end() || !item->is_string()) {
        return {};
    }
    return item->get<std::string>();
}

std::optional<int64_t> number(const json& object, const char* key)
{
    auto item = object.find(key);
    if (item == object.end() || !item->is_number()) {
        return std::nullopt;
    }
    return item->get<int64_t>();
}

bool flag(const json& object, const char* key)
{
    auto item = object.find(key);
    return item != object.end() && item->is_boolean() && item->get<bool>();
}

const json& member(const json& object, const char* key)
{
    static const json empty = json::object();
    auto item = object.find(key);
    return item != object.end() && item->is_object() ? *item : empty;
}

const json& list(const json& object, const char* key)
{
    static const json empty = json::array();
    auto item = object.find(key);
    return item != object.end() && item->is_array() ? *item : empty;
}

json parse_body(const std::string& body, const std::string& path)
{
    try {
        return json::parse(body);
    } catch (const json::exception& error) {
        throw std::runtime_error("The response for " + path + " is not JSON: " + error.what());
    }
}

// Encodes a query value. Only the unreserved characters of RFC 3986 stay unchanged.
std::string encode(const std::string& value)
{
    static const char* hex = "0123456789ABCDEF";
    std::string out;
    for (unsigned char c : value) {
        if (std::isalnum(c) || c == '-' || c == '.' || c == '_' || c == '~') {
            out += (char)c;
        } else {
            out += '%';
            out += hex[c >> 4];
            out += hex[c & 15];
        }
    }
    return out;
}

// A value for the Authorization header. A quote or a comma would end the value too early.
std::string header_value(std::string value)
{
    value.erase(std::remove_if(value.begin(), value.end(), [](char c) { return c == '"' || c == ','; }), value.end());
    return value;
}

// Removes the query, so that an error never shows a secret that is in the query.
std::string path_only(const std::string& path_and_query) { return path_and_query.substr(0, path_and_query.find('?')); }

// The days from 1970-01-01 to a date of the Gregorian calendar.
int64_t days_from_civil(int64_t year, unsigned month, unsigned day)
{
    year -= month <= 2;
    const int64_t era = (year >= 0 ? year : year - 399) / 400;
    const unsigned yoe = (unsigned)(year - era * 400);
    const unsigned doy = (153 * (month + (month > 2 ? -3 : 9)) + 2) / 5 + day - 1;
    const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + (int64_t)doe - 719468;
}

// The profile allows the codecs of broadcast TV and of most IPTV sources. mpv plays them all, so
// the server never needs to convert the stream.
json device_profile()
{
    return {
        {"Name", "twinlead"},
        {"MaxStreamingBitrate", 120000000},
        {"DirectPlayProfiles",
         json::array({{{"Container", "ts,mpegts,m2ts,mp4,mkv"},
                       {"Type", "Video"},
                       {"VideoCodec", "mpeg2video,h264,hevc"},
                       {"AudioCodec", "ac3,eac3,aac,mp2,mp3"}}})},
        {"TranscodingProfiles", json::array()},
        {"SubtitleProfiles", json::array({{{"Format", "eia_608"}, {"Method", "Embed"}}})},
    };
}

// The profile for "Transcoded": no direct play, and one HLS target with H.264 and AAC.
json transcode_profile()
{
    return {
        {"Name", "twinlead"},
        {"MaxStreamingBitrate", 8000000},
        {"DirectPlayProfiles", json::array()},
        {"TranscodingProfiles",
         json::array({{{"Container", "ts"},
                       {"Type", "Video"},
                       {"VideoCodec", "h264"},
                       {"AudioCodec", "aac"},
                       {"Protocol", "hls"},
                       {"Context", "Streaming"},
                       {"MaxAudioChannels", "2"},
                       {"BreakOnNonKeyFrames", true}}})},
        {"SubtitleProfiles", json::array({{{"Format", "eia_608"}, {"Method", "Embed"}}})},
    };
}

// Removes the token from a transcoding URL of the server. The player sends the token in the
// Authorization header, and the log can show the URL.
std::string without_token(const std::string& url)
{
    auto question = url.find('?');
    if (question == std::string::npos) {
        return url;
    }
    std::string result = url.substr(0, question);
    std::string query = url.substr(question + 1);
    char separator = '?';
    size_t start = 0;
    while (start <= query.size()) {
        auto end = query.find('&', start);
        if (end == std::string::npos) {
            end = query.size();
        }
        std::string part = query.substr(start, end - start);
        std::string name = part.substr(0, part.find('='));
        std::string lower;
        for (unsigned char c : name) {
            lower += (char)std::tolower(c);
        }
        if (!part.empty() && lower != "api_key" && lower != "apikey") {
            result += separator + part;
            separator = '&';
        }
        start = end + 1;
    }
    return result;
}

Session read_session(const json& body)
{
    Session session;
    session.token = text(body, "AccessToken");
    session.user_id = text(member(body, "User"), "Id");
    session.user_name = text(member(body, "User"), "Name");
    if (session.token.empty() || session.user_id.empty()) {
        throw std::runtime_error("The sign-in response has no token or no user");
    }
    return session;
}

void add_once(std::vector<std::string>& values, const std::string& value)
{
    if (std::find(values.begin(), values.end(), value) == values.end()) {
        values.push_back(value);
    }
}

}  // namespace

int64_t parse_utc_time(const std::string& text)
{
    int year = 0, month = 0, day = 0, hour = 0, minute = 0, second = 0;
    if (std::sscanf(text.c_str(), "%4d-%2d-%2dT%2d:%2d:%2d", &year, &month, &day, &hour, &minute, &second) != 6) {
        return 0;
    }
    if (month < 1 || month > 12 || day < 1 || day > 31) {
        return 0;
    }
    return days_from_civil(year, (unsigned)month, (unsigned)day) * 86400 + hour * 3600 + minute * 60 + second;
}

Client::Client(std::string base_url, ClientInfo client, std::string token, std::string user_id,
               std::shared_ptr<HttpTransport> transport)
    : base_url_(std::move(base_url))
    , client_(std::move(client))
    , token_(std::move(token))
    , user_id_(std::move(user_id))
    , transport_(std::move(transport))
{
    while (!base_url_.empty() && base_url_.back() == '/') {
        base_url_.pop_back();
    }
}

RecordingSettings Client::recording_settings() const
{
    RecordingSettings settings;
    {
        const std::string path = "/LiveTv/Timers/Defaults";
        auto defaults = parse_body(request("GET", path), path);
        settings.padding = RecordingPadding{(int)number(defaults, "PrePaddingSeconds").value_or(0),
                                            (int)number(defaults, "PostPaddingSeconds").value_or(0)};
    }
    try {
        settings.disk = recordings_disk();
    } catch (const std::exception&) {
        // Only an administrator can read the storage. The other users get status 403.
    }
    return settings;
}

namespace {

// The space of a folder of /System/Info/Storage. -1 means that the server does not know, for
// example for a network folder.
std::optional<DiskSpace> folder_space(const json& folder)
{
    int64_t free = number(folder, "FreeSpace").value_or(-1);
    int64_t used = number(folder, "UsedSpace").value_or(-1);
    if (free < 0 || used < 0) return std::nullopt;
    return DiskSpace{free, free + used};
}

// The path with "/" for each separator and no separator at the end, for a prefix match.
std::string folder_key(std::string path)
{
    std::replace(path.begin(), path.end(), '\\', '/');
    while (!path.empty() && path.back() == '/') path.pop_back();
    return path + "/";
}

}  // namespace

std::optional<DiskSpace> Client::recordings_disk() const
{
    const std::string storage_path = "/System/Info/Storage";
    auto storage = parse_body(request("GET", storage_path), storage_path);

    // 1. A library that the server gives as a recordings folder.
    const std::string folders_path = "/LiveTv/Recordings/Folders";
    auto folders = parse_body(request("GET", folders_path + "?userId=" + encode(user_id_)), folders_path);
    std::set<std::string> ids;
    for (const auto& item : list(folders, "Items")) {
        ids.insert(text(item, "Id"));
    }
    for (const auto& library : list(storage, "Libraries")) {
        if (!ids.count(text(library, "Id"))) continue;
        for (const auto& folder : list(library, "Folders")) {
            if (auto space = folder_space(folder)) return space;
        }
    }

    // 2. The recording path of the Live TV settings: the folder that has it, with the longest
    // path. Without a recording path, the server records into its program data folder.
    const std::string config_path = "/System/Configuration/livetv";
    auto config = parse_body(request("GET", config_path), config_path);
    std::string recording;
    for (const char* key : {"RecordingPath", "SeriesRecordingPath", "MovieRecordingPath"}) {
        recording = text(config, key);
        if (!recording.empty()) break;
    }
    if (recording.empty()) {
        return folder_space(member(storage, "ProgramDataFolder"));
    }
    std::string target = folder_key(recording);
    std::optional<DiskSpace> best;
    size_t best_length = 0;
    auto consider = [&](const json& folder) {
        std::string path = text(folder, "Path");
        if (path.empty()) return;
        std::string key = folder_key(path);
        auto space = folder_space(folder);
        if (space && target.compare(0, key.size(), key) == 0 && key.size() > best_length) {
            best = space;
            best_length = key.size();
        }
    };
    for (const auto& library : list(storage, "Libraries")) {
        for (const auto& folder : list(library, "Folders")) consider(folder);
    }
    for (const auto& item : storage.items()) {
        if (item.value().is_object()) consider(item.value());
    }
    return best;
}

bool Client::set_favorite(const std::string& item_id, bool favorite) const
{
    const std::string path = "/UserFavoriteItems/" + escape_segment(item_id);
    auto body = parse_body(request(favorite ? "POST" : "DELETE", path + "?userId=" + encode(user_id_)), path);
    return flag(body, "IsFavorite");
}

LiveFeed Client::live_feed() const
{
    return LiveFeed{LiveServer::Jellyfin, base_url_ + "/socket", {authorization()}, R"({"MessageType":"KeepAlive"})"};
}

std::string Client::authorization() const
{
    std::string value = "MediaBrowser Client=\"" + header_value(client_.client) + "\", Device=\"" +
                        header_value(client_.device) + "\", DeviceId=\"" + header_value(client_.device_id) +
                        "\", Version=\"" + header_value(client_.version) + "\"";
    if (!token_.empty()) {
        value += ", Token=\"" + token_ + "\"";
    }
    return "Authorization: " + value;
}

std::string Client::request(const std::string& method, const std::string& path_and_query, const std::string& body) const
{
    std::vector<std::string> headers = {authorization(), "Accept: application/json"};
    auto response = transport_->send_with_headers(method, base_url_ + path_and_query, headers, body);
    if (response.status < 200 || response.status >= 300) {
        throw ApiError(response.status, path_only(path_and_query), response.body.substr(0, 300));
    }
    return std::move(response.body);
}

ServerInfo Client::public_info() const
{
    auto body = parse_body(request("GET", "/System/Info/Public"), "/System/Info/Public");
    ServerInfo info;
    info.id = text(body, "Id");
    info.name = text(body, "ServerName");
    info.version = text(body, "Version");
    info.product = text(body, "ProductName");
    return info;
}

bool Client::quick_connect_enabled() const
{
    auto body = parse_body(request("GET", "/QuickConnect/Enabled"), "/QuickConnect/Enabled");
    return body.is_boolean() && body.get<bool>();
}

QuickConnect Client::initiate_quick_connect() const
{
    auto body = parse_body(request("POST", "/QuickConnect/Initiate"), "/QuickConnect/Initiate");
    QuickConnect result;
    result.code = text(body, "Code");
    result.secret = text(body, "Secret");
    if (result.code.empty() || result.secret.empty()) {
        throw std::runtime_error("The Quick Connect response has no code");
    }
    return result;
}

bool Client::quick_connect_ready(const std::string& secret) const
{
    auto body = parse_body(request("GET", "/QuickConnect/Connect?secret=" + encode(secret)), "/QuickConnect/Connect");
    return flag(body, "Authenticated");
}

Session Client::authenticate_quick_connect(const std::string& secret) const
{
    json payload = {{"Secret", secret}};
    return read_session(parse_body(request("POST", "/Users/AuthenticateWithQuickConnect", payload.dump()),
                                   "/Users/AuthenticateWithQuickConnect"));
}

Session Client::authenticate(const std::string& user_name, const std::string& password) const
{
    json payload = {{"Username", user_name}, {"Pw", password}};
    return read_session(
        parse_body(request("POST", "/Users/AuthenticateByName", payload.dump()), "/Users/AuthenticateByName"));
}

bool Client::live_tv_enabled() const
{
    auto body = parse_body(request("GET", "/LiveTv/Info"), "/LiveTv/Info");
    if (!flag(body, "IsEnabled")) {
        return false;
    }
    const auto& users = list(body, "EnabledUsers");
    return users.empty() || std::any_of(users.begin(), users.end(), [this](const json& user) {
               return user.is_string() && user.get<std::string>() == user_id_;
           });
}

std::vector<GuideChannelInfo> Client::channels() const
{
    auto path = "/LiveTv/Channels?UserId=" + encode(user_id_) + "&EnableUserData=true&EnableImageTypes=Primary";
    auto body = parse_body(request("GET", path), "/LiveTv/Channels");
    std::vector<GuideChannelInfo> result;
    for (const auto& item : list(body, "Items")) {
        GuideChannelInfo channel;
        channel.id = text(item, "Id");
        if (channel.id.empty()) {
            continue;
        }
        channel.device_id = "jellyfin";
        channel.number = text(item, "ChannelNumber");
        if (channel.number.empty()) {
            channel.number = text(item, "Number");
        }
        channel.name = text(item, "Name");
        channel.call_sign = channel.name;
        auto tag = text(member(item, "ImageTags"), "Primary");
        if (!tag.empty()) {
            channel.image = base_url_ + "/Items/" + encode(channel.id) + "/Images/Primary?tag=" + encode(tag);
        }
        channel.favorite = flag(member(item, "UserData"), "IsFavorite");
        result.push_back(std::move(channel));
    }
    return result;
}

namespace {

// Reads a program item (BaseItemDto) as an airing, without the channel number. False when the
// item has no valid start and end time.
bool read_program(const json& item, const std::string& base_url, Airing& airing)
{
    airing.source = "jellyfin";
    airing.time = parse_utc_time(text(item, "StartDate"));
    auto end = parse_utc_time(text(item, "EndDate"));
    if (airing.time == 0 || end <= airing.time) {
        return false;
    }
    airing.duration = (int)(end - airing.time);
    airing.title = text(item, "Name");
    airing.episode_title = text(item, "EpisodeTitle");
    // News and paid programs often have the name of the show as the episode title.
    if (airing.episode_title == airing.title) {
        airing.episode_title.clear();
    }
    airing.summary = text(item, "Overview");
    airing.program_id = text(item, "Id");
    airing.content_rating = text(item, "OfficialRating");
    auto tag = text(member(item, "ImageTags"), "Primary");
    if (!tag.empty() && !airing.program_id.empty()) {
        airing.image = base_url + "/Items/" + encode(airing.program_id) + "/Images/Primary?tag=" + encode(tag);
    }

    auto season = number(item, "ParentIndexNumber");
    auto episode = number(item, "IndexNumber");
    if (season && *season > 0 && *season < kFirstYearSeason) {
        airing.season_number = (int)*season;
        if (episode && *episode > 0) {
            airing.episode_number = (int)*episode;
        }
    }

    if (flag(item, "IsMovie")) {
        airing.categories.push_back("Movie");
        airing.movie_id = airing.program_id;
        if (auto year = number(item, "ProductionYear")) {
            airing.release_year = (int)*year;
        }
    }
    if (flag(item, "IsSeries")) {
        airing.categories.push_back("Series");
    }
    if (flag(item, "IsSports")) {
        airing.categories.push_back("Sports event");
    }
    for (const auto& genre : list(item, "Genres")) {
        if (genre.is_string() && !genre.get<std::string>().empty()) {
            add_once(airing.genres, genre.get<std::string>());
        }
    }
    // The guide filters look for these genres, as in the guide data of Channels DVR.
    if (flag(item, "IsNews")) {
        add_once(airing.genres, "News");
    }
    if (flag(item, "IsKids")) {
        add_once(airing.genres, "Children");
    }
    if (flag(item, "IsLive")) {
        airing.tags.push_back("Live");
    }
    if (flag(item, "IsPremiere")) {
        airing.tags.push_back("New");
    }
    return true;
}

}  // namespace

std::vector<std::pair<std::string, Airing>> Client::search_programs(const std::string& text_to_find) const
{
    // /LiveTv/Programs ignores searchTerm. /Items uses it.
    const std::string path = "/Items";
    auto body = parse_body(request("GET", path + "?userId=" + encode(user_id_) + "&searchTerm=" + encode(text_to_find) +
                                              "&includeItemTypes=LiveTvProgram&recursive=true&limit=100"
                                              "&fields=Overview%2CGenres&enableImageTypes=Primary&imageTypeLimit=1"
                                              "&enableUserData=false"),
                           path);
    std::vector<std::pair<std::string, Airing>> result;
    for (const auto& item : list(body, "Items")) {
        Airing airing;
        if (read_program(item, base_url_, airing)) {
            result.emplace_back(text(item, "ChannelId"), std::move(airing));
        }
    }
    return result;
}

std::map<std::string, std::vector<Airing>> Client::programs(int64_t start_unix_seconds, int duration_seconds,
                                                            const std::map<std::string, std::string>& numbers) const
{
    auto iso = [](int64_t unix_seconds) {
        time_t value = (time_t)unix_seconds;
        std::tm parts{};
#ifdef _WIN32
        gmtime_s(&parts, &value);
#else
        gmtime_r(&value, &parts);
#endif
        char buffer[32];
        std::strftime(buffer, sizeof(buffer), "%Y-%m-%dT%H:%M:%SZ", &parts);
        return std::string(buffer);
    };
    json payload = {
        {"UserId", user_id_},
        {"MinEndDate", iso(start_unix_seconds)},
        {"MaxStartDate", iso(start_unix_seconds + duration_seconds)},
        {"Fields", json::array({"Overview", "Genres"})},
        {"EnableImages", true},
        {"ImageTypeLimit", 1},
        {"EnableImageTypes", json::array({"Primary"})},
        {"EnableUserData", false},
        {"SortBy", json::array({"StartDate"})},
    };
    auto body = parse_body(request("POST", "/LiveTv/Programs", payload.dump()), "/LiveTv/Programs");

    std::map<std::string, std::vector<Airing>> result;
    for (const auto& item : list(body, "Items")) {
        auto channel_id = text(item, "ChannelId");
        Airing airing;
        if (!read_program(item, base_url_, airing)) {
            continue;
        }
        auto channel_number = numbers.find(channel_id);
        if (channel_number != numbers.end()) {
            airing.channel = channel_number->second;
        }
        result[channel_id].push_back(std::move(airing));
    }
    return result;
}

std::vector<RecordingJob> Client::timers(const std::map<std::string, std::string>& numbers) const
{
    auto body = parse_body(request("GET", "/LiveTv/Timers"), "/LiveTv/Timers");

    std::vector<RecordingJob> jobs;
    for (const auto& item : list(body, "Items")) {
        auto status = text(item, "Status");
        if (status == "Completed") {
            continue;
        }
        // The program of the timer has the details of the airing. Without it, use the timer.
        Airing airing;
        const json& program = member(item, "ProgramInfo");
        if (!program.is_object() || !read_program(program, base_url_, airing)) {
            airing = Airing();
            if (!read_program(item, base_url_, airing)) {
                continue;
            }
            airing.program_id = text(item, "ProgramId");
        }
        if (airing.summary.empty()) {
            airing.summary = text(item, "Overview");
        }
        auto channel_id = text(item, "ChannelId");
        auto channel_number = numbers.find(channel_id);
        if (channel_number != numbers.end()) {
            airing.channel = channel_number->second;
        }

        RecordingJob job;
        job.id = text(item, "Id");
        job.name = text(item, "Name");
        auto pre = number(item, "PrePaddingSeconds").value_or(0);
        auto post = number(item, "PostPaddingSeconds").value_or(0);
        job.time = airing.time - pre;
        job.duration = (int)(airing.duration + pre + post);
        job.channels.push_back(airing.channel);
        job.channel_id = channel_id;
        if (!channel_id.empty()) job.channel_ids.push_back(channel_id);
        job.channel_name = text(item, "ChannelName");
        job.rule_id = text(item, "SeriesTimerId");
        job.skipped = status == "Cancelled";
        job.failed = status == "Error" || status == "ConflictedNotOk";
        job.conflict = status == "ConflictedOk" || status == "ConflictedNotOk";
        job.airing = std::move(airing);
        jobs.push_back(std::move(job));
    }
    return jobs;
}

void Client::record_program(const std::string& program_id) const
{
    if (program_id.empty()) {
        throw std::invalid_argument("The airing has no program identifier");
    }
    // The web client does the same: it gets the defaults of the program and sends them back.
    const std::string defaults_path = "/LiveTv/Timers/Defaults";
    auto timer = parse_body(request("GET", defaults_path + "?programId=" + encode(program_id)), defaults_path);
    request("POST", "/LiveTv/Timers", timer.dump());
}

void Client::cancel_timer(const std::string& timer_id) const
{
    request("DELETE", "/LiveTv/Timers/" + encode(timer_id));
}

void Client::record_series(const std::string& program_id, bool new_only) const
{
    if (program_id.empty()) {
        throw std::invalid_argument("The airing has no program identifier");
    }
    const std::string defaults_path = "/LiveTv/Timers/Defaults";
    auto timer = parse_body(request("GET", defaults_path + "?programId=" + encode(program_id)), defaults_path);
    timer["RecordNewOnly"] = new_only;
    request("POST", "/LiveTv/SeriesTimers", timer.dump());
}

std::optional<RecordingRule> Client::series_timer(const std::string& program_id) const
{
    if (program_id.empty()) {
        return std::nullopt;
    }
    const std::string program_path = "/LiveTv/Programs/" + escape_segment(program_id);
    auto program = parse_body(request("GET", program_path + "?userId=" + encode(user_id_)), program_path);
    auto id = text(program, "SeriesTimerId");
    if (id.empty()) {
        return std::nullopt;
    }
    const std::string path = "/LiveTv/SeriesTimers/" + escape_segment(id);
    auto item = parse_body(request("GET", path), path);
    RecordingRule rule;
    rule.id = id;
    rule.name = text(item, "Name");
    rule.new_only = flag(item, "RecordNewOnly");
    return rule;
}

void Client::cancel_series_timer(const std::string& series_timer_id) const
{
    request("DELETE", "/LiveTv/SeriesTimers/" + escape_segment(series_timer_id));
}

void Client::delete_item(const std::string& item_id) const
{
    request("DELETE", "/Items/" + encode(item_id));
}

LiveSession Client::open(const std::string& channel_id, bool transcode) const
{
    return playback_info(channel_id, "", true, transcode);
}

LiveSession Client::open_recording(const Episode& episode) const
{
    return playback_info(episode.id, episode.media_key, false, true);
}

LiveSession Client::playback_info(const std::string& item_id, const std::string& media_source_id, bool live,
                                  bool transcode) const
{
    json payload = {
        {"UserId", user_id_},
        {"AutoOpenLiveStream", live},
        {"EnableDirectPlay", !transcode},
        {"EnableDirectStream", !transcode},
        {"EnableTranscoding", transcode},
        {"DeviceProfile", transcode ? transcode_profile() : device_profile()},
    };
    if (!media_source_id.empty()) {
        payload["MediaSourceId"] = media_source_id;
    }
    if (transcode) {
        payload["MaxStreamingBitrate"] = 8000000;
    }
    std::string path = "/Items/" + escape_segment(item_id) + "/PlaybackInfo";
    std::string response;
    try {
        response = request("POST", path, payload.dump());
    } catch (const ApiError& e) {
        // When it cannot open a tuner, the server sends status 500 with no reason. Its log has
        // "Error opening tuner". The Xbox and Windows app shows the same text.
        if (live && e.status() == 500) {
            throw TuneError("The server could not open a tuner for the channel. All of its tuners may be in use.");
        }
        throw;
    }
    auto body = parse_body(response, path);
    auto error = text(body, "ErrorCode");
    const auto& sources = list(body, "MediaSources");
    if (!error.empty() || sources.empty()) {
        throw TuneError("The server cannot open the " + std::string(live ? "channel" : "recording") +
                        (error.empty() ? std::string() : ": " + error));
    }
    const auto& source = sources.front();
    LiveSession session;
    session.item_id = item_id;
    session.media_source_id = text(source, "Id");
    session.live_stream_id = text(source, "LiveStreamId");
    session.play_session_id = text(body, "PlaySessionId");
    for (const auto& stream : list(source, "MediaStreams")) {
        auto type = text(stream, "Type");
        if (type == "Video" && session.video_codec.empty()) {
            session.video_codec = text(stream, "Codec");
        } else if (type == "Audio" && session.audio_codec.empty()) {
            session.audio_codec = text(stream, "Codec");
        }
    }
    if (session.media_source_id.empty()) {
        throw TuneError("The server sent no media source");
    }
    if (transcode) {
        session.transcoding_url = without_token(text(source, "TranscodingUrl"));
        if (session.transcoding_url.empty()) {
            throw TuneError("The server cannot convert the stream");
        }
    }
    return session;
}

StreamRequest Client::live_stream(const LiveSession& session) const
{
    StreamRequest stream;
    if (!session.transcoding_url.empty()) {
        stream.url = base_url_ + session.transcoding_url;
        stream.headers.push_back(authorization());
        return stream;
    }
    stream.url = base_url_ + "/Videos/" + escape_segment(session.item_id) +
                 "/stream?static=true&container=ts&mediaSourceId=" + encode(session.media_source_id);
    if (!session.live_stream_id.empty()) {
        stream.url += "&liveStreamId=" + encode(session.live_stream_id);
    }
    if (!session.play_session_id.empty()) {
        stream.url += "&playSessionId=" + encode(session.play_session_id);
    }
    stream.headers.push_back(authorization());
    return stream;
}

void Client::report(const LiveSession& session, PlayState state, int64_t position_ms) const
{
    json payload = {
        {"ItemId", session.item_id},
        {"MediaSourceId", session.media_source_id},
        {"PlaySessionId", session.play_session_id},
        {"PlayMethod", session.transcoding_url.empty() ? "DirectStream" : "Transcode"},
        {"CanSeek", false},
        {"IsPaused", state == PlayState::Paused},
        {"PositionTicks", position_ms * kTicksPerMillisecond},
    };
    if (!session.live_stream_id.empty()) {
        payload["LiveStreamId"] = session.live_stream_id;
    }
    if (state == PlayState::Started) {
        request("POST", "/Sessions/Playing", payload.dump());
        return;
    }
    payload["EventName"] = state == PlayState::Paused ? "Pause" : "TimeUpdate";
    request("POST", "/Sessions/Playing/Progress", payload.dump());
}

void Client::close(const LiveSession& session) const
{
    json payload = {
        {"ItemId", session.item_id},
        {"MediaSourceId", session.media_source_id},
        {"PlaySessionId", session.play_session_id},
    };
    if (!session.live_stream_id.empty()) {
        payload["LiveStreamId"] = session.live_stream_id;
    }
    // The second request closes the stream also when the first one fails.
    std::exception_ptr first;
    try {
        request("POST", "/Sessions/Playing/Stopped", payload.dump());
    } catch (...) {
        first = std::current_exception();
    }
    if (!session.transcoding_url.empty()) {
        try {
            request("DELETE", "/Videos/ActiveEncodings?deviceId=" + encode(client_.device_id) +
                                  "&playSessionId=" + encode(session.play_session_id));
        } catch (...) {
            if (!first) {
                first = std::current_exception();
            }
        }
    }
    if (!session.live_stream_id.empty()) {
        request("POST", "/LiveStreams/Close?liveStreamId=" + encode(session.live_stream_id));
    }
    if (first) {
        std::rethrow_exception(first);
    }
}

namespace {

// Only the letters and the digits, in lower case.
std::string simple_text(const std::string& value)
{
    std::string result;
    for (unsigned char c : value) {
        if (std::isalnum(c)) {
            result += (char)std::tolower(c);
        }
    }
    return result;
}

}  // namespace

RecordingList Client::recordings(bool* can_delete) const
{
    std::string path = "/LiveTv/Recordings?userId=" + encode(user_id_) +
                       "&fields=Overview,Genres,DateCreated,MediaSources&enableUserData=true&enableImages=true";
    auto body = parse_body(request("GET", path), "/LiveTv/Recordings");

    RecordingList result;
    std::map<std::string, size_t> show_index;
    auto image = [this](const std::string& item_id, const std::string& tag, int width) -> std::string {
        if (item_id.empty() || tag.empty()) {
            return {};
        }
        return base_url_ + "/Items/" + encode(item_id) + "/Images/Primary?tag=" + encode(tag) +
               "&maxWidth=" + std::to_string(width);
    };

    for (const auto& item : list(body, "Items")) {
        Episode episode;
        episode.id = text(item, "Id");
        const auto& sources = list(item, "MediaSources");
        if (episode.id.empty() || sources.empty()) {
            continue;
        }
        episode.media_key = text(sources[0], "Id");

        std::string name = text(item, "Name");
        std::string series = text(item, "SeriesName");
        std::string series_id = text(item, "SeriesId");
        bool movie = flag(item, "IsMovie") || text(item, "Type") == "Movie";
        episode.title = series.empty() ? name : series;
        episode.episode_title = text(item, "EpisodeTitle");
        // After the recording, the server can name the item after its file, for example
        // "Show Name S2026E1214". Such a name is not an episode title.
        if (episode.episode_title.empty() && !series.empty() &&
            simple_text(name).rfind(simple_text(series), 0) != 0) {
            episode.episode_title = name;
        }
        auto season = number(item, "ParentIndexNumber");
        auto index = number(item, "IndexNumber");
        if (season && *season > 0 && *season < kFirstYearSeason) {
            episode.season_number = (int)*season;
            if (index && *index > 0) {
                episode.episode_number = (int)*index;
            }
        }
        episode.summary = text(item, "Overview");
        episode.full_summary = episode.summary;
        episode.content_rating = text(item, "OfficialRating");
        for (const auto& genre : list(item, "Genres")) {
            if (genre.is_string()) {
                episode.genres.push_back(genre.get<std::string>());
            }
        }
        episode.channel = text(item, "ChannelName");
        episode.image_url = image(episode.id, text(member(item, "ImageTags"), "Primary"), 480);
        episode.created_at_ms = parse_utc_time(text(item, "DateCreated")) * 1000;
        episode.original_air_date = text(item, "PremiereDate").substr(0, 10);

        auto ticks = number(item, "RunTimeTicks");
        if (ticks && *ticks > 0) {
            episode.duration = *ticks / (kTicksPerMillisecond * 1000.0);
        } else {
            // A recording that continues has no run time yet.
            int64_t start = parse_utc_time(text(item, "StartDate"));
            int64_t end = parse_utc_time(text(item, "EndDate"));
            if (start > 0 && end > start) {
                episode.duration = (double)(end - start);
            }
        }
        const auto& user = member(item, "UserData");
        episode.playback_time = number(user, "PlaybackPositionTicks").value_or(0) / (kTicksPerMillisecond * 1000.0);
        episode.watched = flag(user, "Played");
        episode.completed = text(item, "Status") != "InProgress";
        episode.processed = true;

        if (movie || series_id.empty()) {
            episode.show_id = "item/" + episode.id;
        } else {
            episode.show_id = series_id;
        }
        auto known = show_index.find(episode.show_id);
        if (known == show_index.end()) {
            Show show;
            show.id = episode.show_id;
            show.name = episode.title;
            show.image_url = image(series_id, text(item, "SeriesPrimaryImageTag"), 480);
            if (show.image_url.empty()) {
                show.image_url = episode.image_url;
            }
            show.created_at_ms = episode.created_at_ms;
            result.shows.push_back(std::move(show));
            known = show_index.emplace(episode.show_id, result.shows.size() - 1).first;
        }
        Show& show = result.shows[known->second];
        show.episode_count++;
        if (!episode.watched) {
            show.number_unwatched++;
        }
        show.last_recorded_at_ms = std::max(show.last_recorded_at_ms, episode.created_at_ms);
        show.created_at_ms = std::min(show.created_at_ms, episode.created_at_ms);
        result.episodes.push_back(std::move(episode));
    }
    // The list leaves out CanDelete, also when the request asks for it. One recording has it,
    // and the permission of the user is the same for all recordings. A recording that continues
    // always has CanDelete false, so use a complete recording.
    auto complete = std::find_if(result.episodes.begin(), result.episodes.end(),
                                 [](const Episode& episode) { return episode.completed; });
    if (can_delete && complete != result.episodes.end()) {
        // Without the answer, the app does not offer a delete. The list still shows.
        try {
            const std::string one = "/LiveTv/Recordings/" + encode(complete->id);
            auto item = parse_body(request("GET", one + "?userId=" + encode(user_id_)), one);
            *can_delete = flag(item, "CanDelete");
        } catch (const std::exception&) {
            *can_delete = false;
        }
    }
    return result;
}

StreamRequest Client::recording_stream(const Episode& episode) const
{
    StreamRequest stream;
    stream.url = base_url_ + "/Videos/" + escape_segment(episode.id) + "/stream?static=true";
    if (!episode.media_key.empty()) {
        stream.url += "&mediaSourceId=" + encode(episode.media_key);
    }
    stream.headers.push_back(authorization());
    return stream;
}

std::vector<std::pair<double, double>> Client::commercial_segments(const std::string& item_id) const
{
    const std::string path = "/MediaSegments/" + escape_segment(item_id);
    auto body = parse_body(request("GET", path + "?includeSegmentTypes=Commercial"), path);
    std::vector<std::pair<double, double>> breaks;
    constexpr double kTicksPerSecond = 10000000.0;
    for (const auto& segment : list(body, "Items")) {
        if (text(segment, "Type") != "Commercial") {
            continue;
        }
        double start = number(segment, "StartTicks").value_or(0) / kTicksPerSecond;
        double end = number(segment, "EndTicks").value_or(0) / kTicksPerSecond;
        if (end > start) {
            breaks.emplace_back(start, end);
        }
    }
    std::sort(breaks.begin(), breaks.end());
    return breaks;
}

void Client::set_position(const std::string& item_id, int64_t position_ms) const
{
    json payload = {{"PlaybackPositionTicks", (position_ms < 0 ? 0 : position_ms) * kTicksPerMillisecond}};
    request("POST", "/UserItems/" + escape_segment(item_id) + "/UserData?userId=" + encode(user_id_), payload.dump());
}

void Client::set_played(const std::string& item_id, bool played) const
{
    request(played ? "POST" : "DELETE", "/UserPlayedItems/" + escape_segment(item_id) + "?userId=" + encode(user_id_));
}

}  // namespace twinlead::jellyfin
