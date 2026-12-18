#include "twinlead/text_format.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace twinlead {

std::string format_bytes(int64_t bytes)
{
    static const char* units[] = {"B", "KB", "MB", "GB", "TB", "PB"};
    double value = (double)std::max<int64_t>(0, bytes);
    int unit = 0;
    while (std::round(value) >= 1000 && unit < 5) {
        value /= 1000;
        unit++;
    }
    char text[32];
    if (value < 10 && unit > 0) {
        double rounded = std::round(value * 10) / 10;
        if (rounded == std::floor(rounded)) {
            std::snprintf(text, sizeof(text), "%.0f %s", rounded, units[unit]);
        } else {
            std::snprintf(text, sizeof(text), "%.1f %s", rounded, units[unit]);
        }
    } else {
        std::snprintf(text, sizeof(text), "%.0f %s", std::round(value), units[unit]);
    }
    return text;
}

std::string format_minutes(int seconds)
{
    int minutes = (int)std::lround(seconds / 60.0);
    if (minutes < 60) return std::to_string(minutes) + " min";
    if (minutes % 60 == 0) return std::to_string(minutes / 60) + " hr";
    return std::to_string(minutes / 60) + " hr " + std::to_string(minutes % 60) + " min";
}

}  // namespace twinlead
