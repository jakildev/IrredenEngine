#ifndef COMPONENT_KEYBOARD_KEY_STATUS_H
#define COMPONENT_KEYBOARD_KEY_STATUS_H

#include <irreden/input/ir_input_types.hpp>

namespace IRComponents {

struct C_KeyStatus {
    IRInput::ButtonStatuses status_;
    // A key can be pressed and released in the same frame
    int pressedThisFrameCount_;
    int releasedThisFrameCount_;

    C_KeyStatus(IRInput::ButtonStatuses status)
        : status_{status}
        , pressedThisFrameCount_{0}
        , releasedThisFrameCount_{0} {}

    C_KeyStatus()
        : status_(IRInput::ButtonStatuses::NOT_HELD)
        , pressedThisFrameCount_{0}
        , releasedThisFrameCount_{0}

    {}
};

} // namespace IRComponents

#endif /* COMPONENT_KEYBOARD_KEY_STATUS_H */
