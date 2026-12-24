#pragma once
#include <linux/input.h>

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "core/math.h"

struct PenSample {
    enum Kind { Down, Move, Up } kind;
    Vec2 position;       // canvas pixels
    float pressure = 0;  // 0..1
    int64_t time = 0;    // microseconds, CLOCK_MONOTONIC
    bool eraser = false;  // the pen's other end, or its side button
};

struct PenAxes {
    int minX = 0, maxX = 0, minY = 0, maxY = 0, minPressure = 0, maxPressure = 0;
};

// Turns digitizer events into pen samples in portrait canvas pixels.
//
// Orientation, from the rM2 case in AppLoad's shim/src/input-shim.cpp: the
// digitizer's x runs up the screen and its y runs to the right. The ranges come from
// the device itself.
class PenDecoder {
public:
    PenDecoder(PenAxes axes, int width, int height) : axes_(axes), width_(width), height_(height) {}

    void feed(const input_event& event, std::vector<PenSample>& out);
    // Whether the pen, either end, is close enough to be sensed.
    bool near() const { return pen_ || eraser_; }

private:
    PenAxes axes_;
    int width_, height_;
    int x_ = 0, y_ = 0, pressure_ = 0;
    bool pen_ = false, eraser_ = false, button_ = false, touching_ = false;
    bool down_ = false;  // as last reported
    bool erasing_ = false;  // the contact in progress
    bool dropped_ = false;
};

// Passes on only strokes that began on the app's own window.
//
// The digitizer reports the pen wherever it is used, including on AppLoad's title bar
// or the lock screen. The server's pen-press message says a contact was on the app, but
// comes later and less precisely. So samples are held back until that message.
class PenGate {
public:
    void sample(const PenSample& s, std::vector<PenSample>& out);
    void windowPress(int64_t now, std::vector<PenSample>& out);

private:
    std::vector<PenSample> held_;
    bool open_ = false;
    std::optional<int64_t> earlyPress_;  // the message overtook the samples
};

// The digitizer's event device, read without grabbing it.
class PenDevice {
public:
    ~PenDevice();
    // Finds the pen among /dev/input/event*. Prints what it found, or why not.
    bool open();
    int fd() const { return fd_; }
    const PenAxes& axes() const { return axes_; }
    // Reads what is queued. False if the device is gone.
    bool read(std::vector<input_event>& out);

private:
    int fd_ = -1;
    PenAxes axes_;
};
