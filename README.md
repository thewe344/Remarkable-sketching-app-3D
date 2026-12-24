# Orbiline

A 3D line sketching app for the reMarkable 2. Draw a line, and it is swept away from
you into a guide surface; draw on that surface, then turn the sketch around.

**Status: milestone 1, the desktop prototype.** It does not run on the tablet yet.

## Build and run

Needs CMake 3.16+, a C++17 compiler and SDL2
(`apt install cmake g++ libsdl2-dev`, or `brew install cmake sdl2`).

    cmake -S . -B build
    cmake --build build
    ./build/orbiline

Tests: `ctest --test-dir build --output-on-failure`. They do not need SDL2 if you
configure with `-DORBILINE_DESKTOP=OFF`.

## Use

1. Draw a line. It becomes a guide, and the view turns 35 degrees to show it.
2. Draw on the guide. A stroke breaks where the pen leaves the guide or crosses to
   a part of it at another depth.
3. Orbit with the right mouse button. Press G to draw another guide.

| Input | Action |
| --- | --- |
| Left drag | Pen |
| Right drag, Shift + left drag | Orbit |
| Wheel, `+` / `-` | Zoom |
| `G` | Draw a new guide; again to keep the current one |
| `H` | Show or hide the guide |
| Ctrl+Z | Undo |
| Ctrl+Shift+Z, Ctrl+Y | Redo |
| `[` / `]` | Pen pressure (a mouse has none) |
| `R` | Reset the view |
| Esc | Quit |

## Layout

- `core/`: maths, camera, guides, strokes, undo, and `Session`, which holds the
  interaction. No platform code.
- `render/`: 1-bit software rasterizer with a dirty rectangle, and the scene drawing.
- `platform/desktop/`: SDL2 window.
- `tests/`: unit tests.

The camera is orthographic: only then is a line swept along the view direction
exactly edge-on in the view it was drawn in. One guide is active at a time; making a
new one replaces it, and undo brings the old one back.

## Milestones

1. Desktop prototype: camera, extruded guide, ray hits, strokes, undo (done)
2. reMarkable 2 port through XOVI and AppLoad (qtfb): display and pen, with latency
   and frame rate measured; deploy and uninstall scripts
3. Touch orbit and zoom, with fast and full-quality refresh
4. Eraser, mirror, save and load, OBJ export
5. Curved and lofted guides
