#include <algorithm>
#include <vector>

#include "core/session.h"
#include "render/canvas.h"
#include "render/scene_renderer.h"
#include "render/toolbar.h"
#include "tests/check.h"

namespace {
bool near(float a, float b, float eps = 1e-4f) { return std::abs(a - b) <= eps; }
bool near(Vec3 a, Vec3 b, float eps = 1e-4f) { return length(a - b) <= eps; }

constexpr int W = 1404, H = 1872;

ExtrudedGuide makeGuide(std::vector<Vec2> profile, float halfDepth = 1) {
    return {std::move(profile), {1, 0, 0}, {0, 1, 0}, {0, 0, -1}, halfDepth};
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
            CHECK(near(dot(c.right(), c.up()), 0));
            CHECK(near(cross(c.right(), c.up()), c.eye()));
            // A projected point lies on the ray through its pixel, at its depth.
            Vec3 p{0.3f, -0.7f, 0.5f};
            Vec3 s = c.project(p);
            Ray r = c.ray({s.x, s.y});
            CHECK(near(r.origin + r.dir * s.z, p));
        }

    c.setAngles(0, 5);
    CHECK(c.pitch() < kPi / 2);
    c.zoom(1e9f);
    CHECK(std::isfinite(c.scale()));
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
        for (float pitch : {-1.4f, -0.5f, 0.0f, 0.7f, 1.4f})
            for (int deg = 0; deg < 180; deg += 15) {
                Session s(W, H);
                float k = kPi / W;
                s.orbit({-yaw / k, pitch / k});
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
                CHECK(near(seen, radians(35), radians(1.5f)));  // slack: clamp at the poles
                auto hit = g.intersect(s.camera().ray(c));
                CHECK(hit && near(hit->position, {0, 0, 0}, 1e-2f));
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
    b.begin(c, wall, px({0, -0.4f, 0.5f}), 0.0f);
    b.move(c, wall, px({0, 0.4f, -0.5f}), 1.0f);
    auto out = b.finish();
    CHECK(out.size() == 1);
    if (out.size() == 1) {
        CHECK(isOneSmoothPiece(out[0]));
        for (const auto& p : out[0].points) CHECK(near(p.position.x, 0));
        CHECK(near(out[0].points.back().position, {0, 0.4f, -0.5f}, 1e-3f));
        CHECK(out[0].points.front().pressure == 0 && near(out[0].points.back().pressure, 1));
    }

    // Leaving the guide and coming back: two pieces, nothing across the notch.
    ExtrudedGuide notch = makeGuide({{0, -1}, {0, -0.3f}, {5, -0.3f}, {5, 0.3f}, {0, 0.3f}, {0, 1}}, 0.5f);
    b.begin(c, notch, px({0, -0.9f, 0}), 0.5f);
    b.move(c, notch, px({0, 0.9f, 0}), 0.5f);
    out = b.finish();
    CHECK(out.size() == 2);
    for (const auto& s : out) CHECK(isOneSmoothPiece(s));

    // Crossing from a near sheet to a far one behind it: split at the depth jump.
    ExtrudedGuide steps = makeGuide({{1, 0}, {1, 1}, {-1, 1}, {-1, -1}}, 10);  // the camera is on the +x side
    b.begin(c, steps, px({1, 0.5f, 0}), 0.5f);
    b.move(c, steps, px({1, -0.5f, 0}), 0.5f);
    out = b.finish();
    CHECK(out.size() == 2);
    if (out.size() == 2) {
        CHECK(near(out[0].points.back().position.x, 1));
        CHECK(near(out[1].points.front().position.x, -1));
        for (const auto& s : out) CHECK(isOneSmoothPiece(s));
    }

    // Taps: a dot on the guide, nothing off it.
    b.begin(c, wall, px({0, 0, 0}), 0.5f);
    out = b.finish();
    CHECK(out.size() == 1 && out[0].points.size() == 1);
    b.begin(c, wall, {0, 0}, 0.5f);
    CHECK(b.finish().empty());
}

void undoRedo() {
    Session s(W, H);
    CHECK(s.mode() == Session::Mode::Guide);
    s.undo();
    s.redo();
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
    CHECK(s.mode() == Session::Mode::Guide);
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
}

void toolbar() {
    Session s(W, H);
    auto press = [&](int button) { return Toolbar::press({72.0f + 112 * button, H - 72.0f}, s); };
    CHECK(!Toolbar::press({72, H - 200.0f}, s));
    CHECK(!Toolbar::press({126, H - 72.0f}, s));  // between two buttons
    drag(s, {{702, 600}, {702, 1200}});
    settle(s);
    drag(s, {{702, 800}, {702, 900}});
    CHECK(press(1) && s.document().strokes().empty());
    CHECK(press(2) && s.document().strokes().size() == 1);
    CHECK(press(3) && !s.guideVisible());
    CHECK(press(0) && s.mode() == Session::Mode::Guide);
    CHECK(press(0) && s.mode() == Session::Mode::Draw);
    CHECK(press(4) && s.camera().yaw() == 0);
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
    toolbar();
    return testResult();
}
