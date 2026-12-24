#include "core/snap.h"

#include <algorithm>
#include <cmath>

#include "core/anchor.h"

namespace {
const Vec3 kAxes[] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
// Largest angle on the screen between a side and an axis that it follows.
constexpr float kAxisAngle = radians(10.0f);
// Axes that look shorter than this part of their length are not followed.
constexpr float kMinVisible = 0.2f;
// Corners about as near as the nearest one count too: they may be behind each other.
constexpr float kTiePx = 6;
constexpr float kCornerCosine = 0.82f;  // 35 degrees

struct Anchor {
    Vec3 at;
    bool corner;  // or somewhere along a line
};

class Snapper {
public:
    Snapper(const SnapScene& scene, const std::vector<Vec2>& corners)
        : s_(scene), c_(corners), closed_(corners.size() > 3 && length(corners.front() - corners.back()) < 1) {
        if (closed_) c_.pop_back();
        for (Vec2 p : c_) anchors_.push_back(anchorsAt(p));
        // Begun on the inside of a surface, not at anything on it, a figure stays on it.
        Vec2 start = screen(s_.start);
        if (s_.plane && anchorsAt(start).empty()) onPlane_ = true;
    }

    std::vector<Vec3> run() {
        std::vector<Vec3> out;
        if (closed_ && c_.size() == 4) out = rectangle();
        if (out.empty()) out = chain();
        if (closed_) out.push_back(out.front());
        return out;
    }

private:
    Vec2 screen(Vec3 p) const {
        Vec3 q = s_.camera.project(p);
        return {q.x, q.y};
    }
    float depth(Vec3 p) const { return s_.camera.project(p).z; }
    float reach() const { return 1.3f * kSnapReachPx / s_.camera.scale(); }
    Vec3 atDepth(Vec2 pixel, float depth) const {
        return s_.camera.unproject(pixel, depth);
    }
    Vec3 onPlane(Vec2 pixel, Vec3 through, Vec3 normal) const {
        Ray ray = s_.camera.ray(pixel);
        return ray.origin + ray.dir * (dot(normal, through - ray.origin) / dot(normal, ray.dir));
    }
    float toGrid(float value) const { return s_.grid > 0 ? std::round(value / s_.grid) * s_.grid : value; }
    Vec3 toGrid(Vec3 p) const {
        if (!(s_.grid > 0)) return p;
        // Not out of the plane that the figure lies in, unless that has no name.
        for (Vec3 axis : kAxes)
            if (!s_.plane || std::abs(dot(axis, *s_.plane)) < 0.01f) p = p + axis * (toGrid(dot(p, axis)) - dot(p, axis));
        return p;
    }

    std::vector<Anchor> anchorsAt(Vec2 pixel) const {
        std::vector<Anchor> out;
        float nearest = kSnapReachPx;
        for (Vec3 p : s_.points) {
            float d = length(screen(p) - pixel);
            if (d <= nearest && !isHidden(s_.camera, s_.faces, p)) nearest = d;
        }
        for (Vec3 p : s_.points) {
            float d = length(screen(p) - pixel);
            if (d > kSnapReachPx || d > nearest + kTiePx || isHidden(s_.camera, s_.faces, p)) continue;
            bool known = std::any_of(out.begin(), out.end(), [&](const Anchor& a) { return length(a.at - p) < 1e-3f; });
            if (!known) out.push_back({p, true});
        }
        if (out.empty())
            if (auto ink = inkPoint(s_.camera, s_.strokes, s_.faces, pixel))
                out.push_back({atDepth({ink->x, ink->y}, ink->z), false});
        return out;
    }

