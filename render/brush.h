#pragma once
#include "core/brush.h"

// How a brush marks the paper at one point of a stroke.
struct Mark {
    float radius;  // pixels
    float density;
    bool grain;
};
// `size` is the width multiple in pixels; 1 is the brush's own size.
Mark markOf(Brush brush, float pressure, float size);
