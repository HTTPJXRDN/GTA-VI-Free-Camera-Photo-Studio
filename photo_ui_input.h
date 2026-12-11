#pragma once

namespace photo_mode {

class PhotoUiInput {
public:
    bool capture_dpad(bool hide_button_down, bool movement_locked) {
        if (movement_locked) {
            armed_ = false;
        } else if (hide_button_down && !was_down_) {
            armed_ = true;
        } else if (!hide_button_down && was_down_ && armed_) {
            hidden_ = !hidden_;
            armed_ = false;
        }
        was_down_ = hide_button_down;
        return hidden_ && !hide_button_down && !movement_locked;
    }

private:
    // Entering Photo Studio with Y already held must not count as a new press.
    bool was_down_ = true;
    bool armed_ = false;
    bool hidden_ = false;
};

}  // namespace photo_mode
