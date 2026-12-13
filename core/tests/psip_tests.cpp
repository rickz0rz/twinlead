#include <doctest/doctest.h>

#include <algorithm>
#include <cstring>
#include <map>
#include <string>
#include <vector>

#include "twinlead/hdhomerun/psip.hpp"

using namespace twinlead::hdhomerun::psip;

namespace {

using Bytes = std::vector<uint8_t>;

void put16(Bytes& b, uint16_t v)
{
    b.push_back((uint8_t)(v >> 8));
    b.push_back((uint8_t)v);
}

void put32(Bytes& b, uint32_t v)
{
    put16(b, (uint16_t)(v >> 16));
    put16(b, (uint16_t)v);
}

// A multiple_string_structure with one English string in one Latin-1 segment.
Bytes text(const std::string& value)
{
    Bytes b = {1, 'e', 'n', 'g', 1, 0x00, 0x00, (uint8_t)value.size()};
    b.insert(b.end(), value.begin(), value.end());
    return b;
}

// A long section: the header, the body and the CRC. body starts after section_number and
// last_section_number, with protocol_version.
Bytes section(uint8_t table, uint16_t extension, uint8_t number, uint8_t last, const Bytes& body)
{
    Bytes s = {table, 0, 0};
    put16(s, extension);
    s.push_back(0xC1);  // reserved, version 0, current_next_indicator 1
    s.push_back(number);
    s.push_back(last);
    s.push_back(0);  // protocol_version
    s.insert(s.end(), body.begin(), body.end());
    size_t length = s.size() - 3 + 4;
    s[1] = (uint8_t)(0xF0 | (length >> 8));
    s[2] = (uint8_t)length;
    put32(s, crc32_mpeg(s.data(), s.size()));
    return s;
}

// MGT entry: table_type, PID.
Bytes mgt(const std::vector<std::pair<uint16_t, uint16_t>>& tables)
{
    Bytes body;
    put16(body, (uint16_t)tables.size());
    for (auto [type, pid] : tables) {
        put16(body, type);
        put16(body, (uint16_t)(0xE000 | pid));
        body.push_back(0xE0);
        put32(body, 0);
        put16(body, 0xF000);
    }
    put16(body, 0xF000);
    return section(0xC7, 0, 0, 0, body);
}

struct Channel {
    std::string name;
    int major, minor;
    uint16_t source;
};

Bytes tvct(const std::vector<Channel>& channels)
{
    Bytes body = {(uint8_t)channels.size()};
    for (const auto& c : channels) {
        for (size_t i = 0; i < 7; i++) {
            put16(body, i < c.name.size() ? (uint8_t)c.name[i] : ' ');
        }
        body.push_back((uint8_t)(0xF0 | (c.major >> 6)));
        body.push_back((uint8_t)(((c.major & 0x3F) << 2) | (c.minor >> 8)));
        body.push_back((uint8_t)c.minor);
        body.push_back(0x04);  // modulation: 8-VSB
        put32(body, 0);        // carrier_frequency
        put16(body, 1);        // channel_TSID
        put16(body, (uint16_t)c.minor);  // program_number
        body.push_back(0x0D);  // ETM_location 0, not hidden, hide_guide 1
        body.push_back(0xC2);  // service_type 2: digital TV
        put16(body, c.source);
        put16(body, 0xFC00);   // descriptors_length 0
    }
    put16(body, 0xFC00);
    return section(0xC8, 1, 0, 0, body);
}

Bytes stt(uint32_t gps_time, uint8_t offset)
{
    Bytes body;
    put32(body, gps_time);
    body.push_back(offset);
    put16(body, 0);  // daylight_saving
    return section(0xCD, 0, 0, 0, body);
}

struct EventSpec {
    uint16_t id;
    uint32_t start_gps;
    uint32_t length;
    std::string title;
    bool has_text;
    Bytes genres;
};

Bytes eit(uint16_t source, uint8_t number, uint8_t last, const std::vector<EventSpec>& events)
{
    Bytes body = {(uint8_t)events.size()};
    for (const auto& e : events) {
        put16(body, (uint16_t)(0xC000 | e.id));
        put32(body, e.start_gps);
        body.push_back((uint8_t)(0xC0 | ((e.has_text ? 1 : 0) << 4) | (e.length >> 16)));
        body.push_back((uint8_t)(e.length >> 8));
        body.push_back((uint8_t)e.length);
        Bytes title = text(e.title);
        body.push_back((uint8_t)title.size());
        body.insert(body.end(), title.begin(), title.end());
        Bytes descriptors;
        if (!e.genres.empty()) {
            descriptors.push_back(0xAB);
            descriptors.push_back((uint8_t)(1 + e.genres.size()));
            descriptors.push_back((uint8_t)(0xE0 | e.genres.size()));
            descriptors.insert(descriptors.end(), e.genres.begin(), e.genres.end());
        }
        put16(body, (uint16_t)(0xF000 | descriptors.size()));
        body.insert(body.end(), descriptors.begin(), descriptors.end());
    }
    return section(0xCB, source, number, last, body);
}

Bytes ett(uint16_t source, uint16_t event, const std::string& value)
{
    Bytes body;
    put32(body, event_etm_id(source, event));
    Bytes t = text(value);
    body.insert(body.end(), t.begin(), t.end());
    return section(0xCC, 0, 0, 0, body);
}

// Packs sections into transport stream packets of one PID. Each section starts in a new packet,
// except when together is true: then the next section starts in the same packet.
struct Stream {
    Bytes bytes;
    std::map<uint16_t, int> continuity;

