#pragma once

#include <array>
#include <cstdint>
#include <optional>

#include "scale/button.hpp"
#include "scale/notification.hpp"

namespace scale::decent {

inline constexpr char name[] = "Decent Scale";
using Packet = std::array<std::uint8_t, 7>;

constexpr std::uint8_t checksum(const Packet& p) {
    return p[0] ^ p[1] ^ p[2] ^ p[3] ^ p[4] ^ p[5];
}

constexpr Packet frame(Packet p) {
    p[6] = checksum(p);
    return p;
}

enum class Key : std::uint8_t { circle = 1, square = 2 };
enum class Action : std::uint8_t { tap = 1, hold = 2 };

constexpr Packet button(Key key, Action action) {
    return frame({3, 0xaa, static_cast<std::uint8_t>(key), static_cast<std::uint8_t>(action), 0, 0, 0});
}

inline std::optional<Packet> weight(std::optional<std::int32_t> cg, bool stable) {
    if (!cg) return std::nullopt;
    // Round ties away from zero without overflowing the signed input.
    const auto tenths = (std::int64_t{*cg} + (*cg < 0 ? -5 : 5)) / 10;
    if (tenths < -32768 || tenths > 32767) return std::nullopt;
    const auto bits = static_cast<std::uint16_t>(tenths);
    return frame({3, static_cast<std::uint8_t>(stable ? 0xce : 0xca),
                  static_cast<std::uint8_t>(bits >> 8), static_cast<std::uint8_t>(bits), 0, 0, 0});
}

inline constexpr Packet heartbeat{3, 10, 3, 255, 255, 0, 10};

inline bool valid(const Packet& p) {
    if (p[0] != 3 || p[6] != checksum(p)) return false;
    if (p == heartbeat) return true;
    if (p[4] != 0 || p[5] > 1) return false;
    switch (p[1]) {
    case 0x0a: return p[2] <= 1 && p[3] <= 1;
    case 0x0b: return (p[2] == 0 || p[2] == 2 || p[2] == 3) && !p[3] && !p[5];
    case 0x0f: return p[3] == 0 || p[2] == 0xfd; // Standard counter or Beanconqueror variant
    default: return false;
    }
}

struct Taps {
    bool square = false;
    bool circle = false;
};

// Snapshot before a calibration control can return the scale to weighing.
constexpr Taps weighing_taps(Gesture left, Gesture right, bool weighing, bool calibrating) {
    if (!weighing || calibrating || left == Gesture::hold || right == Gesture::hold) return {};
    return {left == Gesture::tap, right == Gesture::tap};
}

struct View {
    bool show_weight = true;
    std::optional<unsigned> timer_seconds;
};

struct Update {
    View view;
    bool tare = false;
    bool send_weight = false;
    std::optional<Packet> status;
    std::optional<Packet> tare_ack;
    Taps events;
};

// One session per link. The BLE boundary serializes callback and main task access.
class Session {
public:
    bool enqueue(const Packet& p) {
        if (!valid(p)) return false;
        if (p == heartbeat) return true;
        if (count_ == commands_.size()) return false;
        commands_[count_++] = p;
        return true;
    }

    void connect() { connected_ = true; }

    void subscribe(bool enabled) {
        subscribed_ = enabled;
        if (!enabled) {
            pacer_ = {};
            pending_ack_.reset();
        }
    }

    Update poll(std::uint32_t now, bool weighing, bool fresh, std::optional<int> battery,
                Taps taps = {}) {
        Update out;
        const auto accept_tare = [&] {
            out.tare = true;
            last_tare_ = now;
            if (!started_) elapsed_ = 0;
        };
        // Only a disconnected scale owns its right tap. During BLE setup
        // or notification loss, never silently fall back to a local tare.
        if (!connected_ && weighing && taps.circle) accept_tare();

        // The main loop suspends weighing until all three tare samples
        // have arrived. Only acknowledge on the first valid fresh frame.
        if (pending_ack_ && subscribed_ && weighing && fresh) {
            out.tare_ack = frame({3, 0x0f, *pending_ack_, 0, 0, 0xfe});
            pending_ack_.reset();
        }
        for (unsigned i = 0; i < count_; ++i) {
            const auto& p = commands_[i];
            switch (p[1]) {
            case 0x0a:
                active_ = true;
                show_weight_ = p[2];
                show_timer_ = p[3];
                status_pending_ = true;
                break;
            case 0x0f:
                active_ = true;
                // Beanconqueror repeats after 200 ms with a DIFFERENT counter.
                if (weighing && (!last_tare_ || now - *last_tare_ >= 400)) {
                    accept_tare();
                    if (subscribed_) pending_ack_ = p[3] ? p[3] : p[2];
                }
                break;
            case 0x0b:
                if (p[2] == 3 && !started_) started_ = now;
                if (p[2] == 0 && started_) {
                    elapsed_ += now - *started_;
                    started_.reset();
                }
                if (p[2] == 2) {
                    started_.reset();
                    elapsed_ = 0;
                }
                break;
            }
        }
        count_ = 0;
        if (subscribed_ && weighing) {
            out.events = taps;
        }
        out.view.show_weight = show_weight_;
        if (show_timer_) {
            out.view.timer_seconds = (elapsed_ + (started_ ? now - *started_ : 0)) / 1000;
        }
        if (subscribed_ && status_pending_ && battery && *battery >= 0 && *battery <= 100) {
            out.status = frame({3, 10, 0, 0, static_cast<std::uint8_t>(*battery), 2, 0});
            status_pending_ = false;
        }
        out.send_weight = pacer_.due(now, active_ && subscribed_ && weighing && !out.tare, fresh, 100);
        return out;
    }

private:
    std::array<Packet, 8> commands_{};
    unsigned count_ = 0;
    bool connected_ = false;
    bool subscribed_ = false;
    std::optional<std::uint8_t> pending_ack_;
    bool active_ = false;
    bool status_pending_ = false;
    bool show_weight_ = true;
    bool show_timer_ = false;
    std::optional<std::uint32_t> last_tare_;
    std::optional<std::uint32_t> started_;
    std::uint32_t elapsed_ = 0;
    NotificationPacer pacer_;
};

} // namespace scale::decent
