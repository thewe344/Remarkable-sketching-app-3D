#include "core/file.h"

#include <fcntl.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>

// Layout, all fields 32 bits:
//   "ORBL", version
//   yaw, pitch, scale, target xyz
//   guide present (0 or 1); if so: origin, u, v, axis (xyz each), half depth,
//     profile point count, then x y for each
//   stroke count; for each: brush, size, point count, then position xyz, normal xyz, pressure
//   shape count; for each: closed (0 or 1), tone, extrusion xyz, point count, then xyz
// Version 1 has no brush and size, and no shapes.
namespace {
constexpr char kMagic[] = "ORBL";
constexpr uint32_t kVersion = 2;

static_assert(sizeof(float) == 4 && __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__);

class Writer {
public:
    std::string data;
    void u32(uint32_t v) { raw(&v); }
    void f32(float v) { raw(&v); }
    void vec(Vec3 v) { f32(v.x), f32(v.y), f32(v.z); }

private:
    void raw(const void* p) { data.append(static_cast<const char*>(p), 4); }
};

class Reader {
public:
    explicit Reader(const std::string& data) : data_(data) {}
    bool ok = true;

    uint32_t u32() { return raw<uint32_t>(); }
    float f32() {
        float v = raw<float>();
        if (!std::isfinite(v)) ok = false;
        return ok ? v : 0;
    }
    Vec3 vec() {
        float x = f32(), y = f32(), z = f32();
        return {x, y, z};
    }
    // A choice out of `count`.
    uint32_t choice(uint32_t count) {
        uint32_t v = u32();
        if (v >= count) ok = false;
        return ok ? v : 0;
    }
    // A count of items of at least this many bytes, checked against what is left, so
    // that damaged data cannot ask for huge allocations.
    uint32_t count(size_t itemSize) {
        uint32_t n = u32();
        if (n > (data_.size() - at_) / itemSize) ok = false;
        return ok ? n : 0;
    }
    bool atEnd() const { return at_ == data_.size(); }

private:
    template <typename T>
    T raw() {
        T v{};
        if (!ok || data_.size() - at_ < 4) {
            ok = false;
            return v;
        }
        std::memcpy(&v, data_.data() + at_, 4);
        at_ += 4;
        return v;
    }

    const std::string& data_;
    size_t at_ = 0;
};
}  // namespace

Sketch Sketch::from(const Document& document, const Camera& c) {
    Sketch s;
    s.document = Document(document.strokes(), document.guide(), document.shapes());
    s.yaw = c.yaw();
    s.pitch = c.pitch();
    s.scale = c.scale() / std::min(c.width(), c.height());
    s.target = c.target();
    return s;
}

Camera Sketch::camera(int width, int height) const {
    Camera c(width, height);
    c.setAngles(yaw, pitch);
    c.setScale(scale * std::min(width, height));
    c.setTarget(target);
    return c;
}

std::string encodeSketch(const Sketch& s) {
    Writer w;
    w.data = std::string(kMagic, 4);
    w.u32(kVersion);
    w.f32(s.yaw), w.f32(s.pitch), w.f32(s.scale), w.vec(s.target);
    const auto& guide = s.document.guide();
    w.u32(guide ? 1 : 0);
    if (guide) {
        w.vec(guide->origin), w.vec(guide->u), w.vec(guide->v), w.vec(guide->axis);
        w.f32(guide->halfDepth);
        w.u32(static_cast<uint32_t>(guide->profile.size()));
        for (Vec2 p : guide->profile) w.f32(p.x), w.f32(p.y);
    }
    w.u32(static_cast<uint32_t>(s.document.strokes().size()));
    for (const Stroke& stroke : s.document.strokes()) {
        w.u32(static_cast<uint32_t>(stroke.brush));
        w.f32(stroke.size);
        w.u32(static_cast<uint32_t>(stroke.points.size()));
        for (const StrokePoint& p : stroke.points)
            w.vec(p.position), w.vec(p.normal), w.f32(p.pressure);
    }
    w.u32(static_cast<uint32_t>(s.document.shapes().size()));
    for (const Shape& shape : s.document.shapes()) {
        w.u32(shape.closed ? 1 : 0);
        w.u32(static_cast<uint32_t>(shape.tone));
        w.vec(shape.extrusion);
        w.u32(static_cast<uint32_t>(shape.outline.size()));
        for (Vec3 p : shape.outline) w.vec(p);
    }
    return std::move(w.data);
}

std::optional<Sketch> decodeSketch(const std::string& data) {
    if (data.compare(0, 4, kMagic) != 0) return std::nullopt;
    Reader r(data);
    r.u32();
    uint32_t version = r.u32();
    if (version < 1 || version > kVersion) return std::nullopt;
    Sketch s;
    s.yaw = r.f32(), s.pitch = r.f32(), s.scale = r.f32(), s.target = r.vec();
    std::optional<ExtrudedGuide> guide;
    if (r.choice(2)) {
        guide.emplace();
        guide->origin = r.vec(), guide->u = r.vec(), guide->v = r.vec(), guide->axis = r.vec();
        guide->halfDepth = r.f32();
        guide->profile.resize(r.count(8));
        for (Vec2& p : guide->profile) p.x = r.f32(), p.y = r.f32();
        if (guide->profile.empty() || guide->halfDepth <= 0) return std::nullopt;
    }
    std::vector<Stroke> strokes(r.count(4));
    for (Stroke& stroke : strokes) {
        // Version 1 was only ever used on a screen 1404 pixels wide.
        stroke.size = 1 / (s.scale * 1404);
        if (version > 1) {
            stroke.brush = static_cast<Brush>(r.choice(kBrushes));
            stroke.size = r.f32();
        }
        stroke.points.resize(r.count(28));
        for (StrokePoint& p : stroke.points)
            p.position = r.vec(), p.normal = r.vec(), p.pressure = r.f32();
        if (stroke.points.empty()) return std::nullopt;
    }
    std::vector<Shape> shapes(version > 1 ? r.count(24) : 0);
    for (Shape& shape : shapes) {
        shape.closed = r.choice(2);
        shape.tone = static_cast<int>(r.choice(kToneCount));
        shape.extrusion = r.vec();
        shape.outline.resize(r.count(12));
        for (Vec3& p : shape.outline) p = r.vec();
        if (shape.outline.size() < (shape.closed ? 3u : 2u)) return std::nullopt;
    }
    if (!r.ok || !r.atEnd() || !(s.scale > 0)) return std::nullopt;
    s.document = Document(std::move(strokes), std::move(guide), std::move(shapes));
    return s;
}

bool saveSketch(const std::string& path, const Sketch& sketch) {
    std::string data = encodeSketch(sketch);
    std::string temporary = path + ".tmp";
    int fd = open(temporary.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
    if (fd < 0) return false;
    size_t done = 0;
    while (done < data.size()) {
        ssize_t n = write(fd, data.data() + done, data.size() - done);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) break;
        done += static_cast<size_t>(n);
    }
    bool ok = done == data.size() && fsync(fd) == 0;
    ok = close(fd) == 0 && ok;
    ok = ok && std::rename(temporary.c_str(), path.c_str()) == 0;
    if (!ok) unlink(temporary.c_str());
    return ok;
}

std::optional<Sketch> loadSketch(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return std::nullopt;
    std::string data{std::istreambuf_iterator<char>(in), {}};
    return decodeSketch(data);
}
