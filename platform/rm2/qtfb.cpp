#include "platform/rm2/qtfb.h"

#include <fcntl.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#include <cerrno>
#include <cstdio>
#include <cstring>

namespace {
constexpr char kSocketPath[] = "/tmp/qtfb.sock";

enum MessageType : uint8_t {
    kInitialize = 0,
    kUpdate = 1,
    kTerminate = 3,
    kUserInput = 4,
    kSetRefreshMode = 5,
};
constexpr uint8_t kFormatRm2 = 0;  // 1404x1872 RGB565, rows packed
constexpr int kUpdatePartial = 1;
constexpr int kPenPress = 0x20, kPenRelease = 0x21, kPenUpdate = 0x22;

struct ClientMessage {
    uint8_t type;
    union {
        struct {
            int key;
            uint8_t format;
        } init;
        struct {
            int type, x, y, w, h;
        } update;
        int refreshMode;
    };
};
static_assert(sizeof(ClientMessage) == 24 && offsetof(ClientMessage, update) == 4);

struct ServerMessage {
    uint8_t type;
    union {
        struct {
            int shmKey;
            size_t shmSize;  // makes the layout differ between 32 and 64 bit
        } init;
        struct {
            int type, device, x, y, pressure;  // pressure 0..100
        } input;
    };
};
static_assert(sizeof(ServerMessage) == (sizeof(size_t) == 4 ? 24 : 32));

bool fail(const char* what) {
    std::fprintf(stderr, "orbiline: %s: %s\n", what, std::strerror(errno));
    return false;
}

// Blocks if the server is behind, which keeps stale frames from piling up.
bool sendMessage(int fd, const ClientMessage& m) {
    ssize_t n;
    do n = send(fd, &m, sizeof m, MSG_NOSIGNAL);
    while (n < 0 && errno == EINTR);
    return n == static_cast<ssize_t>(sizeof m);
}
}  // namespace

bool Qtfb::connect(int framebufferKey) {
    socket_ = socket(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0);
    if (socket_ < 0) return fail("socket");
    sockaddr_un address{};
    address.sun_family = AF_UNIX;
    std::memcpy(address.sun_path, kSocketPath, sizeof kSocketPath);
    if (::connect(socket_, reinterpret_cast<sockaddr*>(&address), sizeof address) != 0)
        return fail(kSocketPath);

    ClientMessage hello{};
    hello.type = kInitialize;
    hello.init.key = framebufferKey;
    hello.init.format = kFormatRm2;
    if (!sendMessage(socket_, hello)) return fail("qtfb initialize");
    ServerMessage reply{};
    // Input for the window can already be on its way.
    do {
        if (recv(socket_, &reply, sizeof reply, 0) != static_cast<ssize_t>(sizeof reply))
            return fail("qtfb initialize reply");
    } while (reply.type != kInitialize);
    if (reply.init.shmSize != size_t{kWidth} * kHeight * 2) {
        std::fprintf(stderr, "orbiline: unexpected framebuffer size %zu\n", reply.init.shmSize);
        return false;
    }

    char name[32];
    std::snprintf(name, sizeof name, "/qtfb_%d", reply.init.shmKey);
    int shm = shm_open(name, O_RDWR, 0);
    if (shm < 0) return fail(name);
    void* memory = mmap(nullptr, reply.init.shmSize, PROT_READ | PROT_WRITE, MAP_SHARED, shm, 0);
    close(shm);
    if (memory == MAP_FAILED) return fail("mmap");
    pixels_ = static_cast<uint16_t*>(memory);
    size_ = reply.init.shmSize;
    return true;
}

Qtfb::~Qtfb() {
    if (pixels_) munmap(pixels_, size_);
    if (socket_ >= 0) {
        ClientMessage bye{};
        bye.type = kTerminate;
        sendMessage(socket_, bye);
        close(socket_);
    }
}

bool Qtfb::show(const Canvas& canvas, Rect r) {
    if (r.empty()) return true;
    for (int y = r.y0; y < r.y1; ++y) {
        const uint8_t* from = canvas.row(y);
        uint16_t* to = pixels_ + static_cast<size_t>(y) * kWidth;
        for (int x = r.x0; x < r.x1; ++x) to[x] = from[x] ? 0xFFFF : 0;
    }
    ClientMessage m{};
    m.type = kUpdate;
    m.update = {kUpdatePartial, r.x0, r.y0, r.width(), r.height()};
    return sendMessage(socket_, m);
}

bool Qtfb::setRefreshMode(int mode) {
    ClientMessage m{};
    m.type = kSetRefreshMode;
    m.refreshMode = mode;
    return sendMessage(socket_, m);
}

Qtfb::Input Qtfb::poll() {
    ServerMessage m{};
    ssize_t n = recv(socket_, &m, sizeof m, MSG_DONTWAIT);
    if (n < 0 && (errno == EAGAIN || errno == EINTR)) return {};
    if (n <= 0) return {Event::Closed, {}, 0};
    if (n != static_cast<ssize_t>(sizeof m) || m.type != kUserInput) return {Event::Other, {}, 0};
    Input in{Event::Other,
             {static_cast<float>(m.input.x), static_cast<float>(m.input.y)},
             m.input.pressure / 100.0f};
    if (m.input.type == kPenPress) in.event = Event::PenPress;
    if (m.input.type == kPenUpdate) in.event = Event::PenMove;
    if (m.input.type == kPenRelease) in.event = Event::PenRelease;
    return in;
}
