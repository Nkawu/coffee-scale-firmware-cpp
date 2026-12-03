#pragma once

#include <cstdint>

namespace scale {

enum class Gesture { none, tap, hold };

class Button {
public:
    Button(bool pressed, std::uint32_t now, std::uint32_t hold_ms)
        : raw_(pressed), pressed_(pressed), armed_(!pressed), changed_at_(now),
          pressed_at_(now), hold_ms_(hold_ms) {}

    Gesture update(bool level, std::uint32_t now) {
        if (level != raw_) {
            raw_ = level;
            changed_at_ = now;
        }
        if (now - changed_at_ < 30) {
            return Gesture::none;
        }
        if (raw_ != pressed_) {
            pressed_ = raw_;
            if (pressed_) {
                pressed_at_ = changed_at_;
            } else {
                const bool report = armed_ && !held_;
                armed_ = true;
                held_ = false;
                if (report) {
                    return changed_at_ - pressed_at_ >= hold_ms_ ? Gesture::hold : Gesture::tap;
                }
            }
        }
        if (pressed_ && armed_ && !held_ && now - pressed_at_ >= hold_ms_) {
            held_ = true;
            return Gesture::hold;
        }
        return Gesture::none;
    }

private:
    bool raw_;
    bool pressed_;
    bool armed_; // Ignore a button held at startup until it has been released.
    bool held_ = false;
    std::uint32_t changed_at_;
    std::uint32_t pressed_at_;
    std::uint32_t hold_ms_;
};

} // namespace scale
