#pragma once

#include <cstdint>
#include <optional>

namespace twinlead {

// One automatic retry per interruption. Only continuous playback restores the retry.
class PlaybackRetry {
public:
    bool interrupt(bool temporary)
    {
        normal_since_.reset();
        if (!temporary || used_) return false;
        used_ = true;
        return true;
    }

    void manual_retry()
    {
        used_ = true;
        normal_since_.reset();
    }

    bool update(int64_t now_us, bool playing)
    {
        if (!playing || !used_) {
            normal_since_.reset();
        } else if (!normal_since_) {
            normal_since_ = now_us;
        } else if (now_us - *normal_since_ >= 30'000'000) {
            *this = {};
            return true;
        }
        return false;
    }

private:
    bool used_ = false;
    std::optional<int64_t> normal_since_;
};

}  // namespace twinlead
