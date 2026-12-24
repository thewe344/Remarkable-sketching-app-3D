#pragma once
#include <cstddef>
#include <cstdint>

#include "render/canvas.h"

// Client for AppLoad's shared framebuffer ("qtfb").
//
// The protocol follows AppLoad v0.5.3, the release for OS 3.27, file
// src/qtfb/common.h and its server in src/qtfb/fbmanagement.cpp: fixed-size structs
// in native layout over a SOCK_SEQPACKET socket, and pixels in POSIX shared memory.
class Qtfb {
public:
    static constexpr int kWidth = 1404, kHeight = 1872;

    enum RefreshMode { UltraFast = 0, Fast = 1, Animate = 2, Content = 3, Ui = 4 };

    enum class Event {
        None, PenPress, PenMove, PenRelease, TouchDown, TouchMove, TouchRelease, Other, Closed
    };
    struct Input {
        Event event = Event::None;
        Vec2 position;
        float pressure = 0;
        int finger = 0;
    };

    Qtfb() = default;
    ~Qtfb();
    Qtfb(const Qtfb&) = delete;
    Qtfb& operator=(const Qtfb&) = delete;

    // Prints the reason to stderr and returns false on failure.
    bool connect(int framebufferKey);
    int fd() const { return socket_; }

    // Copies the canvas's area to the shared framebuffer, `top` rows further down, and
    // asks for it to be shown.
    bool show(const Canvas& canvas, Rect area, int top);
    // These go over a second connection, because the server stops handling a connection
    // for one second after either.
    bool setRefreshMode(int mode);
    bool cleanScreen();
    // Next queued message, or None. Never blocks.
    Input poll();

private:
    int socket_ = -1, control_ = -1;
    uint16_t* pixels_ = nullptr;
    size_t size_ = 0;
};
