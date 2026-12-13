#pragma once

#include <atomic>
#include <cstdint>

// The time that the app uses to write the log file. Each line is flushed and synced to the SD
// card. The mpv log messages are written on the UI thread, so slow writes can delay the player.
// The player puts these values in the log when a stream starts.
namespace twinlead::log_timing {

inline std::atomic<uint64_t> lines{0};
inline std::atomic<uint64_t> writeUs{0};

}  // namespace twinlead::log_timing
