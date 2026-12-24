#include "render/icon.h"

#include <cmath>
#include <cstdlib>

namespace {
// Line drawings on a field of 24 by 24. "M x y" moves, "L x y ..." draws on through
// points, "Z" returns to where it moved, "C x y r" is a circle, "A x y r from to" an arc in
// degrees (0 right, 90 down), and "D x y" a dot.
const char* shapeOf(Icon icon) {
    switch (icon) {
        case Icon::Draw: return "M4 20 L5 15 16 4 20 8 9 19 Z M13.5 6.5 L17.5 10.5";
        case Icon::Erase: return "M9 20 L3.5 14.5 14 4 20.5 10.5 11 20 Z M8.5 9.5 L15 16 M11 20 L21 20";
        case Icon::Fill: return "M4 12 L12 4 20 12 12 20 Z M4 12 L20 12 M7 15 L17 15 M10 18 L14 18";
        case Icon::Pull: return "M3 13 L10 10 17 13 10 16 Z M3 13 L3 18 10 21 17 18 17 13 M10 16 L10 21 M10 8 L10 2 M7 5 L10 2 13 5";
        case Icon::Surface: return "M3 9 L6 6.5 9 6 12 8 15 10 18 9.5 21 7 M3 18 L6 15.5 9 15 12 17 15 19 18 18.5 21 16 M3 9 L3 18 M21 7 L21 16 M12 8 L12 17";
        case Icon::Select: return "M4 9 L4 4 9 4 M15 4 L20 4 20 9 M20 13 L20 14 M4 15 L4 20 9 20 M11 10 L20 13.5 16 15.5 14 20 Z";
        case Icon::Sketches: return "M4 4 L10 4 10 10 4 10 Z M14 4 L20 4 20 10 14 10 Z M4 14 L10 14 10 20 4 20 Z M14 14 L20 14 20 20 14 20 Z";
        case Icon::Undo: return "M8 4 L4 8 8 12 M4 8 L14 8 A14 13.5 5.5 -90 90 M14 19 L7 19";
        case Icon::Redo: return "M16 4 L20 8 16 12 M20 8 L10 8 A10 13.5 5.5 90 270 M10 19 L17 19";
        case Icon::Snap: return "M5 4 L5 12 A12 12 7 0 180 M19 12 L19 4 M5 4 L9 4 9 12 A12 12 3 0 180 M15 12 L15 4 19 4 M5 8 L9 8 M15 8 L19 8";
        case Icon::Mirror: return "M12 3 L12 6 M12 9 L12 12 M12 15 L12 18 M12 20.5 L12 21 M9 6 L9 18 3 18 Z M15 6 L15 18 21 18 Z";
        case Icon::View: return "M2 12 L6 7.5 12 5.5 18 7.5 22 12 18 16.5 12 18.5 6 16.5 Z C12 12 3";
        case Icon::Export: return "M12 15 L12 3 M8 7 L12 3 16 7 M5 11 L5 20 19 20 19 11";
        case Icon::Help: return "C12 12 9 M9.3 9.5 L10 8 11.3 7.2 13 7.3 14.4 8.4 14.6 10 13.6 11.5 12 12.8 12 14 D12 16.8";
        case Icon::Perspective: return "M3 3 L21 3 21 21 3 21 Z M9 9 L15 9 15 15 9 15 Z M3 3 L9 9 M21 3 L15 9 M21 21 L15 15 M3 21 L9 15";
        case Icon::Grid: return "M7 5 L17 5 22 19 2 19 Z M12 5 L12 19 M5.4 9.5 L18.6 9.5 M3.8 14 L20.2 14";
        case Icon::Depth: return "M3 18 L21 18 M3 18.7 L21 18.7 M3 17.3 L21 17.3 M5 12 L19 12 M7 7 L9 7 M11 7 L13 7 M15 7 L17 7";
        case Icon::Light: return "C12 12 4 M12 2 L12 4.5 M12 19.5 L12 22 M2 12 L4.5 12 M19.5 12 L22 12 M5 5 L6.7 6.7 M17.3 17.3 L19 19 M5 19 L6.7 17.3 M17.3 6.7 L19 5";
        case Icon::Fit: return "M4 9 L4 4 9 4 M15 4 L20 4 20 9 M20 15 L20 20 15 20 M9 20 L4 20 4 15 M9 9 L15 9 15 15 9 15 Z";
        case Icon::Home: return "M3 12 L12 4 21 12 M6 10 L6 20 18 20 18 10";
        case Icon::Dots: return "D5 5 D12 5 D19 5 D5 12 D12 12 D19 12 D5 19 D12 19 D19 19";
        case Icon::Copy: return "M9 9 L20 9 20 20 9 20 Z M15 9 L15 4 4 4 4 15 9 15";
        case Icon::Delete: return "M4 7 L20 7 M9 7 L9 4 15 4 15 7 M6 7 L7 20 17 20 18 7 M10 11 L10 16 M14 11 L14 16";
        case Icon::Turn: return "A12 13 7.5 -180 90 M16 9 L19.5 13 23 9";
        case Icon::Flip: return "M12 3 L12 21 M8 8 L4 12 8 16 M4 12 L20 12 M16 8 L20 12 16 16";
        case Icon::All: return "M4 4 L20 4 20 20 4 20 Z M8 12 L11 15 16 9";
        case Icon::None: return "M4 4 L20 4 20 20 4 20 Z M9 9 L15 15 M15 9 L9 15";
        case Icon::Picture: return "M3 5 L21 5 21 19 3 19 Z M3 16 L9 10 14 16 17 13 21 17 C16 9 1.4";
        case Icon::Model: return "M12 2.5 L20.5 7 20.5 17 12 21.5 3.5 17 3.5 7 Z M3.5 7 L12 11.5 20.5 7 M12 11.5 L12 21.5";
        case Icon::Plus: return "M12 4 L12 20 M4 12 L20 12";
        case Icon::Left: return "M15 4 L7 12 15 20";
        case Icon::Right: return "M9 4 L17 12 9 20";
        case Icon::Close: return "M5 5 L19 19 M19 5 L5 19";
        case Icon::Whole: return "M3 15 L7 9 12 14 17 8 21 12 M3 20 L21 20";
    }
    return "";
}
}  // namespace

