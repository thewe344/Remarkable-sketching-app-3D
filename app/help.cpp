#include "app/help.h"

#include "render/icon.h"

namespace {
struct Entry {
    Icon icon;
    const char* title;
    const char* lines[3];
};
const Entry kTools[] = {
    {Icon::Draw, "Draw", {"Six brushes and four widths.", "Hold still at the end of a line", "to make it exact."}},
    {Icon::Erase, "Erase", {"Rubs out ink. The other end of", "the pen always erases.", ""}},
    {Icon::Select, "Select", {"Tap things or loop round them.", "Drag to move, or copy, turn,", "flip, resize and delete them."}},
    {Icon::Fill, "Fill", {"Turns a closed line into a", "surface that hides what is", "behind it."}},
    {Icon::Pull, "Pull", {"Drags a line out: a square", "becomes a box, a circle a", "cylinder."}},
    {Icon::Surface, "Surface", {"Stretches a line into a dotted", "surface to draw on.", ""}},
};
const Entry kRest[] = {
    {Icon::Snap, "Snap", {"Straight lines become exact and", "join the corners that are there.", ""}},
    {Icon::Mirror, "Mirror", {"Draws on both sides of the", "dotted plane at once.", ""}},
    {Icon::Perspective, "View: Perspective", {"Far things look smaller, as in", "a photo.", ""}},
    {Icon::Grid, "View: Grid", {"A floor to draw on. Lines snap", "to its dots.", ""}},
    {Icon::Export, "Export", {"Saves a picture, or a 3D model", "for Blender and other apps.", ""}},
    {Icon::Sketches, "Sketches", {"Everything is saved by itself.", "Copy, delete and open here.", ""}},
};
struct Pair {
    const char *what, *does;
};
const Pair kFingers[] = {
    {"One finger", "turns the sketch"},      {"Two fingers", "move and zoom it"},
    {"Double tap", "fits it to the screen"}, {"Two-finger tap", "undoes"},
    {"Three-finger tap", "redoes"},          {"Cube, arrows", "turn a quarter"},
};
const char* kRoom[] = {
    "1.  Draw a rectangle: the back wall.",
    "2.  Tap an arrow beside the cube.",
    "3.  Draw the next wall from the edge of the first. It joins by itself.",
    "4.  Use Fill to make walls solid, and Pull for furniture.",
};

void entry(Canvas& canvas, int x, int y, const Entry& e) {
    drawIcon(canvas, e.icon, {x + 36.0f, y + 36.0f}, 64);
    canvas.text(x + 100, y, e.title, Font::Body);
    canvas.fill({x + 100, y + 31, x + 100 + textWidth(e.title, Font::Body), y + 33}, true);
    for (int i = 0; i < 3; ++i) canvas.text(x + 100, y + 48 + i * 34, e.lines[i], Font::Small);
}
}  // namespace

void drawHelp(Canvas& canvas) {
    canvas.clear();
    const int left = 50, right = canvas.width() / 2 + 20;
    int y = 44;
    for (int i = 0; i < 6; ++i) {
        entry(canvas, left, y + i * 156, kTools[i]);
        entry(canvas, right, y + i * 156, kRest[i]);
    }
    y += 6 * 156 + 6;
    canvas.fill({left, y, canvas.width() - left, y + 2}, true);
    y += 34;
    for (int i = 0; i < 6; ++i) {
        int x = i % 2 ? right : left, line = y + i / 2 * 46;
        canvas.text(x, line, kFingers[i].what, Font::Body);
        canvas.text(x + 280, line, kFingers[i].does, Font::Body);
    }
    y += 3 * 46 + 8;
    canvas.fill({left, y, canvas.width() - left, y + 2}, true);
    y += 34;
    canvas.text(left, y, "Try it: build a room", Font::Body);
    for (int i = 0; i < 4; ++i) canvas.text(left, y + 50 + i * 38, kRoom[i], Font::Small);
    canvas.text(left, y + 50 + 4 * 38 + 14, "To close the app, swipe down from the top edge and tap the X.", Font::Small);
}
