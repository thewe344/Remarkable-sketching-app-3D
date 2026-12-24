#pragma once
#include "render/canvas.h"

enum class Icon {
    Draw, Erase, Fill, Pull, Surface, Select, Sketches, Undo, Redo, Snap, Mirror, View, Export, Help,
    Perspective, Grid, Depth, Light, Fit, Home, Dots, Copy, Delete, Turn, Flip, All, None, Picture, Model, Plus,
    Left, Right, Close, Whole
};
// Centred, `size` pixels across. A faint one is drawn in grey.
void drawIcon(Canvas& canvas, Icon icon, Vec2 centre, float size, bool black = true, bool faint = false);
