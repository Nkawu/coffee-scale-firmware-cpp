#pragma once

#include "scale/decent.hpp"

void test_decent() {
    using namespace scale::decent;
    assert(weight(10000, true) == (Packet{3, 0xce, 3, 0xe8, 0, 0, 0x26}));
    assert(weight(-10000, false) == (Packet{3, 0xca, 0xfc, 0x18, 0, 0, 0x2d}));
    assert(weight(0, true) == (Packet{3, 0xce, 0, 0, 0, 0, 0xcd}));
    assert(weight(5, false).value()[3] == 1);
    assert(weight(-5, false).value()[3] == 255);
    assert(weight(-327680, true) && weight(327670, true));
    assert(!weight(-327685, true) && !weight(327675, true));
    assert(!weight(INT32_MIN, false) && !weight(INT32_MAX, false));
    assert(!weight(std::nullopt, true));

    constexpr Packet on{3, 10, 1, 1, 0, 0, 9};
    constexpr Packet off{3, 10, 0, 0, 0, 0, 9};
    constexpr Packet start{3, 11, 3, 0, 0, 0, 11};
    constexpr Packet stop{3, 11, 0, 0, 0, 0, 8};
    constexpr Packet reset{3, 11, 2, 0, 0, 0, 10};
    assert(button(Key::circle, Action::tap) == (Packet{3, 0xaa, 1, 1, 0, 0, 0xa9}));
    assert(button(Key::circle, Action::hold) == (Packet{3, 0xaa, 1, 2, 0, 0, 0xaa}));
    assert(button(Key::square, Action::tap) == (Packet{3, 0xaa, 2, 1, 0, 0, 0xaa}));
    assert(button(Key::square, Action::hold) == (Packet{3, 0xaa, 2, 2, 0, 0, 0xa9}));

    using scale::Gesture;
    const auto left = weighing_taps(Gesture::tap, Gesture::none, true, false);
    const auto right = weighing_taps(Gesture::none, Gesture::tap, true, false);
    assert(!weighing_taps(Gesture::tap, Gesture::none, true, true).square);
    assert(!weighing_taps(Gesture::none, Gesture::tap, true, true).circle);
    assert(!weighing_taps(Gesture::none, Gesture::tap, false, false).circle);
    assert(!weighing_taps(Gesture::hold, Gesture::none, true, false).square);
    assert(!weighing_taps(Gesture::none, Gesture::hold, true, false).circle);

    Session buttons;
    assert(!buttons.enqueue(button(Key::circle, Action::tap))); // notification only
    auto result = buttons.poll(0, true, true, 95, right);
    assert(result.tare && !result.events.circle); // standalone
    buttons.connect();
    result = buttons.poll(450, true, true, 95, right);
    assert(!result.tare && !result.events.circle);
    buttons.subscribe(true);
    result = buttons.poll(480, true, true, 95, right);
    assert(result.events.circle && !result.tare);
    assert(!buttons.poll(490, true, true, 95).events.circle);
    result = buttons.poll(500, true, false, 95, left);
    assert(result.events.square && !result.events.circle && !result.tare && !result.send_weight);
    assert(!buttons.poll(501, true, false, 95).events.square);
    assert(buttons.enqueue(on) && buttons.enqueue(start));
    buttons.poll(600, true, true, 95);
    result = buttons.poll(1700, true, true, 95, right);
    assert(result.events.circle && !result.tare && result.view.timer_seconds == 1);
    assert(buttons.enqueue(stop));
    assert(buttons.poll(2600, true, false, 95).view.timer_seconds == 2);
    result = buttons.poll(2700, false, false, 95, right);
    assert(!result.tare && !result.events.circle && result.view.timer_seconds == 2);
    assert(buttons.enqueue(frame({3, 15})));
    result = buttons.poll(2800, true, true, 95, right);
    assert(result.tare && result.events.circle && !result.events.square);
    assert(!result.send_weight && result.view.timer_seconds == 0 && !result.tare_ack);
    assert(!buttons.poll(2850, false, true, 95).tare_ack);
    assert(!buttons.poll(2900, true, false, 95).tare_ack);
    assert(buttons.poll(2950, true, true, 95).tare_ack == frame({3, 15, 0, 0, 0, 0xfe}));
    assert(buttons.enqueue(frame({3, 15, 0xfd, 1})));
    result = buttons.poll(3000, true, true, 95);
    assert(!result.tare && !result.events.circle);
    // A queued start after a new tare must not resume the previous elapsed time.
    assert(buttons.enqueue(start));
    buttons.poll(3010, true, true, 95);
    assert(buttons.enqueue(stop));
    assert(buttons.poll(4010, true, true, 95).view.timer_seconds == 1);
    assert(buttons.enqueue(frame({3, 15})) && buttons.enqueue(start));
    result = buttons.poll(4020, true, true, 95);
    assert(result.tare && !result.events.circle && result.view.timer_seconds == 0);
    buttons.subscribe(false);
    result = buttons.poll(4080, true, true, 95, right);
    assert(!result.tare && !result.events.circle && !result.tare_ack);
    buttons.subscribe(true);
    assert(!buttons.poll(4090, true, true, 95).tare_ack);
    buttons.subscribe(false);
    assert(!buttons.poll(4100, true, true, 95, left).events.square);
    buttons = {};
    result = buttons.poll(4150, true, true, 95, right);
    assert(result.tare && !result.events.circle && !result.view.timer_seconds);

    Session standard;
    standard.connect();
    standard.subscribe(true);
    for (unsigned counter = 0; counter < 256; ++counter) {
        const auto id = static_cast<std::uint8_t>(counter);
        const auto t = counter * 500;
        assert(standard.enqueue(frame({3, 15, id, 0, 0, 1})));
        assert(standard.poll(t, true, true, 95).tare);
        assert(standard.poll(t+300, true, true, 95).tare_ack == frame({3, 15, id, 0, 0, 0xfe}));
        assert(!standard.poll(t+400, true, true, 95).tare_ack);
    }
    assert(!standard.enqueue(frame({3, 15, 2, 1})));
    Session s;
    s.connect();
    assert(!s.enqueue({3, 10, 1, 1, 0, 0, 8}));
    assert(!s.enqueue(frame({2, 10, 1, 1})));
    assert(!s.enqueue(frame({3, 10, 2}))); // remote power-off
    assert(!s.enqueue(frame({3, 11, 1})));
    assert(!s.enqueue(frame({3, 0x1f})));
    assert(s.enqueue(on));
    assert(!s.poll(0, true, true, 95).send_weight);
    assert(s.enqueue(on));
    s.subscribe(true);
    auto out = s.poll(200, true, true, 95);
    assert(out.send_weight && out.status == frame({3, 10, 0, 0, 95, 2}));
    assert(out.view.show_weight && out.view.timer_seconds == 0);
    assert(!s.poll(250, true, true, 95).send_weight);
    assert(s.poll(300, true, false, 95).send_weight);
    assert(!s.poll(400, true, false, 95).send_weight);
    assert(!s.poll(500, false, true, 95).send_weight);
    assert(s.enqueue(start));
    s.poll(600, true, true, 95);
    assert(s.enqueue(start) && s.enqueue(heartbeat));
    s.poll(800, true, true, 95);
    assert(s.enqueue(stop));
    assert(s.poll(1600, true, true, 95).view.timer_seconds == 1);
    assert(s.poll(3000, true, true, 95).view.timer_seconds == 1);
    assert(s.enqueue(reset));
    assert(s.poll(3200, true, true, 95).view.timer_seconds == 0);
    assert(s.enqueue(off));
    out = s.poll(3400, true, true, std::nullopt);
    assert(!out.view.show_weight && !out.view.timer_seconds && !out.status);
    assert(s.enqueue(frame({3, 15, 0xfd, 255, 0, 1})));
    out = s.poll(3600, true, true, 95);
    assert(out.tare && !out.send_weight && !out.events.circle);
    assert(s.enqueue(frame({3, 15, 0xfd, 0, 0, 1})));
    assert(!s.poll(3800, true, true, 95).tare);
    assert(s.enqueue(frame({3, 15, 0xfd, 1, 0, 1})));
    assert(s.poll(4200, true, true, 95).tare);
    assert(s.enqueue(frame({3, 15, 0xfd, 2, 0, 1})));
    assert(!s.poll(4800, false, true, 95).tare);
    s.subscribe(false);
    assert(!s.poll(5000, true, true, 95).send_weight);
    for (int i = 0; i < 8; ++i) assert(s.enqueue(frame({3, 15})));
    assert(!s.enqueue(on));
    s = {}; // disconnect discards pending writes
    s.connect();
    s.subscribe(true);
    out = s.poll(5300, true, true, 95);
    assert(!out.tare && !out.send_weight && out.view.show_weight);
    assert(s.enqueue(on));
    assert(s.poll(5400, true, true, 95).send_weight);
}
