#include <dirent.h>
#include <stdlib.h>

#include <algorithm>
#include <fstream>
#include <string>
#include <map>
#include <sstream>
#include <vector>

#include "app/app.h"
#include "render/export.h"
#include "core/anchor.h"
#include "core/correct.h"
#include "core/eraser.h"
#include "core/file.h"
#include "core/snap.h"
#include "tests/check.h"

namespace {
bool near(float a, float b, float eps = 1e-4f) { return std::abs(a - b) <= eps; }
bool near(Vec3 a, Vec3 b, float eps = 1e-4f) { return length(a - b) <= eps; }

constexpr int W = 1404, H = 1872;

ExtrudedGuide makeGuide(std::vector<Vec2> profile, float halfDepth = 1) {
    return {std::move(profile), {1, 0, 0}, {0, 1, 0}, {0, 0, -1}, halfDepth, {}};
}

void drag(Session& s, std::vector<Vec2> px, float pressure = 0.5f) {
    s.penDown(px.front(), pressure);
    for (size_t i = 1; i < px.size(); ++i) s.penMove(px[i], pressure);
    s.penUp();
}

void settle(Session& s) {
    for (int i = 0; i < 1000 && s.animating(); ++i) s.tick(0.02f);
}

std::vector<uint8_t> pixels(const Canvas& c) {
    std::vector<uint8_t> out;
    for (int y = 0; y < c.height(); ++y) out.insert(out.end(), c.row(y), c.row(y) + c.width());
    return out;
}

void projection() {
    Camera c(W, H);
    CHECK(near(c.project({0, 0, 0}), {W / 2.0f, H / 2.0f, 0}));
    CHECK(near(c.project({1, 0, 0}), {float(W), H / 2.0f, 0}, 1e-2f));
    CHECK(c.project({0, 1, 0}).y < H / 2.0f);                        // y up in world, down on screen
    CHECK(c.project({0, 0, 1}).z < c.project({0, 0, -1}).z);         // +z starts nearer

    for (float yaw : {-3.0f, -1.0f, 0.0f, 0.6f, 2.5f})
        for (float pitch : {-1.5f, -0.4f, 0.0f, 0.9f, 1.5f}) {
            c.setAngles(yaw, pitch);
            c.setTarget({0.2f, 0.1f, -0.4f});
            CHECK(near(dot(c.right(), c.up()), 0));
            CHECK(near(cross(c.right(), c.up()), c.eye()));
            // A projected point lies on the ray through its pixel, at its depth.
            Vec3 p{0.3f, -0.7f, 0.5f};
            Vec3 s = c.project(p);
            Ray r = c.ray({s.x, s.y});
            CHECK(near(r.origin + r.dir * s.z, p));
        }

    // The point under the fingers stays there.
    Vec2 px{300, 1200};
    Vec3 before = c.ray(px).origin;
    c.zoomAt(1.7f, px);
    CHECK(near(c.ray(px).origin, before));
    c.pan({50, -30});
    CHECK(near(c.ray(px + Vec2{50, -30}).origin, before));
    c.zoomAt(1e9f, px);
    CHECK(std::isfinite(c.scale()) && std::isfinite(c.target().x));

    // Turns all the way round, over the poles as well, without a jump.
    c.reset();
    Vec3 up = c.up();
    for (int i = 0; i < 360; ++i) {
        c.setAngles(c.yaw(), c.pitch() + radians(1));
        CHECK(near(c.up(), up, 0.03f));
        up = c.up();
    }
    CHECK(near(up, {0, 1, 0}, 1e-3f));
}

void rayHits() {
    // The plane x = 0.5 as a guide, seen from 45 degrees to its side.
    ExtrudedGuide g = makeGuide({{0.5f, -1}, {0.5f, 1}});
    Vec3 dir = normalize({1, 0, -1});
    auto hit = g.intersect({Vec3{0, 0.2f, 0} - dir * 5, dir});
    CHECK(hit.has_value());
    if (hit) {
        CHECK(near(hit->position, {0.5f, 0.2f, -0.5f}));
        CHECK(near(hit->normal, {-1, 0, 0}));  // faces the viewer
    }
    CHECK(!g.intersect({{0, 1.5f, 0}, dir}));       // above the profile
    CHECK(!g.intersect({{-1, 0.2f, 0}, dir}));      // beyond the back edge
    CHECK(!g.intersect({{0.5f, 0, 0}, {0, 0, -1}}));  // edge-on

    // Two sheets: the nearer one wins from either side, whatever the segment order.
    ExtrudedGuide two = makeGuide({{-0.5f, -1}, {-0.5f, 1}, {0.5f, 1}, {0.5f, -1}}, 10);
    auto fromLeft = two.intersect({{-3, 0, 0}, {1, 0, 0}});
    auto fromRight = two.intersect({{3, 0, 0}, {-1, 0, 0}});
    CHECK(fromLeft && near(fromLeft->position.x, -0.5f));
    CHECK(fromRight && near(fromRight->position.x, 0.5f));
    // Starting between them (negative distances allowed), still the nearer one.
    auto between = two.intersect({{0, 0, 0}, {1, 0, 0}});
    CHECK(between && near(between->position.x, -0.5f));

    // No leaks at the joints of a finely divided curve.
    std::vector<Vec2> arc;
    for (int i = 0; i <= 200; ++i) {
        float a = kPi * i / 200;
        arc.push_back({std::cos(a), std::sin(a)});
    }
    ExtrudedGuide curve = makeGuide(arc);
    for (Vec2 p : arc)
        if (p.y > 0.01f) CHECK(curve.intersect({{p.x, 3, 0}, {0, -1, 0}}).has_value());
}

void polylines() {
    std::vector<Vec2> pts{{0, 0}, {1, 0.01f}, {2, -0.01f}, {3, 0}, {3, 3}};
    auto s = simplifyPolyline(pts, 0.1f);
    CHECK(s.size() == 3 && s[1].x == 3 && s[1].y == 0);
    // A closed line survives, although its end points coincide.
    CHECK(simplifyPolyline({{0, 0}, {1, 0}, {1, 1}, {0, 0}}, 0.1f).size() == 4);

    Vec2 d = dominantDirection({{0, 0}, {1, 1}, {0, 0}});  // there and back
    CHECK(near(std::abs(d.x + d.y), std::sqrt(2.0f)));
}

void guideIsEdgeOnThenRevealed() {
    // From any view and for any line direction, the camera ends 35 degrees off the
    // guide. Seen that way, the angle between view direction and guide is 35.
    for (float yaw : {0.0f, 2.0f})
        for (float pitch : {-1.55f, -0.5f, 0.0f, 0.7f, 1.55f, 2.6f})
            for (int deg = 0; deg < 180; deg += 15) {
                Session s(W, H);
                float k = kPi / W;
                s.orbit({-yaw / k, pitch / k});
                s.pan({120, -80});
                s.newGuide();
                Vec2 c{W / 2.0f, H / 2.0f};
                Vec2 d = Vec2{std::cos(radians(deg)), std::sin(radians(deg))} * 300;
                drag(s, {c - d, c, c + d});
                CHECK(s.document().guide().has_value());
                const ExtrudedGuide& g = *s.document().guide();
                CHECK(!g.intersect(s.camera().ray(c)));
                CHECK(s.animating());
                settle(s);
                CHECK(!s.animating());
                Vec2 seg = g.profile.back() - g.profile.front();
                Vec3 n = normalize(g.u * -seg.y + g.v * seg.x);
                float seen = std::asin(std::abs(dot(n, s.camera().eye())));
                CHECK(near(seen, radians(35), radians(0.2f)));
                auto hit = g.intersect(s.camera().ray(c));
                CHECK(hit && near(hit->position, s.camera().target(), 1e-2f));
            }
}

void strokeSplitting() {
    Camera c(W, H);
    c.setAngles(radians(35), 0);
    StrokeBuilder b;
    auto px = [&](Vec3 p) {
        Vec3 s = c.project(p);
        return Vec2{s.x, s.y};
    };
    auto isOneSmoothPiece = [&](const Stroke& s) {
        for (size_t i = 1; i < s.points.size(); ++i)
            if (length(s.points[i].position - s.points[i - 1].position) > 0.1f) return false;
        return s.points.size() > 1;
    };

    // Wholly on the guide, in one fast move: one piece, on the surface.
    ExtrudedGuide wall = makeGuide({{0, -0.5f}, {0, 0.5f}});
    b.begin(c, &wall, px({0, -0.4f, 0.5f}), 0.0f);
    b.move(c, &wall, px({0, 0.4f, -0.5f}), 1.0f);
    auto out = b.finish();
    CHECK(out.size() == 1);
    if (out.size() == 1) {
        CHECK(isOneSmoothPiece(out[0]));
        for (const auto& p : out[0].points) CHECK(near(p.position.x, 0));
        CHECK(near(out[0].points.back().position, {0, 0.4f, -0.5f}, 1e-3f));
        CHECK(out[0].points.front().pressure == 0 && near(out[0].points.back().pressure, 1));
    }

    // Off the guide and back: guide, flat sheet, guide, with no line across.
    ExtrudedGuide notch = makeGuide({{0, -1}, {0, -0.3f}, {5, -0.3f}, {5, 0.3f}, {0, 0.3f}, {0, 1}}, 0.5f);
    Vec3 aside{0, 0, 0.3f};  // where the guide is not on the sheet
    b.begin(c, &notch, px(Vec3{0, -0.9f, 0} + aside), 0.5f);
    b.move(c, &notch, px(Vec3{0, 0.9f, 0} + aside), 0.5f);
    out = b.finish();
    CHECK(out.size() == 3);
    if (out.size() == 3) {
        CHECK(near(out[0].points[0].position, Vec3{0, -0.9f, 0} + aside, 1e-3f));
        CHECK(near(dot(out[1].points[0].position, c.eye()), 0));
    }
    for (const auto& s : out) CHECK(isOneSmoothPiece(s));

    // Begun beside the guide, a stroke stays on the flat sheet even across it. The
    // sheet goes through the target.
    c.setTarget({0.1f, 0, 0.2f});
    for (const ExtrudedGuide* g : {static_cast<const ExtrudedGuide*>(&wall),
                                   static_cast<const ExtrudedGuide*>(nullptr)}) {
        b.begin(c, g, {60, 900}, 0.5f);
        b.move(c, g, {1300, 900}, 0.5f);
        out = b.finish();
        CHECK(out.size() == 1);
        for (const auto& p : out[0].points) CHECK(near(dot(p.position - c.target(), c.eye()), 0));
    }
    c.setTarget({});

    // Crossing from a near sheet to a far one behind it: split at the depth jump.
    ExtrudedGuide steps = makeGuide({{1, 0}, {1, 1}, {-1, 1}, {-1, -1}}, 10);  // the camera is on the +x side
    b.begin(c, &steps, px({1, 0.5f, 0}), 0.5f);
    b.move(c, &steps, px({1, -0.5f, 0}), 0.5f);
    out = b.finish();
    CHECK(out.size() == 2);
    if (out.size() == 2) {
        CHECK(near(out[0].points.back().position.x, 1));
        CHECK(near(out[1].points.front().position.x, -1));
        for (const auto& s : out) CHECK(isOneSmoothPiece(s));
    }

    // A tap leaves a dot, on the guide or off it.
    b.begin(c, &wall, px({0, 0, 0}), 0.5f);
    out = b.finish();
    CHECK(out.size() == 1 && out[0].points.size() == 1);
    b.begin(c, &wall, {0, 0}, 0.5f);
    CHECK(b.finish().size() == 1);
}

void undoRedo() {
    Session s(W, H);
    s.undo();
    s.redo();
    drag(s, {{600, 900}, {800, 900}});  // plain ink, and the view stays
    CHECK(s.document().strokes().size() == 1 && !s.document().guide() && !s.animating());
    s.undo();
    s.newGuide();
    drag(s, {{700, 900}, {705, 900}});  // too short for a guide
    CHECK(!s.document().guide());

    drag(s, {{702, 600}, {702, 1200}});
    CHECK(s.mode() == Session::Mode::Draw);
    drag(s, {{702, 800}, {702, 900}});  // ignored: still turning
    CHECK(s.document().strokes().empty());
    settle(s);
    drag(s, {{702, 800}, {702, 900}});
    drag(s, {{650, 800}, {750, 900}});
    CHECK(s.document().strokes().size() == 2);
    Vec3 second = s.document().strokes()[1].points[0].position;

    s.undo();
    CHECK(s.document().strokes().size() == 1);
    s.undo();
    s.undo();
    CHECK(s.document().strokes().empty() && !s.document().guide());
    s.redo();
    s.redo();
    s.redo();
    s.redo();
    CHECK(s.document().strokes().size() == 2 && s.mode() == Session::Mode::Draw);
    CHECK(near(s.document().strokes()[1].points[0].position, second));

    s.undo();
    drag(s, {{650, 850}, {750, 850}});  // a new edit drops the redo history
    s.redo();
    CHECK(s.document().strokes().size() == 2);

    // Replacing the guide keeps the strokes; undo brings the old guide back.
    Vec3 axis = s.document().guide()->axis;
    s.newGuide();
    drag(s, {{400, 900}, {1000, 900}});
    settle(s);
    CHECK(!near(s.document().guide()->axis, axis));
    CHECK(s.document().strokes().size() == 2);
    s.undo();
    CHECK(near(s.document().guide()->axis, axis));

    // A piecewise stroke undoes as one.
    Document d;
    d.addStrokes(std::vector<Stroke>(3));
    d.undo();
    CHECK(d.strokes().empty());
}

void canvasLines() {
    auto countBlack = [](const Canvas& c) {
        auto p = pixels(c);
        return std::count(p.begin(), p.end(), uint8_t{0});
    };
    // The dirty rectangle is exactly the bounding box of the black pixels.
    for (auto [a, b] : std::vector<std::pair<Vec2, Vec2>>{{{20, 30}, {60, 33}},
                                                          {{20, 30}, {22, 80}},
                                                          {{50, 50}, {50, 50}},
                                                          {{-40, 10}, {30, 50}},
                                                          {{10, 10}, {1e7f, 1e7f}}}) {
        Canvas c(100, 100);
        c.takeDirty();
        c.line(a, 1, b, 3);
        Rect r = c.takeDirty();
        Rect box{100, 100, 0, 0};
        for (int y = 0; y < 100; ++y)
            for (int x = 0; x < 100; ++x)
                if (!c.row(y)[x])
                    box = {std::min(box.x0, x), std::min(box.y0, y), std::max(box.x1, x + 1),
                           std::max(box.y1, y + 1)};
        CHECK(!r.empty());
        CHECK(r.x0 == box.x0 && r.y0 == box.y0 && r.x1 == box.x1 && r.y1 == box.y1);
        CHECK(c.takeDirty().empty());
    }

    // The thinnest line has no gaps at any slope.
    for (int deg = 0; deg < 180; deg += 7) {
        Canvas c(100, 100);
        Vec2 d{std::cos(radians(deg)), std::sin(radians(deg))};
        Vec2 a = Vec2{50.3f, 49.6f} - d * 40, b = Vec2{50.3f, 49.6f} + d * 40;
        c.line(a, 0, b, 0);
        bool wide = std::abs(d.x) > std::abs(d.y);
        int lo = int(std::ceil(wide ? std::min(a.x, b.x) : std::min(a.y, b.y)));
        int hi = int(std::floor(wide ? std::max(a.x, b.x) : std::max(a.y, b.y)));
        for (int i = lo; i <= hi; ++i) {
            bool any = false;
            for (int j = 0; j < 100; ++j) any |= !(wide ? c.row(j)[i] : c.row(i)[j]);
            CHECK(any);
        }
    }

    Canvas c(100, 100);
    c.takeDirty();
    c.line({-50, -50}, 2, {-10, 200}, 2);
    c.square({1e20f, 5}, 2);
    c.square({-5, 5}, 2);
    CHECK(countBlack(c) == 0 && c.takeDirty().empty());
}

void incrementalDrawingMatchesFull() {
    Session s(W, H);
    Canvas canvas(W, H);
    SceneRenderer renderer;
    auto matchesFull = [&] {
        renderer.update(s, canvas);
        Canvas fresh(W, H);
        SceneRenderer().update(s, fresh);
        return pixels(canvas) == pixels(fresh);
    };

    s.newGuide();
    s.penDown({702, 600}, 0.5f);
    for (int y = 620; y <= 1200; y += 20) {
        s.penMove({702 + 100 * std::sin(y * 0.01f), float(y)}, 0.5f);
        renderer.update(s, canvas);
    }
    CHECK(matchesFull());
    s.penUp();
    CHECK(matchesFull());
    settle(s);
    CHECK(matchesFull());

    canvas.takeDirty();
    s.penDown({650, 800}, 0.2f);
    renderer.update(s, canvas);
    canvas.takeDirty();
    s.penMove({670, 810}, 0.8f);
    renderer.update(s, canvas);
    Rect r = canvas.takeDirty();
    CHECK(!r.empty() && r.width() < 40 && r.height() < 40);
    // Several strokes, and off the guide and back, between two updates.
    s.penMove({700, 900}, 0.9f);
    s.penUp();
    drag(s, {{600, 850}, {40, 850}, {600, 870}});
    drag(s, {{700, 950}});
    s.penDown({690, 700}, 0.4f);
    s.penMove({720, 760}, 0.4f);
    CHECK(s.document().strokes().size() >= 3);
    CHECK(matchesFull());
    s.penUp();
    CHECK(matchesFull());
    s.undo();
    CHECK(matchesFull());
    s.orbit({100, 50});
    CHECK(matchesFull());
    renderer.update(s, canvas, true);
    CHECK(matchesFull());  // nothing of the draft is left
}

void gestures() {
    Session s(W, H);
    TouchGesture g(s);
    int64_t t = 0;
    auto touch = [&](int id, float x, float y, bool allowed = true) { g.touch(id, {x, y}, t += 10000, allowed); };
    auto lift = [&](int id) { return g.release(id, t += 10000); };

    // One finger turns; the picture follows it.
    touch(1, 500, 500);
    touch(1, 505, 500);
    CHECK(s.camera().yaw() == 0 && !g.moving(t));  // not yet
    for (int x = 520; x <= 700; x += 10) touch(1, float(x), 500);
    CHECK(s.camera().yaw() < 0 && near(s.camera().pitch(), 0) && g.moving(t));
    CHECK(!g.moving(t + 1000000));  // resting
    CHECK(!lift(1) && !g.moving(t));

    // Two fingers move without zooming or turning. A repeated press is a resting finger.
    s.resetView();
    float scale = s.camera().scale();
    Vec3 origin{0, 0, 0};
    touch(1, 400, 500);
    touch(2, 700, 500);
    for (int i = 0; i <= 20; ++i) {
        touch(1, 400 + i * 10.0f, 500);
        touch(2, 700 + i * 10.0f, 500);
        touch(2, 700 + i * 10.0f, 500);
    }
    CHECK(s.camera().scale() == scale && s.camera().yaw() == 0);
    CHECK(near(s.camera().project(origin).x, W / 2.0f + 195, 12));
    lift(2);
    touch(1, 900, 900);  // the finger left behind does nothing
    CHECK(s.camera().yaw() == 0);
    lift(1);

    // Pinching out zooms in, about the middle of the fingers.
    s.resetView();
    touch(1, 650, 900);
    touch(2, 750, 900);
    for (int i = 0; i <= 20; ++i) {
        touch(1, 650 - i * 5.0f, 900);
        touch(2, 750 + i * 5.0f, 900);
    }
    CHECK(s.camera().scale() > scale * 2 && s.camera().scale() < scale * 3.2f);
    CHECK(near(s.camera().project(origin).x, W / 2.0f, 30));
    lift(1), lift(2);

    // Taps.
    touch(1, 100, 200);
    auto tap = lift(1);
    CHECK(tap && tap->x == 100 && tap->y == 200);
    drag(s, {{600, 900}, {800, 900}});
    touch(1, 500, 500);
    touch(2, 700, 500);
    CHECK(!lift(1) && !lift(2) && s.document().strokes().empty());

    // Not while the pen is near, not even once it has gone, until the hand lifts.
    s.resetView();
    touch(1, 500, 500, false);
    for (int x = 520; x <= 700; x += 10) touch(1, float(x), 500);
    CHECK(s.camera().yaw() == 0 && !lift(1));

    // A lost release does not turn the next finger into a second one.
    touch(1, 500, 500);
    t += 5000000;
    for (int x = 500; x <= 700; x += 10) touch(2, float(x), 500);
    CHECK(s.camera().yaw() < 0);
}

// Draws a circle of radius 250 px, then works on it from the side.
void joiningInk() {
    constexpr float R = 250;
    for (float cx : {702.0f, 480.0f, 930.0f})
        for (float cy : {936.0f, 700.0f})
            for (float turn : {90.0f, -90.0f, 84.0f, 97.0f}) {
                Session s(W, H);
                float unit = s.camera().scale();
                std::vector<Vec2> circle;
                for (int i = 0; i <= 90; ++i)  // begun at an arbitrary place
                    circle.push_back({cx + R * std::cos(1 + i * kPi / 45), cy + R * std::sin(1 + i * kPi / 45)});
                drag(s, circle);
                auto world = [&](float x, float y) { return Vec3{(x - W / 2.0f) / unit, (H / 2.0f - y) / unit, 0}; };
                auto screen = [&](Vec3 p) {
                    Vec3 q = s.camera().project(p);
                    return Vec2{q.x, q.y};
                };
                Vec3 top = world(cx, cy - R), bottom = world(cx, cy + R);
                s.orbit({-turn / 180 * W, 0});

                // Out from the top and the bottom, begun a little inaccurately.
                for (Vec3 from : {top, bottom})
                    for (Vec2 slip : {Vec2{0, 0}, Vec2{6, -9}, Vec2{-5, 12}}) {
                        Vec2 a = screen(from) + slip;
                        drag(s, {a, a + Vec2{150, 0}, a + Vec2{300, 0}});
                        const Stroke& line = s.document().strokes().back();
                        CHECK(near(line.points.front().position, from, 40 / unit));
                        CHECK(near(line.points.back().position,
                                   from + (s.camera().right() * (300 / unit)), 60 / unit));  // follows the axis
                        s.undo();
                        // The other way round: the line ends on the circle.
                        drag(s, {a + Vec2{300, 0}, a + Vec2{150, 0}, a});
                        CHECK(near(s.document().strokes().back().points.back().position, from, 40 / unit));
                        s.undo();
                    }

                // A line between two points at different depths joins both.
                Vec2 a = screen(top);
                drag(s, {a, a + Vec2{150, 0}, a + Vec2{300, 0}});
                Vec3 far = s.document().strokes().back().points.back().position;
                s.orbit({turn / 180 * W + 200, 90});
                drag(s, {screen(bottom), (screen(bottom) + screen(far)) * 0.5f, screen(far)});
                const Stroke& joint = s.document().strokes().back();
                CHECK(near(joint.points.front().position, bottom, 60 / unit));
                CHECK(near(joint.points.back().position, far, 20 / unit));
            }

    // Depth is all that changes, so what is on the screen stays right, except that the
    // depth cue is brought up to date only by the next full drawing.
    Session s(W, H);
    s.setLook({false, false, true, false});
    drag(s, {{300, 500}, {500, 500}});
    s.orbit({500, 200});
    Canvas canvas(W, H), fresh(W, H);
    SceneRenderer renderer;
    Vec3 end = s.camera().project(s.document().strokes()[0].points.back().position);
    s.penDown({end.x + 300, end.y + 200}, 0.5f);
    s.penMove({end.x, end.y}, 0.5f);
    renderer.update(s, canvas);
    s.penUp();
    renderer.update(s, canvas);
    SceneRenderer().update(s, fresh);
    auto a = pixels(canvas), b = pixels(fresh);
    size_t different = 0;
    for (size_t i = 0; i < a.size(); ++i) different += a[i] != b[i];
    CHECK(different < 20);  // rounding along the edges

    // Letting go near a side view squares it up; elsewhere the view stays.
    auto turnBy = [](float degrees) {
        Session t(W, H);
        t.orbit({-degrees / 180 * W, 0});
        t.snapView();
        return t.camera().yaw() * 180 / kPi;
    };
    CHECK(near(turnBy(84), 90, 0.01f) && near(turnBy(-97), -90, 0.01f) && near(turnBy(4), 0, 0.01f));
    CHECK(near(turnBy(45), 45, 0.01f) && near(turnBy(78), 78, 0.01f));
}

// The corners of the last stroke, as snapping places them.
std::vector<Vec3> cornersOf(const Session& s) { return snapPoints(s.document().strokes().back()); }
bool hasCorner(const std::vector<Vec3>& corners, Vec3 p) {
    return std::any_of(corners.begin(), corners.end(), [&](Vec3 c) { return length(c - p) < 2e-3f; });
}
// Moves along a path the way a hand does: many samples, a little off.
void draw(Session& s, const std::vector<Vec2>& path, float shake = 5) {
    s.penDown(path[0], 0.5f);
    float along = 0;
    for (size_t i = 1; i < path.size(); ++i) {
        Vec2 d = path[i] - path[i - 1];
        int steps = static_cast<int>(length(d) / 8) + 1;
        for (int k = 1; k <= steps; ++k, along += 0.21f)
            s.penMove(path[i - 1] + d * (static_cast<float>(k) / steps) + Vec2{std::sin(along), std::cos(along * 0.8f)} * shake, 0.5f);
    }
    s.penUp();
}
Vec2 screenOf(const Session& s, Vec3 p) {
    Vec3 q = s.camera().project(p);
    return {q.x, q.y};
}

// A room: a wall, then the ones beside it, the floor and the far wall, each drawn from
// its own side and a little inaccurately.
void room() {
    Session s(W, H);
    draw(s, {{310, 505}, {1090, 498}, {1100, 1100}, {303, 1096}, {300, 512}});
    auto wall = cornersOf(s);
    CHECK(wall.size() == 4);
    if (wall.size() != 4) return;
    Vec3 low = wall[0], high = wall[0];
    for (Vec3 p : wall) {
        CHECK(near(p.z, 0));
        low = {std::min(low.x, p.x), std::min(low.y, p.y), 0};
        high = {std::max(high.x, p.x), std::max(high.y, p.y), 0};
    }
    // Exactly upright and level.
    for (Vec3 p : wall) CHECK((near(p.x, low.x) || near(p.x, high.x)) && (near(p.y, low.y) || near(p.y, high.y)));

    // From the right, the wall is a line. A square drawn beside it, begun away from it,
    // shares its edge, and does so exactly.
    s.turn(1, 0);
    settle(s);
    Vec2 top = screenOf(s, high), bottom = screenOf(s, {high.x, low.y, 0});
    CHECK(near(top.x, bottom.x, 0.1f));
    draw(s, {top + Vec2{-600, 15}, top + Vec2{12, -14}, bottom + Vec2{-10, 13}, bottom + Vec2{-610, -8}, top + Vec2{-598, 12}});
    auto side = cornersOf(s);
    CHECK(side.size() == 4 && hasCorner(side, high) && hasCorner(side, {high.x, low.y, 0}));
    for (Vec3 p : side) CHECK(near(p.x, high.x) && (near(p.y, low.y) || near(p.y, high.y)));
    float depth = 0;
    for (Vec3 p : side)
        if (std::abs(p.z) > std::abs(depth)) depth = p.z;
    CHECK(near(std::abs(depth), 600 / 702.0f, 0.03f));

    // From above, the floor plan: the walls are lines at right angles, and the figure takes
    // its size from them.
    s.turn(0, 1);
    settle(s);
    CHECK(near(s.camera().pitch(), kPi / 2, 1e-3f));
    Vec2 a = screenOf(s, {low.x, 0, 0}), b = screenOf(s, {high.x, 0, 0});
    Vec2 c = screenOf(s, {high.x, 0, depth}), d = screenOf(s, {low.x, 0, depth});
    draw(s, {a + Vec2{9, 6}, b + Vec2{-8, 9}, c + Vec2{10, 10}, d + Vec2{12, -9}, a + Vec2{6, 9}});
    auto roof = cornersOf(s);
    CHECK(roof.size() == 4);
    for (Vec3 p : {high, Vec3{low.x, high.y, 0}, Vec3{high.x, high.y, depth}}) CHECK(hasCorner(roof, p));

    // Obliquely, single lines follow the directions of the room, and close the far side.
    s.lookFrom({1, 0.8f, depth > 0 ? 1.0f : -1.0f});
    settle(s);
    Vec3 from{low.x, high.y, depth}, to{low.x, low.y, depth};
    draw(s, {screenOf(s, from) + Vec2{7, 5}, screenOf(s, to) + Vec2{4, -12}}, 2);
    auto post = cornersOf(s);
    CHECK(post.size() == 2 && hasCorner(post, from));
    if (post.size() == 2) CHECK(near(post[0].x, post[1].x) && near(post[0].z, post[1].z) && std::abs(post[0].y - post[1].y) > 0.5f);
    to = from.y == post[0].y ? post[1] : post[0];
    draw(s, {screenOf(s, to), screenOf(s, {high.x, low.y, depth}) + Vec2{-9, 9}}, 2);
    auto foot = cornersOf(s);
    CHECK(foot.size() == 2 && hasCorner(foot, to) && hasCorner(foot, {high.x, low.y, depth}));

    // A window, drawn inside the first wall in an oblique view, lies in that wall.
    size_t count = s.document().strokes().size();
    s.lookFrom({0.6f, 0.4f, depth > 0 ? -1.0f : 1.0f});
    settle(s);
    float w = high.x - low.x, h = high.y - low.y;
    auto inWall = [&](float x, float y) { return screenOf(s, {low.x + w * x, low.y + h * y, 0}); };
    draw(s, {inWall(.3f, .3f), inWall(.6f, .3f), inWall(.6f, .7f), inWall(.3f, .7f), inWall(.3f, .3f)}, 2);
    CHECK(s.document().strokes().size() == count + 1);
    auto window = cornersOf(s);
    CHECK(window.size() == 4);
    for (Vec3 p : window) CHECK(near(p.z, 0));

    // Without snapping, or for a line that is no figure, ink stays as drawn.
    Session free(W, H);
    std::vector<Vec2> wave;
    for (int x = 300; x <= 900; x += 5) wave.push_back({float(x), 700 + 90 * std::sin(x * 0.02f)});
    draw(free, wave, 0);
    CHECK(near(screenOf(free, free.document().strokes()[0].points[40].position).y,
               700 + 90 * std::sin(0.02f * screenOf(free, free.document().strokes()[0].points[40].position).x), 2));
    std::vector<Vec2> arc;
    for (int i = 0; i <= 40; ++i) arc.push_back({700 + 300 * std::cos(i * 0.05f), 700 + 300 * std::sin(i * 0.05f)});
    CHECK(!recogniseLine(arc) && !recogniseLine(wave) && !recogniseLine({{10, 10}, {40, 12}}));
    free.toggleSnap();
    draw(free, {{300, 900}, {900, 930}}, 0);
    CHECK(near(screenOf(free, free.document().strokes().back().points.back().position).y, 930, 1));
}

void turning() {
    Session s(W, H);
    auto go = [&](int x, int y) {
        s.turn(x, y);
        settle(s);
        return s.camera().eye();
    };
    CHECK(near(go(1, 0), {1, 0, 0}) && near(go(1, 0), {0, 0, -1}) && near(go(-1, 0), {1, 0, 0}));
    CHECK(near(go(0, 1), {0, 1, 0}) && near(go(0, -1), {1, 0, 0}) && near(go(0, -1), {0, -1, 0}));
    CHECK(near(go(0, 1), {1, 0, 0}) && near(go(-1, 0), {0, 0, 1}) && near(s.camera().up(), {0, 1, 0}));
    // From above, right leads to the right side, upright.
    go(0, 1);
    CHECK(near(go(1, 0), {1, 0, 0}) && near(s.camera().up(), {0, 1, 0}));

    // A turn that would take the sketch off the screen brings it back.
    Session big(W, H);
    draw(big, {{100, 60}, {1300, 60}, {1300, 1700}, {100, 1700}, {100, 60}}, 0);
    big.zoomAt(1.4f, {W / 2.0f, 0});
    for (int i = 0; i < 4; ++i) {
        big.turn(i % 2, 1 - i % 2);
        settle(big);
        for (const auto& p : big.document().strokes()[0].points) {
            Vec2 at = screenOf(big, p.position);
            CHECK(at.x >= 0 && at.y >= 0 && at.x <= W && at.y <= H);
        }
    }

    ViewCube cube({1000, 1000, 1250, 1250});
    s.resetView();
    Vec2 middle{1125, 1125};
    auto eye = [&](Vec2 off) { return cube.press(s.camera(), middle + off).eye.value_or(Vec3{}); };
    CHECK(near(eye({0, 0}), {0, 0, 1}) && near(eye({40, 0}), {1, 0, 1}) && near(eye({40, -40}), {1, 1, 1}));
    CHECK(near(eye({60, -60}), {1, 1, 1}) && near(eye({0, 62}), {0, -1, 1}));  // just beside it
    CHECK(cube.press(s.camera(), middle + Vec2{110, 5}).x == 1 && cube.press(s.camera(), middle + Vec2{5, -110}).y == 1);
    CHECK(cube.press(s.camera(), middle + Vec2{-110, 5}).x == -1 && cube.press(s.camera(), middle + Vec2{5, 110}).y == -1);
    s.lookFrom({1, 1, 1});
    settle(s);
    CHECK(near(s.camera().eye(), normalize(Vec3{1, 1, 1})) && near(eye({0, -30}), {0, 1, 0}));
}

std::vector<Vec2> ring(Vec2 c, float rx, float ry, float start = 1, float wobble = 0) {
    std::vector<Vec2> out;
    for (int i = 0; i <= 90; ++i) {
        float a = start + i * kPi / 45, k = 1 + wobble * std::sin(5 * a);
        out.push_back({c.x + rx * k * std::cos(a), c.y + ry * k * std::sin(a)});
    }
    return out;
}
std::vector<Vec2> box(float x0, float y0, float x1, float y1) {
    return {{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}, {x0, y0}};
}
void quarter(Session& s) {
    s.turn(1, 0);
    settle(s);
}
Vec2 onScreen(const Session& s, Vec3 p) {
    Vec3 q = s.camera().project(p);
    return {q.x, q.y};
}

void corrections() {
    // A wavy line, close to level.
    std::vector<Vec2> line;
    for (int x = 200; x <= 900; x += 5) line.push_back({float(x), 500 + 9 * std::sin(x * 0.02f)});
    auto out = correctLine(line);
    CHECK(out && out->points.size() == 2 && out->points.front().x == 200 && out->points.back().x == 900);

    out = correctLine(ring({500, 600}, 210, 200, 1, 0.02f));
    CHECK(out && out->points.size() > 20);
    if (out)
        for (Vec2 p : out->points) CHECK(near(length(p - Vec2{500, 600}), 205, 6));

    out = correctLine(ring({500, 600}, 300, 150));
    CHECK(out && out->points.size() > 20);
    if (out)
        for (Vec2 p : out->points) CHECK(near(std::hypot((p.x - 500) / 300, (p.y - 600) / 150), 1, 0.05f));

    // A crooked rectangle, begun in the middle of a side.
    out = correctLine({{500, 200}, {805, 208}, {795, 600}, {204, 607}, {196, 204}, {490, 197}});
    CHECK(out && out->points.size() == 5);
    if (out && out->points.size() == 5)
        for (int i = 0; i < 4; ++i) {
            Vec2 d = out->points[i + 1] - out->points[i];
            CHECK(std::min(std::abs(d.x), std::abs(d.y)) < 0.1f && length(d) > 350);
        }
    out = correctLine({{500, 200}, {800, 700}, {200, 700}, {498, 203}});
    CHECK(out && out->points.size() == 4);  // a triangle

    CHECK(!correctLine({{0, 0}, {5, 5}}));
    CHECK(!correctLine({{0, 0}, {300, 300}, {600, 0}, {900, 300}}));  // a zigzag

    // While drawing. What the pen does afterwards does not matter.
    Session s(W, H);
    s.penDown(line[0], 0.5f);
    for (Vec2 p : line) s.penMove(p, 0.5f);
    CHECK(s.correct() && !s.correct());
    s.penMove({950, 700}, 0.5f);
    s.penUp();
    CHECK(s.document().strokes().size() == 1);
    for (const auto& p : s.document().strokes()[0].points)
        CHECK(near(onScreen(s, p.position).y, line.front().y + (line.back().y - line.front().y) *
                                                                (onScreen(s, p.position).x - 200) / 700, 0.1f));
}

void erasing() {
    Session s(W, H);
    drag(s, {{200, 500}, {1000, 500}});
    drag(s, {{200, 900}, {1000, 900}});
    s.setMode(Session::Mode::Erase);
    drag(s, {{600, 400}, {600, 600}});
    const auto& strokes = s.document().strokes();
    CHECK(strokes.size() == 3);  // cut in two, and the other line whole
    if (strokes.size() != 3) return;
    CHECK(near(onScreen(s, strokes[0].points.back().position).x, 600 - kEraserRadiusPx, 4));
    CHECK(near(onScreen(s, strokes[1].points.front().position).x, 600 + kEraserRadiusPx, 4));
    CHECK(near(onScreen(s, strokes[2].points.front().position).y, 900));
    s.undo();
    CHECK(strokes.size() == 2 && near(onScreen(s, strokes[1].points[0].position).y, 900));
    s.redo();
    CHECK(strokes.size() == 3);
    uint64_t changes = s.document().changes();
    drag(s, {{600, 1200}, {700, 1200}});  // nothing there
    CHECK(s.document().changes() == changes);
    drag(s, {{180, 500}, {1020, 500}});  // all of it
    CHECK(strokes.size() == 1);

    // Zoomed in, points are far apart.
    s.setMode(Session::Mode::Draw);
    s.zoomAt(8, {600, 900});
    s.penDown({600, 800}, 0.5f, true);  // the pen's other end
    s.penMove({600, 1000}, 0.5f);
    s.penUp();
    CHECK(s.mode() == Session::Mode::Draw && strokes.size() == 2);
    if (strokes.size() == 2) CHECK(near(onScreen(s, strokes[0].points.back().position).x, 600 - kEraserRadiusPx, 4));
}

// A cylinder, the way the hint says: circle, turn, pull.
void solids() {
    for (float cx : {702.0f, 450.0f}) {
        Session s(W, H);
        float unit = s.camera().scale();
        drag(s, ring({cx, 800}, 200, 200));
        s.setMode(Session::Mode::Extrude);
        drag(s, {{cx, 800}, {cx + 200, 800}});
        CHECK(s.document().shapes().empty() && *s.note());  // face-on
        quarter(s);
        CHECK(near(s.camera().yaw(), kPi / 2) && near(s.camera().pitch(), 0));
        Vec2 top = onScreen(s, {(cx - W / 2.0f) / unit, (H / 2.0f - 600) / unit, 0});
        drag(s, {top, top + Vec2{100, 5}, top + Vec2{-300, 5}});
        CHECK(!*s.note() && s.document().shapes().size() == 1 && s.document().strokes().size() == 2);
        if (s.document().shapes().empty()) return;
        const Shape& shape = s.document().shapes()[0];
        CHECK(shape.closed && near(length(shape.extrusion), 300 / unit, 2 / unit));
        for (size_t i = 0; i < shape.outline.size(); ++i) CHECK(!shape.corner(i));
        // The far circle is ink of the same form.
        for (const auto& p : s.document().strokes()[1].points)
            CHECK(near(std::hypot(p.position.x - (cx - W / 2.0f) / unit, p.position.y - (H / 2.0f - 800) / unit),
                       200 / unit, 3 / unit));

        // Ink on the side of it follows the round.
        s.setMode(Session::Mode::Draw);
        Vec2 middle{top.x - 150, 800};
        drag(s, {{middle.x, middle.y - 150}, {middle.x, middle.y + 150}});
        CHECK(s.document().strokes().size() == 3);
        for (const auto& p : s.document().strokes().back().points)
            CHECK(near(std::hypot(p.position.x - (cx - W / 2.0f) / unit, p.position.y - (H / 2.0f - 800) / unit),
                       200 / unit, 4 / unit));
        // From the other side it cannot be seen, or erased, or joined.
        quarter(s);
        quarter(s);
        auto faces = facesOf(s.document().shapes());
        Vec3 mark = s.document().strokes().back().points[20].position;
        CHECK(isHidden(s.camera(), faces, mark));
        s.setMode(Session::Mode::Erase);
        Vec2 at = onScreen(s, mark);
        drag(s, {at - Vec2{0, 30}, at + Vec2{0, 30}});
        CHECK(s.document().strokes().size() == 3 && s.document().shapes().size() == 1);
        drag(s, {at});  // a tap takes the shape away
        CHECK(s.document().shapes().empty() && s.document().strokes().size() == 3);
        s.undo();
        CHECK(s.document().shapes().size() == 1);
    }

    // A box has edges along its corners, and hides what is behind it.
    Session s(W, H);
    drag(s, {{500, 600}, {800, 600}});  // behind, once the box is pulled forward
    drag(s, box(400, 500, 900, 1000));
    quarter(s);
    s.setMode(Session::Mode::Extrude);
    Vec2 side = onScreen(s, {0, 0, 0});
    drag(s, {{side.x, 700}, {side.x - 400, 700}});
    CHECK(s.document().strokes().size() == 7 && s.document().shapes().size() == 1);
    for (int i = 0; i < 3; ++i) quarter(s);
    CHECK(near(std::remainder(s.camera().yaw(), 2 * kPi), 0));
    if (s.document().shapes().empty()) return;
    bool forward = s.document().shapes()[0].extrusion.z > 0;
    if (!forward) quarter(s), quarter(s);
    CHECK(isHidden(s.camera(), facesOf(s.document().shapes()), {0, (H / 2.0f - 600) / 702, 0}) == forward);
    s.setLook({false, true, false, false});
    Canvas c(W, H);
    SceneRenderer().update(s, c);
    auto black = [&](int x0, int y0, int x1, int y1) {
        int n = 0;
        for (int y = y0; y < y1; ++y) n += static_cast<int>(std::count(c.row(y) + x0, c.row(y) + x1, 0));
        return n;
    };
    CHECK(black(520, 520, 780, 980) == 0);
    CHECK(black(380, 520, 1020, 980) > 500);

    // An open line becomes a wall.
    Session w(W, H);
    drag(w, {{300, 500}, {500, 700}, {900, 700}});
    quarter(w);
    w.setMode(Session::Mode::Extrude);
    Vec2 end = onScreen(w, w.document().strokes()[0].points.back().position);
    drag(w, {end, end + Vec2{250, 0}});
    CHECK(w.document().shapes().size() == 1 && !w.document().shapes()[0].closed);
    CHECK(w.document().strokes().size() == 5);  // the line, its copy, two ends and a corner
}

void filling() {
    Session s(W, H);
    s.setMode(Session::Mode::Fill);
    drag(s, {{600, 600}});
    CHECK(*s.note() && s.document().empty());
    s.setMode(Session::Mode::Draw);
    drag(s, box(300, 300, 900, 900));
    drag(s, box(400, 400, 600, 600));
    s.setMode(Session::Mode::Fill);
    s.setTone(2);
    drag(s, {{800, 800}});
    CHECK(s.document().shapes().size() == 1 && !*s.note());
    s.setTone(4);
    drag(s, {{500, 500}});  // the smaller one, inside the first
    CHECK(s.document().shapes().size() == 2);
    CHECK(s.document().shapes()[1].tone == 4 && area({{0, 0}, {2, 0}, {2, 3}, {0, 3}}) == 6);
    s.setTone(1);
    drag(s, {{500, 500}});  // again: another grey
    CHECK(s.document().shapes().size() == 2 && s.document().shapes()[1].tone == 1);
    s.undo();
    CHECK(s.document().shapes()[1].tone == 4);

    s.setLook({false, true, !s.look().light, false});
    Canvas c(W, H);
    SceneRenderer().update(s, c);
    auto grey = [&](int x0, int y0) {
        int n = 0;
        for (int y = y0; y < y0 + 64; ++y) n += static_cast<int>(std::count(c.row(y) + x0, c.row(y) + x0 + 64, 0));
        return n / 4096.0f;
    };
    CHECK(near(grey(700, 700), kTones[2], 0.02f) && grey(460, 460) == 1 && grey(1000, 1000) == 0);
}

void mirroring() {
    Session s(W, H);
    s.toggleMirror();
    drag(s, {{900, 500}, {1100, 700}});
    CHECK(s.document().strokes().size() == 2);
    if (s.document().strokes().size() != 2) return;
    Vec3 a = s.document().strokes()[0].points.back().position, b = s.document().strokes()[1].points.back().position;
    CHECK(near(a.x, -b.x) && near(a.y, b.y) && near(a.z, b.z) && a.x > 0.1f);
    s.undo();  // both at once
    CHECK(s.document().empty());
}

void brushes() {
    // Every brush leaves ink, incremental drawing equals a fresh one, and pressing harder
    // makes a pencil darker.
    for (int i = 0; i < kBrushes; ++i) {
        Session s(W, H);
        s.setBrush(static_cast<Brush>(i));
        auto ink = [&](float pressure) {
            Canvas c(W, H), fresh(W, H);
            SceneRenderer renderer;
            s.penDown({300, 500}, pressure);
            for (int x = 300; x <= 800; x += 25) {
                s.penMove({float(x), 500}, pressure);
                renderer.update(s, c);
            }
            s.penUp();
            renderer.update(s, c);
            SceneRenderer().update(s, fresh);
            auto p = pixels(c);
            CHECK(p == pixels(fresh));
            s.undo();
            return std::count(p.begin(), p.end(), 0);
        };
        auto light = ink(0.2f), hard = ink(0.9f);
        CHECK(light > 300 && hard >= light);
        bool pressed = i != int(Brush::Fineliner) && i != int(Brush::Marker);
        CHECK(!pressed || hard > light * 3 / 2);
    }

    // With the depth cue, the farther of two equal lines has less ink.
    Session s(W, H);
    drag(s, {{300, 500}, {900, 500}});
    std::vector<Stroke> two = s.document().strokes();
    two.push_back(two[0]);
    for (auto& p : two[1].points) p.position = p.position + Vec3{0, -0.5f, -1.5f};
    s.open(Document(two, std::nullopt), s.camera());
    Canvas c(W, H);
    SceneRenderer().update(s, c);
    auto rows = [&](int y0, int y1) {
        long n = 0;
        for (int y = y0; y < y1; ++y) n += std::count(c.row(y), c.row(y) + W, 0);
        return n;
    };
    CHECK(rows(480, 520) * 2 > 3 * rows(520, 1200) && rows(520, 1200) > 100);
}

struct TemporaryDirectory {
    std::string path = "/tmp/orbiline-test-XXXXXX";
    TemporaryDirectory() { CHECK(mkdtemp(&path[0])); }
    ~TemporaryDirectory() { CHECK(system(("rm -r " + path).c_str()) == 0); }
};

void files() {
    Session s(W, H);
    drag(s, {{600, 900}, {800, 950}}, 0.7f);
    s.setBrush(Brush::Pencil);
    s.setBrushSize(2);
    s.setMode(Session::Mode::Fill);
    s.setTone(3);
    drag(s, {{200, 200}, {400, 200}, {400, 400}, {200, 400}, {200, 200}});
    CHECK(s.document().shapes().size() == 1);
    s.pan({40, 60});
    s.newGuide();
    drag(s, {{600, 900}, {700, 800}, {800, 900}});
    settle(s);
    s.zoomAt(1.5f, {200, 300});
    std::string data = encodeSketch(Sketch::from(s.document(), s.camera()));
    auto loaded = decodeSketch(data);
    CHECK(loaded.has_value());
    if (!loaded) return;
    CHECK(encodeSketch(*loaded) == data);
    // The same picture comes back.
    Session copy(W, H);
    Camera camera = loaded->camera(W, H);
    copy.open(std::move(loaded->document), camera);
    Canvas a(W, H), b(W, H);
    SceneRenderer().update(s, a);
    SceneRenderer().update(copy, b);
    CHECK(pixels(a) == pixels(b));

    // Damage is refused: every truncation, and any change of a length or a number.
    for (size_t n = 0; n < data.size(); n += 1 + n / 50) CHECK(!decodeSketch(data.substr(0, n)));
    CHECK(!decodeSketch(data + "x"));
    std::string newer = data;
    newer[4] = 3;
    CHECK(!decodeSketch(newer));
    for (size_t at = 0; at + 4 <= data.size(); at += 4) {
        std::string bad = data;
        bad.replace(at, 4, "\xff\xff\xff\xff");  // a huge count, and not a number
        CHECK(!decodeSketch(bad));
    }

    // Sketches from the first version, which had only positions, normals and pressure.
    std::string old = "ORBL";
    auto put = [&](auto v) { old.append(reinterpret_cast<const char*>(&v), 4); };
    put(uint32_t{1});
    for (float v : {0.1f, 0.2f, 0.5f, 0.0f, 0.0f, 0.0f}) put(v);
    for (uint32_t v : {0u, 1u, 1u}) put(v);
    for (float v : {1.0f, 2.0f, 3.0f, 0.0f, 0.0f, 1.0f, 0.5f}) put(v);
    auto first = decodeSketch(old);
    CHECK(first && first->document.strokes().size() == 1 && first->document.strokes()[0].brush == Brush::Pen);
    CHECK(first && near(first->document.strokes()[0].size * first->camera(W, H).scale(), 1));

    TemporaryDirectory dir;
    CHECK(saveSketch(dir.path + "/a", *decodeSketch(data)));
    auto fromDisk = loadSketch(dir.path + "/a");
    CHECK(fromDisk && encodeSketch(*fromDisk) == data);
    CHECK(!saveSketch(dir.path + "/missing/a", *decodeSketch(data)));
    CHECK(!loadSketch(dir.path + "/b"));
}

// Drives the application as a user would.
struct User {
    App app;
    int64_t now = 1000000;
    int cleans = 0;
    std::vector<uint8_t> screen = std::vector<uint8_t>(size_t{W} * H, 77);
    explicit User(const std::string& dir) : app(W, H, dir) { run(0); }

