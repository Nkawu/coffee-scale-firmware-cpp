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
    Session s;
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
    assert(out.tare && !out.send_weight);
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
    s.subscribe(true);
    out = s.poll(5300, true, true, 95);
    assert(!out.tare && !out.send_weight && out.view.show_weight);
    assert(s.enqueue(on));
    assert(s.poll(5400, true, true, 95).send_weight);
}
