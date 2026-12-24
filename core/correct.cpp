#include "core/correct.h"

#include <algorithm>
#include <cmath>

#include "core/guide.h"

namespace {
constexpr float kMinLength = 40;
constexpr float kLineBow = 0.07f;        // of the line's length
constexpr float kClosedGap = 0.2f;       // of the shape's size
constexpr float kEllipseError = 0.055f;  // root mean square, relative
constexpr float kRoundRatio = 0.85f;
constexpr float kSideTolerance = 0.07f;
// For unasked corrections:
constexpr float kMinSure = 60, kMinSureClosed = 90;
constexpr float kSureBow = 0.045f, kSureSide = 0.05f, kSureOpenSide = 0.03f;
constexpr float kSureTurnCosine = 0.65f;  // about 50 degrees
constexpr float kAxisSnap = radians(7.0f);
constexpr float kSquareness = radians(16.0f);

// The angle, moved to the nearest multiple of 90 degrees if that is close.
float snapped(float angle) {
    float square = std::round(angle / (kPi / 2)) * (kPi / 2);
    return std::abs(angle - square) < kAxisSnap ? square : angle;
}

Vec2 direction(float angle) { return {std::cos(angle), std::sin(angle)}; }

// Points at equal distances, so that slow parts of the line do not weigh more.
std::vector<Vec2> even(const std::vector<Vec2>& in, float step) {
    std::vector<Vec2> out{in[0]};
    float next = step;
    for (size_t i = 1; i < in.size(); ++i) {
        Vec2 d = in[i] - in[i - 1];
        float len = length(d);
        for (; next <= len; next += step) out.push_back(in[i - 1] + d * (next / len));
        next -= len;
    }
    return out;
}

std::optional<std::vector<Vec2>> ellipse(const std::vector<Vec2>& p) {
    // Moments, with each point weighted by the sector that it covers seen from the centre.
    // For an ellipse that is an even weight around it, however stretched it is.
    Vec2 c;
    for (Vec2 q : p) c = c + q * (1.0f / p.size());
    float xx = 0, xy = 0, yy = 0, total = 0;
    std::vector<float> weights(p.size());
    for (size_t i = 0; i < p.size(); ++i) {
        size_t before = (i + p.size() - 1) % p.size(), after = (i + 1) % p.size();
        weights[i] = std::abs(cross(p[i] - c, p[after] - p[before]));
        total += weights[i];
    }
    if (!(total > 0)) return std::nullopt;
    for (size_t i = 0; i < p.size(); ++i) {
        Vec2 q = p[i] - c;
        float w = weights[i] / total;
        xx += w * q.x * q.x, xy += w * q.x * q.y, yy += w * q.y * q.y;
    }
    float middle = (xx + yy) / 2, spread = std::hypot((xx - yy) / 2, xy);
    float angle = snapped(0.5f * std::atan2(2 * xy, xx - yy));
    Vec2 u = direction(angle), v{-u.y, u.x};
    float a = std::sqrt(2 * (middle + spread)), b = std::sqrt(2 * std::max(middle - spread, 0.0f));
    if (b < 0.1f * a) return std::nullopt;
    float sum = 0, squares = 0;
    for (Vec2 q : p) {
        float r = std::hypot(dot(q - c, u) / a, dot(q - c, v) / b);
        sum += r / p.size(), squares += r * r / p.size();
    }
    if (std::sqrt(std::max(squares - sum * sum, 0.0f)) > kEllipseError * sum) return std::nullopt;
    a *= sum, b *= sum;
    if (b > kRoundRatio * a) a = b = (a + b) / 2;
    float start = std::atan2(dot(p[0] - c, v) / b, dot(p[0] - c, u) / a);
    std::vector<Vec2> out;
    constexpr int kSteps = 96;
    for (int i = 0; i <= kSteps; ++i) {
        Vec2 d = direction(start + 2 * kPi * i / kSteps);
        out.push_back(c + u * (a * d.x) + v * (b * d.y));
    }
    out.back() = out.front();
    return out;
}

std::optional<std::vector<Vec2>> straightSided(const std::vector<Vec2>& p, float size, bool sure) {
    size_t far = 0;
    for (size_t i = 0; i < p.size(); ++i)
        if (length(p[i] - p[0]) > length(p[far] - p[0])) far = i;
    // Start at a corner: the point farthest from another one.
    std::vector<Vec2> turned(p.begin() + far, p.end());
    turned.insert(turned.end(), p.begin(), p.begin() + far + 1);
    size_t half = 0;
    for (size_t i = 0; i < turned.size(); ++i)
        if (length(turned[i] - turned[0]) > length(turned[half] - turned[0])) half = i;
    float tolerance = (sure ? kSureSide : kSideTolerance) * size;
    auto corners = simplifyPolyline({turned.begin(), turned.begin() + half + 1}, tolerance);
    auto rest = simplifyPolyline({turned.begin() + half, turned.end()}, tolerance);
    corners.insert(corners.end(), rest.begin() + 1, rest.end() - 1);
    size_t n = corners.size();
    if (n < 3 || n > (sure ? 6u : 8u)) return std::nullopt;

    bool square = n == 4;
    float longest = 0, angle = 0;
    for (size_t i = 0; i < n; ++i) {
        Vec2 in = corners[i] - corners[(i + n - 1) % n], out = corners[(i + 1) % n] - corners[i];
        square = square && std::abs(dot(in, out)) < std::sin(kSquareness) * length(in) * length(out);
        if (length(out) > longest) longest = length(out), angle = std::atan2(out.y, out.x);
    }
    if (square && !sure) {
        Vec2 u = direction(snapped(angle)), v{-u.y, u.x}, c;
        for (Vec2 q : corners) c = c + q * 0.25f;
        float a = 0, b = 0;
        for (Vec2 q : corners) a += std::abs(dot(q - c, u)) / 4, b += std::abs(dot(q - c, v)) / 4;
        corners = {c - u * a - v * b, c + u * a - v * b, c + u * a + v * b, c - u * a + v * b};
    }
    corners.push_back(corners.front());
    return corners;
}

std::optional<Figure> correct(const std::vector<Vec2>& drawn, bool sure) {
    if (drawn.size() < 2) return std::nullopt;
    float total = 0;
    Vec2 low = drawn[0], high = drawn[0];
    for (size_t i = 1; i < drawn.size(); ++i) {
        total += length(drawn[i] - drawn[i - 1]);
        low = {std::min(low.x, drawn[i].x), std::min(low.y, drawn[i].y)};
        high = {std::max(high.x, drawn[i].x), std::max(high.y, drawn[i].y)};
    }
    if (total < (sure ? kMinSure : kMinLength)) return std::nullopt;
    float size = length(high - low);
    Vec2 a = drawn.front(), b = drawn.back(), d = b - a;
    float across = length(d);
    if (across > kClosedGap * size) {
        float bow = 0;
        for (Vec2 p : drawn) bow = std::max(bow, std::abs(cross(p - a, d)) / across);
        // Keep the ends where they are, since they may join other ink.
        if (bow <= (sure ? kSureBow : kLineBow) * across && total <= 1.2f * across) return Figure{{a, b}};
        if (!sure) return std::nullopt;
        auto corners = simplifyPolyline(drawn, kSureOpenSide * size);
        if (corners.size() < 3 || corners.size() > 4) return std::nullopt;
        for (size_t i = 1; i + 1 < corners.size(); ++i) {
            Vec2 in = corners[i] - corners[i - 1], out = corners[i + 1] - corners[i];
            if (dot(in, out) > kSureTurnCosine * length(in) * length(out)) return std::nullopt;
        }
        return Figure{std::move(corners)};
    }
    if (sure && size < kMinSureClosed) return std::nullopt;
    std::vector<Vec2> p = even(drawn, std::max(total / 200, 0.5f));
    if (auto round = ellipse(p)) return Figure{std::move(*round), true};
    if (auto sides = straightSided(p, size, sure)) return Figure{std::move(*sides)};
    return std::nullopt;
}
}  // namespace

std::optional<Figure> correctLine(const std::vector<Vec2>& drawn) { return correct(drawn, false); }
std::optional<Figure> recogniseLine(const std::vector<Vec2>& drawn) { return correct(drawn, true); }
