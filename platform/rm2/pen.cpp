#include "platform/rm2/pen.h"

#include <fcntl.h>
#include <sys/ioctl.h>
#include <time.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstring>

namespace {
// Longest time a contact and the server's message about it can be apart.
constexpr int64_t kGateWindow = 500000;

float fraction(int value, int min, int max) {
    return std::clamp(static_cast<float>(value - min) / (max - min), 0.0f, 1.0f);
}

template <size_t N>
bool hasBit(const unsigned char (&bits)[N], int bit) {
    return bits[bit / 8] >> (bit % 8) & 1;
}
}  // namespace

void PenDecoder::feed(const input_event& e, std::vector<PenSample>& out) {
    if (e.type == EV_SYN && e.code == SYN_DROPPED) {
        dropped_ = true;
        return;
    }
    if (dropped_) {
        // Events were lost: end the stroke rather than guess, and wait for a new contact.
        if (e.type == EV_SYN && e.code == SYN_REPORT) {
            dropped_ = false;
            touching_ = pen_ = eraser_ = button_ = false;
        } else {
            return;
        }
    }
    if (e.type == EV_KEY) {
        if (e.code == BTN_TOUCH) touching_ = e.value;
        if (e.code == BTN_TOOL_PEN) pen_ = e.value;
        if (e.code == BTN_TOOL_RUBBER) eraser_ = e.value;
        if (e.code == BTN_STYLUS) button_ = e.value;
        return;
    }
    if (e.type == EV_ABS) {
        if (e.code == ABS_X) x_ = e.value;
        if (e.code == ABS_Y) y_ = e.value;
        if (e.code == ABS_PRESSURE) pressure_ = e.value;
        return;
    }
    if (e.type != EV_SYN || e.code != SYN_REPORT) return;

    bool contact = touching_;
    if (!contact && !down_) return;
    PenSample s;
    s.kind = !contact ? PenSample::Up : down_ ? PenSample::Move : PenSample::Down;
    s.position = {fraction(y_, axes_.minY, axes_.maxY) * (width_ - 1),
                  (1 - fraction(x_, axes_.minX, axes_.maxX)) * (height_ - 1)};
    s.pressure = fraction(pressure_, axes_.minPressure, axes_.maxPressure);
    s.time = static_cast<int64_t>(e.input_event_sec) * 1000000 + e.input_event_usec;
    if (s.kind == PenSample::Down) erasing_ = eraser_ || button_;
    s.eraser = erasing_;
    down_ = contact;
    out.push_back(s);
}

void PenGate::sample(const PenSample& s, std::vector<PenSample>& out) {
    if (s.kind == PenSample::Down) {
        held_.clear();
        open_ = earlyPress_ && s.time - *earlyPress_ < kGateWindow;
        earlyPress_.reset();
    }
    if (open_)
        out.push_back(s);
    else if (s.kind == PenSample::Down || !held_.empty())
        held_.push_back(s);
    if (s.kind == PenSample::Up) open_ = false;
}

void PenGate::windowPress(int64_t now, std::vector<PenSample>& out) {
    if (open_) return;
    if (held_.empty() || now - held_.back().time > kGateWindow) {
        held_.clear();
        earlyPress_ = now;
        return;
    }
    open_ = held_.back().kind != PenSample::Up;
    out.insert(out.end(), held_.begin(), held_.end());
    held_.clear();
}

PenDevice::~PenDevice() {
    if (fd_ >= 0) close(fd_);
}

bool PenDevice::open() {
    for (int i = 0; i < 16; ++i) {
        std::string path = "/dev/input/event" + std::to_string(i);
        int fd = ::open(path.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (fd < 0) continue;
        unsigned char keys[KEY_MAX / 8 + 1] = {};
        input_absinfo x{}, y{}, pressure{};
        bool pen = ioctl(fd, EVIOCGBIT(EV_KEY, sizeof keys), keys) >= 0 &&
                   hasBit(keys, BTN_TOOL_PEN) && ioctl(fd, EVIOCGABS(ABS_X), &x) >= 0 &&
                   ioctl(fd, EVIOCGABS(ABS_Y), &y) >= 0 &&
                   ioctl(fd, EVIOCGABS(ABS_PRESSURE), &pressure) >= 0 && x.maximum > x.minimum &&
                   y.maximum > y.minimum && pressure.maximum > pressure.minimum;
        int clock = CLOCK_MONOTONIC;
        if (!pen || ioctl(fd, EVIOCSCLOCKID, &clock) < 0) {
            close(fd);
            continue;
        }
        fd_ = fd;
        axes_ = {x.minimum, x.maximum, y.minimum, y.maximum, pressure.minimum, pressure.maximum};
        std::fprintf(stderr, "orbiline: pen %s x %d..%d y %d..%d pressure %d..%d\n", path.c_str(),
                     x.minimum, x.maximum, y.minimum, y.maximum, pressure.minimum,
                     pressure.maximum);
        return true;
    }
    std::fprintf(stderr, "orbiline: no pen device; using the window's pen events\n");
    return false;
}

bool PenDevice::read(std::vector<input_event>& out) {
    input_event events[64];
    for (;;) {
        ssize_t n = ::read(fd_, events, sizeof events);
        if (n < 0) return errno == EAGAIN || errno == EINTR;
        if (n == 0) return false;
        out.insert(out.end(), events, events + n / sizeof(input_event));
    }
}
