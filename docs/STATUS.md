# Status

Last updated 25 December 2026. Version 0.1.0 is not released yet.

## Done

- Scenario files, the runner, the comparison, text and JSON reports.
- Two engines: any command that takes `{fps}` and prints `rsfr` lines, and Godot 4
  through a script embedded in `src/godot_probe.h`.
- Unit tests, end-to-end tests, and a Godot test that builds its own small project.
  The Godot test is skipped unless `GODOT` points to a Godot 4 binary, so CI skips it.
- CI on Linux for every push. Windows and macOS only run when the workflow is started
  by hand with `all_systems`.

## Tested on

- Linux: GCC 13 and clang 18. With GCC also under the address and undefined behaviour
  sanitizers. The Godot test ran with Godot 4.8.
- Windows: a MinGW build passed the unit and end-to-end tests under Wine. The Godot
  test, MSVC and a real Windows machine are still open.
- macOS: nothing yet.
- Ten scenarios in real Godot projects, with hand-picked values and the default
  allowance. Nine had no finding. In the tenth, one value out of nine was different,
  and the code confirmed that it depends on the frame rate.
- One real C++ game with a variable time step, on two levels.
- Five mistakes put into copies of real projects on purpose were all found. That was
  with the prototype, before the C++ version, and has not been repeated since.

## Decisions

- Only values the user picks can fail. Comparing every value in a scene gave far too
  many false alarms (animated bones, smoothed cameras, one or two frames of delay).
- A value that never moves is reported as `NEVER MOVED`. If nothing moved, the exit
  code is 2.
- Every rate runs twice. If the two runs disagree, the value is `NOT CHECKED`.
- In Godot the second run waits 2 ms per frame. Values that read the real clock then
  differ between the two runs and don't pass for frame rate bugs.
- `frame=` is required. Without it nothing shows that the game ran at the rate it was
  asked for.
- Output that stops in the middle of an `rsfr` line makes the run unusable, because a
  cut number still reads as a number.
- The default allowance is 1% of the range at the reference rate and 2 frames of the
  slower rate. With 1 frame, a scene restart in one real project was a false alarm.
- Input times must fall on a frame at every rate. With the default rates that is a
  multiple of 1/6 second.
- The Godot probe spends one frame with a shorter physics step before it loads the
  scene. Without it, rounding moves physics ticks to the next frame at 144 FPS only.
- No source file may be called `process.h`. It hides the Windows header of that name
  and breaks `<thread>`.

## Next

1. Measure false alarms on more real Godot projects.
2. `rsframerate scan`: compare the whole scene and suggest lines for `[watch]`. It
   never fails a build.
3. A GitHub Action with a job summary.
4. A second real C++ game.
5. One manual CI run on real Windows and macOS.
6. Release 0.1.0 by 10 January 2027.
7. Unreal, after the release.

Features stop on 20 January. From 21 January only checks and fixes, and the last
version has to be ready by 25 January 2027.

## Working on it

    cmake -B build && cmake --build build
    GODOT=/path/to/godot ctest --test-dir build --output-on-failure

Bugs found in other projects don't go into this repository, its commit messages or its
CI logs before the owners know about them.
