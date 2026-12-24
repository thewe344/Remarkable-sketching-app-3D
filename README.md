# Orbiline

A 3D line sketching app for the reMarkable 2. Draw a line, and it is swept away from
you into a guide surface; draw on that surface, then turn the sketch around.

**Status:** the desktop prototype is done (milestone 1). The reMarkable 2 port
(milestone 2) runs against AppLoad's own server code on a PC; it has not been tried or
measured on a tablet yet.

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
"pen down at ...; window says ..." should show nearly equal positions; if not, the pen
axes are wrong for this device.

`ORBILINE_REFRESH_MODE` (0 ultra fast, 1 fast, 2 animate, 3 content, 4 UI) and
`ORBILINE_FRAME_MS`, the shortest time between frames of a turn, are set in
`external.manifest.json` in the installed app; tap Reload in AppLoad after a change.

### Limits of AppLoad v0.5.3

- It repaints the whole window whatever area an app reports, because
  `FBController::markedUpdate` divides integers. Orbiline sends exact areas, which later
  versions honour.
- It stops handling a connection for one second after a refresh mode change, so
  Orbiline sets the mode once, at the start.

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

The buttons at the bottom left do the same with the pen: new guide, undo, redo, show or
hide the guide, reset the view.

## Layout

- `core/`: maths, camera, guides, strokes, undo, and `Session`, which holds the
  interaction. No platform code.
- `render/`: 1-bit software rasterizer with a dirty rectangle, and the scene drawing.
- `platform/desktop/`: SDL2 window.
- `platform/rm2/`: qtfb display, evdev pen, and the AppLoad manifest.
- `scripts/`: install and uninstall over SSH.
- `tests/`: unit tests.

The camera is orthographic: only then is a line swept along the view direction
exactly edge-on in the view it was drawn in. One guide is active at a time; making a
new one replaces it, and undo brings the old one back.

## Milestones

1. Desktop prototype: camera, extruded guide, ray hits, strokes, undo (done)
2. reMarkable 2 port through XOVI and AppLoad (qtfb): display and pen, with latency
   and frame rate measured; deploy and uninstall scripts (built, not yet run on a tablet)
3. Touch orbit and zoom, with fast and full-quality refresh
4. Eraser, mirror, save and load, OBJ export
5. Curved and lofted guides
