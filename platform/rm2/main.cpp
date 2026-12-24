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

#include "core/session.h"
#include "platform/rm2/pen.h"
#include "platform/rm2/qtfb.h"
#include "render/canvas.h"
#include "render/scene_renderer.h"
#include "render/toolbar.h"

namespace {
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
    const int64_t frameInterval = envInt("ORBILINE_FRAME_MS", 40, 0, 1000) * int64_t{1000};

    PenDevice penDevice;
    const bool rawPen = penDevice.open();
    PenDecoder decoder(penDevice.axes(), Qtfb::kWidth, Qtfb::kHeight);
    PenGate gate;

    Session session(Qtfb::kWidth, Qtfb::kHeight);
    Canvas canvas(Qtfb::kWidth, Qtfb::kHeight);
    SceneRenderer scene;

    bool penOnCanvas = false;       // false while the contact began on a button
    bool modeSet = false;
    int64_t lastFrame = 0, turnStart = 0;
    int turnFrames = 0;
    std::vector<int64_t> pendingInput;  // times of samples not yet shown
    Timing latency, frameWork;
    std::vector<input_event> events;
    std::vector<PenSample> decoded, samples;
    std::optional<Vec2> lastRawDown;

    while (!stopRequested) {
        // Wait for input, or for the next frame while the view turns. Draw at once at first.
        int timeout = modeSet ? -1 : 0;
        if (session.animating())
            timeout = static_cast<int>(
                std::clamp<int64_t>((lastFrame + frameInterval - now() + 999) / 1000, 0, 1000));
        pollfd fds[2] = {{display.fd(), POLLIN, 0}, {rawPen ? penDevice.fd() : -1, POLLIN, 0}};
        if (poll(fds, 2, timeout) < 0) continue;  // a signal

        samples.clear();
        if (rawPen) {
            events.clear();
            decoded.clear();
            if (!penDevice.read(events)) {
                std::fprintf(stderr, "orbiline: lost the pen device\n");
                return 1;
            }
            for (const input_event& e : events) decoder.feed(e, decoded);
            for (const PenSample& s : decoded) {
                if (s.kind == PenSample::Down) lastRawDown = s.position;
                gate.sample(s, samples);
            }
        }
        bool closed = false;
        for (Qtfb::Input in = display.poll(); in.event != Qtfb::Event::None; in = display.poll()) {
            if (in.event == Qtfb::Event::Closed) {
                closed = true;
                break;
            }
            if (rawPen) {
                if (in.event != Qtfb::Event::PenPress) continue;
                // Both describe the same contact, so a large gap means wrong axes.
                if (lastRawDown)
                    std::fprintf(stderr, "orbiline: pen down at %.0f,%.0f; window says %.0f,%.0f\n",
                                 lastRawDown->x, lastRawDown->y, in.position.x, in.position.y);
                gate.windowPress(now(), samples);
            } else if (in.event != Qtfb::Event::Other) {
                PenSample::Kind kind = in.event == Qtfb::Event::PenPress  ? PenSample::Down
                                       : in.event == Qtfb::Event::PenMove ? PenSample::Move
                                                                          : PenSample::Up;
                samples.push_back({kind, in.position, in.pressure, now()});
            }
        }
        if (closed) break;

        bool strokeEnded = false;
        for (const PenSample& s : samples) {
            if (s.kind == PenSample::Down) {
                penOnCanvas = !Toolbar::press(s.position, session);
                if (penOnCanvas) session.penDown(s.position, s.pressure);
            }
            if (!penOnCanvas) continue;
            if (s.kind == PenSample::Move) session.penMove(s.position, s.pressure);
            if (s.kind == PenSample::Up) {
                session.penUp();
                strokeEnded = true;
            }
            pendingInput.push_back(s.time);
        }

        int64_t frameStart = now();
        if (session.animating()) {
            if (turnFrames == 0) turnStart = lastFrame = frameStart;
            if (turnFrames == 0 || frameStart - lastFrame >= frameInterval) {
                session.tick((frameStart - lastFrame) / 1e6f);
                lastFrame = frameStart;
                ++turnFrames;
            }
        }

        if (scene.update(session, canvas)) Toolbar::draw(session, canvas);
        Rect dirty = canvas.takeDirty();
        if (!dirty.empty()) {
            if (!display.show(canvas, dirty)) break;
            int64_t shown = now();
            if (turnFrames > 0) frameWork.add(shown - frameStart);
            for (int64_t t : pendingInput) latency.add(shown - t);
        }
        pendingInput.clear();
        if (!modeSet) {
            // After the first picture, because the server then pauses for a second.
            modeSet = true;
            if (!display.setRefreshMode(refreshMode)) break;
        }

        if (strokeEnded) latency.report("pen event to update sent");
        if (turnFrames > 0 && !session.animating()) {
            double seconds = (now() - turnStart) / 1e6;
            std::fprintf(stderr, "orbiline: turn: %d frames in %.2fs, %.1f fps sent\n", turnFrames,
                         seconds, turnFrames / seconds);
            frameWork.report("turn frame, draw and copy");
            turnFrames = 0;
        }
    }
    return 0;
}
