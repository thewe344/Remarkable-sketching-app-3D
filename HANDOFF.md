# Handoff

State of the project at version 0.7, for whoever works on it next. The README covers use,
building and installing; this covers what is not obvious from it or from the code.

## State

- Version 0.7 (new interface, select, perspective, grid, export) is built, and is in
  `prebuilt/`. Unit tests pass on a PC, with address and undefined-behaviour sanitizers,
  and as the ARM build under qemu. There is no log from a tablet for 0.7 yet.
- Version 0.6 did run on a reMarkable 2 with OS 3.27.3.0. Its log showed: pen event to
  update sent, 1.1 ms median and 14 ms at worst; 24.5 pictures per second sent while
  turning; direct touch reading in use (`touch positions agree`). The eraser end worked in
  the version before it (`eraser down`).
- Not measured: the delay of the screen itself. That needs a slow-motion video.

## Rules set by the owner

- Do not change the tablet, its system files or AppLoad without asking. The app only writes
  its own folder in AppLoad and `/home/root/.local/share/orbiline`.
- No Toltec, no rm2fb. Only XOVI with AppLoad (`"qtfb": true`), and reMarkable's own SDK.
- Do not guess protocols, pixel formats or axes: read the source or the device.
- `core/` has no platform code. Few dependencies.
- The interface, name and code are original. Feather 3D is inspiration only.
- Installing is done from Termux on a phone over Wi-Fi, with `prebuilt/`. So every change
  to the code needs a new `prebuilt/orbiline-rm2`, and a new version in `CMakeLists.txt`,
  which the log shows.
- The repository is public: no addresses, passwords or personal details in it.

## Things learned the hard way

- AppLoad must be v0.5.3 on OS 3.27; v0.6.0 targets 3.28.
- AppLoad v0.5.3 repaints the whole window for every update, because
  `FBController::markedUpdate` divides integers. Only a patched AppLoad would fix that. It
  would help drawing more than turning, which changes most of the screen anyway.
- It passed on only 5 to 8 finger positions per second during a turn. The likely reason is
  that touch and painting share a thread. Hence `platform/rm2/touch.cpp`, which reads the
  touchscreen and lets only touches through that began on the window.
- After a refresh mode change or a full refresh, its server sleeps for one second on that
  connection. Hence the second connection in `platform/rm2/qtfb.cpp`.
- It reports the eraser end as an ordinary pen. The difference comes from the pen device.
- A finger swiping down from the top 100 pixels opens its title bar. Taps there still
  arrive, so the top bar works by taps only.
- `Camera::project` returns true depth. Depth buffers need `bufferDepth`, which is linear
  over the screen in perspective too. Never multiply by `scale()` where `scaleAt(depth)` or
  `slope()` is meant.
- Old sketches must keep opening: raise the version in `core/file.cpp` when the format
  changes, and keep reading versions 1 and 2.

## Checking a change

    cmake -S . -B build && cmake --build build && ctest --test-dir build
    cmake -S . -B build-asan -DCMAKE_BUILD_TYPE=Debug -DORBILINE_DESKTOP=OFF \
        -DCMAKE_CXX_FLAGS="-O1 -fsanitize=address,undefined"
    cmake --build build-asan && ctest --test-dir build-asan

Then the tablet build (see the README), its tests and a run against a stand-in for AppLoad:

    qemu-arm -L $SYSROOT build-rm2/orbiline_tests
    SYSROOT=$SYSROOT tools/emulate.py      # look at the screenshots it leaves
    cp build-rm2/orbiline-rm2 prebuilt/

On the tablet, `journalctl -b --no-pager | grep orbiline` tells the version, pen delay,
pictures per second while turning, and whether touch and eraser are read directly.

## Open

1. A log and impressions of 0.7 from the tablet, above all of turning and of the top bar.
2. The screen delay, by slow-motion video, which closes milestone 2.
3. Surfaces stretched between two curves, and curved guides (milestone 5).
4. Naming sketches, which needs a keyboard, and layers.
5. A patched AppLoad, only if the owner agrees.
