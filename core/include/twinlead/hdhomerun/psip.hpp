// A reader for the guide data in an ATSC 1.0 broadcast: the PSIP tables of ATSC A/65.
//
// Give the parser the MPEG transport stream of a full RF channel, for example from
// http://<hdhomerun>:5004/auto/ch<frequency>. The stream of one program does not contain the
// PSIP tables. The parser reads these tables:
//   MGT  (table 0xC7 on PID 0x1FFB): the PIDs of the other tables.
//   TVCT (0xC8) or CVCT (0xC9) on PID 0x1FFB: the virtual channels, for example 2.1 to 2.6.
//   STT  (0xCD) on PID 0x1FFB: the difference between GPS time and UTC.
//   EIT  (0xCB): the events (programs) of each channel, in blocks of 3 hours.
//   ETT  (0xCC): the extended text of an event, for example a description.
//
// The parser does not use the network and does not keep a thread. It is not thread-safe.

#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace twinlead::hdhomerun::psip {

struct VirtualChannel {
    int major = 0;
    int minor = 0;
    // The short name of the VCT, without the spaces at the end. For example "KXYZ-HD".
    std::string short_name;
    uint16_t source_id = 0;
    uint16_t program_number = 0;
    // The A/65 service type: 0x02 is ATSC digital TV, 0x03 is ATSC audio, 0x04 is data.
    uint8_t service_type = 0;
    // The station asks receivers not to show the channel.
    bool hidden = false;
};

struct Event {
    uint16_t source_id = 0;
    uint16_t event_id = 0;
    // The start time in Unix seconds (UTC).
    int64_t start = 0;
    int duration_seconds = 0;
    std::string title;
    // The extended text from the ETT. Empty when the station sends no ETT for the event.
    std::string description;
    // The categories of the genre descriptor (A/65 table 6.20), when the station sends one.
    std::vector<uint8_t> genres;
    // True when the title uses a compression that the parser cannot decode. The title is then empty.
    bool title_compressed = false;
};

struct Guide {
    std::vector<VirtualChannel> channels;
    // Sorted by source_id, then by start time.
    std::vector<Event> events;
};

// How much of the guide has arrived. The EIT tables arrive first. The ETT tables can take
// 20 seconds or more. Some stations never send an ETT for each event that announces one, so
// texts_seen can stay below texts_expected.
struct Progress {
    bool mgt = false;
    bool vct = false;
    int eit_sections_seen = 0;
    int eit_sections_expected = 0;
    int texts_seen = 0;
    int texts_expected = 0;

    // True when each EIT section of each channel has arrived.
    bool events_complete() const { return mgt && vct && eit_sections_expected > 0 && eit_sections_seen >= eit_sections_expected; }
};

class Parser {
public:
    // Reads bytes of the transport stream. The bytes do not need to start or end at a packet
    // boundary.
    void feed(const uint8_t* data, size_t size);

    Guide guide() const;
    Progress progress() const;
    // The number of transport stream packets read.
    size_t packets() const { return packets_; }

private:
    struct PidState {
        std::vector<uint8_t> section;
        int continuity = -1;
        bool collecting = false;
    };
    enum class TableKind { Base, Eit, Ett };

    void readPacket(const uint8_t* packet);
    void readPayload(uint16_t pid, const uint8_t* payload, size_t size, bool start);
    void readSection(uint16_t pid, const std::vector<uint8_t>& section);
    void readMgt(const std::vector<uint8_t>& s);
    void readVct(const std::vector<uint8_t>& s);
    void readEit(uint16_t pid, const std::vector<uint8_t>& s);
    void readEtt(const std::vector<uint8_t>& s);

    std::vector<uint8_t> carry_;
    size_t packets_ = 0;
    std::map<uint16_t, PidState> pids_;
    std::map<uint16_t, TableKind> tables_;
    bool mgt_ = false;
    bool vct_ = false;
    int gps_utc_offset_ = 18;

    std::map<uint16_t, VirtualChannel> channels_;
    // Key: source_id, event_id.
    std::map<std::pair<uint16_t, uint16_t>, Event> events_;
    // Key: ETM_id. The text of an event whose EIT has not arrived yet waits here.
    std::map<uint32_t, std::string> texts_;
    // The ETM_id of each event that announces an ETT.
    std::set<uint32_t> announced_texts_;
    // Key: EIT PID, source_id. The section numbers that arrived, and the last section number.
    std::map<std::pair<uint16_t, uint16_t>, std::pair<std::set<int>, int>> eit_sections_;
};

// The ETM_id of the extended text of an event (A/65 table 6.13).
uint32_t event_etm_id(uint16_t source_id, uint16_t event_id);

// GPS seconds (since 1980-01-06 00:00:00 UTC) to Unix seconds.
int64_t gps_to_unix(uint32_t gps_seconds, int gps_utc_offset);

// The CRC-32 of MPEG-2 sections. The CRC of a full section, with its CRC at the end, is 0.
uint32_t crc32_mpeg(const uint8_t* data, size_t size);

// Decodes a multiple_string_structure (A/65 section 6.10) to UTF-8. It uses the first string,
// in the first language. compressed becomes true when a segment uses Huffman compression, which
// the function does not decode.
std::string decode_multiple_string(const uint8_t* data, size_t size, bool* compressed = nullptr);

}  // namespace twinlead::hdhomerun::psip
