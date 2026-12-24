#include "render/brush.h"

#include <algorithm>
#include <cmath>

Mark markOf(Brush brush, float pressure, float size) {
    float p = std::clamp(pressure, 0.0f, 1.0f);
    switch (brush) {
        case Brush::Fineliner: return {1.3f * size, 1, false};
        case Brush::Pencil: return {(1.3f + 1.2f * p) * size, 0.3f + 0.7f * p, true};
        case Brush::Paint: return {(0.6f + 9 * std::pow(p, 1.6f)) * size, 1, false};
        case Brush::Marker: return {10 * size, 0.3f, false};
        case Brush::Charcoal: return {(7 + 6 * p) * size, 0.1f + 0.75f * p, true};
        case Brush::Pen: break;
    }
    return {(0.8f + 3.2f * p) * size, 1, false};
}
