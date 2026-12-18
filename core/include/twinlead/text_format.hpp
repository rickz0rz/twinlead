// Text for sizes and durations. The rules are the same as in the Xbox and Windows app.

#pragma once

#include <cstdint>
#include <string>

namespace twinlead {

// Bytes in units of 1000, as disks are sold: "931 GB" or "1.2 TB". A value under 10 has one
// decimal. 999.8 GB is "1 TB", not "1000 GB".
std::string format_bytes(int64_t bytes);

// Seconds as minutes: "1 min", "2 hr" or "1 hr 30 min". The value is rounded to the nearest
// minute.
std::string format_minutes(int seconds);

}  // namespace twinlead
