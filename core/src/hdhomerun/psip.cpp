#include "twinlead/hdhomerun/psip.hpp"

#include <algorithm>
#include <tuple>

namespace twinlead::hdhomerun::psip {
namespace {

constexpr size_t kPacketSize = 188;
constexpr uint8_t kSync = 0x47;
constexpr uint16_t kBasePid = 0x1FFB;
// The largest private section: 3 header bytes and 4093 bytes of data.
constexpr size_t kMaxSection = 4096;

constexpr uint8_t kTableMgt = 0xC7;
constexpr uint8_t kTableTvct = 0xC8;
constexpr uint8_t kTableCvct = 0xC9;
constexpr uint8_t kTableEit = 0xCB;
constexpr uint8_t kTableEtt = 0xCC;
constexpr uint8_t kTableStt = 0xCD;
constexpr uint8_t kGenreDescriptor = 0xAB;

// Seconds from 1970-01-01 to 1980-01-06, the start of GPS time.
constexpr int64_t kGpsEpochUnix = 315964800;

uint16_t u16(const uint8_t* p) { return (uint16_t)((p[0] << 8) | p[1]); }
uint32_t u32(const uint8_t* p) { return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3]; }

void appendUtf8(std::string& out, uint32_t code)
{
    if (code < 0x80) {
        out += (char)code;
    } else if (code < 0x800) {
        out += (char)(0xC0 | (code >> 6));
        out += (char)(0x80 | (code & 0x3F));
    } else if (code < 0x10000) {
        out += (char)(0xE0 | (code >> 12));
        out += (char)(0x80 | ((code >> 6) & 0x3F));
        out += (char)(0x80 | (code & 0x3F));
    } else {
        out += (char)(0xF0 | (code >> 18));
        out += (char)(0x80 | ((code >> 12) & 0x3F));
        out += (char)(0x80 | ((code >> 6) & 0x3F));
        out += (char)(0x80 | (code & 0x3F));
    }
}

// Removes the NUL characters and the spaces at the end.
std::string trimEnd(std::string text)
{
    while (!text.empty() && (text.back() == ' ' || text.back() == '\0')) {
        text.pop_back();
    }
    return text;
}

}  // namespace

uint32_t event_etm_id(uint16_t source_id, uint16_t event_id)
{
    return ((uint32_t)source_id << 16) | ((uint32_t)(event_id & 0x3FFF) << 2) | 0x2;
}

int64_t gps_to_unix(uint32_t gps_seconds, int gps_utc_offset)
{
    return kGpsEpochUnix + (int64_t)gps_seconds - gps_utc_offset;
}

uint32_t crc32_mpeg(const uint8_t* data, size_t size)
{
    uint32_t crc = 0xFFFFFFFF;
    for (size_t i = 0; i < size; i++) {
        crc ^= (uint32_t)data[i] << 24;
        for (int bit = 0; bit < 8; bit++) {
            crc = (crc & 0x80000000) ? (crc << 1) ^ 0x04C11DB7 : crc << 1;
        }
    }
    return crc;
}

std::string decode_multiple_string(const uint8_t* data, size_t size, bool* compressed)
{
    if (compressed) {
        *compressed = false;
    }
    // number_strings, then for the first string: 3 bytes of language and number_segments.
    if (size < 5 || data[0] == 0) {
        return "";
    }
    size_t p = 4;
    int segments = data[p++];
    std::string out;
    for (int i = 0; i < segments; i++) {
        if (p + 3 > size) {
            break;
        }
        uint8_t compression = data[p];
        uint8_t mode = data[p + 1];
        size_t count = data[p + 2];
        p += 3;
        if (p + count > size) {
            break;
        }
        const uint8_t* bytes = data + p;
        p += count;
        if (compression != 0) {
            // Huffman compression with the tables of A/65 annex C. US stations rarely use it.
            if (compressed) {
                *compressed = true;
            }
            continue;
        }
        if (mode == 0x3F) {
            // UTF-16, big endian.
            for (size_t j = 0; j + 1 < count; j += 2) {
                uint32_t unit = u16(bytes + j);
                if (unit >= 0xD800 && unit < 0xDC00 && j + 3 < count) {
                    uint32_t low = u16(bytes + j + 2);
                    unit = 0x10000 + ((unit - 0xD800) << 10) + (low - 0xDC00);
                    j += 2;
                }
                appendUtf8(out, unit);
            }
        } else if (mode <= 0x33) {
            // Each byte is the low byte of a Unicode character in the page of the mode. Mode 0
            // is ISO Latin-1.
            for (size_t j = 0; j < count; j++) {
                appendUtf8(out, ((uint32_t)mode << 8) | bytes[j]);
            }
        }
    }
    return out;
}

