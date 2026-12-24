#pragma once
#include <linux/input.h>

#include <cstdint>
#include <vector>

#include "core/math.h"

// The touchscreen, read directly. AppLoad passes on finger positions from the thread that
// also repaints the screen, so while the view turns only a few arrive per second.

struct TouchSample {
    int finger = 0;
    bool up = false;
    Vec2 position;     // canvas pixels
    int64_t time = 0;  // microseconds, CLOCK_MONOTONIC
};

struct TouchAxes {
    int minX = 0, maxX = 0, minY = 0, maxY = 0;
};

// Turns the kernel's multi-touch events (protocol B, with slots) into samples.
//
// Orientation, from the rM2 case in AppLoad's shim/src/input-shim.cpp: x runs to the
// right and y runs up the screen. The ranges come from the device itself.
class TouchDecoder {
public:
    TouchDecoder(TouchAxes axes, int width, int height) : axes_(axes), width_(width), height_(height) {}

    void setSlot(int slot) { slot_ = slot; }
    void feed(const input_event& event, std::vector<TouchSample>& out);
    // After lost events, until setSlot() is called with the device's current slot.
    bool lost() const { return lost_; }
    void recover(int slot) { slot_ = slot, lost_ = false; }

private:
    struct Contact {
        int id = -1;  // of the finger touching now
        int x = 0, y = 0;
        int reported = -1;  // the finger last passed on, until it is lifted
        bool changed = false;
        Vec2 last;
    };
    static constexpr int kSlots = 32;

    TouchAxes axes_;
    int width_, height_, slot_ = 0;
    bool dropping_ = false, lost_ = false;
    Contact contacts_[kSlots];
};

// Passes on only touches that began on the app's own window, which the server's press
// message tells, and compares the positions of the two on the way.
class TouchGate {
public:
    enum class Match { None, Yes, No };

    void sample(const TouchSample& s, std::vector<TouchSample>& out);
    // The server reported a finger here. No means that the device's positions disagree,
    // so that this class should not be used.
    Match windowPress(Vec2 position, int64_t now, std::vector<TouchSample>& out);

private:
    std::vector<TouchSample> held_;
    std::vector<int> down_;
    bool open_ = false;
};

class TouchDevice {
public:
    ~TouchDevice();
    // Finds the touchscreen among /dev/input/event*. Prints what it found, or why not.
    bool open();
    int fd() const { return fd_; }
    const TouchAxes& axes() const { return axes_; }
    int slot() const;  // that events are about at the moment
    bool read(std::vector<input_event>& out);

private:
    int fd_ = -1;
    TouchAxes axes_;
};