void drawIcon(Canvas& canvas, Icon icon, Vec2 centre, float size, bool black, bool faint) {
    float k = size / 24, radius = std::max(size / 24 * 0.85f, 1.0f);
    Ink ink;
    ink.white = !black;
    if (faint) ink.densityA = ink.densityB = 0.3f;
    auto at = [&](float x, float y) { return centre + Vec2{x - 12, y - 12} * k; };
    auto line = [&](Vec2 a, Vec2 b) { canvas.line(a, radius, b, radius, ink); };
    auto arc = [&](float x, float y, float r, float from, float to) {
        constexpr int kSteps = 28;
        auto on = [&](int i) {
            float a = radians(from + (to - from) * i / kSteps);
            return at(x + r * std::cos(a), y + r * std::sin(a));
        };
        for (int i = 0; i < kSteps; ++i) line(on(i), on(i + 1));
    };
    const char* s = shapeOf(icon);
    char command = 0;
    Vec2 first, last;
    auto number = [&] {
        char* end = nullptr;
        float v = std::strtof(s, &end);
        s = end;
        return v;
    };
    while (*s) {
        if (*s == ' ') {
            ++s;
            continue;
        }
        if (*s >= 'A' && *s <= 'Z') {
            command = *s++;
            if (command == 'Z') line(last, first);
            continue;
        }
        float x = number(), y = number();
        Vec2 p = at(x, y);
        if (command == 'L') line(last, p);
        if (command == 'M') first = p;
        if (command == 'D') canvas.line(p, radius * 1.6f, p, radius * 1.6f, ink);
        if (command == 'C') arc(x, y, number(), 0, 360);
        if (command == 'A') {
            float r = number(), from = number();
            arc(x, y, r, from, number());
        }
        last = p;
    }
}
