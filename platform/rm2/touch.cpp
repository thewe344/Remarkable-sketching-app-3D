#include "platform/rm2/touch.h"

#include <fcntl.h>
#include <sys/ioctl.h>
#include <time.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <string>

namespace {
// The server can be this late with its message while it repaints the screen.
constexpr int64_t kGateWindow = 1000000;
// Fingers are blunt and may have moved on before the message.
constexpr float kMatchPx = 80;

float fraction(int value, int min, int max) {
    return std::clamp(static_cast<float>(value - min) / (max - min), 0.0f, 1.0f);
}
}  // namespace

void TouchDecoder::feed(const input_event& e, std::vector<TouchSample>& out) {
    int64_t time = static_cast<int64_t>(e.input_event_sec) * 1000000 + e.input_event_usec;
    auto lift = [&](Contact& c) {
        if (c.reported >= 0) out.push_back({c.reported, true, c.last, time});
        c.reported = -1;
    };
    if (e.type == EV_SYN && e.code == SYN_DROPPED) {
        dropping_ = true;
        return;
    }
    if (dropping_) {
        if (e.type != EV_SYN || e.code != SYN_REPORT) return;
        // Events were lost: lift everything, and wait for new contacts.
        dropping_ = false;
        lost_ = true;
        for (Contact& c : contacts_) {
            lift(c);
            c.id = -1;
        }
        return;
    }
    if (e.type == EV_ABS && e.code == ABS_MT_SLOT) slot_ = e.value;
    if (slot_ < 0 || slot_ >= kSlots) return;
    Contact& c = contacts_[slot_];
    if (e.type == EV_ABS) {
        if (e.code == ABS_MT_TRACKING_ID) c.id = e.value, c.changed = true;
        if (e.code == ABS_MT_POSITION_X) c.x = e.value, c.changed = true;
        if (e.code == ABS_MT_POSITION_Y) c.y = e.value, c.changed = true;
        if (e.code == ABS_MT_TOOL_TYPE && e.value == MT_TOOL_PALM) c.id = -1, c.changed = true;
        return;
    }
    if (e.type != EV_SYN || e.code != SYN_REPORT) return;
    for (Contact& contact : contacts_) {
        if (!contact.changed) continue;
        contact.changed = false;
        if (contact.reported >= 0 && contact.reported != contact.id) lift(contact);
        if (contact.id < 0) continue;
        contact.reported = contact.id;
        contact.last = {fraction(contact.x, axes_.minX, axes_.maxX) * (width_ - 1),
                        (1 - fraction(contact.y, axes_.minY, axes_.maxY)) * (height_ - 1)};
        out.push_back({contact.id, false, contact.last, time});
    }
}

void TouchGate::sample(const TouchSample& s, std::vector<TouchSample>& out) {
    auto finger = std::find(down_.begin(), down_.end(), s.finger);
    if (s.up) {
        if (finger != down_.end()) down_.erase(finger);
    } else if (finger == down_.end()) {
        if (down_.empty()) {
            // A new touch. What was held belongs to one that the window never saw.
            held_.clear();
            open_ = false;
        }
        down_.push_back(s.finger);
    }
    (open_ ? out : held_).push_back(s);
    if (down_.empty()) open_ = false;
}

TouchGate::Match TouchGate::windowPress(Vec2 position, int64_t now, std::vector<TouchSample>& out) {
    if (open_ || held_.empty()) return Match::None;
    if (down_.empty() && now - held_.back().time > kGateWindow) return Match::None;
    float nearest = 1e9f;
    for (const TouchSample& s : held_) nearest = std::min(nearest, length(s.position - position));
    if (nearest > kMatchPx) return Match::No;
    out.insert(out.end(), held_.begin(), held_.end());
    held_.clear();
    open_ = !down_.empty();
    return Match::Yes;
}

TouchDevice::~TouchDevice() {
    if (fd_ >= 0) close(fd_);
}

bool TouchDevice::open() {
    for (int i = 0; i < 16; ++i) {
        std::string path = "/dev/input/event" + std::to_string(i);
        int fd = ::open(path.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (fd < 0) continue;
        input_absinfo x{}, y{}, slot{};
        unsigned char axes[ABS_MAX / 8 + 1] = {};
        auto has = [&](int axis) { return axes[axis / 8] >> (axis % 8) & 1; };
        bool touch = ioctl(fd, EVIOCGBIT(EV_ABS, sizeof axes), axes) >= 0 && has(ABS_MT_SLOT) &&
                     has(ABS_MT_TRACKING_ID) && ioctl(fd, EVIOCGABS(ABS_MT_POSITION_X), &x) >= 0 &&
                     ioctl(fd, EVIOCGABS(ABS_MT_POSITION_Y), &y) >= 0 &&
                     ioctl(fd, EVIOCGABS(ABS_MT_SLOT), &slot) >= 0 && x.maximum > x.minimum &&
                     y.maximum > y.minimum;
        int clock = CLOCK_MONOTONIC;
        if (!touch || ioctl(fd, EVIOCSCLOCKID, &clock) < 0) {
            close(fd);
            continue;
        }
        fd_ = fd;
        axes_ = {x.minimum, x.maximum, y.minimum, y.maximum};
        std::fprintf(stderr, "orbiline: touch %s x %d..%d y %d..%d\n", path.c_str(), x.minimum, x.maximum,
                     y.minimum, y.maximum);
        return true;
    }
    std::fprintf(stderr, "orbiline: no touch device; using the window's touch events\n");
    return false;
}

int TouchDevice::slot() const {
    input_absinfo slot{};
    return ioctl(fd_, EVIOCGABS(ABS_MT_SLOT), &slot) >= 0 ? slot.value : 0;
}

bool TouchDevice::read(std::vector<input_event>& out) {
    input_event events[64];
    for (;;) {
        ssize_t n = ::read(fd_, events, sizeof events);
        if (n < 0) return errno == EAGAIN || errno == EINTR;
        if (n == 0) return false;
        out.insert(out.end(), events, events + n / sizeof(input_event));
    }
}
