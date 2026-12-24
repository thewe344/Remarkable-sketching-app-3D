# Orbiline

A 3D line sketching app for the reMarkable 2. Draw, turn the sketch with a finger, and
draw on from the new side. Any line can be stretched into a surface to draw on.

**Status:** runs on a reMarkable 2 with OS 3.27.3.0. Version 0.7, with its new interface,
has been tested on a PC and as an ARM build under emulation, not yet on a tablet.

## Desktop: build and run

Needs CMake 3.16+, a C++17 compiler and SDL2
(`apt install cmake g++ libsdl2-dev`, or `brew install cmake sdl2`).

    cmake -S . -B build
    cmake --build build
    ./build/orbiline

Tests: `ctest --test-dir build --output-on-failure`. They do not need SDL2 if you
configure with `-DORBILINE_DESKTOP=OFF`.

## reMarkable 2: build and install

For OS 3.27 (written for 3.27.3.0). On the tablet you need XOVI with
qt-resource-rebuilder, and **AppLoad v0.5.3**: v0.6.0 changed its patch of the system
UI to that of OS 3.28. After installing them, and after every OS update, run
`/home/root/xovi/rebuild_hashtable` on the tablet before starting XOVI. Without a
hashtab the system UI [crash-loops on 3.27.3](https://github.com/usetrmnl/trmnl-remarkable/issues/19).

The SDK is reMarkable's own, from <https://developer.remarkable.com/links>. There is
none for 3.27.3.0 itself; 3.27.0.97 is the one for the 3.27 series. On x86_64 Linux:

    curl -O https://storage.googleapis.com/remarkable-codex-toolchain/3.27.0.97/rm2/remarkable-production-image-5.7.119-rm2-public-x86_64-toolchain.sh
    sh remarkable-production-image-5.7.119-rm2-public-x86_64-toolchain.sh -y -d ~/rm2-sdk

    . ~/rm2-sdk/environment-setup-cortexa7hf-neon-remarkable-linux-gnueabi
    cmake -S . -B build-rm2 -DORBILINE_RM2=ON -DORBILINE_DESKTOP=OFF
    cmake --build build-rm2

Then, with the tablet on USB (or give `root@address`):

    scripts/deploy.sh --check    # looks only
    scripts/deploy.sh            # installs
    scripts/uninstall.sh         # removes it again

`prebuilt/` holds a build for installing without the SDK, for example from Termux:
`ORBILINE_BUILD=prebuilt sh scripts/deploy.sh root@address`. Rebuild it when the code
changes.

Deploying writes only to `/home/root/xovi/exthome/appload/orbiline`. To close the app,
swipe down from the top centre with a finger and tap the X.

### Measuring

The app logs pen latency after each stroke, and frame rate after each turn of the view:

    ssh root@10.11.99.1 'journalctl -f' | grep orbiline

The latency runs from the pen event to the update being handed to AppLoad. qtfb does
not report when the screen has changed, so the rest needs a slow-motion video.

On a reMarkable 2 with 3.27.3.0 a pen event takes 1.1 ms (median), and each picture of a
turning view 2 to 4 ms. AppLoad passed on only 5 to 8 finger positions per second during a
turn, so Orbiline reads the touchscreen itself, once its positions have been seen to agree
with the window's.

`ORBILINE_REFRESH_MODE` (0 ultra fast, 1 fast, 2 animate, 3 content, 4 UI) and
`ORBILINE_FRAME_MS`, the shortest time between frames of a turn, are set in
`external.manifest.json` in the installed app; tap Reload in AppLoad after a change.

### Limits of AppLoad v0.5.3

- It repaints the whole window whatever area an app reports, because
  `FBController::markedUpdate` divides integers. Orbiline sends exact areas, which later
  versions honour.
- It stops handling a connection for one second after a refresh mode change, or a
  full refresh request, so Orbiline sends those over a second connection.

## Use

The bar on top is about the whole sketch, the dock below about the pen: tools at the
bottom, the options of the tool above them, and a line that says what to do. **Help**
explains it on the tablet.

| Tool | What it does |
| --- | --- |
| Draw | Pen, fineliner, pencil, brush, marker or charcoal, each with its own of four widths |
| Erase | Rubs out ink, except ink hidden behind a surface, with one of three sizes; **Whole lines** takes every line it touches. A tap removes a filled area or solid |
| Select | Tap things, or draw a loop round them. Drag inside the frame to move, the corner handle to resize, the upper one to rotate; or copy, turn a quarter, flip and delete |
| Fill | Tap inside a closed line to fill it, or draw round an area. Tap a surface to change its grey |
| Pull | Drag from a line to pull it straight out: a closed line becomes a solid, an open one a wall |
| Surface | Stretches the next line into a dotted surface to draw on, and turns the view 35 degrees |

The other end of the pen, or its side button, always erases.

| On top | What it does |
| --- | --- |
| Sketches | The gallery: open, copy, delete and bring back |
| Snap | Straight lines become exact and join corners, see below |
| Mirror | New ink and shapes also appear on the other side of the dotted plane |
| View | **Perspective**: far things look smaller. **Grid**: a floor to draw on, under the sketch, or a plane that faces a level view. **Depth**: lines get thinner with distance. **Light**: shades surfaces. **Fit**: brings the sketch, or the selection, onto the screen |
| Export | A picture (PNG) or a 3D model (OBJ, for Blender and others) |

| Finger | Action |
| --- | --- |
| One finger | Rotate, without limit |
| Two fingers | Move; pinch to zoom |
| Double tap | Fit the sketch to the screen |
| Two-finger tap | Undo |
| Three-finger tap | Redo |
| Five fingers | Full screen refresh (AppLoad) |

Fingers are ignored while the pen is near. Buttons work with pen or finger.

### Snap

- Lines and figures become exact, and their corners go to corners and lines that are there.
  A small square marks a corner that the pen has come near.
- Sides that run along one of the three axes on the screen do so in space, also in an
  oblique view or in perspective.
- A figure drawn inside a closed line, like a window in a wall, lies in the same plane.
- Seen from the side, near and far corners coincide; the near ones are taken.
- With the grid on, corners that join nothing go to its dots.
- Selected things move along an axis, or corner to corner, and rotate in steps of 15 degrees.

For a room: draw a wall, press an arrow beside the cube, draw the next wall against the
edge of the first, and so on. Curves and scribbles are left as they are. Without Snap, hold
the pen still at the end of a line to make it exact.

The cube in the corner shows the direction of view. Its arrows turn a quarter to the left,
right, up or down. A tap on a face, an edge or a corner of it looks from there. The view
squares up when you let go within 8 degrees of a straight one.

### Where ink goes

Without anything to snap to, ink goes on the grid if it is on, and otherwise on a flat
sheet that faces you. A line that starts or ends on ink joins it in depth. Ink drawn over a
solid or a filled area lies on it. Solids hide what is behind them.

There is one dotted surface at a time: a new one replaces it, and undo brings the old one
back.

### Files

Sketches save themselves a few seconds after a change, when you go to **Sketches**, and on
closing. They are in `/home/root/.local/share/orbiline` on the tablet, and stay there when
the app is updated or uninstalled. Deleted ones move to `deleted` in that folder, exports
are in `exports`, and `settings` remembers the tools. Sketches do not appear among the
tablet's own documents. Undo history is not saved.

To copy the exports to a phone (Termux) or computer:

    scripts/get-exports.sh root@address

On the desktop: left drag is the pen, with Alt the eraser, right drag one finger, middle
drag two fingers, the wheel zooms, Ctrl+Z and Ctrl+Shift+Z undo and redo, `[` and `]` set
the pen pressure, and Esc quits. Sketches are in `~/.local/share/orbiline`; `ORBILINE_DIR`
changes that.

## Layout

`HANDOFF.md` has the state of the project, what was learned, and what is open.

- `core/`: maths, camera, guides, strokes, selection, undo, finger gestures, the file format, and
  `Session`, which holds the interaction. No platform code.
- `render/`: 1-bit software rasterizer with a dirty rectangle, text, icons, the scene
  drawing and export.
- `app/`: the bars, the gallery, the help page, settings and automatic saving.
- `platform/desktop/`: SDL2 window.
- `platform/rm2/`: qtfb display, evdev pen, and the AppLoad manifest.
- `scripts/`: install, uninstall and fetch exports over SSH.
- `tools/emulate.py`: runs the tablet build on a PC and takes screenshots.
- `tools/make_font.py`: makes the letters from Inter, whose licence (SIL OFL 1.1) is in
  `third_party/inter`.
- `tests/`: unit tests.

The camera is orthographic unless perspective is on: only then is a line swept along the
view direction exactly edge-on in the view it was drawn in.

## Milestones

1. Desktop prototype (done)
2. reMarkable 2 port (done, except measuring the screen's own delay)
3. Finger control of the view, fast drawing while it moves, clean-up afterwards (built)
4. Save and load, eraser, mirror and OBJ export (built)
5. Curved and lofted guides
