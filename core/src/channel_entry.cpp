#include "twinlead/channel_entry.hpp"

#include <climits>

namespace twinlead {

namespace {

// Reads a number of 1 to 9 digits.
bool read_int(const std::string& text, int& value)
{
    if (text.empty() || text.size() > 9) {
        return false;
    }
    value = 0;
    for (char c : text) {
        if (c < '0' || c > '9') {
            return false;
        }
        value = value * 10 + (c - '0');
    }
    return true;
}

// Reads "4.1", "4-1" or "4 1" as 4 and 1, and "41" as 41 with no subchannel.
bool parse(const std::string& number, int& major, std::optional<int>& minor)
{
    size_t start = number.find_first_not_of(" \t");
    size_t end = number.find_last_not_of(" \t");
    if (start == std::string::npos) {
        return false;
    }
    std::string text = number.substr(start, end - start + 1);
    size_t split = text.find_first_of(".- ");
    minor.reset();
    if (split == std::string::npos) {
        return read_int(text, major);
    }
    int sub = 0;
    if (!read_int(text.substr(0, split), major) || !read_int(text.substr(split + 1), sub)) {
        return false;
    }
    minor = sub;
    return true;
}

}  // namespace

bool ChannelEntry::add_digit(int digit)
{
    if (digit < 0 || digit > 9 || typed.size() >= kMaxLength) {
        return false;
    }
    typed += (char)('0' + digit);
    return true;
}

bool ChannelEntry::add_dot()
{
    if (typed.empty() || typed.size() >= kMaxLength || typed.find('.') != std::string::npos) {
        return false;
    }
    typed += '.';
    return true;
}

std::string ChannelEntry::take()
{
    std::string result = typed;
    if (!result.empty() && result.back() == '.') {
        result.pop_back();
    }
    typed.clear();
    return result;
}

std::optional<size_t> ChannelEntry::find(const std::vector<std::string>& numbers, const std::string& typed)
{
    int major = 0;
    std::optional<int> minor;
    if (!parse(typed, major, minor)) {
        return std::nullopt;
    }
    std::optional<size_t> best;
    int bestMinor = INT_MAX;
    for (size_t i = 0; i < numbers.size(); i++) {
        int m = 0;
        std::optional<int> n;
        if (!parse(numbers[i], m, n) || m != major) {
            continue;
        }
        if (n == minor) {
            return i;
        }
        if (!minor && n && *n < bestMinor) {
            best = i;
            bestMinor = *n;
        }
    }
    return best;
}

}  // namespace twinlead