    void packet(uint16_t pid, bool start, const Bytes& payload)
    {
        Bytes p = {0x47, (uint8_t)((start ? 0x40 : 0) | (pid >> 8)), (uint8_t)pid,
                   (uint8_t)(0x10 | (continuity[pid]++ & 0x0F))};
        p.insert(p.end(), payload.begin(), payload.end());
        p.resize(188, 0xFF);
        bytes.insert(bytes.end(), p.begin(), p.end());
    }

    void sections(uint16_t pid, const std::vector<Bytes>& list)
    {
        Bytes all;
        for (const auto& s : list) {
            all.insert(all.end(), s.begin(), s.end());
        }
        Bytes first = {0};  // pointer_field
        size_t take = std::min(all.size(), (size_t)183);
        first.insert(first.end(), all.begin(), all.begin() + (long)take);
        packet(pid, true, first);
        for (size_t i = take; i < all.size(); i += 184) {
            size_t n = std::min(all.size() - i, (size_t)184);
            packet(pid, false, Bytes(all.begin() + (long)i, all.begin() + (long)(i + n)));
        }
    }
};

constexpr uint16_t kEit0 = 0x1D00;
constexpr uint16_t kEtt0 = 0x1E00;
// 2026-01-01 00:00:00 UTC is GPS time 1451260818 with an offset of 18 seconds.
constexpr uint32_t kStartGps = 1451260818;
constexpr int64_t kStartUnix = 1767225600;

Stream fullStream()
{
    Stream s;
    s.sections(0x1FFB, {mgt({{0x0100, kEit0}, {0x0200, kEtt0}})});
    s.sections(0x1FFB, {tvct({{"TEST-HD", 2, 1, 3}, {"TEST2", 2, 2, 4}})});
    s.sections(0x1FFB, {stt(kStartGps, 18)});
    std::string longTitle(150, 'x');
    s.sections(kEit0, {eit(3, 0, 0, {{1, kStartGps, 1800, "News", true, {0x2B}},
                                     {2, kStartGps + 1800, 3600, longTitle, false, {}}}),
                       eit(4, 0, 0, {{7, kStartGps, 7200, "Movie", true, {}}})});
    s.sections(kEtt0, {ett(3, 1, "The news of the day.")});
    return s;
}

}  // namespace

TEST_CASE("crc32_mpeg gives the CRC-32/MPEG-2 check value")
{
    const char* check = "123456789";
    CHECK(crc32_mpeg((const uint8_t*)check, 9) == 0x0376E6E7u);
}

TEST_CASE("gps_to_unix subtracts the leap seconds")
{
    CHECK(gps_to_unix(0, 0) == 315964800);
    CHECK(gps_to_unix(kStartGps, 18) == kStartUnix);
}

TEST_CASE("decode_multiple_string decodes Latin-1 and UTF-16")
{
    Bytes latin = {1, 'e', 'n', 'g', 1, 0x00, 0x00, 4, 'C', 'a', 'f', 0xE9};
    CHECK(decode_multiple_string(latin.data(), latin.size()) == "Caf\xC3\xA9");

    Bytes utf16 = {1, 'e', 'n', 'g', 1, 0x00, 0x3F, 4, 0x00, 'O', 0x20, 0xAC};
    CHECK(decode_multiple_string(utf16.data(), utf16.size()) == "O\xE2\x82\xAC");

    Bytes huffman = {1, 'e', 'n', 'g', 1, 0x01, 0x00, 2, 0x12, 0x34};
    bool compressed = false;
    CHECK(decode_multiple_string(huffman.data(), huffman.size(), &compressed).empty());
    CHECK(compressed);

    Bytes none = {0};
    CHECK(decode_multiple_string(none.data(), none.size()).empty());
}

