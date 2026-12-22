// A small guide over the video of the live player. It shows the program on now and the next
// program of some channels around the selected channel. The video, the sound, the pause state
// and the place behind live do not change. The player tunes only when the user selects a channel.

#pragma once

#include <borealis.hpp>
#include <cstdint>
#include <optional>

#include "player/playback_session.hpp"

namespace twinlead {

class MiniGuide {
public:
    bool isOpen() const { return open_; }
    // Opens the guide with the selection on the channel that plays.
    void open(size_t playing);
    void close() { open_ = false; }
    // Moves the selection down (1) or up (-1). The list wraps around at each end.
    void move(int delta, size_t count);
    size_t selected() const { return selected_; }
    // True when the guide was open and closed now, because nobody used it for some time.
    bool closeWhenIdle();

    // Draws the guide at the bottom of the rectangle. now is the time for the programs on now.
    void draw(NVGcontext* vg, float x, float y, float width, float height, const PlayQueue& queue,
              size_t playing, int64_t now);
    // The item of the row at the point of the last draw, or null when the point is on no row.
    std::optional<size_t> itemAt(brls::Point point) const;
    // True when the point is in the guide panel.
    bool contains(brls::Point point) const;

private:
    void touch();

    bool open_ = false;
    size_t selected_ = 0;
    brls::Time hideTime_ = 0;
    brls::Rect panel_;
    struct Row {
        brls::Rect rect;
        size_t item;
    };
    std::vector<Row> rows_;
};

}  // namespace twinlead
