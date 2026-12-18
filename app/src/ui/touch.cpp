#include "ui/touch.hpp"

#include <cmath>

namespace twinlead::touch {
namespace {

// A finger that moves less than this distance does not start a drag.
constexpr float kSlop = 16;
constexpr brls::Time kLongPressUs = 500 * 1000;

}  // namespace

brls::GestureState Gesture::recognitionLoop(brls::TouchState touch, brls::MouseState mouse, brls::View* view,
                                            brls::Sound* soundToPlay)
{
    (void)view;
    (void)soundToPlay;
    brls::TouchPhase phase = touch.phase;
    brls::Point position = touch.position;
    if (phase == brls::TouchPhase::NONE) {
        if (mouse.rightButton == brls::TouchPhase::START) {
            if (enabled && onLongPress) {
                onLongPress(mouse.position);
                state = brls::GestureState::END;
                return state;
            }
            return brls::GestureState::FAILED;
        }
        phase = mouse.leftButton;
        position = mouse.position;
    }
    if (!enabled || phase == brls::TouchPhase::NONE) {
        state = brls::GestureState::FAILED;
        return state;
    }

    if (phase == brls::TouchPhase::START) {
        drag = Drag{position, position};
        dragging = false;
        longPressed = false;
        startTime = brls::getCPUTimeUsec();
        state = brls::GestureState::UNSURE;
        return state;
    }
    if (state == brls::GestureState::FAILED || state == brls::GestureState::INTERRUPTED ||
        (state == brls::GestureState::END && phase != brls::TouchPhase::END)) {
        // A long press ended the gesture. Ignore the rest of it.
        return state == brls::GestureState::END ? brls::GestureState::FAILED : state;
    }
    drag.position = position;

    if (phase == brls::TouchPhase::STAY) {
        if (!dragging && (std::fabs(drag.dx()) > kSlop || std::fabs(drag.dy()) > kSlop)) {
            if (!onDrag) {
                state = brls::GestureState::FAILED;
                return state;
            }
            // START stops the other gestures, for example the tap of a cell below the finger.
            dragging = true;
            drag.horizontal = std::fabs(drag.dx()) > std::fabs(drag.dy());
            state = brls::GestureState::START;
            drag.first = true;
            onDrag(drag, false);
            drag.first = false;
            return state;
        }
        if (dragging) {
            state = brls::GestureState::STAY;
            onDrag(drag, false);
            return state;
        }
        if (onLongPress && !longPressed && brls::getCPUTimeUsec() - startTime >= kLongPressUs) {
            longPressed = true;
            state = brls::GestureState::END;
            onLongPress(drag.start);
        }
        return state;
    }

    // TouchPhase::END
    if (longPressed) {
        state = brls::GestureState::FAILED;
        return state;
    }
    state = brls::GestureState::END;
    if (dragging) {
        onDrag(drag, true);
    } else if (onTap) {
        onTap(drag.start);
    }
    return state;
}

Gesture* add(brls::View* view)
{
    auto* gesture = new Gesture();
    view->addGestureRecognizer(gesture);
    return gesture;
}

bool press(brls::View* view, brls::ControllerButton button)
{
    for (brls::View* current = view; current; current = current->getParent()) {
        for (const auto& action : current->getActions()) {
            if (action->getType() != brls::ACTION_GAMEPAD || action->getButton() != button) {
                continue;
            }
            if (!action->isAvailable()) {
                return false;
            }
            if (action->getActionListener()(current)) {
                brls::Application::getAudioPlayer()->play(action->getSound());
                return true;
            }
        }
    }
    return false;
}

}  // namespace twinlead::touch
