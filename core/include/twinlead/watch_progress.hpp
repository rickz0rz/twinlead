#pragma once

#include <cmath>

namespace twinlead {

// The last action given to the retry queue for this playback. The queue keeps the action
// until the server confirms it or a later action replaces it.
class WatchProgress {
public:
    enum class Action { None, Position, Watched };

    explicit WatchProgress(double start = 0) : position_(start) {}

    Action update(double position, double length, bool ended)
    {
        bool watched = ended || (length > 0 && length - position <= 120);
        if (watched == watched_ && (watched || std::fabs(position - position_) < 1)) {
            return Action::None;
        }
        // A position after a rewind replaces a pending watched action. Send it again at the end.
        watched_ = watched;
        position_ = position;
        return watched ? Action::Watched : Action::Position;
    }

private:
    double position_;
    bool watched_ = false;
};

}  // namespace twinlead