    // Axes that this side may follow, the likeliest first.
    std::vector<Vec3> axesAlong(Vec2 side, Vec3 at) const {
        std::vector<std::pair<float, Vec3>> found;
        for (Vec3 axis : kAxes) {
            if (onPlane_ && std::abs(dot(axis, *s_.plane)) > 0.05f) continue;
            Vec2 v = s_.camera.slope(at, axis);
            float shown = length(v) / s_.camera.scale(), len = length(side);
            if (shown < kMinVisible || len < 1) continue;
            float angle = std::asin(std::min(std::abs(cross(v, side)) / (length(v) * len), 1.0f));
            // Of axes that look alike, the one seen more from the side.
            if (angle < kAxisAngle) found.push_back({angle - radians(8.0f) * shown, axis});
        }
        std::sort(found.begin(), found.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
        std::vector<Vec3> out;
        for (auto& f : found) out.push_back(f.second);
        return out;
    }

    // Lines one after another, from whichever corner makes the most of what is there.
    std::vector<Vec3> chain() {
        std::vector<Vec3> best;
        float bestScore = -1, bestDepth = 0;
        auto attempt = [&](size_t from, Vec3 at, float score) {
            std::vector<Vec3> points(c_.size());
            points[from] = at;
            for (size_t i = from; i + 1 < c_.size(); ++i) points[i + 1] = next(points[i], i, i + 1, score);
            for (size_t i = from; i > 0; --i) points[i - 1] = next(points[i], i, i - 1, score);
            float d = depth(at);
            if (score < bestScore - 0.01f || (score < bestScore + 0.01f && d >= bestDepth)) return;
            best = std::move(points);
            bestScore = score;
            bestDepth = d;
        };
        attempt(0, defaultFor(c_[0]), 0);
        if (!onPlane_)
            for (size_t i = 0; i < c_.size(); ++i)
                for (const Anchor& a : anchors_[i]) attempt(i, a.at, (a.corner ? 2 : 1.2f) + (i == 0 ? 0.1f : 0));
        return best;
    }

    Vec3 defaultFor(Vec2 pixel) const {
        return toGrid(onPlane_ ? onPlane(pixel, s_.start, *s_.plane) : atDepth(pixel, depth(s_.start)));
    }

    Vec3 next(Vec3 at, size_t from, size_t to, float& score) const {
        std::optional<Vec3> along;
        for (Vec3 axis : axesAlong(c_[to] - c_[from], at)) {
            Vec3 end = at + axis * s_.camera.distanceAlong(at, axis, c_[to]);
            for (const Anchor& a : anchors_[to]) {
                if (length(a.at - end) > reach()) continue;
                score += a.corner ? 3 : 2.5f;
                return a.corner ? a.at : at + axis * dot(a.at - at, axis);
            }
            if (!along) along = end + axis * (toGrid(dot(end, axis)) - dot(end, axis));
        }
        // Something else under the end: a corner always, a line if there is no axis.
        const Anchor* other = nullptr;
        for (const Anchor& a : anchors_[to])
            if ((a.corner || !along) && (!other || std::abs(depth(a.at) - depth(at)) < std::abs(depth(other->at) - depth(at))))
                other = &a;
        if (other && !onPlane_) {
            score += other->corner ? 2 : 1.2f;
            return other->at;
        }
        if (along) {
            score += 1;
            return *along;
        }
        return toGrid(onPlane_ ? onPlane(c_[to], at, *s_.plane) : atDepth(c_[to], depth(at)));
    }

    std::vector<Vec3> rectangle() {
        std::vector<Vec3> best;
        float bestScore = -1, bestDepth = 0;
        Vec3 middle = atDepth((c_[0] + c_[1] + c_[2] + c_[3]) * 0.25f, depth(s_.start));
        for (Vec3 a : axesAlong((c_[1] - c_[0]) + (c_[2] - c_[3]), middle))
            for (Vec3 b : axesAlong((c_[2] - c_[1]) + (c_[3] - c_[0]), middle)) {
                if (dot(a, b) > 0.5f) continue;
                Vec3 normal = cross(a, b);
                float facing = std::abs(dot(normal, s_.camera.eye()));
                if (facing < 0.1f) continue;
                std::vector<Vec3> through{onPlane(c_[0], s_.start, normal)};
                if (!onPlane_)
                    for (const auto& list : anchors_)
                        for (const Anchor& anchor : list) through.push_back(anchor.at);
                for (Vec3 p : through) {
                    float score = facing * 0.5f;
                    auto points = fit(a, b, normal, p, score);
                    // Prefer the near one, but let a real difference in fit decide.
                    float d = depth(p);
                    if (score < bestScore - 0.01f || (score < bestScore + 0.01f && d >= bestDepth)) continue;
                    best = std::move(points);
                    bestScore = score;
                    bestDepth = d;
                }
            }
        return best;
    }

    // The rectangle along a and b in the plane through p, resting on the anchors in it.
    std::vector<Vec3> fit(Vec3 a, Vec3 b, Vec3 normal, Vec3 p, float& score) const {
        // Corners 0 and 3 share the first position along a; corners 0 and 1 along b.
        const int sideA[] = {0, 1, 1, 0}, sideB[] = {0, 0, 1, 1};
        float drawnA[2] = {}, drawnB[2] = {}, fixedA[2] = {}, fixedB[2] = {}, weightA[2] = {}, weightB[2] = {};
        for (int i = 0; i < 4; ++i) {
            Vec3 at = onPlane(c_[i], p, normal) - p;
            drawnA[sideA[i]] += dot(at, a) / 2;
            drawnB[sideB[i]] += dot(at, b) / 2;
            for (const Anchor& anchor : anchors_[i]) {
                Vec3 off = anchor.at - p;
                if (std::abs(dot(off, normal)) > 0.02f || length(off - at) > reach()) continue;
                score += anchor.corner ? 2 : 1;
                auto rest = [&](float value, float& fixed, float& weight, float w) {
                    if (w > weight) fixed = value, weight = w;
                };
                if (anchor.corner) {
                    rest(dot(off, a), fixedA[sideA[i]], weightA[sideA[i]], 2);
                    rest(dot(off, b), fixedB[sideB[i]], weightB[sideB[i]], 2);
                } else if (std::abs(dot(off - at, a)) > std::abs(dot(off - at, b))) {
                    rest(dot(off, a), fixedA[sideA[i]], weightA[sideA[i]], 1);
                } else {
                    rest(dot(off, b), fixedB[sideB[i]], weightB[sideB[i]], 1);
                }
                break;
            }
        }
        std::vector<Vec3> out;
        for (int i = 0; i < 4; ++i) {
            int m = sideA[i], n = sideB[i];
            float alongA = toGrid(dot(p, a) + drawnA[m]) - dot(p, a), alongB = toGrid(dot(p, b) + drawnB[n]) - dot(p, b);
            out.push_back(p + a * (weightA[m] > 0 ? fixedA[m] : alongA) + b * (weightB[n] > 0 ? fixedB[n] : alongB));
        }
        return out;
    }

    const SnapScene& s_;
    std::vector<Vec2> c_;
    bool closed_, onPlane_ = false;
    std::vector<std::vector<Anchor>> anchors_;
};
}  // namespace

std::vector<Vec3> snapCorners(const SnapScene& scene, const std::vector<Vec2>& corners) {
    return Snapper(scene, corners).run();
}

std::vector<Vec3> snapPoints(const Stroke& stroke) {
    std::vector<Vec3> line;
    for (const StrokePoint& p : stroke.points) line.push_back(p.position);
    bool closed = isClosed(line);
    std::vector<Vec3> out;
    if (!closed) out = {line.front(), line.back()};
    auto outline = makeOutline(line, closed);
    if (!outline) return out;
    const auto& o = *outline;
    size_t n = o.size();
    for (size_t i = closed ? 0 : 1; i + (closed ? 0 : 1) < n; ++i)
        if (dot(normalize(o[i] - o[(i + n - 1) % n]), normalize(o[(i + 1) % n] - o[i])) < kCornerCosine)
            out.push_back(o[i]);
    if (!closed || !out.empty()) return out;
    Vec3 normal = outlineNormal(o);
    for (Vec3 axis : kAxes) {
        if (std::abs(dot(axis, normal)) > 0.7f) continue;
        auto [low, high] = std::minmax_element(
            line.begin(), line.end(), [&](Vec3 a, Vec3 b) { return dot(a, axis) < dot(b, axis); });
        out.push_back(*low);
        out.push_back(*high);
    }
    return out;
}
