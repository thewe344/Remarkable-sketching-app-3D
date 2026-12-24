#include "render/toolbar.h"

#include <cmath>
#include <vector>

namespace {
constexpr float kSize = 96, kGap = 16, kMargin = 24;

enum Button { NewGuide, Undo, Redo, ToggleGuide, ResetView, ButtonCount };

Vec2 corner(int button, int canvasHeight) {
    return {kMargin + button * (kSize + kGap), canvasHeight - kMargin - kSize};
}

// Points in a 0..1 square, y down.
void polyline(Canvas& canvas, Vec2 at, const std::vector<Vec2>& points, float radius = 1.5f) {
    for (size_t i = 0; i + 1 < points.size(); ++i)
        canvas.line(at + points[i] * kSize, radius, at + points[i + 1] * kSize, radius);
}

void turnArrow(Canvas& canvas, Vec2 at, bool mirrored) {
    auto place = [&](Vec2 p) { return mirrored ? Vec2{1 - p.x, p.y} : p; };
    std::vector<Vec2> arc{place({0.25f, 0.4f})};
    for (int i = 0; i <= 8; ++i) {
        float a = kPi * (i / 8.0f - 0.5f);
        arc.push_back(place({0.58f + 0.17f * std::cos(a), 0.57f + 0.17f * std::sin(a)}));
    }
    arc.push_back(place({0.35f, 0.74f}));
    polyline(canvas, at, arc);
    polyline(canvas, at, {place({0.38f, 0.27f}), place({0.25f, 0.4f}), place({0.38f, 0.53f})});
}
}  // namespace

bool Toolbar::press(Vec2 p, Session& session) {
    for (int i = 0; i < ButtonCount; ++i) {
        Vec2 at = corner(i, session.camera().height());
        if (p.x < at.x || p.y < at.y || p.x >= at.x + kSize || p.y >= at.y + kSize) continue;
        switch (i) {
            case NewGuide:
                if (session.mode() == Session::Mode::Draw) session.newGuide();
                else session.cancelGuide();
                break;
            case Undo: session.undo(); break;
            case Redo: session.redo(); break;
            case ToggleGuide: session.toggleGuideVisible(); break;
            case ResetView: session.resetView(); break;
        }
        return true;
    }
    return false;
}

void Toolbar::draw(const Session& session, Canvas& canvas) {
    const std::vector<Vec2> sheet{{0.2f, 0.45f}, {0.6f, 0.25f}, {0.8f, 0.6f}, {0.4f, 0.8f}, {0.2f, 0.45f}};
    for (int i = 0; i < ButtonCount; ++i) {
        Vec2 at = corner(i, canvas.height());
        canvas.erase({int(at.x), int(at.y), int(at.x + kSize), int(at.y + kSize)});
        // A heavy frame marks the button whose mode is on.
        bool on = (i == NewGuide && session.mode() == Session::Mode::Guide) ||
                  (i == ToggleGuide && session.guideVisible());
        polyline(canvas, at, {{0, 0}, {1, 0}, {1, 1}, {0, 1}, {0, 0}}, on ? 4.0f : 1.0f);
        switch (i) {
            case NewGuide:
                polyline(canvas, at, {{0.2f, 0.7f}, {0.35f, 0.45f}, {0.55f, 0.6f}, {0.8f, 0.3f}});
                break;
            case Undo: turnArrow(canvas, at, false); break;
            case Redo: turnArrow(canvas, at, true); break;
            case ToggleGuide:
                polyline(canvas, at, sheet);
                for (float u : {0.33f, 0.67f})
                    for (float v : {0.33f, 0.67f})
                        canvas.square(at + (sheet[0] + (sheet[1] - sheet[0]) * u +
                                            (sheet[3] - sheet[0]) * v) * kSize, 4);
                break;
            case ResetView:
                polyline(canvas, at, {{0.2f, 0.5f}, {0.5f, 0.22f}, {0.8f, 0.5f}});
                polyline(canvas, at, {{0.3f, 0.42f}, {0.3f, 0.78f}, {0.7f, 0.78f}, {0.7f, 0.42f}});
                break;
        }
    }
}
