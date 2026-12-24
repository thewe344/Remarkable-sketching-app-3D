#include <cmath>
#include <vector>

#include "platform/rm2/pen.h"
#include "platform/rm2/touch.h"
#include "tests/check.h"

namespace {
constexpr PenAxes kAxes{0, 20967, 0, 15725, 0, 4095};

input_event event(int type, int code, int value, int64_t us = 0) {
    input_event e{};
    e.input_event_sec = us / 1000000;
    e.input_event_usec = us % 1000000;
    e.type = type;
    e.code = code;
    e.value = value;
    return e;
}

struct Pen {
    PenDecoder decoder{kAxes, 1404, 1872};
    std::vector<PenSample> out;
    void send(int type, int code, int value) { decoder.feed(event(type, code, value), out); }
    void at(int x, int y, int pressure, int64_t us = 0) {
        send(EV_ABS, ABS_X, x);
        send(EV_ABS, ABS_Y, y);
        send(EV_ABS, ABS_PRESSURE, pressure);
        decoder.feed(event(EV_SYN, SYN_REPORT, 0, us), out);
    }
};

bool at(const PenSample& s, float x, float y) {
    return std::abs(s.position.x - x) < 0.5f && std::abs(s.position.y - y) < 0.5f;
}

void decoding() {
    Pen p;
    p.send(EV_KEY, BTN_TOOL_PEN, 1);
    p.at(100, 100, 0);
    CHECK(p.out.empty());  // hovering

    p.send(EV_KEY, BTN_TOUCH, 1);
    p.at(20967, 0, 4095, 3000005);  // top left
    p.at(20967, 15725, 0);          // top right
    p.at(0, 0, 2048);               // bottom left
    p.send(EV_KEY, BTN_TOUCH, 0);
    p.at(0, 15725, 0);  // bottom right
    CHECK(p.out.size() == 4);
    if (p.out.size() != 4) return;
    CHECK(p.out[0].kind == PenSample::Down && at(p.out[0], 0, 0));
    CHECK(p.out[0].pressure == 1 && p.out[0].time == 3000005);
    CHECK(p.out[1].kind == PenSample::Move && at(p.out[1], 1403, 0));
    CHECK(p.out[2].kind == PenSample::Move && at(p.out[2], 0, 1871));
    CHECK(std::abs(p.out[2].pressure - 0.5f) < 0.01f);
    CHECK(p.out[3].kind == PenSample::Up && at(p.out[3], 1403, 1871));

    // The kernel sends only what changed.
    p.out.clear();
    p.send(EV_KEY, BTN_TOUCH, 1);
    p.send(EV_SYN, SYN_REPORT, 0);
    CHECK(p.out.size() == 1 && at(p.out[0], 1403, 1871));

    // Lost events end the stroke; nothing until the next contact.
    p.out.clear();
    p.send(EV_SYN, SYN_DROPPED, 0);
    p.at(5000, 5000, 1000);
    p.at(5100, 5000, 1000);
    CHECK(p.out.size() == 1 && p.out[0].kind == PenSample::Up);

    p.out.clear();
    p.send(EV_KEY, BTN_TOOL_RUBBER, 1);
    p.send(EV_KEY, BTN_TOUCH, 1);
    p.at(5000, 5000, 1000);
    CHECK(p.out.size() == 1 && p.out[0].kind == PenSample::Down && p.out[0].eraser);
    p.send(EV_KEY, BTN_TOUCH, 0);
    p.at(5000, 5000, 0);
    p.send(EV_KEY, BTN_TOOL_RUBBER, 0);
    p.send(EV_KEY, BTN_TOUCH, 1);
    p.at(5000, 5000, 1000);
    CHECK(p.out.size() == 3 && !p.out[2].eraser);
}

void gating() {
    auto sample = [](PenSample::Kind k, int64_t t) { return PenSample{k, {}, 0, t}; };
    std::vector<PenSample> out;
    {
        PenGate g;  // a stroke elsewhere never gets through
        g.sample(sample(PenSample::Down, 0), out);
        g.sample(sample(PenSample::Move, 10), out);
        g.sample(sample(PenSample::Up, 20), out);
        CHECK(out.empty());
        // The next one does, whole and in order, once the window reports it.
        g.sample(sample(PenSample::Down, 1000), out);
        g.sample(sample(PenSample::Move, 1010), out);
        g.windowPress(1020, out);
        CHECK(out.size() == 2 && out[0].time == 1000);
        g.sample(sample(PenSample::Move, 1030), out);
        CHECK(out.size() == 3);
        g.sample(sample(PenSample::Up, 1040), out);
        CHECK(out.size() == 4);
        g.sample(sample(PenSample::Down, 2000), out);
        CHECK(out.size() == 4);
    }
    out.clear();
    {
        PenGate g;  // a tap already over when the message comes
        g.sample(sample(PenSample::Down, 0), out);
        g.sample(sample(PenSample::Up, 10), out);
        g.windowPress(20, out);
        CHECK(out.size() == 2);
        g.sample(sample(PenSample::Down, 1000), out);
        CHECK(out.size() == 2);
    }
    out.clear();
    {
        PenGate g;  // the message comes first
        g.windowPress(0, out);
        g.sample(sample(PenSample::Down, 100), out);
        CHECK(out.size() == 1);
        g.sample(sample(PenSample::Up, 200), out);
        g.windowPress(300, out);  // a stale one does not open a much later contact
        g.sample(sample(PenSample::Down, 9000000), out);
        CHECK(out.size() == 2);
    }
}

void touching() {
    TouchDecoder decoder({0, 1403, 0, 1871}, 1404, 1872);
    std::vector<TouchSample> out;
    auto send = [&](int type, int code, int value) { decoder.feed(event(type, code, value, 5000), out); };
    auto finger = [&](int slot, int id, int x, int y) {
        send(EV_ABS, ABS_MT_SLOT, slot);
        send(EV_ABS, ABS_MT_TRACKING_ID, id);
        send(EV_ABS, ABS_MT_POSITION_X, x);
        send(EV_ABS, ABS_MT_POSITION_Y, y);
    };
    auto near = [](Vec2 a, Vec2 b) { return length(a - b) < 0.5f; };
    // The first finger's slot is not announced, since it is the current one already.
    send(EV_ABS, ABS_MT_TRACKING_ID, 40);
    send(EV_ABS, ABS_MT_POSITION_X, 100);
    send(EV_ABS, ABS_MT_POSITION_Y, 1771);
    CHECK(out.empty());
    send(EV_SYN, SYN_REPORT, 0);
    CHECK(out.size() == 1 && !out[0].up && near(out[0].position, {100, 100}) && out[0].time == 5000);
    out.clear();
    finger(1, 41, 500, 871);
    send(EV_SYN, SYN_REPORT, 0);
    CHECK(out.size() == 1 && out[0].finger == 41 && near(out[0].position, {500, 1000}));
    out.clear();
    send(EV_ABS, ABS_MT_SLOT, 0);
    send(EV_ABS, ABS_MT_TRACKING_ID, -1);
    send(EV_SYN, SYN_REPORT, 0);
    CHECK(out.size() == 1 && out[0].up && out[0].finger == 40);
    out.clear();
    // Lost events lift the other one, and its later movements are ignored.
    send(EV_SYN, SYN_DROPPED, 0);
    finger(0, 42, 5, 5);
    send(EV_SYN, SYN_REPORT, 0);
    CHECK(out.size() == 1 && out[0].up && out[0].finger == 41 && decoder.lost());
    decoder.recover(1);
    out.clear();
    send(EV_ABS, ABS_MT_POSITION_X, 510);
    send(EV_SYN, SYN_REPORT, 0);
    CHECK(out.empty() && !decoder.lost());

    // The gate: a turn, held until the window's message and then passed on directly.
    using Match = TouchGate::Match;
    TouchGate gate;
    auto at = [&](int id, float x, int64_t time, bool up = false) { gate.sample({id, up, {x, 500}, time}, out); };
    at(1, 100, 1000);
    at(1, 120, 2000);
    CHECK(out.empty());
    CHECK(gate.windowPress({102, 501}, 3000, out) == Match::Yes && out.size() == 2);
    at(1, 140, 4000);
    at(2, 600, 5000);
    CHECK(out.size() == 4);
    CHECK(gate.windowPress({120, 500}, 5500, out) == Match::None && out.size() == 4);  // a repeat
    at(1, 140, 6000, true);
    at(2, 600, 7000, true);
    CHECK(out.size() == 6);
    out.clear();
    // A tap that is over before the message comes.
    at(3, 300, 10000);
    at(3, 300, 60000, true);
    CHECK(out.empty());
    CHECK(gate.windowPress({300, 500}, 200000, out) == Match::Yes && out.size() == 2 && out[1].up);
    out.clear();
    // A touch elsewhere, such as on AppLoad's title bar, never gets through.
    at(4, 300, 3000000);
    at(4, 300, 3050000, true);
    at(5, 900, 6000000);
    CHECK(out.empty() && gate.windowPress({900, 500}, 6010000, out) == Match::Yes && out.size() == 1);
    at(5, 900, 6020000, true);
    out.clear();
    // Mirrored axes would show.
    at(6, 100, 9000000);
    CHECK(gate.windowPress({1300, 500}, 9010000, out) == Match::No && out.empty());
}
}  // namespace

int main() {
    touching();
    decoding();
    gating();
    return testResult();
}