    void run(int ms) {
        int64_t end = now + ms * 1000;
        for (int guard = 0;; ++guard) {
            CHECK(guard < 2000);  // wait() must not make it spin
            if (guard >= 2000) return;
            app.update(now, [&](const Canvas& c, Rect r, int top) {
                for (int y = r.y0; y < r.y1; ++y)
                    std::copy(c.row(y) + r.x0, c.row(y) + r.x1, &screen[size_t(y + top) * W + r.x0]);
            });
            cleans += app.takeCleanRequest(now);
            int64_t wait = app.wait(now);
            if (wait < 0 || now + wait > end) break;
            now += std::max<int64_t>(wait, 1);
        }
        now = end;
    }
    void stroke(std::vector<Vec2> px) {
        app.penDown(px[0], 0.5f, now);
        for (Vec2 p : px) app.penMove(p, 0.5f, now);
        app.penUp(now);
        run(20);
    }
    // Rows of buttons: 8 on top, up to 200 wide options, and 6 tools.
    void top(int i, int of = 8) { stroke({{(i + 0.5f) * W / of, 45}}); }
    static Vec2 tool(int i) { return {(i + 0.5f) * W / 6, H - 50.0f}; }
    void option(int i, int of) {
        float width = std::min(W / float(of), 200.0f);
        stroke({{W / 2.0f + (i + 0.5f - of / 2.0f) * width, H - 165.0f}});
    }
    void pressTool(int i) { stroke({tool(i)}); }
    // Cards of the gallery, and their two small buttons.
    static Vec2 card(int i) { return {(i % 3 + 0.5f) * W / 3, 300.0f + i / 3 * 500}; }
    static Vec2 cardButton(int i, int which) { return {(i % 3 + 1) * W / 3 - (which ? 60.0f : 138.0f), 560.0f + i / 3 * 500}; }
    void fingerTap(Vec2 p) {
        app.touch(1, p, now);
        now += 50000;
        app.release(1, now);
        run(20);
    }
    size_t strokes() { return app.session().document().strokes().size(); }
};

void application() {
    TemporaryDirectory dir;
    Library library(dir.path);
    {
        User u(dir.path);
        CHECK(std::count(u.screen.begin(), u.screen.end(), 77) == 0);  // all of it is drawn
        u.stroke({{300, 900}, {900, 900}});  // closes the help page
        CHECK(u.strokes() == 0);
        u.top(0);  // an empty sketch is not kept
        CHECK(library.list().empty());
        u.stroke({User::card(0)});  // new

        u.stroke({{300, 900}, {900, 900}});
        CHECK(u.strokes() == 1 && !u.app.session().animating());
        CHECK(library.list().empty());
        u.run(5000);  // saves by itself
        CHECK(library.list().size() == 1);

        u.top(1);
        CHECK(u.strokes() == 0);
        u.fingerTap({W * 2.5f / 8, 45});  // redo, by finger, though it is where AppLoad's swipe starts
        CHECK(u.strokes() == 1);
        // Fingers that start on a bar do not turn the view.
        for (int y = 40; y < 900; y += 20) u.app.touch(1, {300, float(y)}, u.now);
        u.app.release(1, u.now);
        CHECK(u.app.session().camera().pitch() == 0);

        // Turning by finger, then the clean-up. Near the pen, a finger does nothing.
        u.app.setPenNear(true, u.now);
        u.app.touch(1, {300, 500}, u.now);
        u.app.touch(1, {600, 500}, u.now);
        u.app.touch(1, {700, 500}, u.now);
        u.app.release(1, u.now);
        u.app.setPenNear(false, u.now);
        CHECK(u.app.session().camera().yaw() == 0);
        u.run(1000);
        int cleans = u.cleans;
        for (int x = 300; x <= 700; x += 5) {
            u.app.touch(1, {float(x), 500}, u.now);
            u.run(5);
        }
        CHECK(u.app.session().camera().yaw() != 0 && u.app.viewMoving(u.now));
        u.app.release(1, u.now);
        u.run(100);
        CHECK(u.cleans == cleans);
        u.run(1000);
        CHECK(u.cleans == cleans + 1);
        // A double tap fits the sketch.
        float scale = u.app.session().camera().scale();
        u.fingerTap({400, 500});
        u.fingerTap({405, 500});
        CHECK(u.app.session().animating());
        u.run(1000);
        CHECK(u.app.session().camera().scale() != scale);

        u.pressTool(5);
        u.stroke({{700, 600}, {700, 1200}});
        CHECK(u.app.session().document().guide() && u.app.session().animating());
        u.run(1000);
        CHECK(!u.app.session().animating());
        u.pressTool(5);
        u.option(0, 1);
        CHECK(!u.app.session().guideVisible());
        // Tools: brush choice, eraser by either end of the pen, and holding still.
        u.pressTool(0);
        u.option(8, 10);
        CHECK(u.app.session().brushSize() == 2);
        u.option(2, 10);
        CHECK(u.app.session().brush() == Brush::Pencil && u.app.session().brushSize() == 1);
        u.pressTool(1);
        CHECK(u.app.session().mode() == Session::Mode::Erase);
        u.option(0, 4);
        CHECK(u.app.session().eraserSize() == 0);
        u.pressTool(0);
        CHECK(u.app.session().mode() == Session::Mode::Draw);
        size_t before = u.strokes();
        u.app.penDown({200, 1300}, 0.5f, u.now);
        for (int x = 200; x <= 800; x += 10) u.app.penMove({float(x), 1300 + 12 * std::sin(x * 0.01f)}, 0.5f, u.now);
        u.run(1000);
        u.app.penUp(u.now);
        u.run(20);
        CHECK(u.strokes() == before + 1);
        Vec3 bent = u.app.session().document().strokes().back().points[60].position;
        Vec3 a = u.app.session().document().strokes().back().points.front().position;
        Vec3 b = u.app.session().document().strokes().back().points.back().position;
        CHECK(near(length(cross(bent - a, normalize(b - a))), 0, 1e-3f));
        u.app.penDown({500, 1250}, 0.5f, u.now, true);
        u.app.penMove({500, 1350}, 0.5f, u.now);
        u.app.penUp(u.now);
        u.run(20);
        CHECK(u.strokes() == before + 2);

        // The view and export options, and help in between.
        u.top(5);
        u.option(1, 6);
        CHECK(u.app.session().look().grid);
        u.option(0, 6);
        CHECK(u.app.session().look().perspective && u.app.session().camera().perspective());
        u.option(0, 6);
        u.option(1, 6);
        auto drawing = u.screen;
        u.top(7);
        CHECK(u.screen != drawing);
        u.stroke({{600, 600}});
        CHECK(u.screen == drawing);  // nothing of the help page is left
        u.top(6);
        u.option(0, 2);
        u.option(1, 2);
        CHECK(std::ifstream(dir.path + "/exports/sketch-0001.png").good());
        CHECK(std::ifstream(dir.path + "/exports/sketch-0001.obj").good());

        u.top(0);  // to the gallery, which saves
        u.stroke({User::card(0)});
        u.stroke({{300, 300}, {500, 900}});
        u.stroke({{300, 400}, {500, 900}});
        CHECK(u.app.save());  // as on closing
    }
    auto entries = library.list();
    CHECK(entries.size() == 2);
    {
        User u(dir.path);  // starts with the gallery, the latest first, and no help
        CHECK(u.app.session().brush() == Brush::Pencil && u.app.session().eraserSize() == 0);  // remembered
        u.stroke({User::card(1)});
        CHECK(u.strokes() == 2 || u.strokes() == 3);
        size_t first = u.strokes();
        u.top(0);
        u.stroke({User::card(2)});
        CHECK(u.strokes() + first == 5);
        CHECK(library.list().size() == 2);
        u.top(0);

        std::string victim = library.list()[0].path;
        u.stroke({User::cardButton(1, 1)});  // delete keeps the file aside
        CHECK(library.list().size() == 1 && library.list()[0].path != victim);
        CHECK(loadSketch(dir.path + "/deleted" + victim.substr(victim.rfind('/'))).has_value());
        CHECK(library.newPath() == dir.path + "/sketch-0003.orbl");
        u.option(0, 1);  // bring back
        CHECK(library.list().size() == 2);
        u.stroke({User::cardButton(1, 0)});  // copy
        CHECK(library.list().size() == 3 && loadSketch(dir.path + "/sketch-0003.orbl"));
        std::ofstream(library.newPath()) << "junk";
        u.stroke({User::card(1)});
        u.top(0);  // draws the gallery with an unreadable file in it
        for (int i = 0; i < 8; ++i) library.duplicate(victim);
        u.stroke({User::card(0)});
        u.top(0);
        auto page = u.screen;
        u.app.touch(1, {900, 600}, u.now);  // a swipe turns the page
        u.app.touch(1, {500, 620}, u.now);
        u.app.release(1, u.now);
        u.run(20);
        CHECK(u.screen != page);
    }
}

void perspective() {
    Camera c(W, H);
    c.setPerspective(true);
    c.setAngles(0.6f, 0.4f);
    c.setTarget({0.1f, 0.2f, -0.1f});
    Vec3 p{0.4f, -0.3f, 0.5f}, d = normalize({1, 2, -0.5f});
    Vec3 s = c.project(p);
    CHECK(near(c.unproject({s.x, s.y}, s.z), p, 1e-4f));
    Vec3 moved = c.project(p + d * 0.7f), little = c.project(p + d * 0.001f);
    CHECK(near(c.distanceAlong(p, d, {moved.x, moved.y}), 0.7f, 1e-3f));
    CHECK(length((Vec2{little.x, little.y} - Vec2{s.x, s.y}) * 1000 - c.slope(p, d)) < 3);
    CHECK(c.project(c.target() + c.eye() * -1).z > 0 && c.scaleAt(1) < c.scale() && c.scaleAt(-1) > c.scale());
    CHECK(!c.inFront(c.target() + c.eye() * 50) && std::isfinite(c.project(c.target() + c.eye() * 50).x));
    // Across a plane, buffer depth is linear on the screen.
    for (bool on : {false, true}) {
        c.setPerspective(on);
        Vec3 n = normalize({0.2f, 0.9f, 0.3f}), u = normalize(cross(n, {1, 0, 0}));
        float at = 0, dx = 0, dy = 0;
        CHECK(c.bufferPlane(n, p, at, dx, dy));
        for (Vec3 q : {p, p + u * 0.4f, p + cross(n, u) * 0.6f}) {
            Vec3 z = c.project(q);
            CHECK(near(at + dx * z.x + dy * z.y, c.bufferDepth(z.z), 1e-3f));
        }
    }

    // A wall and one that goes away from it, drawn where they appear.
    Session session(W, H);
    session.setLook({true, true, true, false});
    draw(session, {{400, 600}, {1000, 600}, {1000, 1100}, {400, 1100}, {400, 600}});
    CHECK(session.document().strokes().size() == 1);
    session.lookFrom({0.5f, 0.35f, 1});
    settle(session);
    Vec3 top = snapPoints(session.document().strokes()[0])[1], bottom = snapPoints(session.document().strokes()[0])[2];
    auto on = [&](Vec3 q) {
        Vec3 z = session.camera().project(q);
        return Vec2{z.x, z.y};
    };
    Vec3 away{0, 0, 0.8f};
    draw(session, {on(top), on(top + away), on(bottom + away), on(bottom), on(top)}, 3);
    CHECK(session.document().strokes().size() == 2);
    auto corners = snapPoints(session.document().strokes().back());
    CHECK(corners.size() == 4 && hasCorner(corners, top) && hasCorner(corners, bottom));
    for (Vec3 q : corners) CHECK(near(q.x, top.x, 1e-3f));
    // Everything can be brought onto the screen again.
    session.zoomAt(9, {100, 100});
    session.fitView();
    settle(session);
    for (const Stroke& stroke : session.document().strokes())
        for (const StrokePoint& q : stroke.points) CHECK(on(q.position).x > 0 && on(q.position).x < W && on(q.position).y > 0 && on(q.position).y < H);
}

void gridding() {
    Session s(W, H);
    s.setLook({false, true, true, true});
    CHECK(s.grid() && near(s.grid()->step, 0.1f));
    auto multiple = [&](float v) { return near(v / s.grid()->step, std::round(v / s.grid()->step), 1e-2f); };
    draw(s, {{330, 640}, {1010, 640}, {1010, 1080}, {330, 1080}, {330, 640}});
    for (Vec3 p : snapPoints(s.document().strokes().back())) CHECK(multiple(p.x) && multiple(p.y) && near(p.z, 0));
    // From above, ink lands on the floor.
    s.undo();
    CHECK(s.document().strokes().empty());
    s.lookFrom({0.4f, 0.8f, 1});
    settle(s);
    draw(s, {{500, 1000}, {900, 1000}});
    CHECK(s.document().strokes().size() == 1);
    for (const StrokePoint& p : s.document().strokes().back().points) CHECK(near(p.position.y, 0, 1e-3f));
    drag(s, {{300, 900}, {400, 700}, {500, 950}, {600, 720}, {700, 900}, {500, 800}});  // a scribble too
    CHECK(s.document().strokes().size() == 2);
    for (const StrokePoint& p : s.document().strokes().back().points) CHECK(near(p.position.y, 0, 1e-3f));
    // The floor is what the sketch stands on.
    s.lookFrom({0, 0, 1});
    settle(s);
    draw(s, {{800, 900}, {800, 1300}});
    float low = snapPoints(s.document().strokes().back())[1].y;
    CHECK(low < -0.3f);
    s.lookFrom({0.4f, 0.8f, 1});
    settle(s);
    CHECK(near(s.grid()->centre.y, low));
}

void selecting() {
    using Mode = Session::Mode;
    Session s(W, H);
    draw(s, {{300, 600}, {600, 600}, {600, 900}, {300, 900}, {300, 600}});
    s.setMode(Mode::Fill);
    drag(s, {{450, 750}});
    s.setMode(Mode::Draw);
    draw(s, {{900, 700}, {1200, 700}});
    CHECK(s.document().strokes().size() == 2 && s.document().shapes().size() == 1);

    s.setMode(Mode::Select);
    drag(s, {{450, 700}});  // the area comes with its outline
    CHECK(s.selection().strokes == std::vector<size_t>{0} && s.selection().shapes == std::vector<size_t>{0});
    CHECK(s.selectionBox());
    // Moved along an axis, exactly.
    Vec3 before = s.document().shapes()[0].outline[0];
    drag(s, {{450, 750}, {550, 755}});
    Vec3 after = s.document().shapes()[0].outline[0];
    CHECK(near(after.y, before.y) && near(after.z, before.z) && near((after.x - before.x) * s.camera().scale(), 100, 0.5f));
    CHECK(!s.selection().empty() && !s.liveTransform());
    s.undo();
    CHECK(near(s.document().shapes()[0].outline[0], before) && !s.selection().empty());
    // Its corner goes to the end of the line that it comes near to.
    drag(s, {{450, 750}, {755, 845}});
    auto corners = snapPoints(s.document().strokes()[0]);
    CHECK(hasCorner(corners, s.document().strokes()[1].points.front().position));
    s.undo();

    // Resizing and turning keep the middle where it is.
    auto middle = [&] {
        Vec3 sum;
        for (Vec3 p : s.document().shapes()[0].outline) sum = sum + p;
        return sum * (1.0f / s.document().shapes()[0].outline.size());
    };
    auto size = [&] { return length(s.document().shapes()[0].outline[1] - s.document().shapes()[0].outline[0]); };
    Vec3 centre = middle();
    float wide = size();
    Vec3 c = s.camera().project(centre);
    Vec2 c2{c.x, c.y}, grip = s.selectionBox()->resize;
    drag(s, {grip, c2 + (grip - c2) * 2});
    CHECK(near(size(), 2 * wide, 1e-2f) && near(middle(), centre, 5e-3f));
    s.undo();
    grip = s.selectionBox()->rotate;
    drag(s, {grip, c2 + Vec2{length(grip - c2), 0}});
    CHECK(near(size(), wide, 1e-3f) && near(middle(), centre, 5e-3f));
    s.turnSelection(), s.turnSelection(), s.turnSelection();
    CHECK(near(s.document().shapes()[0].outline[0], before, 2e-3f));
    s.flipSelection(), s.flipSelection();
    CHECK(near(s.document().shapes()[0].outline[0], before, 2e-3f));

    s.copySelection();
    CHECK(s.document().strokes().size() == 3 && s.document().shapes().size() == 2);
    CHECK(s.selection().strokes == std::vector<size_t>{2} && s.selection().shapes == std::vector<size_t>{1});
    s.deleteSelection();
    CHECK(s.document().strokes().size() == 2 && s.document().shapes().size() == 1 && s.selection().empty());

    // A loop, adding by a tap, taking away by another, and a tap on nothing.
    drag(s, {{850, 600}, {1250, 600}, {1250, 800}, {850, 800}, {850, 610}});
    CHECK(s.selection().strokes == std::vector<size_t>{1} && s.selection().shapes.empty());
    drag(s, {{450, 700}});
    CHECK(s.selection().strokes.size() == 2);
    drag(s, {{1000, 700}});
    CHECK(s.selection().strokes == std::vector<size_t>{0});
    drag(s, {{200, 1500}});
    CHECK(s.selection().empty());
    s.selectAll();
    CHECK(s.selection().strokes.size() == 2);
    s.setMode(Mode::Draw);
    CHECK(s.selection().empty());

    // A box is taken with all its edges, and an undo that removes things deselects them.
    Session box(W, H);
    draw(box, {{500, 700}, {800, 700}, {800, 1000}, {500, 1000}, {500, 700}});
    box.lookFrom({1, 0.5f, 1});
    settle(box);
    box.setMode(Mode::Extrude);
    Vec3 corner = box.camera().project(box.document().strokes()[0].points[0].position);
    drag(box, {{corner.x, corner.y}, {corner.x - 200, corner.y + 60}});
    CHECK(box.document().shapes().size() == 1);
    size_t edges = box.document().strokes().size();
    box.setMode(Mode::Select);
    corner = box.camera().project(box.document().strokes()[0].points[20].position);
    box.tapSelect({corner.x, corner.y});
    CHECK(box.selection().strokes.size() == edges && box.selection().shapes.size() == 1);
    box.undo();
    CHECK(box.selection().empty());

    // The whole of every line touched.
    Session rub(W, H);
    draw(rub, {{300, 600}, {900, 600}});
    rub.toggleEraseWhole();
    rub.setMode(Mode::Erase);
    drag(rub, {{600, 500}, {600, 700}});
    CHECK(rub.document().strokes().empty());
}

void exporting() {
    Session s(W, H);
    draw(s, {{500, 700}, {800, 700}, {800, 1000}, {500, 1000}, {500, 700}});
    s.lookFrom({1, 0.5f, 1});
    settle(s);
    s.setMode(Session::Mode::Extrude);
    Vec3 corner = s.camera().project(s.document().strokes()[0].points[0].position);
    drag(s, {{corner.x, corner.y}, {corner.x - 200, corner.y + 60}});
    // Every edge of the solid is used once each way: it is closed and faces outwards.
    Document solid({}, {}, s.document().shapes());
    std::istringstream in(encodeObj(solid, "a.mtl"));
    std::vector<Vec3> v{{}};
    std::map<std::pair<int, int>, int> sides;
    float volume = 0;
    for (std::string line; std::getline(in, line);) {
        std::istringstream words(line);
        std::string kind;
        words >> kind;
        if (kind == "v") {
            Vec3 p;
            words >> p.x >> p.y >> p.z;
            v.push_back(p);
        } else if (kind == "f") {
            std::vector<int> face;
            for (int i; words >> i;) face.push_back(i);
            for (size_t i = 0; i < face.size(); ++i) ++sides[{face[i], face[(i + 1) % face.size()]}];
            for (size_t i = 1; i + 1 < face.size(); ++i) volume += dot(v.at(face[0]), cross(v.at(face[i]), v.at(face[i + 1]))) / 6;
        }
    }
    CHECK(!sides.empty() && volume > 0.001f);
    for (auto& side : sides) CHECK(side.second == 1 && sides.count({side.first.second, side.first.first}));
    CHECK(encodeObj(s.document(), "a.mtl").find("usemtl ink") != std::string::npos);

    Canvas c(9, 2);
    c.fill({0, 0, 1, 1}, true);
    std::string png = encodePng(c);
    CHECK(png.substr(1, 3) == "PNG" && png.size() == 8 + 25 + 12 + (2 + 5 + 6 + 4) + 12);
}
}  // namespace

int main() {
    projection();
    rayHits();
    polylines();
    guideIsEdgeOnThenRevealed();
    strokeSplitting();
    undoRedo();
    canvasLines();
    incrementalDrawingMatchesFull();
    joiningInk();
    room();
    turning();
    corrections();
    erasing();
    solids();
    filling();
    mirroring();
    brushes();
    gestures();
    files();
    perspective();
    gridding();
    selecting();
    exporting();
    application();
    return testResult();
}
