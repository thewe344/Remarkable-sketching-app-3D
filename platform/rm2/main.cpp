// reMarkable 2 front end: an AppLoad external app that draws through qtfb and reads
// the pen from evdev.
#include <poll.h>
#include <signal.h>
#include <time.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <optional>
#include <vector>

#include "app/app.h"
#include "platform/rm2/pen.h"
#include "platform/rm2/qtfb.h"

namespace {
// Outside the app's own folder, which is replaced when a new version is installed.
constexpr char kSketches[] = "/home/root/.local/share/orbiline";

volatile sig_atomic_t stopRequested = 0;

int64_t now() {
    timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return static_cast<int64_t>(t.tv_sec) * 1000000 + t.tv_nsec / 1000;
}

int envInt(const char* name, int fallback, int min, int max) {
    const char* text = std::getenv(name);
    return text ? std::clamp(std::atoi(text), min, max) : fallback;
}

// Collects durations in microseconds and prints them as one log line.
class Timing {
public:
    void add(int64_t us) { values_.push_back(us); }
    void report(const char* what) {
        if (values_.empty()) return;
        std::sort(values_.begin(), values_.end());
        auto ms = [&](double q) { return values_[size_t(q * (values_.size() - 1))] / 1000.0; };
        std::fprintf(stderr, "orbiline: %s: n=%zu median=%.1fms p95=%.1fms max=%.1fms\n", what,
                     values_.size(), ms(0.5), ms(0.95), ms(1));
        values_.clear();
    }

private:
    std::vector<int64_t> values_;
};
}  // namespace

int main() {
    const char* key = std::getenv("QTFB_KEY");
    if (!key) {
        std::fprintf(stderr, "orbiline: QTFB_KEY is not set; start this from AppLoad\n");
        return 1;
    }
    struct sigaction action{};
    action.sa_handler = [](int) { stopRequested = 1; };
    sigaction(SIGTERM, &action, nullptr);
    sigaction(SIGINT, &action, nullptr);

    Qtfb display;
    if (!display.connect(std::atoi(key))) return 1;
    const int refreshMode =
        envInt("ORBILINE_REFRESH_MODE", Qtfb::UltraFast, Qtfb::UltraFast, Qtfb::Ui);
    if (!display.setRefreshMode(refreshMode)) return 1;

    PenDevice penDevice;
    const bool rawPen = penDevice.open();
    PenDecoder decoder(penDevice.axes(), Qtfb::kWidth, Qtfb::kHeight);
    PenGate gate;

    const char* directory = std::getenv("ORBILINE_DIR");
    App app(Qtfb::kWidth, Qtfb::kHeight, directory ? directory : kSketches);
    app.setFrameInterval(envInt("ORBILINE_FRAME_MS", 40, 0, 1000) * int64_t{1000});

    bool failed = false, wasMoving = false;
    int64_t moveStart = 0, moveEnd = 0;
    std::vector<int64_t> pendingInput;  // times of samples not yet shown
    Timing latency, frameWork;
    std::vector<input_event> events;
    std::vector<PenSample> decoded, samples;

    while (!stopRequested && !failed) {
        samples.clear();
        if (rawPen) {
            events.clear();
            decoded.clear();
            if (!penDevice.read(events)) {
                std::fprintf(stderr, "orbiline: lost the pen device\n");
                break;
            }
            for (const input_event& e : events) decoder.feed(e, decoded);
            for (const PenSample& s : decoded) gate.sample(s, samples);
            app.setPenNear(decoder.near(), now());
        }
        bool closed = false;
        for (Qtfb::Input in = display.poll(); in.event != Qtfb::Event::None; in = display.poll()) {
            using Event = Qtfb::Event;
            PenSample s{PenSample::Down, in.position, in.pressure, now()};
            switch (in.event) {
                case Event::Closed: closed = true; break;
                case Event::TouchDown:
                case Event::TouchMove: app.touch(in.finger, in.position, now()); break;
                case Event::TouchRelease: app.release(in.finger, now()); break;
                case Event::PenPress:
                    if (rawPen) gate.windowPress(now(), samples);
                    else samples.push_back(s);
                    break;
                case Event::PenMove:
                    s.kind = PenSample::Move;
                    if (!rawPen) samples.push_back(s);
                    break;
                case Event::PenRelease:
                    s.kind = PenSample::Up;
                    if (!rawPen) samples.push_back(s);
                    break;
                default: break;
            }
            if (closed) break;
        }
        if (closed) break;

        bool strokeEnded = false;
        for (const PenSample& s : samples) {
            if (s.kind == PenSample::Down) {
                app.penDown(s.position, s.pressure, now(), s.eraser);
                if (s.eraser) std::fprintf(stderr, "orbiline: eraser down\n");
            }
            if (s.kind == PenSample::Move) app.penMove(s.position, s.pressure, now());
            if (s.kind == PenSample::Up) {
                app.penUp(now());
                strokeEnded = true;
            }
            pendingInput.push_back(s.time);
        }

        int64_t start = now();
        bool moving = app.viewMoving(start);
        if (moving && !wasMoving) moveStart = start;
        wasMoving = wasMoving || moving;
        app.update(start, [&](const Canvas& canvas, Rect area, int top) {
            failed = failed || !display.show(canvas, area, top);
            int64_t shown = now();
            for (int64_t t : pendingInput) latency.add(shown - t);
            pendingInput.clear();
            if (moving) {
                frameWork.add(shown - start);
                moveEnd = shown;
            }
        });
        pendingInput.clear();
        if (app.takeCleanRequest(now())) failed = failed || !display.cleanScreen();

        if (strokeEnded) latency.report("pen event to update sent");
        if (wasMoving && !moving) {
            wasMoving = false;
            double seconds = (moveEnd - moveStart) / 1e6;
            if (seconds > 0)
                std::fprintf(stderr, "orbiline: view moved: %d frames in %.2fs, %.1f fps sent\n",
                             app.framesDrawn(), seconds, app.framesDrawn() / seconds);
            frameWork.report("moving frame, draw and copy");
        }

        int64_t wait = app.wait(now());
        int timeout = wait < 0 ? -1 : static_cast<int>(std::min<int64_t>((wait + 999) / 1000, 60000));
        pollfd fds[2] = {{display.fd(), POLLIN, 0}, {rawPen ? penDevice.fd() : -1, POLLIN, 0}};
        poll(fds, 2, timeout);  // a signal also ends it, which the loop condition sees
    }
    if (!app.save()) {
        std::fprintf(stderr, "orbiline: could not save the sketch\n");
        return 1;
    }
    return 0;
}
