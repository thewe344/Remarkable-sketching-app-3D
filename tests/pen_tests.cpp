#include <cmath>
#include <vector>

#include "platform/rm2/pen.h"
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
}  // namespace

int main() {
    decoding();
    gating();
    return testResult();
}
