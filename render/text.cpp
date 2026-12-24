#include <algorithm>
#include <cmath>

#include "render/canvas.h"
#include "render/font_data.h"

namespace {
const FontData& dataOf(Font font) { return kFonts[static_cast<int>(font)]; }
const Glyph& glyphOf(const FontData& data, char c) { return data.glyphs[c < 32 || c > 126 ? 0 : c - 32]; }
bool inked(const FontData& data, const Glyph& g, int x, int y) {
    return data.bits[g.offset + y * ((g.width + 7) / 8) + x / 8] >> (7 - x % 8) & 1;
}
}  // namespace

int textWidth(const std::string& s, Font font) {
    int width = 0;
    for (char c : s) width += glyphOf(dataOf(font), c).advance;
    return width;
}

int textHeight(Font font) { return dataOf(font).height; }

void Canvas::text(int x, int y, const std::string& s, Font font, bool black) {
    const FontData& data = dataOf(font);
    for (char c : s) {
        const Glyph& g = glyphOf(data, c);
        Rect r{std::max(x + g.x, 0), std::max(y + g.y, 0), std::min(x + g.x + g.width, width_),
               std::min(y + g.y + g.height, height_)};
        for (int py = r.y0; py < r.y1; ++py)
            for (int px = r.x0; px < r.x1; ++px)
                if (inked(data, g, px - x - g.x, py - y - g.y))
                    pixels_[static_cast<size_t>(py) * width_ + px] = black ? 0 : 255;
        markDirty(r);
        x += g.advance;
    }
}

void Canvas::slantedText(Vec2 at, Vec2 right, Vec2 down, const std::string& s) {
    const FontData& data = dataOf(Font::Title);
    float area = cross(right, down);
    if (std::abs(area) < 1e-6f) return;
    for (char c : s) {
        const Glyph& g = glyphOf(data, c);
        Vec2 corner = at + right * g.x + down * g.y, w = right * g.width, h = down * g.height;
        float x0 = corner.x + std::min(w.x, 0.0f) + std::min(h.x, 0.0f), x1 = corner.x + std::max(w.x, 0.0f) + std::max(h.x, 0.0f);
        float y0 = corner.y + std::min(w.y, 0.0f) + std::min(h.y, 0.0f), y1 = corner.y + std::max(w.y, 0.0f) + std::max(h.y, 0.0f);
        Rect r{std::max(int(x0), 0), std::max(int(y0), 0), std::min(int(x1) + 2, width_), std::min(int(y1) + 2, height_)};
        for (int py = r.y0; py < r.y1; ++py)
            for (int px = r.x0; px < r.x1; ++px) {
                // Several places in each pixel, since the letters are made smaller.
                int hits = 0;
                for (int k = 0; k < 9; ++k) {
                    Vec2 off = Vec2{px + (k % 3 - 1) / 3.0f, py + (k / 3 - 1) / 3.0f} - corner;
                    int x = static_cast<int>(std::floor(cross(off, down) / area));
                    int y = static_cast<int>(std::floor(cross(right, off) / area));
                    hits += x >= 0 && y >= 0 && x < g.width && y < g.height && inked(data, g, x, y);
                }
                if (hits >= 4) pixels_[static_cast<size_t>(py) * width_ + px] = 0;
            }
        markDirty(r);
        at = at + right * g.advance;
    }
}
