#pragma once
#include "core/session.h"
#include "render/canvas.h"

// Pen-operated buttons in the bottom left corner, for devices without a keyboard:
// new guide, undo, redo, show or hide the guide, reset the view.
class Toolbar {
public:
    // Handles a pen-down. Returns false if it was not on a button.
    static bool press(Vec2 pixel, Session& session);
    static void draw(const Session& session, Canvas& canvas);
};
