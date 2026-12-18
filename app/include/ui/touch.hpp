// Touch gestures for the views that draw themselves: the guide, its header, the On Now tiles, the
// library list and the player. Borealis gives taps only to its own buttons and cells.
//
// The Xbox and Windows app has the same gestures. Keep the two apps the same.

#pragma once

#include <borealis.hpp>
#include <functional>

namespace twinlead::touch {

// A drag that moved more than a small distance. The axis is set when the drag starts and does
// not change.
struct Drag {
    brls::Point start;
    brls::Point position;
    bool horizontal = false;
    bool first = false;  // True for the first move of the drag.
    float dx() const { return position.x - start.x; }
    float dy() const { return position.y - start.y; }
};

// One recognizer for a tap, a long press and a drag. A mouse works too: the left button is a
// finger, and the right button is a long press.
class Gesture : public brls::GestureRecognizer {
public:
    // A finger that goes down and comes up again without a drag and without a long press.
    std::function<void(brls::Point)> onTap;
    // A finger that stays down without a drag, or a right click.
    std::function<void(brls::Point)> onLongPress;
    // Called for each move of a drag, and one time more with ended set when the finger comes up.
    // Without onDrag, a drag goes to the views below, for example to a scrolling frame.
    std::function<void(const Drag&, bool ended)> onDrag;

    brls::GestureState recognitionLoop(brls::TouchState touch, brls::MouseState mouse, brls::View* view,
                                       brls::Sound* soundToPlay) override;

private:
    Drag drag;
    bool dragging = false;
    bool longPressed = false;
    brls::Time startTime = 0;
};

// Adds a Gesture to the view and returns it.
Gesture* add(brls::View* view);

// Runs the action of the button, as a press of the button does: the first available action of
// the view or of a view that contains it. Returns false when no view has an action.
bool press(brls::View* view, brls::ControllerButton button);

}  // namespace twinlead::touch
