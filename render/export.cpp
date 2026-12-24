#include "render/export.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <fstream>

#include "render/brush.h"

namespace {
uint32_t crc(const std::string& data) {
    static const auto table = [] {
        std::array<uint32_t, 256> t{};
        for (uint32_t n = 0; n < 256; ++n) {
            uint32_t c = n;
            for (int k = 0; k < 8; ++k) c = c & 1 ? 0xEDB88320u ^ c >> 1 : c >> 1;
            t[n] = c;
        }
        return t;
    }();
    uint32_t c = ~0u;
    for (unsigned char b : data) c = table[(c ^ b) & 255] ^ c >> 8;
    return ~c;
}

std::string big(uint32_t v) {
    return {static_cast<char>(v >> 24), static_cast<char>(v >> 16), static_cast<char>(v >> 8), static_cast<char>(v)};
}

std::string chunk(const std::string& type, const std::string& data) {
    std::string body = type + data;
    return big(static_cast<uint32_t>(data.size())) + body + big(crc(body));
}

// Triangles of a flat outline that may be hollow, by cutting off ears.
std::vector<std::array<size_t, 3>> triangles(const std::vector<Vec3>& outline) {
    Vec3 n = outlineNormal(outline);
    Vec3 u = normalize(std::abs(n.x) < 0.7f ? cross(n, {1, 0, 0}) : cross(n, {0, 1, 0})), v = cross(n, u);
    std::vector<Vec2> flat;
    std::vector<size_t> left;
    for (size_t i = 0; i < outline.size(); ++i) flat.push_back({dot(outline[i], u), dot(outline[i], v)}), left.push_back(i);
    std::vector<std::array<size_t, 3>> out;
    while (left.size() > 3) {
        size_t k = left.size(), ear = 0;
        bool found = false;
        for (size_t i = 0; i < k && !found; ++i) {
            Vec2 a = flat[left[(i + k - 1) % k]], b = flat[left[i]], c = flat[left[(i + 1) % k]];
            if (cross(b - a, c - b) <= 0) continue;
            bool empty = true;
            for (size_t j = 0; j < k && empty; ++j) {
                if (j == i || j == (i + 1) % k || j == (i + k - 1) % k) continue;
                Vec2 p = flat[left[j]];
                empty = !(cross(b - a, p - a) >= 0 && cross(c - b, p - b) >= 0 && cross(a - c, p - c) >= 0);
            }
            if (empty) ear = i, found = true;
        }
        // An outline that crosses itself has no ears at some point; cut anywhere then.
        out.push_back({left[(ear + k - 1) % k], left[ear], left[(ear + 1) % k]});
        left.erase(left.begin() + static_cast<long>(ear));
    }
    if (left.size() == 3) out.push_back({left[0], left[1], left[2]});
    return out;
}

class Obj {
public:
    std::string text;
    size_t vertices = 0;

    size_t vertex(Vec3 p) {
        add("v %.5f %.5f %.5f\n", p.x, p.y, p.z);
        return ++vertices;
    }
    void face(size_t a, size_t b, size_t c) { add("f %zu %zu %zu\n", a, b, c); }
    void face(size_t a, size_t b, size_t c, size_t d) { add("f %zu %zu %zu %zu\n", a, b, c, d); }
    template <typename... T>
    void add(const char* format, T... values) {
        char line[128];
        std::snprintf(line, sizeof line, format, values...);
        text += line;
    }

    void tube(const Stroke& stroke) {
        constexpr int kSides = 6;
        auto radius = [&](const StrokePoint& p) { return markOf(stroke.brush, p.pressure, 1).radius * stroke.size; };
        // Points no closer than the ink is wide.
        std::vector<StrokePoint> path{stroke.points[0]};
        for (size_t i = 1; i < stroke.points.size(); ++i) {
            const StrokePoint& p = stroke.points[i];
            float gap = length(p.position - path.back().position);
            if (gap > 1.5f * radius(p) || (i + 1 == stroke.points.size() && gap > 0)) path.push_back(p);
        }
        if (path.size() == 1) {  // a dot
            path.push_back(path[0]);
            path[1].position = path[1].position + Vec3{0, radius(path[0]), 0};
        }
        Vec3 side;
        size_t before = 0;
        for (size_t i = 0; i < path.size(); ++i) {
            Vec3 along = normalize(path[std::min(i + 1, path.size() - 1)].position - path[i ? i - 1 : 0].position);
            // Carried along, so that the tube does not twist.
            side = side - along * dot(side, along);
            if (length(side) < 1e-3f) side = std::abs(along.y) < 0.9f ? cross(along, {0, 1, 0}) : cross(along, {1, 0, 0});
            side = normalize(side);
            Vec3 other = cross(along, side);
            size_t first = vertices + 1;
            for (int k = 0; k < kSides; ++k) {
                float a = 2 * kPi * k / kSides;
                vertex(path[i].position + (side * std::cos(a) + other * std::sin(a)) * radius(path[i]));
            }
            if (i)
                for (size_t k = 0; k < kSides; ++k) {
                    size_t next = (k + 1) % kSides;
                    face(before + k, before + next, first + next, first + k);
                }
            if (i == 0 || i + 1 == path.size())
                for (size_t k = 1; k + 1 < kSides; ++k) {
                    if (i) face(first, first + k, first + k + 1);
                    else face(first, first + k + 1, first + k);
                }
            before = first;
        }
    }

