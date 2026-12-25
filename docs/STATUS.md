# Status

Last updated 25 December 2026. Version 0.1.0 is not released yet.

## Done

- Scenario files, the runner, the comparison, text and JSON reports.
- Two engines: any command that takes `{fps}` and prints `rsfr` lines, and Godot
  4.3 or newer through a script embedded in `src/godot_probe.h`.
- `rsframerate scan` records a whole Godot scene and prints `[watch]` lines. Its exit
  code never depends on what it finds.
- `action.yml`, a composite action. It builds the tool, can download Godot and writes
  the report into the job summary.
- Unit tests, end-to-end tests, and a Godot test that builds its own small project.
  The Godot test is skipped unless `GODOT` points to a Godot binary.
- CI on Linux for every push. With `all_systems`, started by hand, it also runs on
  Windows and macOS and includes Godot and the action.

## Tested on

- Linux: GCC 13, with Godot 4.3, 4.5 and 4.8. With 4.8 also under the address and
  undefined behaviour sanitizers. Clang 18 passed the unit and end-to-end tests.
- Windows Server 2022 with MSVC, and macOS 15 on ARM, both on GitHub's machines: all
  three test groups, with Godot 4.8. That was run 14 on 25 December.
- The action ran on all three systems in the same run, with the C++ example and with
  the Godot download. With a Godot project it was only tried in a Linux shell, by
  running its steps by hand.
- Two real C++ games with a variable time step.

### False alarms

Measured on 25 December 2026 with Godot 4.8, hand-picked values and the default
allowance: 42 scenarios in 38 real projects.

| Result | Scenarios |
|---|---|
| No finding | 33 |
| Different, and the code depends on the frame rate | 7 |
| Different because mouse travel arrives once per frame | 1 |
| Different at 30 FPS only, a chain reaction in a fight, cause not traced | 1 |

The first pass had wrong findings in five of the scenarios. They led to the rules on
missed peaks, rounding and navigation below.

21 mistakes put on purpose into copies of these projects were all found: the wrong
delta time in physics code, no delta time, movement in the wrong callback, and
damping by a fixed factor.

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
- A slow rate can miss the last value before a landing, a turn or the end of the run.
  At such a point the reference may go on for one more frame at the speed it had.
- Rounding noise is measured against the largest component of a vector, and a vector
  with one unreliable component is `NOT CHECKED` as a whole.
- The report says when a difference shrinks in step with the frame time. That is a
  coarse calculation with delta time, not a missing one.
- The probe turns off asynchronous navigation. With it, paths changed from run to run.
- Mouse travel is centred on the frames, with half a step first and last.
- Every action comes from its own device number. In Godot 4.3 a second action from the
  same device releases the first one.
- From Godot 4.8 on there is one macOS download for each processor. The action tries
  that first and then the older universal file.
- The full CI run costs macOS minutes, so it is started by hand, before a release or
  after a change to the action or to `src/child_process.cpp`.
- The scan lists at most three nodes for each script property.
- Input times must fall on a frame at every rate. With the default rates that is a
  multiple of 1/6 second.
- The Godot probe spends one frame with a shorter physics step before it loads the
  scene. Without it, rounding moves physics ticks to the next frame at 144 FPS only.
- No source file may be called `process.h`. It hides the Windows header of that name
  and breaks `<thread>`.

## Next

1. Release 0.1.0 by 10 January 2027, with programs for Windows, Linux and macOS.
   Before that, repeat the full CI run once on the release commit.
2. Unreal, after the release.

Features stop on 20 January. From 21 January only checks and fixes, and the last
version has to be ready by 25 January 2027.

## Working on it

    cmake -B build && cmake --build build
    GODOT=/path/to/godot ctest --test-dir build --output-on-failure

Bugs found in other projects don't go into this repository, its commit messages or its
CI logs before the owners know about them.
