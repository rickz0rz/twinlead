#include <doctest/doctest.h>

#include "twinlead/live_updates.hpp"

using namespace twinlead;
using json = nlohmann::json;

TEST_CASE("Channels DVR events: jobs and rules change the schedule, files the recordings")
{
    CHECK(channels_event_change(json{{"Type", "jobs.created"}, {"Name", "1700000000-ch2.1"}}) == kScheduleChange);
    CHECK(channels_event_change(json{{"Type", "jobs.deleted"}}) == kScheduleChange);
    CHECK(channels_event_change(json{{"Type", "rules.updated"}}) == kScheduleChange);
    CHECK(channels_event_change(json{{"Type", "files.deleted"}, {"Name", "12"}}) == kRecordingsChange);
    CHECK(channels_event_change(json{{"Type", "groups.set"}}) == kRecordingsChange);
    CHECK(channels_event_change(json{{"Type", "upnext.set"}}) == kRecordingsChange);
    CHECK(channels_event_change(json{{"Type", "hello"}, {"Version", "1.0"}}) == kNoChange);
    CHECK(channels_event_change(json{{"Type", "activities.set"}, {"Name", "6-scanner"}}) == kNoChange);
    CHECK(channels_event_change(json{{"Type", "programs.set"}}) == kNoChange);
    CHECK(channels_event_change(json::array()) == kNoChange);
}

TEST_CASE("EventLineReader joins lines that come in parts and skips bad lines")
{
    EventLineReader reader;
    CHECK(reader.feed("{\"Type\": \"hel").empty());
    auto events = reader.feed("lo\"}\n\n{\"Type\": \"jobs.created\"}\nnot json\n{\"Type\":");
    REQUIRE(events.size() == 2);
    CHECK(events[0]["Type"] == "hello");
    CHECK(events[1]["Type"] == "jobs.created");
    events = reader.feed(" \"files.deleted\"}\r\n");
    REQUIRE(events.size() == 1);
    CHECK(events[0]["Type"] == "files.deleted");
}

TEST_CASE("Jellyfin messages: timers change the schedule, a library change the recordings")
{
    CHECK(jellyfin_message_change(json::parse(R"({"MessageType":"TimerCreated","Data":{"Id":"a","ProgramId":"b"}})")) ==
          kScheduleChange);
    CHECK(jellyfin_message_change(json{{"MessageType", "TimerCancelled"}}) == kScheduleChange);
    CHECK(jellyfin_message_change(json{{"MessageType", "SeriesTimerCreated"}}) == kScheduleChange);
    CHECK(jellyfin_message_change(json{{"MessageType", "SeriesTimerCancelled"}}) == kScheduleChange);
    CHECK(jellyfin_message_change(json::parse(
              R"({"MessageType":"LibraryChanged","Data":{"ItemsAdded":[],"ItemsUpdated":[],"ItemsRemoved":["c"]}})")) ==
          kRecordingsChange);
    CHECK(jellyfin_message_change(json::parse(
              R"({"MessageType":"LibraryChanged","Data":{"ItemsAdded":[],"ItemsUpdated":[],"ItemsRemoved":[]}})")) ==
          kNoChange);
    CHECK(jellyfin_message_change(json{{"MessageType", "ForceKeepAlive"}, {"Data", 60}}) == kNoChange);
    CHECK(jellyfin_message_change(json{{"MessageType", "RefreshProgress"}}) == kNoChange);
}

TEST_CASE("Plex notifications: subscriptions change the schedule, library items the recordings")
{
    CHECK(plex_notification_change(json::parse(R"({"NotificationContainer":{"type":"provider.subscription.change",
        "MediaProviderSubscriptionNotification":[{"event":"created","id":1,"type":"episode"}]}})")) == kScheduleChange);
    auto activity = [](const char* event, const char* type) {
        return json{{"NotificationContainer",
                     {{"type", "activity"},
                      {"ActivityNotification", json::array({{{"event", event}, {"Activity", {{"type", type}}}}})}}}};
    };
    CHECK(plex_notification_change(activity("ended", "provider.subscriptions.process")) == kScheduleChange);
    CHECK(plex_notification_change(activity("started", "provider.subscriptions.process")) == kNoChange);
    CHECK(plex_notification_change(activity("ended", "library.update.section")) == kNoChange);

    auto timeline = [](const char* identifier, int type, int state) {
        return json{{"NotificationContainer",
                     {{"type", "timeline"},
                      {"TimelineEntry",
                       json::array({{{"identifier", identifier}, {"type", type}, {"state", state}, {"itemID", "1"}}})}}}};
    };
    CHECK(plex_notification_change(timeline("com.plexapp.plugins.library", 4, 5)) == kRecordingsChange);
    CHECK(plex_notification_change(timeline("com.plexapp.plugins.library", 1, 9)) == kRecordingsChange);
    CHECK(plex_notification_change(timeline("com.plexapp.plugins.library", 4, 3)) == kNoChange);
    CHECK(plex_notification_change(timeline("com.plexapp.plugins.library", 8, 5)) == kNoChange);
    CHECK(plex_notification_change(timeline("tv.plex.providers.epg.cloud:1", 4, 5)) == kNoChange);
    CHECK(plex_notification_change(json::parse(R"({"NotificationContainer":{"type":"playing"}})")) == kNoChange);
    CHECK(plex_notification_change(json::parse(R"({"NotificationContainer":{"type":"provider.content.change"}})")) ==
          kNoChange);
}