    void shape(const Shape& s) {
        size_t n = s.outline.size(), near = vertices + 1, far = near + n;
        for (Vec3 p : s.outline) vertex(p);
        if (s.swept())
            for (Vec3 p : s.outline) vertex(p + s.extrusion);
        // Which way the outline turns, seen from where it is swept to.
        bool along = s.closed && dot(outlineNormal(s.outline), s.extrusion) >= 0;
        if (s.closed)
            for (auto [a, b, c] : triangles(s.outline)) {
                if (!s.swept()) {
                    face(near + a, near + b, near + c);
                    continue;
                }
                if (!along) std::swap(b, c);
                face(near + a, near + c, near + b);
                face(far + a, far + b, far + c);
            }
        for (size_t i = 0; i < s.walls(); ++i) {
            size_t j = (i + 1) % n;
            if (along || !s.closed) face(near + i, near + j, far + j, far + i);
            else face(near + j, near + i, far + i, far + j);
        }
    }
};
}  // namespace

std::string encodePng(const Canvas& canvas) {
    std::string pixels;  // one bit each, with a filter byte before every row
    for (int y = 0; y < canvas.height(); ++y) {
        const uint8_t* row = canvas.row(y);
        pixels += '\0';
        for (int x = 0; x < canvas.width(); x += 8) {
            int bits = 0;
            for (int k = 0; k < 8; ++k) bits = bits << 1 | (x + k < canvas.width() && row[x + k] != 0);
            pixels += static_cast<char>(bits);
        }
    }
    // Stored without compression.
    std::string z = "\x78\x01";
    uint32_t a = 1, b = 0;
    for (size_t at = 0; at < pixels.size(); at += 65535) {
        size_t n = std::min<size_t>(pixels.size() - at, 65535);
        z += static_cast<char>(at + n == pixels.size());
        for (size_t v : {n, ~n}) z += static_cast<char>(v), z += static_cast<char>(v >> 8);
        z.append(pixels, at, n);
    }
    for (unsigned char c : pixels) a = (a + c) % 65521, b = (b + a) % 65521;
    z += big(b << 16 | a);
    std::string header = big(static_cast<uint32_t>(canvas.width())) + big(static_cast<uint32_t>(canvas.height()));
    header += std::string("\x01\x00\x00\x00\x00", 5);
    return "\x89PNG\r\n\x1a\n" + chunk("IHDR", header) + chunk("IDAT", z) + chunk("IEND", "");
}

std::string encodeObj(const Document& document, const std::string& materials) {
    Obj obj;
    obj.text = "# Orbiline. y is up.\nmtllib " + materials + "\n";
    if (!document.strokes().empty()) obj.text += "o ink\nusemtl ink\n";
    for (const Stroke& stroke : document.strokes()) obj.tube(stroke);
    for (size_t i = 0; i < document.shapes().size(); ++i) {
        obj.add("o shape%zu\nusemtl grey%d\n", i + 1, document.shapes()[i].tone);
        obj.shape(document.shapes()[i]);
    }
    return obj.text;
}

std::string objMaterials() {
    std::string out = "newmtl ink\nKd 0 0 0\n";
    for (int i = 0; i < kToneCount; ++i) {
        char line[80];
        float v = 1 - kTones[i];
        std::snprintf(line, sizeof line, "newmtl grey%d\nKd %.2f %.2f %.2f\n", i, v, v, v);
        out += line;
    }
    return out;
}

bool writeFile(const std::string& path, const std::string& data) {
    std::string temporary = path + ".tmp";
    {
        std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
        out.write(data.data(), static_cast<std::streamsize>(data.size()));
        out.close();
        if (!out) {
            std::remove(temporary.c_str());
            return false;
        }
    }
    return std::rename(temporary.c_str(), path.c_str()) == 0;
}