void Parser::feed(const uint8_t* data, size_t size)
{
    size_t i = 0;
    // Complete the packet that the last call did not finish.
    if (!carry_.empty()) {
        size_t need = kPacketSize - carry_.size();
        size_t take = std::min(need, size);
        carry_.insert(carry_.end(), data, data + take);
        i = take;
        if (carry_.size() < kPacketSize) {
            return;
        }
        if (carry_[0] == kSync) {
            readPacket(carry_.data());
        }
        carry_.clear();
    }
    while (i < size) {
        if (data[i] != kSync) {
            // Find the next packet start.
            i++;
            continue;
        }
        if (size - i < kPacketSize) {
            carry_.assign(data + i, data + size);
            return;
        }
        readPacket(data + i);
        i += kPacketSize;
    }
}

void Parser::readPacket(const uint8_t* packet)
{
    packets_++;
    if (packet[1] & 0x80) {
        // The transport error indicator: the packet is damaged.
        return;
    }
    uint16_t pid = (uint16_t)(((packet[1] & 0x1F) << 8) | packet[2]);
    if (pid != kBasePid && tables_.find(pid) == tables_.end()) {
        return;
    }
    bool start = packet[1] & 0x40;
    int adaptation = (packet[3] >> 4) & 0x3;
    int continuity = packet[3] & 0x0F;
    size_t p = 4;
    if (adaptation & 0x2) {
        p += 1 + packet[4];
    }
    if (!(adaptation & 0x1) || p >= kPacketSize) {
        return;
    }

    PidState& state = pids_[pid];
    if (state.continuity >= 0 && continuity != ((state.continuity + 1) & 0x0F)) {
        if (continuity == state.continuity) {
            // A duplicate packet.
            return;
        }
        // A packet is lost: the section that is in progress is not complete.
        state.collecting = false;
        state.section.clear();
    }
    state.continuity = continuity;
    readPayload(pid, packet + p, kPacketSize - p, start);
}

void Parser::readPayload(uint16_t pid, const uint8_t* payload, size_t size, bool start)
{
    PidState& state = pids_[pid];
    // Takes each complete section out of the buffer.
    auto drain = [&]() {
        while (state.collecting && state.section.size() >= 3) {
            if (state.section[0] == 0xFF) {
                // Stuffing: the next section starts in a later packet.
                state.section.clear();
                state.collecting = false;
                return;
            }
            size_t length = 3 + (((state.section[1] & 0x0F) << 8) | state.section[2]);
            if (length > kMaxSection) {
                state.section.clear();
                state.collecting = false;
                return;
            }
            if (state.section.size() < length) {
                return;
            }
            std::vector<uint8_t> section(state.section.begin(), state.section.begin() + (long)length);
            state.section.erase(state.section.begin(), state.section.begin() + (long)length);
            readSection(pid, section);
        }
    };

    size_t p = 0;
    if (start) {
        // The pointer field gives the number of bytes that end the section of the last packet.
        size_t pointer = payload[0];
        p = 1;
        if (p + pointer > size) {
            state.section.clear();
            state.collecting = false;
            return;
        }
        if (state.collecting) {
            state.section.insert(state.section.end(), payload + p, payload + p + pointer);
            drain();
        }
        // A section that is still not complete is damaged.
        state.section.clear();
        state.collecting = true;
        p += pointer;
    }
    if (!state.collecting) {
        return;
    }
    state.section.insert(state.section.end(), payload + p, payload + size);
    drain();
}

void Parser::readSection(uint16_t pid, const std::vector<uint8_t>& s)
{
    // Each PSIP table has the long section syntax and a CRC.
    if (s.size() < 13 || !(s[1] & 0x80) || crc32_mpeg(s.data(), s.size()) != 0) {
        return;
    }
    uint8_t table = s[0];
    if (pid == kBasePid) {
        if (table == kTableMgt) {
            readMgt(s);
        } else if (table == kTableTvct || table == kTableCvct) {
            readVct(s);
        } else if (table == kTableStt && s.size() >= 18) {
            gps_utc_offset_ = s[13];
        }
        return;
    }
    auto kind = tables_.find(pid);
    if (kind == tables_.end()) {
        return;
    }
    if (kind->second == TableKind::Eit && table == kTableEit) {
        readEit(pid, s);
    } else if (kind->second == TableKind::Ett && table == kTableEtt) {
        readEtt(s);
    }
}

void Parser::readMgt(const std::vector<uint8_t>& s)
{
    size_t end = s.size() - 4;
    int count = u16(&s[9]);
    size_t p = 11;
    for (int i = 0; i < count && p + 11 <= end; i++) {
        uint16_t type = u16(&s[p]);
        uint16_t pid = (uint16_t)(u16(&s[p + 2]) & 0x1FFF);
        size_t descriptors = u16(&s[p + 9]) & 0x0FFF;
        if (type >= 0x0100 && type <= 0x017F) {
            tables_[pid] = TableKind::Eit;
        } else if (type >= 0x0200 && type <= 0x027F) {
            tables_[pid] = TableKind::Ett;
        }
        p += 11 + descriptors;
    }
    mgt_ = true;
}

