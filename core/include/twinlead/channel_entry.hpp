// A channel number that the user types with the number keys, in the guide or the player: digits
// and one dot, for example "4.1". The rules are the same as in the Xbox and Windows app.

#pragma once

#include <optional>
#include <string>
#include <vector>

namespace twinlead {

class ChannelEntry {
public:
    // The time after the last key, in milliseconds, when the typed number goes in.
    static constexpr int kDelayMs = 1500;
    // The maximum length. The entry ignores more keys.
    static constexpr size_t kMaxLength = 8;

    const std::string& text() const { return typed; }
    bool active() const { return !typed.empty(); }

    // Adds a digit. False when the number has its maximum length.
    bool add_digit(int digit);
    // Adds the dot. The dot cannot be first, and the number can have only one dot.
    bool add_dot();
    // Gives the typed number without a dot at its end, and clears the entry.
    std::string take();
    void clear() { typed.clear(); }

    // The index of the channel for a typed number. The numbers are compared as numbers: "04.1" is
    // 4.1, and a channel number "4-1" is 4.1. An exact match comes first: "41" is 41, not 4.1. A
    // number without a dot that no channel has goes to its lowest subchannel: "4" goes to 4.1.
    static std::optional<size_t> find(const std::vector<std::string>& numbers, const std::string& typed);

private:
    std::string typed;
};

}  // namespace twinlead