TEST_CASE("ChangeBatcher gives one change for each 600 ms window")
{
    ChangeBatcher batcher;
    CHECK(batcher.take(0) == kNoChange);
    batcher.add(kScheduleChange, 1000);
    batcher.add(kNoChange, 1100);
    batcher.add(kRecordingsChange, 1500);
    CHECK(batcher.take(1599) == kNoChange);
    CHECK(batcher.take(1600) == kAllChanges);
    CHECK(batcher.take(5000) == kNoChange);
    batcher.add(kRecordingsChange, 6000);
    CHECK(batcher.take(6600) == kRecordingsChange);
}

TEST_CASE("next_reconnect_seconds doubles to 64 seconds")
{
    CHECK(next_reconnect_seconds(0) == 1);
    CHECK(next_reconnect_seconds(1) == 2);
    CHECK(next_reconnect_seconds(32) == 64);
    CHECK(next_reconnect_seconds(64) == 64);
}

TEST_CASE("WebSocket frames: the client masks its frames, and the reader joins parts")
{
    const uint8_t mask[4] = {1, 2, 3, 4};
    std::string frame = websocket::encode_frame(websocket::kText, "Hi", mask);
    REQUIRE(frame.size() == 8);
    CHECK((uint8_t)frame[0] == 0x81);
    CHECK((uint8_t)frame[1] == 0x82);
    CHECK(frame[6] == ('H' ^ 1));
    CHECK(frame[7] == ('i' ^ 2));
    // A 300-byte payload uses the 16-bit length.
    std::string long_frame = websocket::encode_frame(websocket::kText, std::string(300, 'x'), mask);
    CHECK((uint8_t)long_frame[1] == (0x80 | 126));
    CHECK(long_frame.size() == 4 + 4 + 300);

    websocket::Reader reader;
    // The server does not mask. The first part of a text message, a ping between the parts, then
    // the last part, which comes in two reads.
    std::string data = std::string("\x01\x03" "abc", 5) + std::string("\x89\x00", 2) + std::string("\x80\x02" "de", 4);
    reader.feed(data.substr(0, 8));
    auto ping = reader.next();
    REQUIRE(ping);
    CHECK(ping->opcode == websocket::kPing);
    CHECK_FALSE(reader.next());
    reader.feed(data.substr(8));
    auto text = reader.next();
    REQUIRE(text);
    CHECK(text->opcode == websocket::kText);
    CHECK(text->payload == "abcde");
    CHECK_FALSE(reader.next());

    // A masked frame is read too, and a 16-bit length.
    websocket::Reader masked;
    masked.feed(websocket::encode_frame(websocket::kText, std::string(200, 'y'), mask));
    auto big = masked.next();
    REQUIRE(big);
    CHECK(big->payload == std::string(200, 'y'));

    websocket::Reader bad;
    bad.feed(std::string("\x80\x01" "x", 3));
    CHECK_THROWS(bad.next());
}

TEST_CASE("WebSocket handshake and base64")
{
    CHECK(websocket::base64("") == "");
    CHECK(websocket::base64("f") == "Zg==");
    CHECK(websocket::base64("fo") == "Zm8=");
    CHECK(websocket::base64("foo") == "Zm9v");
    std::string request = websocket::handshake_request("http://192.0.2.10:32400/:/websockets/notifications",
                                                       {"X-Plex-Token: made-up"}, "a2V5", "twinlead/1.0");
    CHECK(request.rfind("GET /:/websockets/notifications HTTP/1.1\r\nHost: 192.0.2.10:32400\r\n", 0) == 0);
    CHECK(request.find("Sec-WebSocket-Key: a2V5\r\n") != std::string::npos);
    CHECK(request.find("X-Plex-Token: made-up\r\n") != std::string::npos);
    CHECK(request.substr(request.size() - 4) == "\r\n\r\n");
    CHECK(websocket::handshake_request("http://192.0.2.10", {}, "k", "").rfind("GET / HTTP/1.1", 0) == 0);
}