void Parser::readVct(const std::vector<uint8_t>& s)
{
    size_t end = s.size() - 4;
    int count = s[9];
    size_t p = 10;
    for (int i = 0; i < count && p + 32 <= end; i++) {
        VirtualChannel channel;
        std::string name;
        for (size_t j = 0; j < 14; j += 2) {
            appendUtf8(name, u16(&s[p + j]));
        }
        channel.short_name = trimEnd(name);
        channel.major = ((s[p + 14] & 0x0F) << 6) | (s[p + 15] >> 2);
        channel.minor = ((s[p + 15] & 0x03) << 8) | s[p + 16];
        channel.program_number = u16(&s[p + 24]);
        channel.hidden = s[p + 26] & 0x10;
        channel.service_type = s[p + 27] & 0x3F;
        channel.source_id = u16(&s[p + 28]);
        size_t descriptors = u16(&s[p + 30]) & 0x03FF;
        channels_[channel.source_id] = channel;
        p += 32 + descriptors;
    }
    vct_ = true;
}

void Parser::readEit(uint16_t pid, const std::vector<uint8_t>& s)
{
    uint16_t source = u16(&s[3]);
    auto& sections = eit_sections_[{pid, source}];
    sections.first.insert(s[6]);
    sections.second = s[7];

    size_t end = s.size() - 4;
    int count = s[9];
    size_t p = 10;
    for (int i = 0; i < count && p + 10 <= end; i++) {
        Event event;
        event.source_id = source;
        event.event_id = u16(&s[p]) & 0x3FFF;
        event.start = gps_to_unix(u32(&s[p + 2]), gps_utc_offset_);
        int etm_location = (s[p + 6] >> 4) & 0x3;
        event.duration_seconds = ((s[p + 6] & 0x0F) << 16) | (s[p + 7] << 8) | s[p + 8];
        size_t title_length = s[p + 9];
        p += 10;
        if (p + title_length + 2 > end) {
            break;
        }
        event.title = decode_multiple_string(&s[p], title_length, &event.title_compressed);
        p += title_length;
        size_t descriptors_end = p + 2 + (u16(&s[p]) & 0x0FFF);
        p += 2;
        while (p + 2 <= descriptors_end && descriptors_end <= end) {
            uint8_t tag = s[p];
            size_t length = s[p + 1];
            if (tag == kGenreDescriptor && length >= 1 && p + 2 + length <= descriptors_end) {
                int genres = s[p + 2] & 0x1F;
                for (int g = 0; g < genres && (size_t)(3 + g) < 2 + length; g++) {
                    event.genres.push_back(s[p + 3 + g]);
                }
            }
            p += 2 + length;
        }
        p = descriptors_end;

        uint32_t etm = event_etm_id(source, event.event_id);
        if (etm_location != 0) {
            announced_texts_.insert(etm);
        }
        auto text = texts_.find(etm);
        if (text != texts_.end()) {
            event.description = text->second;
        }
        events_[{source, event.event_id}] = std::move(event);
    }
}

void Parser::readEtt(const std::vector<uint8_t>& s)
{
    uint32_t etm = u32(&s[9]);
    if ((etm & 0x3) != 0x2) {
        // A text of a channel, not of an event.
        return;
    }
    std::string text = decode_multiple_string(&s[13], s.size() - 13 - 4);
    uint16_t source = (uint16_t)(etm >> 16);
    uint16_t event_id = (uint16_t)((etm >> 2) & 0x3FFF);
    auto event = events_.find({source, event_id});
    if (event != events_.end()) {
        event->second.description = text;
    }
    texts_[etm] = std::move(text);
}

Guide Parser::guide() const
{
    Guide result;
    for (const auto& [source, channel] : channels_) {
        result.channels.push_back(channel);
    }
    std::sort(result.channels.begin(), result.channels.end(), [](const VirtualChannel& a, const VirtualChannel& b) {
        return std::tie(a.major, a.minor) < std::tie(b.major, b.minor);
    });
    for (const auto& [key, event] : events_) {
        result.events.push_back(event);
    }
    std::sort(result.events.begin(), result.events.end(), [](const Event& a, const Event& b) {
        return std::tie(a.source_id, a.start) < std::tie(b.source_id, b.start);
    });
    return result;
}

Progress Parser::progress() const
{
    Progress result;
    result.mgt = mgt_;
    result.vct = vct_;
    // Each EIT table has one or more sections for each channel. A channel that has not sent a
    // section yet counts as one section that is missing.
    for (const auto& [pid, kind] : tables_) {
        if (kind != TableKind::Eit) {
            continue;
        }
        for (const auto& [source, channel] : channels_) {
            if (channel.hidden) {
                continue;
            }
            auto sections = eit_sections_.find({pid, source});
            if (sections == eit_sections_.end()) {
                result.eit_sections_expected += 1;
            } else {
                result.eit_sections_expected += sections->second.second + 1;
                result.eit_sections_seen += (int)sections->second.first.size();
            }
        }
    }
    result.texts_expected = (int)announced_texts_.size();
    for (uint32_t etm : announced_texts_) {
        result.texts_seen += texts_.count(etm) ? 1 : 0;
    }
    return result;
}

}  // namespace twinlead::hdhomerun::psip