TEST_CASE("Parser reads the channels, the events and the texts")
{
    Stream s = fullStream();
    Parser parser;
    parser.feed(s.bytes.data(), s.bytes.size());
    Guide guide = parser.guide();

    REQUIRE(guide.channels.size() == 2);
    CHECK(guide.channels[0].short_name == "TEST-HD");
    CHECK(guide.channels[0].major == 2);
    CHECK(guide.channels[0].minor == 1);
    CHECK(guide.channels[0].source_id == 3);
    CHECK(guide.channels[0].service_type == 2);
    CHECK(guide.channels[1].short_name == "TEST2");

    REQUIRE(guide.events.size() == 3);
    const Event& news = guide.events[0];
    CHECK(news.source_id == 3);
    CHECK(news.title == "News");
    CHECK(news.start == kStartUnix);
    CHECK(news.duration_seconds == 1800);
    CHECK(news.description == "The news of the day.");
    CHECK(news.genres == Bytes{0x2B});
    // The second event has a title that makes the section longer than one packet.
    CHECK(guide.events[1].title == std::string(150, 'x'));
    CHECK(guide.events[1].start == kStartUnix + 1800);
    CHECK(guide.events[1].description.empty());
    CHECK(guide.events[2].source_id == 4);
    CHECK(guide.events[2].title == "Movie");

    Progress progress = parser.progress();
    CHECK(progress.events_complete());
    CHECK(progress.eit_sections_seen == 2);
    CHECK(progress.texts_expected == 2);
    CHECK(progress.texts_seen == 1);
}

TEST_CASE("Parser reads a stream in pieces of any size")
{
    Stream s = fullStream();
    Parser parser;
    for (size_t i = 0; i < s.bytes.size(); i += 7) {
        parser.feed(s.bytes.data() + i, std::min((size_t)7, s.bytes.size() - i));
    }
    CHECK(parser.guide().events.size() == 3);
    CHECK(parser.packets() == s.bytes.size() / 188);
}

TEST_CASE("Parser ignores the EIT before the MGT and drops a section with a bad CRC")
{
    Stream s;
    s.sections(kEit0, {eit(3, 0, 0, {{1, kStartGps, 1800, "Early", false, {}}})});
    s.sections(0x1FFB, {mgt({{0x0100, kEit0}})});
    Bytes bad = eit(3, 0, 0, {{2, kStartGps, 1800, "Bad", false, {}}});
    bad[12] ^= 0xFF;
    s.sections(kEit0, {bad});
    s.sections(kEit0, {eit(3, 0, 0, {{3, kStartGps, 1800, "Good", false, {}}})});

    Parser parser;
    parser.feed(s.bytes.data(), s.bytes.size());
    Guide guide = parser.guide();
    REQUIRE(guide.events.size() == 1);
    CHECK(guide.events[0].title == "Good");
}

TEST_CASE("Parser drops a section when a packet is lost")
{
    Stream s;
    s.sections(0x1FFB, {mgt({{0x0100, kEit0}})});
    Stream eits;
    eits.sections(kEit0, {eit(3, 0, 0, {{1, kStartGps, 1800, std::string(250, 'y'), false, {}}})});
    // Remove the second packet of the EIT section.
    eits.bytes.erase(eits.bytes.begin() + 188, eits.bytes.begin() + 376);
    s.bytes.insert(s.bytes.end(), eits.bytes.begin(), eits.bytes.end());

    Parser parser;
    parser.feed(s.bytes.data(), s.bytes.size());
    CHECK(parser.guide().events.empty());
}

TEST_CASE("Parser adds a text that arrives before its event")
{
    Stream s;
    s.sections(0x1FFB, {mgt({{0x0100, kEit0}, {0x0200, kEtt0}})});
    s.sections(kEtt0, {ett(3, 1, "Early text.")});
    s.sections(kEit0, {eit(3, 0, 0, {{1, kStartGps, 1800, "News", true, {}}})});

    Parser parser;
    parser.feed(s.bytes.data(), s.bytes.size());
    REQUIRE(parser.guide().events.size() == 1);
    CHECK(parser.guide().events[0].description == "Early text.");
}

TEST_CASE("Progress counts the EIT sections that are missing")
{
    Stream s;
    s.sections(0x1FFB, {mgt({{0x0100, kEit0}, {0x0101, kEit0 + 1}})});
    s.sections(0x1FFB, {tvct({{"TEST-HD", 2, 1, 3}})});
    // EIT-0 has 2 sections, and only the first arrives. EIT-1 does not arrive.
    s.sections(kEit0, {eit(3, 0, 1, {{1, kStartGps, 1800, "News", false, {}}})});

    Parser parser;
    parser.feed(s.bytes.data(), s.bytes.size());
    Progress progress = parser.progress();
    CHECK(progress.mgt);
    CHECK(progress.vct);
    CHECK(progress.eit_sections_seen == 1);
    CHECK(progress.eit_sections_expected == 3);
    CHECK_FALSE(progress.events_complete());
}
