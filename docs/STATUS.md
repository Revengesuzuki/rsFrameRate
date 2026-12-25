# Status

Last updated 25 December 2026. Version 0.1.0 is released, in the private repository.
`main` has two fixes that are not in it, see the changelog.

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
- Windows Server 2022 with MSVC, and macOS 15 on ARM, both on GitHub's machines, for
  0.1.0: all three test groups with Godot 4.8, the action with a C++ game and a Godot
  project, and the packed program. That was CI run 18 on commit a53cb81. The fixes
  after it were only tested on Linux.
- The published 0.1.0 files, after downloading them again: the Linux program with a
  C++ game and two Godot projects, the Windows program with a C++ game under Wine.
  Godot itself does not run under that Wine.
- Two real C++ games with a variable time step.

### False alarms

Measured on 25 December 2026 with Godot 4.8, hand-picked values and the default
allowance. The rules were adjusted on the first group. The values for the second
group were chosen before its first run. One of its scenarios was made longer after
that, because the game starts with an intro.

| Result | First group | Second group |
|---|---|---|
| Scenarios | 42 | 17 |
| Projects | 38 | 15 |
| No finding | 34 | 10 |
| Different, and the code depends on the frame rate | 8 | 5 |
| False alarm | 0 | 1 |
| `NOT CHECKED` | 0 | 1 |

The false alarm is a level that restarts while a key is held. The restart waits for
the next frame, and at 30 FPS the player walks one physics step (1/60 s) further.
The game that could not be checked calls `randomize()`.

One result of the first group was unclear before: a fight that went another way at
30 FPS. An attack there ends with an animation that follows the drawn frames, and one
physics step decides whether the enemy touches the player. With the animation tied to
physics steps in a copy, all rates agree, so the finding is right.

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
- The mouse is where a steady hand would be in the middle of each physics step, or in
  the middle of each frame when the player only moves in `_process`. Before that, all
  four scenarios (two games) that walk and turn in physics steps were false alarms.
- The scene is loaded with `change_scene_to_packed`, and the count starts when its root
  enters the tree. The first physics step then falls on the same moment at every rate.
- Every action comes from its own device number. In Godot 4.3 a second action from the
  same device releases the first one.
- From Godot 4.8 on there is one macOS download for each processor. The action tries
  that first and then the older universal file.
- The full CI run costs macOS minutes, so it is started by hand, once before a release.
  It also writes the release files, which are then attached to the release by hand.
- The scan lists at most three nodes for each script property.
- Input times must fall on a frame at every rate. With the default rates that is a
  multiple of 1/6 second.
- The Godot probe spends one frame with a shorter physics step before it loads the
  scene. Without it, rounding moves physics ticks to the next frame at 144 FPS only.
- No source file may be called `process.h`. It hides the Windows header of that name
  and breaks `<thread>`.

## Next

1. Unreal: find out what a scenario needs there, and whether it can be tested without
   an Unreal installation on the build machine.
2. 0.1.1 or 0.2.0 with the fixes on `main`. It needs one full CI run, so it can wait
   for more changes.

Features stop on 20 January. From 21 January only checks and fixes, and the last
version has to be ready by 25 January 2027.

## Working on it

    cmake -B build && cmake --build build
    GODOT=/path/to/godot ctest --test-dir build --output-on-failure

Bugs found in other projects don't go into this repository, its commit messages or its
CI logs before the owners know about them.
