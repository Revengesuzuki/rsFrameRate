# Status

Last updated 1 January 2027. Version 3.1.0 is released, and no more features are planned. The repository is public.

## Done

- Scenario files, the runner, the comparison, text and JSON reports.
- Two engines: any command that takes `{fps}` and prints `rsfr` lines, and Godot
  4.3 or newer through a script embedded in `src/godot_probe.h`.
- `rsframerate scan` records a whole Godot scene and prints `[watch]` lines. Its exit
  code never depends on what it finds.
- The search for the script behind a difference (`src/cause.cpp`, `RsFrameRateSteps` in the probe).
- `rsframerate project` plays every scene without a scenario (`src/project.cpp`), in a copy that it imports itself.
- `rsframerate record` (also in `src/project.cpp`, `RsFrameRateRecorder` in the probe, `runLive` in the runner) opens a copy of the game in a window, writes down what the window
  gets, and plays that at two rates.
- `action.yml`, a composite action. It builds the tool, can download Godot and writes
  the report into the job summary.
- When two runs of a Godot scenario disagree, the report says whether random numbers are
  the likely reason (`src/judge.cpp`, `write_seeds` in the probe, `disagreementNote`). Then
  it plays everything again with fixed seeds (`kGodotScripts`, `addFixedSeeds`).
- Unit tests, end-to-end tests, and a Godot test that builds its own small project.
  The Godot test is skipped unless `GODOT` points to a Godot binary.
- CI on Linux for every push. With `all_systems`, started by hand, it also runs on
  Windows and macOS and includes Godot and the action. `only` limits that to one system.

- An `rsfr` line is found behind a log prefix, so packaged Unreal games work through
  `command`.

## Tested on

- Linux: GCC 13, with Godot 4.3, 4.5 and 4.8. With 4.8 also under the address and
  undefined behaviour sanitizers. Clang 18 passed the unit and end-to-end tests. All of
  that was repeated for 0.2.14, the sanitizers with GCC. With Godot 4.5 the Linux program from that release was used.
  For 1.0.0 it was GCC with Godot 4.3 and 4.8, the sanitizers with 4.8, and Clang. For 1.0.1 the same without Clang. For 2.0.0 the
  sanitizers and Godot 4.3 ran the test for whole projects, and the large Godot test ran with 4.8 only. For 3.0.0 the same, and the test for recordings ran with the sanitizers
  and Godot 4.3 and 4.8.
- Windows Server 2022 with MSVC, and macOS 15 on ARM, both on GitHub's machines, for
  3.0.0: all test groups with Godot 4.8, the action with a C++ game and a Godot
  project, and the packed program, in CI run 65 on commit e68c0b7. The Godot tests may take 1000 seconds each. MSVC takes no more than 16380 bytes in one
  string, so the probe is in several pieces.
- The window of `record` was opened on Linux, and on Windows Server 2022 by `tests/other_keys.py` in the workflow `harmless`, with a game of a few lines. On macOS the tests for it run without a window,
  and nobody has tried one. Retina screens, several monitors, keyboards that are not American and a real graphics card were not tried anywhere.
- The published 3.1.0 files have the SHA-256 of the ones from that run, where each was unpacked
  and played the C++ example once. `release.yml` was not started since 0.2.8, to save macOS
  minutes. The Linux programs of 0.2.6 and 0.2.7 also played games of the sixth group.
  The Unreal game below was tried with 0.2.0.
- Two real C++ games with a variable time step.
- 19 Godot games that hang, crash, print without end, free the nodes of the tool or change its settings, and about 160000 made-up sets of runs through the
  comparison under the sanitizers. The mistakes from there are in the changelog of 0.2.12. A game that takes the tool's own node out of the tree
  still runs into the timeout.

### Unreal

Unreal can't be installed on the build machine: the engine and its containers need an
Epic account. Packaged games don't. Tried on 25 December 2026, all on Linux, as a user
without root rights, because Unreal does not start as root:

- Cosys-AirSim 4.0.0, `Blocks_packaged_Linux_58_400.zip` (544 MB) from its GitHub
  releases. Unreal 5.8.2, Development.
- AirSim 1.8.1, `Blocks.zip`, Unreal 4.27.2, Development. Only the options were tried.

What came out:

- `-UseFixedTimeStep -FPS=N -seconds=5` ends the game by itself with exit code 0 after
  5 N + 6 or 7 frames, at 30 and 144 in both engines. A run takes about 2.5 seconds.
  At 240, tried in 5.8 with `-deterministic`, it is the same. With `-FPS` alone the
  step is not fixed.
- On Linux the log goes to stdout by itself. `-stdout` alone leaves out most lines.
- Unreal holds stdout back while it runs into a pipe and writes the rest when it quits.
  After a crash or a timeout the last lines can be missing.
- The frame number in the log also counts paused frames, so it is no use as `frame=`.
- The simulator's Python interface moved the game on and ran `rsfr t=...` as a console
  command. Unreal answers with `[date][frame]Command not recognized: rsfr t=...`, which
  is a line of its real log. Values from `UE_LOG` or Print String were not tried.
- A box in free fall: `SAME` at all four rates, both runs agree. A counter with a fixed
  step per frame: `DIFFERENT`. A driven car was `NOT CHECKED`, because the script
  outside often lets two frames pass, and the throttle then starts on another frame.

### Random numbers as the reason

Tried on 26 December 2026 with Godot 4.8. 223 Godot 4 games with a license came from 15
searches on GitHub. 56 of them call `randomize()` or make a `RandomNumberGenerator`, and
from the 100 that only use `randf()` and the like the first 50 were taken. Up to three
scenes each, 3 seconds without input, at 30 and 60 FPS. The rule was set before the first
run: the hint is right when the disagreement is gone after all seeds are fixed in a copy.

| | With generators or `randomize()` | Without |
|---|---|---|
| Scenes | 111 | 113 |
| Nothing to compare, or the project is broken | 11 | 14 |
| All runs agree | 78 | 97 |
| Disagree, "likely reason" | 16 | 0 |
| Of those right | 16 | |
| Disagree, lines of the source as a possible reason | 2 | 0 |
| Of those right | 2 | |
| Disagree, no hint | 4 | 2 |

- The six without a hint are three games. One fills a real audio buffer, one
  loads files on another thread, and one takes a seed from the clock itself. 0.2.6 names
  the line where the last one does that. With a fixed number there, all 61 values that
  were left out agree.
- The lines of the source were added because of the two scenes in the table. A generator in
  a local or static variable can't be found from outside.
- One scene of each of 106 of these projects, at all four rates, with 0.2.3 and with
  0.2.4: no value became `DIFFERENT`. 61 values in six projects were `NOT CHECKED` and now
  are not, for example the seed of a map that an autoload draws. Three went the other way,
  in a game that calls `randomize()`.

### Checking the code and the readme

Done for 0.2.4, on 26 December 2026. Apart from the hint, the changelog of 0.2.4 lists
what came out of it, and each point has a test that failed before. There are two
exceptions. The delay in the JSON report got its test afterwards. The folder names on
Windows are in the end-to-end test, which passes there, but the failure before was only
read from the code.

### Full audits

Each one reads every file in `src/`, `action.yml` and the readme against the program, and tries broken, empty, very large and hostile
input with the sanitizers. Since 1 January 2027 a main version needs no clean round
of its own any more. For 2.0.0 the new code and all older files were read once while it was measured. For 3.0.0 only the new code was. Damaged and very large projects were
not tried with `project`, apart from a broken scene, links in a circle and a temporary folder inside the project.

- **1 January 2027, on 3.0.0:** every file in `src/`, `action.yml` and the readme, and the list of known flaws in PLAN.md. What came out of it is in the changelog of 3.1.0. Tests: the unit tests and
  the Godot test for recordings (4.3 and 4.8) for the window size, double and repeated keys, a crash, and values that only move in the replay. `harmless` run 13 for a path of more than 260 characters
  and for a closed console window on Windows, where nothing stayed. The two versions of the action in one job were tried by hand on Linux. That a long path stopped 3.0.0 on Windows was read from the code and not seen.
  1200 damaged scenarios with the new input lines were tried with the sanitizers. `project` gave the same answers as 3.0.0 in 8 open source games, and `record` was played again in 8.
- **1 January 2027, on the code that is new in 3.1.0:** nothing that needs a release. Three small things are in the readme as limits: nodes that only come in the replay, keys that a game sends to itself, and
  a sentence about slow games that says too much. Tried with Godot 4.3 and 4.8: a recording over a scene change, restarts, a pause, slow motion, 120 physics steps and a password field in a popup. Tried in a real window with 4.8 on Linux: clicks on 2D and
  3D bodies, a slider, and the mouse entering and leaving. All values were the same in the replays.
- **31 December 2026, on 0.2.14: seven findings,** all fixed in 0.2.15 and listed in its changelog. One of them is that
  the cmake step of the action worked in the folder of the project. Tests that failed before: the unit tests and the end-to-end tests on Linux, those for the
  `PATH` also for Windows under Wine. For the action the failure was seen on Linux only, with its steps run by hand. Whether
  it also happened on Windows and macOS is not known. CI now uses the action with such files on all three. Ctrl+C during the comparison was tried by hand.
  Input that was tried: 4272 made-up sets of runs, 1500 damaged scenarios, 20 programs with strange output, and 50 MB of random bytes as a scenario.
- **31 December 2026, on 0.2.15: two findings,** both fixed in 0.2.16 with tests that failed before. Besides the readme and the input above, 14 small Godot projects that quit early, never end,
  stop the time, remove the node of the tool or watch odd paths were played with the sanitizers. Their files stayed as they were.
- **31 December 2026, on 0.2.16: six findings,** all fixed in 0.2.17 and listed in its changelog. Tests that failed before: the unit tests and the end-to-end tests
  on Linux. The settings of the editor in the home folder were seen with the steps of the action run by hand, and CI now looks for them.
  12000 made-up sets of runs give the same reports with the old and the new comparison. Input that was tried: 2500 damaged scenarios, 20 programs with strange
  output, 600000 inputs from libFuzzer for scenarios and output, games that print names or numbers without end, and `/dev/zero` as a scenario.
- **What it leaves behind** was tried on Linux on 31 December 2026, as a user without rights: a C++ game and a Godot project, with a list of all files,
  their content and permissions before and after, in the project with its `.git`, the home folder and the temporary folder. The tool changed nothing, also with a read-only project, with links that point out of it,
  after Ctrl+C and `kill`, and when `--json` names a file that is no report. After `kill -9` the games end too, but an empty or small folder
  `rsframerate-...` stays in the temporary folder. The program started only the game and connected to nothing. The action left the `.godot` folder in the project, and with new scripts `.uid` files.
  Its inputs were tried with quotes, `$(...)`, backticks and line breaks. No code in them ran. With 1.0.1 this became `tests/harmless.py` and the
  workflow `harmless`, which passed on Linux, Windows and macOS (run 4): copies, links out of the project and in a circle, a project without the right
  to write, a sudden end, and inputs of the action that look like commands.
- **31 December 2026, on 1.0.0: five findings,** all fixed in 1.0.1. Every file in `src/`, `action.yml` and the parts of the readme that were left out before were read
  again. Two came from reading: a scan played the runs of the search for nothing, and Ctrl+C on Windows left the folder in the temporary one. Two came from
  `tests/harmless.py`: links in a circle, seen on all three systems with 1.0.0, and on macOS a game that went on after `kill -9` of the tool. The fifth is
  that others on the same machine could read the temporary folder. Runs 1 to 4 of the workflow `harmless` show the tests before and after.
  Not tried: closing the console window on Windows by hand, and the read-only project with Godot 4.3 on Windows and macOS.
- **31 December 2026, on the code of 1.0.0:** the search for the script was read again and tried with 11 small Godot projects that hang when a script is
  held, quit then, remove the tool's own objects, have 1500 scripts, a line of 1 MB, broken UTF-8 or a line break in a file name. Two mistakes came out before that, from
  the names of files and classes, and are in the changelog. The search used to keep all runs without a limit for the memory, and with fixed seeds it could take twice as many runs as it should.
  The older code had its audits above and was only tested again. Unit tests, end-to-end tests and the Godot test passed with the sanitizers (Godot 4.8), with GCC (4.3 and 4.8), and without the Godot test with Clang.
  On macOS the Godot test watches four of the 13 values in the game made for this, because with all of them it took longer than its 1000 seconds (CI run 57).
  The Godot test now compares the project, the home folder and the temporary folder before and after, on all three systems. On Windows a test ends the tool from outside and
  looks whether the game ends too.
- **The commands of the readme** worked on 31 December 2026 with the Linux file of 0.2.15, as a user without rights and without a network: the build from source, the C++ example, a new
  Godot project with the scenario from the readme, and `scan`. The program also runs in a folder that holds nothing but itself and the game.
- **The action** was used from [another public repository](https://github.com/Revengesuzuki/rsFrameRate-example) with 0.2.15, on Linux: two scenarios without a mistake passed and two with one failed.

### Games with slow motion of their own

The plan was written on 26 December 2026, before the first run. The tool is the one from
commit d4c437f, which is 0.2.7 with the new hints.

- **Projects:** Godot 4 games with a license that set `Engine.time_scale` in a script, from
  searches on GitHub, in the order of the SHA-256 of their names. They may have been used in
  an earlier group. Left out: games in which only a pause menu, a setting or a cheat changes
  it, and games in which nobody gets there with up to 10 seconds of keys from the start of a
  scene. The first 12 that are left are used, or all of them if there are fewer.
- **Scenarios:** one for each project, with keys that lead to the slow motion at 60 FPS and at
  least one second after it began. Up to four values: the player, what was hit, a number that
  the player sees, and one more thing that moves.
- **False alarms and hints:** as in the fifth group.
- **Good enough:** the slow motion happens in all scenarios, and at most one has a false alarm.

What came out:

- 1974 projects from 32 code searches for scripts that set `Engine.time_scale`. The 12 are among
  the first 157 in the order of the SHA-256 of `owner/name`. 125 of those were left out by a
  script: no license, larger than 300 MB, Godot 3, native code or C#, no project, or the time
  scale is only set in an add-on. The size limit was not in the plan.
- 20 more were left out by hand. In eleven only a menu, a setting or a tool for the developer
  changes the time scale, or it always sets it to 1. Three can't be loaded, because a file, Blender
  or memory is missing. Three need a mouse or a finger to start. In two no key leads to the
  slow motion, and one is a library.
- The SHA-256 of the 12 scenario files in a row is
  `5052a7e3e58a51bcc8c60b4d3cf1cec15f1deb1a20ed017d01ff91bb7ea12fe7`.

| Result | Scenarios |
|---|---|
| No finding | 5 |
| Different, and the code depends on the frame rate | 1 |
| False alarm | 0 |
| A value is `NOT CHECKED`, nothing is different | 6 |

- **The slow motion** came in 11 scenarios, in one of them not at 144 FPS. In the last one a boss picks its attack with a new seed
  in every run, and it came in one of eight runs. So the first goal was missed by one. The second
  one, at most one false alarm, was reached.
- **The finding is right.** The player joins a group one drawn frame after the start. At high rates
  that is before the first physics step, and a far enemy then sleeps from the start. With that wait
  tied to a physics step and a fixed number in place of a random one in a copy, all rates agree. The
  report had no hint there, so nothing can be said about hints.
- **`NOT CHECKED`:** two games end the slow motion by the real clock, and one has the boss from
  above. The other three depend on random numbers. In one of those only the camera shake is to blame.
  It draws two random numbers in every drawn frame, and then the boss gets others. With a generator of
  its own for the shake, all rates agree. The other two were not followed to the end.
- One change came out of this: the report now says so when slow motion begins at the same moment in
  two runs at one rate and ends at different ones. It does in both games with the real clock. The
  other reports are the same as before, apart from the numbers of the boss with a new seed.

### Random numbers dealt again

The plan was written on 26 December 2026, before the first run. The idea: a camera shake that draws
random numbers in every drawn frame gives everything after it other numbers at another rate. When a
value is different in a game that uses them, every rate plays again with random numbers of its own for
each step, the same ones at every rate. If nothing is left of the difference in two such deals, the
value is `SAME`, with a note. Compared are 0.2.8 and the program from the commit with this plan.

- **Projects:** the ones after the 157th from the 1974 of the group before, in the same order and with
  the same rules for the license, the size, the engine and native code. A program makes the scenarios:
  3 seconds with the keys of the fifth group, the main scene or else the first of six others in the
  order of their names, and the first scene in which at least two values move. Up to four values: the
  first position with "player" in its name, another position, a number and one more position.
- **What counts:** projects in which 0.2.8 gives up on a value because of another seed, or in which
  the game takes global random numbers and a value is `DIFFERENT`. The first 15 of them, or all that
  are among the next 400 names.
- **Right or wrong:** in a copy, every call that takes a global random number gets a fixed one instead.
  A `SAME` from the deals is right when all rates agree there too. The sentence about random numbers
  in every drawn frame is right when the source has a call that runs in every drawn frame.
- **Good enough:** no wrong `SAME`, at least 9 of 10 sentences right, and at least half of the values
  that 0.2.8 gave up on because of another seed get an answer.

What came out:

- 10 of the 400 projects count. Most of the others have no license, or are too large, or nothing
  moves with these keys. In three of the 10, five values were given up on because of another seed.
- **The goal was missed.** One of the five got an answer, a `SAME`, and that was right. In the other
  two projects the rates differ in the copy with fixed numbers too, so `NOT CHECKED` is right there.
  In all other projects a value was `DIFFERENT` before and after, apart from one that counts sounds and
  now differs between two runs. The SHA-256 of the 10 scenario files in a row is
  `98438c93af088439250ed4c162e79b851b78f59e0204de3a41f71460e2270ec8`.
- **The sentence** came once and was wrong. The game draws nothing in drawn frames, but reading the
  watched value does, because its getter has a random number in it. Now each value is tested for that, the
  report names it, and the reading no longer shifts the numbers of the deals. That value is
  `NOT CHECKED` again, because it is only a random number.
- The sentence needed half as many numbers again at the highest rate, and a game that takes thousands
  at the start never gets there. Now it has to be more at each higher rate, and 10% in all.
- So a camera shake was not in this group. It is in the first and the last of the 12 games with slow
  motion, which were used to build this. In the first one the horizontal position of the boss is `SAME`
  now. The vertical one stays `NOT CHECKED`. In the last one timers mix up the numbers even with the deals.
- **Made-up games,** each with 6 to 12 seeds: a random step in physics next to a shake was `SAME` in
  all 24 runs of the last two versions, and so was a goal that a timer sets once in 16. An enemy that may come in every
  drawn frame, with a chance between 0.4% and 10%, was never `SAME`, in 64 runs. A timer that is started
  again and again falls behind at slow rates, and stays `NOT CHECKED` or `DIFFERENT`.

### Camera shake and new seeds

The plan was written on 26 December 2026, before the first run. Two things are measured: the random
numbers dealt again, in games with a camera shake that were not used to build them, and a new step for
games that pick a new seed in every run. When two runs disagree and a new seed is the likely or possible
reason, the tool plays everything again with `randomize()` and each new `RandomNumberGenerator` tied to the
seed of the scenario. The scripts are only changed in memory. Compared are 0.2.9 and the program from the
commit with this plan.

- **Projects:** Godot 4 games with a license and a shake that takes global random numbers in every drawn
  frame, from 28 code searches with 1972 projects, in the order of the SHA-256 of `owner/name`. Names whose SHA-256 begins with
  less than `60` are left out, so 1196 are left. The projects that the deals were built and measured with are the first 556
  of 1974 names in that order, so they all end near `48`. The other rules are the ones from before: no more
  than 300 MB, no native code and no C#.
- **The shake:** a script in a copy calls the function of the game that starts it, in physics steps 40 and
  100, with the numbers from the first call in the source. Keys alone rarely lead to a hit.
- **Scenarios:** 3 seconds with the keys of the fifth group, in the first scene in which the shake starts
  and something else changes with another seed at 60 FPS. That is the main scene or one of up to six others that
  hold the shake. Up to four values, all of them such that change with the seed and don't belong to the shake: the
  first position with "player" in its name, another position, a number and one more position.
- **What counts:** projects in which the shake takes at least twice as many numbers at 240 FPS as at 30,
  and 0.2.9 says about at least one value something other than a plain `SAME`. The first 20 of them, or
  all among the first 800 names.
- **Right or wrong,** each in a copy: a `SAME` is right when all rates agree with a fixed number in place of
  every random one. A value should get an answer when it is a plain `SAME` as soon as the
  shake has a generator of its own and no seed is new. A `DIFFERENT` with fixed seeds is right when the
  rates also differ with fixed numbers, or the code explains it.
- **Good enough:** no wrong `SAME`, at least 9 of 10 findings with fixed seeds right, and at least half of the
  values that should get an answer get `SAME`. This is counted for each version.

What came out:

- Of the first 800 names 439 have no license, 89 are too large and 112 have no shake that draws global numbers in drawn
  frames, only one with noise or a generator of its own for example. In 38 no scene that can be played has both
  the shake and something random that moves. 11 projects count, so all of them were used. The SHA-256 of their scenarios in a row, with `%s` as the
  folder of the project, is `82dc47b97abf5f60e4d2f04fc54ab85f4da6706e976ce5ef84280e06c7cc96f5`.
- **The goal was missed by both versions.** Nine values in five projects should get an answer, and none got one. There was
  no `SAME` at all, so also no wrong one, and no finding with fixed seeds.
- **Why:** four of the five draw numbers when something ends that waits. In three a `Timer` node goes off, which happens
  between the nodes, and the drawn frame it falls into has another number at every rate. In the fourth one waits follow each
  other, and each one takes up to a frame longer.
- **Two changes** came out of that. Every time a `Timer` goes off, it begins with numbers of its own. And there
  is a second way to deal, with two deals of its own, in which what comes after the last `_process` goes by the order and not
  by the time. With both, six of the nine values are `SAME`, and all six are right. The other three are in a game
  with bots that decide in drawn frames. These projects are not new any more.
- **The sentence** about numbers in every drawn frame came in six projects and was right in all of them.
- **Made-up games:** four chances that are taken in drawn frames or after them, with 12 seeds each, were never `SAME`.

**The other half,** planned before its first run: the 396 names that are left, with the same rules, and the program from the
commit with this text next to 0.2.9. All projects that count are used. Good enough is the same as above.

What came out of the other half:

- Only two of the 396 count, so this says little. In both 0.2.9 gives up on every value that should get an answer, because two runs
  disagree. The new program answers five of those seven values with `SAME`, and all five are right. In the first
  game two are left, the positions of the player's ship and of its camera. They were not followed up.
- No finding with fixed seeds, and no wrong `SAME`. The SHA-256 of the two scenarios in a row is
  `c9d24933169df487406fdf665a2c4ad2163f962421cf1d407d68f0ca02bebd9b`.

### Games with new seeds

The plan was written on 26 December 2026, before the first run. The two halves above have too few games with a new
seed in every run to say how good the runs with fixed seeds are. Compared are again 0.2.9 and the program from before.

- **Projects:** the 278 from the 1196 names above that have a license, can be loaded into Godot 4 and don't count there, in the same
  order, if a script outside of add-ons calls `randomize()` or makes a `RandomNumberGenerator`. There is no script that starts a shake.
- **Scenarios:** 3 seconds with the keys of the fifth group, in the first scene in which two runs at 60 FPS differ. That is the main
  scene or one of the first six others. Up to four values, all of them such that differ between the two runs, picked as above.
- **What counts:** projects in which two runs of 0.2.9 disagree on at least one of these values and it names a new seed as the
  likely or possible reason. The first 25 of them, or all.
- **Right or wrong,** each in a copy: a `SAME` is right when all rates agree with a fixed number in place of every random one, or with
  fixed seeds in the files. A `DIFFERENT` is right when the rates differ with fixed numbers too, or the code explains it.
- **Good enough:** no wrong `SAME`, at least 9 of 10 values that are `DIFFERENT` right, and at least half of the values on which two runs
  of 0.2.9 disagree get one of the two answers.

What came out:

- 24 of the 278 projects count. In 109 no script asks for a new seed, in 134 nothing differs between two runs or no scene can be
  played, in 8 the reason is something else, and 3 can't be imported or don't run. The SHA-256 of the 24 scenarios in a row is
  `759aa1751a178fda3604f07e77d3d4eda8de11c7e80f2e734d420c65abd89631`.

| Values on which two runs of 0.2.9 disagree | 41 |
|---|---|
| `SAME` now | 22 |
| `NEVER MOVED` now | 2 |
| `NOT CHECKED`, another seed changes it or another part of its position as much | 3 |
| `NOT CHECKED`, two runs still disagree | 14 |

- **Both goals that can be judged were reached.** 21 of the 22 are right. The last one can't be judged, because its game runs in
  circles with fixed numbers. It is `SAME` with four other seeds of the scenario too. For one more value the
  copy had to be mended by hand first.
- **No value became `DIFFERENT`,** so nothing can be said about those. The test project has one.
- **The 14** are not about seeds alone: 13 of them also disagree in the copy with fixed seeds in the files. Seven have a name that
  says that they hold the real clock. The others were not followed up.

### Numbers for each place in the source

The plan was written on 27 December 2026, before the first run. There is a third way to deal: every place in the scripts
that draws a random number gets numbers of its own, for each object that comes there. The scripts are only changed in
memory. It is meant for games with bots that decide in drawn frames. The same games are to show how good a `DIFFERENT` with
fixed seeds is, because no group so far had one. Compared are 0.2.10 and the program from the commit with this plan.

- **Projects:** Godot 4 games that ask for a new seed with `randomize()` or make a `RandomNumberGenerator`, outside of add-ons.
  3701 names come from 60 code searches for scripts with a `_process` that leaves its delta time unused and next to it a line that
  moves, counts or draws something. They are taken in the order of the SHA-256 of `owner/name`. The rules for the license, the size,
  native code and C# are the ones from before. Projects with `time_scale`, "shake" or "trauma" in any script are left out,
  because those were searched for in the groups above. So nothing from there can come up again. A project from the first six groups could.
- **Scenarios:** 3 seconds with the keys of the fifth group, in the first scene in which two runs at 60 FPS differ. That is the main
  scene or one of the first six others. Up to four values, all of them such that differ between the two runs: the first position
  with "player" in its name, another position, a number and one more position.
- **What counts:** projects in which two runs of 0.2.10 disagree on at least one of these values and it names a new seed as the likely
  or possible reason. The first 40 of them, or all among the first 1500 names.
- **Right or wrong,** each in a copy with a fixed number in place of every random one: a `SAME` is right when all rates agree there. A
  `DIFFERENT` is right when the rates differ there too, or the code explains it. A value should get an answer when the
  copy gives it a plain `SAME` or `DIFFERENT`.
- **Good enough:** no wrong `SAME`, at least 9 of 10 values that are `DIFFERENT` right, and the new program gives at least half of the
  values that should get an answer one.

What came out of the first 1500 names:

- 993 have no file with a license, 48 are too large, 121 have native code or C#, 34 are not for Godot 4 and 20 have no project that can be
  unpacked. In 115 no script asks for a new seed, and 107 were left out because of the words. Of the 62 that are left nothing differs between
  two runs in 48, two don't run, and in three the reason is something else. 9 count. The SHA-256 of their scenarios in a row, with `%s` as the
  folder of the project, is `88d83f3a3467646a14ee6c0d23d6f16d3564a3386bfac7e726046762872cbf9f`.

| Values on which two runs of 0.2.10 disagree | 22 |
|---|---|
| `SAME` | 14 |
| `NEVER MOVED` | 2 |
| `DIFFERENT` | 3 |
| `NOT CHECKED`, another seed changes it as much | 1 |
| `NOT CHECKED`, two runs still disagree | 2 |

- Both programs give the same answers, so these games say nothing about the third way to deal. 12 of the 14 are right. The other two
  stand still in the copies. In one project the enemies only come with numbers that change, so its copy got a fixed row of numbers for each place.
- **The three that are `DIFFERENT` are right.** They are in one project, and they differ with three other fixed numbers too.
- **One change** came out of that. A function that picks something from a list is called in every drawn frame and by a timer in one of the games,
  and both shared the numbers of that place. From Godot 4.5 on a place is now also where it was called from.

**The other names,** 1501 to 3701, planned before the first run there: the same rules, and the program from the commit with this text next to
0.2.10. All projects that count are used. Good enough is the same as above.

What came out of the other names:

- 21 projects count. The SHA-256 of their scenarios in a row is `8ff0fc38c9a51fa9ab9834d61891114532c5d33b087c0527c2863ed3005087f6`.

| Values on which two runs disagree | 55 |
|---|---|
| `SAME` | 36 |
| `NEVER MOVED` | 6 |
| `DIFFERENT` | 1 |
| `NOT CHECKED`, another seed changes it as much | 2 |
| `NOT CHECKED`, two runs still disagree | 6 |
| No answer, because the program did not come to an end | 4 |

- **Both programs give the same answers here too,** so the third way to deal has only helped in made-up games so far. No `SAME` is wrong:
  all 36 are right in a copy with a fixed row of numbers for each place. With one number for everything two of them differ or stand still,
  because all enemies then begin at the same point, or the figure never turns.
- **`DIFFERENT` with fixed seeds:** four values in two projects in both halves, all of them right. That is few.
- Three of the six on which two runs still disagree do so in the copies too.
- **Three mistakes in the tool** came out of this, each with a test that failed before:
  - When a value ends at one rate before it begins at another, the search for a hint never ended. One of the games did that, with 0.2.10 too.
  - A coin that is picked up in the very first frame is not seen at 30 FPS, and another one with the same name came later. That was
    `DIFFERENT`, a false alarm. What is there for no longer than the allowed frames at the start or the end doesn't count any more.
  - Two files that need each other could not be loaded when the seeds were fixed, because the scripts came in the order of their names. Now the
    scripts of the autoloads and the scene are loaded first, as in the game.
- With these fixes seven more values are `SAME`, and all seven are right. These projects are not new any more.
- **Left:** a figure that glides to a place that depends on the seed. The rates differ in the copies, but another seed changes it more, so it stays
  `NOT CHECKED`.

### One number for each place, and chances in drawn frames

The plan was written on 27 December 2026, before the first run. When another seed changes a value as much as another
rate, the tool now plays two more games in which every place in the scripts gives the same random number again and
again. A value that still depends on the rate in both is `DIFFERENT (random numbers held still)`. If it doesn't, the slowest and
the fastest rate play with eight seeds each, and the value is `DIFFERENT` when it ends in two ranges that don't touch. That is
for a chance in every drawn frame. The same runs also take a `DIFFERENT` back when only the numbers were behind it. Compared
are 0.2.11 and the program from the commit with this plan.

Before that, 19 made-up games with 12 seeds each, 12 of them right and 7 with a mistake, all with random numbers in drawn frames. They
were used to build this, so they say little about other games.

- **Projects:** Godot 4 games in which something is counted down in `_process` and a random number is drawn, from 56 code
  searches. They are taken in the order of the SHA-256 of `owner/name`. Left out: the names that the 60 searches of the group
  before give when they are made again, and projects with `time_scale`, "shake" or "trauma" in any script, because the groups before were
  searched for with those. A project from the first six groups could come up again. The rules for the license, the
  size, native code and C# are the ones from before. The first 1500 names are used.
- **Scenarios:** 3 seconds with the keys of the fifth group, in the first scene in which seed 1 and seed 2 differ at 60 FPS. That is
  the main scene or one of the first six others. Up to four values, all of them such that differ there: the first position with
  "player" in its name, another position, a number and one more position.
- **What counts:** projects in which 0.2.11 calls one of these values `DIFFERENT`, `SAME (random numbers dealt again)` or
  `NOT CHECKED` because of random numbers.
- **Right or wrong:** a `DIFFERENT` is right when the code explains it, and the new program doesn't say it any more in a copy in which that
  code uses the length of a frame or physics steps. A `DIFFERENT` that the new program takes back was wrong when the code uses
  the length of a frame rightly. A `SAME` is right when all rates agree in a copy with a fixed number in place of every random one.
- **The third way to deal** is measured with the same games. For that 0.2.11 also plays without it. What counts is how many values
  only get their `SAME` from it.
- **Good enough:** at least 9 of 10 values are right that are `DIFFERENT` with held numbers or with a chance, no wrong `SAME`, and at most
  one right `DIFFERENT` in 10 is taken back. For the third way to deal: a `SAME` in at least three projects.

**More projects,** planned after the first ones were picked and before any of them was played at four rates. The searches gave 1320 new names and
not 1500, and only 75 of them can be used, mostly because the others have no license. So a second list is added: repositories
that GitHub knows as GDScript with an MIT license, with "game" in the name or the description and less than 150 MB, from a repository search for each half of
a month from January 2024 to December 2026, up to 50 names each. Names from the other lists are left out. The first 500 are used, again in the order of the SHA-256,
and with the same rules. Good enough is the same as above, for both lists together. The program is the one from commit 9268a02.

What came out of both lists:

- Of the 1820 names 1001 have no file with a license, 107 have native code or C#, 21 have no project, 148 draw no random number, 36 are not for Godot 4,
  30 are too large and 231 were left out because of the words. Of the 246 that are left nothing differs between two seeds in 164, or no scene can be played. 82 have a scenario, and 26 of
  those count. The SHA-256 of their scenarios in a row, with `%s` as the folder of the project, is
  `4bb4ca0527bd29303216389a2d872b4488c5ac95330e5259533c33b71a88dd46`.

| Values in the 26 projects | 0.2.11 | Planned program | 0.2.12 |
|---|---|---|---|
| `SAME` or `NEVER MOVED` | 37 | 37 | 37 |
| `SAME (random numbers dealt again)` | 8 | 6 | 7 |
| `DIFFERENT` | 10 | 9 | 10 |
| `DIFFERENT (random numbers held still)` | 0 | 14 | 14 |
| `DIFFERENT`, two ranges that don't touch | 0 | 2 | 1 |
| `NOT CHECKED` because of random numbers | 32 | 18 | 17 |
| `NOT CHECKED` for another reason | 1 | 2 | 2 |

- **`DIFFERENT` with held numbers: 14 of 14 are right,** in 10 projects. Four values depend on a count of frames or a step without delta time.
  The others follow from waits, hits and turns that are only noticed in the next drawn frame, or from a rigid body that is moved in drawn frames. In copies
  in which that code runs in physics steps all of them agree. Two of the 14 are a figure that trembles around its goal, because the held
  numbers give it the same goal again. In the real game it would get another one.
- **Two ranges that don't touch:** two values of one bullet. They are right, but nothing there is a chance in a drawn frame, and the ranges were less than 0.1
  apart. Since then the gap has to be larger than the allowance, and the report says only that a chance looks like that. No game here had such a chance.
- **No right `DIFFERENT` was taken back.**
- **The goal for `SAME` was missed.** One of the 6 is wrong: it differs in one of two copies with other fixed numbers. Another one stands still in
  the copies. In 0.2.12 three of 7 differ in at least one of two such copies. They would need more than two deals.
- **The third way to deal** gave 5 values in 4 projects their `SAME` with 0.2.11, so its goal of three projects was reached. Three of them agree in two copies with fixed
  numbers, and two stand still there.
- **It did not give the same numbers twice.** The path of the script that asks belongs to the place, and that was the tool's own temporary folder when the tool
  was among the callers. So in some of these projects another call of the tool gave another answer. That is fixed in 0.2.12, with a test. With the numbers that come now, four of the
  five values are open again.
- **`DIFFERENT` with fixed seeds:** three values in three projects, all right. With the group before that makes seven in five projects.
- A value that agreed in two deals and differs with held numbers was `SAME` in the planned program. Now it isn't, with a test.
- These projects are not new any more.

### More deals, and chances in drawn frames

The plan was written on 27 December 2026, before the first run. In the group before three of 7 answers `SAME (random numbers dealt again)`
were probably wrong. The two deals agree by luck when the frame rate only matters with some of the numbers. So such a value now takes
six more deals, each at the reference rate and at the fastest rate that was different, and has to agree in all of them. That
is 12 runs more, 39 instead of 27 in the simplest case. When the frame rate matters with one deal in three, two deals miss it in 44% of the games and eight in 4%.
Compared are 0.2.12, the program from the commit with this plan, and the same program without the six deals, which uses the same numbers.

Before that, 9 made-up games with 12 seeds each. In five a mistake only shows with some random numbers, and in four there is none, apart from a wait
in one of them that ends up to one frame late. They were used to build this:

| `SAME (random numbers dealt again)` | Without the six deals | With them |
|---|---|---|
| Values with a mistake, 60 runs | 40 | 11 |
| Position after waits that end up to a frame late, 12 runs | 3 | 1 |
| Values without a mistake, 60 runs | 60 | 60 |

9 of the 11 are from a game in which the mistake needs a rare row of numbers.

**The first group, for the deals:**

- **Projects:** the list of repositories with an MIT license from the group before, made again. It has 3535 names now, in the order of the SHA-256
  of `owner/name`. The first 700 are left out, because about 500 of them were used, and so are all names that the 116 code searches of the last two groups give. The
  rules for the size, native code, C# and the words `time_scale`, "shake" and "trauma" are the ones from before.
- **Scenarios:** made by the same program as before, so 3 seconds in the first scene in which seed 1 and seed 2 differ at 60 FPS, with up to four values that differ there.
- **What counts:** projects in which one of the three programs says `SAME (random numbers dealt again)`. They are taken in that order until the program
  without the six deals has given 30 of these answers that can be judged, or to the end of the list.
- **Right or wrong:** in four copies every random number has the same place in its range, at 0.12, 0.37, 0.62 and 0.87. A `SAME` is wrong when
  the rates differ in one of them, unless the code shows that this comes from the copy. It can't be judged when the value stands still in all four.
- **Good enough:** of the answers `SAME (random numbers dealt again)` that can be judged at most one in 10 is wrong, and at least 9 of 10 right ones that the program without
  the six deals gives are still there.

**The second group, for the chances:** none of the 26 games before had a chance in every drawn frame.

- **Projects:** Godot 4 games with a line such as `if randf() < 0.01:` in `_process`, without a delta time in it. They come from the list above, all 2835 names, and
  from 126 code searches for such lines with 581 names. The words don't matter here, so a project from an earlier group could come up again. The names that the 116 searches give are left out.
- **Scenarios:** 10 seconds with the same keys, in one of up to six scenes that use such a script or else the main scene, the first one in which a value differs between seed 1
  and seed 2 and also changes in a copy in which that chance never comes true. Up to four such values. The number of nodes in a node (`child_count`) is one of
  the numbers. The plan first said 3 seconds, and there was no `child_count`. In the first projects most chances only made nodes or were too rare for that,
  so both were changed, before any project of the group was played at another rate than 60 FPS. Then the code is read, and a scenario only counts when the chance is asked for in every drawn frame.
- **Right or wrong:** a `DIFFERENT` is right when the code explains it, and the new program doesn't say it any more in a copy in which the script runs in physics steps. A
  `SAME (random numbers dealt again)` is wrong here, because each of these values depends on a chance per drawn frame.
- **Good enough:** no such `SAME`, at least 9 of 10 `DIFFERENT` right, and at least half of the projects get one.

**What came out, 31 December 2026.** The 116 old searches gave 4030 names. 891 projects of the first list could be used, 241 had a scenario, and 21 count.
Columns: the program without the six deals, the one from the commit with the plan, and 0.2.13, which has two more changes that are described below. In all of them only values with this answer count.

| `SAME (random numbers dealt again)` | 0.2.12 | Without | With | 0.2.13 |
|---|---|---|---|---|
| The rates agree in the four copies | 16 | 15 | 12 | 7 |
| They differ in one of them | 6 | 5 | 1 | 2 |
| Can't be judged | 5 | 4 | 4 | 1 |
| Runs for all 21 games | 867 | 865 | 1107 | 1097 |

- **Both goals were missed by the count of the plan.** 2 of 9 are wrong and not 1 in 10, and 7 of 15 are still there and not 9 of 10.
- The code was read for the 8 that are gone. All of them do depend on the frame rate with some numbers: five come from a chance in a drawn frame, one from adding
  up a cosine step by step, one from a wait that ends up to a frame late, and one from `move_and_slide` in `_process` with a speed that is set in a physics step. The
  four copies are too few to show that. So no right answer is known to be lost, but that was not the way to judge that the plan had.
- One of the two wrong ones needs two short waits in a row. In the other game a second value is `DIFFERENT`, so the user sees that something is wrong.

**The second group** had 82 projects with such a line. 19 had a scenario, and in 10 of them the chance is taken in every drawn frame and matters.

- Three have a `DIFFERENT`: a score that goes down in 1% of the drawn frames, and the number of nodes in two games that make enemies or shots that way. In copies that take
  the chance in physics steps all three are `SAME`. The two games are only caught with `child_count`.
- In two games the program from the plan said `SAME (random numbers dealt again)`, about an enemy that wakes up and about a jitter. That was wrong, so the goal was missed. In
  the first two ways to deal, all drawn frames in a stretch of time get the same numbers, and a chance that comes true once then does so at the same moment
  at every rate. Now a place that was asked in three drawn frames in a row has a row of numbers of its own in the six deals. Both are `NOT CHECKED` now.
- Fewer than half of the projects have a `DIFFERENT`, so that goal was missed too. In the other seven the chance switches something on or off or shakes it. All
  runs then end alike, and nothing can be said from the end.

**The two changes** were made after the first results, so for them the two groups are not new projects any more.

- The row of numbers for places that draw in every drawn frame, see above.
- Six independent numbers often leave out the part of the range in which a mistake shows. Now they come from six different sixths of it, for each place and moment. A
  made-up mistake that needs one certain sixth was `SAME` in 2 of the 12 runs before and in none after.

The made-up games again, with 0.2.13: 9 of 60 values with a mistake are `SAME (random numbers dealt again)`, 8 of them from the game that needs a rare row of
numbers. All 60 without a mistake still are, and also all 24 in two new games, one with waits of 0.1 seconds and one with bursts in physics steps. In two new games with a chance in every
drawn frame none of the 36 is.

### Two rare numbers, and something that is switched on once

The plan was written on 31 December 2026, before the first run of the new games and projects. There are two changes after 0.2.13:

- A mistake may need two rare numbers in a row, such as two short waits. In the six more deals two of three numbers of a place now
  come from the same sixth of the range in the whole run. The deals by place take their numbers from the sixths too, which they didn't before.
- When something is switched on once, all runs end alike. Now the moments at which the value first changes are compared too, over the eight
  seeds at the slowest and the fastest rate, with the rank test of Mann and Whitney. Two frames of the slowest rate are allowed. When the fastest rate
  is earlier in a way that comes up once in 2000 times without a reason, the value is `DIFFERENT`. When it is only a little unlikely, eight more seeds are played.

The games below were used to build this, with rates 60 and 240, 12 seeds each and 24 for the last row, which has the rates 30 and 240:

| Made-up games | 0.2.13 | Now |
|---|---|---|
| Two or more rare numbers, 4 games: `SAME (random numbers dealt again)`, which is wrong | 18 of 48 | 1 of 48 |
| 7 values without a mistake: `SAME` | 84 of 84 | 84 of 84 |
| Position after waits that end up to a frame late: `SAME` | 2 of 12 | 0 of 12 |
| A chance in every drawn frame that comes true once, 4 games with rates 30 and 240: `DIFFERENT` | not played | 37 of 48 |
| Switched on once by waits, by a chance with delta time or in physics steps, 6 games: called a chance in every drawn frame | not played | 0 of 144 |

**New made-up games:** 17 with 12 seeds each and the default rates, played once. In four a mistake needs two rare numbers or more, four are the same without the mistake, in
four a chance in every drawn frame switches something, and in five something is switched on rightly. The SHA-256 of their names and scripts in a row is
`51db56758829ea284edc132c6d898a4226cd2011353aaf85d05a15792bb7ea88`. Good enough:

- at most one in 10 of the values with a mistake is `SAME (random numbers dealt again)`;
- no value that 0.2.13 calls `SAME` in the ones without a mistake is lost, unless the code shows that the rate matters;
- none of the five is called a chance in every drawn frame, and at least half of the chances are `DIFFERENT`.

**Projects:** Godot 4 games from code searches for a line such as `if randf() < 0.01:` in `_process`. Most of them were used in the group before, so they are not
new. The rules for the license, the size, native code and C# are the ones from before. Each plays 5 seconds with the usual keys, at 30, 60 and 240 FPS, in the first scene in
which seed 1 and seed 2 differ at 60 FPS. Up to eight values that differ there are watched, five of them numbers or switches if there are so many. 0.2.13 and the program from the commit
with this plan play all of them. What counts:

- **A `DIFFERENT` from the moment of the first change** is right when the code explains it, and the program doesn't say it any more in a copy in which that code runs in
  physics steps. One wrong one is too many: then this change is taken out again.
- **A `SAME (random numbers dealt again)` that is gone** was wrong when the code shows that the rate matters with some numbers. At most one in 10 may be without such a reason.

**The new made-up games, played once with the program from the commit with this plan:**

- 5 of 48 values with a mistake were `SAME (random numbers dealt again)`, so that goal was just missed. All five are from a game with a die in which two sixes in a row matter.
- All 72 without a mistake are `SAME`.
- Of the five games in which something is switched on rightly none was called a chance in every drawn frame, in 60 runs. The chances were `DIFFERENT` in 45 of 48.

**Changed after that, before any project was played:**

- The six deals covered the range only for numbers like `randf()`. A whole number comes from the rest of a division, so a die could miss its six in all of them. Now the seeds are
  chosen so that a die, a number out of a hundred and `randf()` all come from the wanted sixth.
- Which numbers stay in the same sixth was the same in all six deals, and so an unlucky order was unlucky in all of them. Now there are twelve deals. In six of them all numbers of
  a place come from one sixth, and in the other six each has its own. That makes 51 runs instead of 39 with the default rates, only for values that would be `SAME` this way.
- After it none of the 12 runs of the game with the die is `SAME`. Three more games with whole numbers, two or more in a row, were written before this program was played. None of their 36 values with a mistake
  is `SAME (random numbers dealt again)`, 5 of them are `SAME` because no such row comes up in the first runs, and all 60 values without a mistake are `SAME`. The first of the two changes alone was worse
  than before, with 11 of 12 for the die.

With 0.2.14 all these games were played again, apart from the ones with rates 30 and 240. None of the 144 values that depend on two rare numbers or more is `SAME (random numbers dealt again)`, and all 240 values
without a mistake are still `SAME`. 14 of the 144 are `SAME`, because the mistake never came up at any rate.

**A hang** came up while the first projects were played, so all of them were played again after the fix. A game may ask for a number until it is far from the last one. When all numbers of a place
come from one sixth, that loop never ends. Now the ninth question in the same part of a frame has a sixth of its own. The hang also showed an older mistake: when a run with other random
numbers doesn't end, the runs that could take a `DIFFERENT` back are not played, and it was reported anyway. Such a value is `NOT CHECKED` now, with the reason. Both have a test.

**The projects, 31 December 2026:** 80 searches gave 516 names. 380 have no file with a license, 23 have native code or C#, 26 are not for Godot 4, 11 are too large, 8 have no project
and one draws no number in `_process`. Of the 67 that are left nothing differs between two seeds in 42, and 25 have a scenario. The SHA-256 of their scenarios in a row, with `%s` as the folder of the
project, is `555efc1af3e57a2bf53c9c2970d78d4cfb1325ba646cfc5c2488c2e0c2b801dc`.

- **`DIFFERENT` from the moment of the first change: 6 of 6 values are right,** in four games. 0.2.13 gave up on all of them. A light goes out, a price falls, an obstacle comes and
  a turret fires, each after a chance in every drawn frame. In copies that take that chance in physics steps all six are `SAME`.
- **Two of four `SAME (random numbers dealt again)` are gone,** both with a reason in the code. A player aims at the mouse through a camera whose shake fades by a fixed share per frame, and a lamp
  starts several short waits again without the time that was left. Another lamp with the same script is still `SAME`, so that one is doubtful. That is too few to say how often this answer is wrong now.
- No other verdict changed between the two programs, apart from one game that did not end within 90 seconds with 0.2.13 and did with this one. Both runs were made next to other work.
- Most of these projects were used in the group before.

### Games made for the hints

The plan was written on 26 December 2026, before the first run. Until then the games were
only loaded once, to see that Godot can read them.

- **Games:** `tests/hint_games.cpp` writes eight small games and puts 53 known mistakes into
  them, one at a time. The SHA-256 of that file was
  `8cc0b25684e8a49ae1a45c8327df3bdaaa77898da1af518d9256426e70e851fe`. Every mistake has a
  list of the hints that describe it. For some of them no hint is fine too, because the report
  has no sentence for that kind.
- **Two halves:** the first four games may lead to changes in the tool. The last four are
  played only once after that. What comes out there is the result that counts. Mistakes in the
  games themselves can be corrected, and each correction is written down.
- **Good enough,** in the last four games: at least 9 of 10 hints are right, at least 8 of 10
  mistakes of a kind that has a hint get one, and nothing is found in the games without a mistake.

What came out:

| | First four games, 0.2.7 | First four, after the changes | Last four, played once |
|---|---|---|---|
| Mistakes | 26 | 26 | 27 |
| Right hint | 12 | 23 | 19 |
| Wrong hint | 1 | 0 | 2 |
| No hint, and the report has a sentence for it | 7 | 1 | 2 |
| No hint, and that is fine | 2 | 2 | 3 |
| Not found | 4 | 0 | 1 |

- Nothing was found in the games without a mistake.
- **Hints:** 19 of 21 in the last four games, so the goal of 9 in 10 is just reached. 21 is not many.
- **Kinds that have a hint:** without the mistakes for which no hint is fine too, 17 are left of
  the 26 that were found. 15 of them got a right hint, 2 got none and none got a wrong one.
- **The wrong ones** are both about a ball that bounces between two walls and loses a little at
  each wall. The report says that one thing went another way. It was several, one at each wall.
  Since 0.2.8 it doesn't say that any more. One of the two now gets the hint for a difference that
  shrinks with the length of a frame, which is right, and the other one gets none, which is fine too.
  All eight games were played again after that: 43 right hints, none wrong, and the three without a
  hint are still there. They are not new games any more.
- **No hint:** a figure that stops for a timer and then goes on, in both halves, and a lift that
  moves by a fixed step per drawn frame until it is at the top. The lift moves for less time at
  high rates, so three stretches in a row with the same proportion never come.
- **Not found:** a gem that should only be missed at 30 FPS lies where that rate sees it too.
  That is a mistake in the game, not in the tool.
- **Corrections in the games** before the last four were played: the program did not import the
  project first, so the very first start played nothing. The target of the shooter, the lift, the
  stun and the engine were moved or got a smaller allowance, because the mistake was smaller than
  what is allowed or hit by chance. Two lists of right hints got longer by the new hint for waits, and
  delta time applied twice next to a right part may be called shrinking, because the numbers are the
  same. The gear that comes late may have no hint, because the value catches up. The same
  corrections went into the last four games without playing them. The SHA-256 of the file is now
  `b95358b7ea4cb82bc1bbedff7e337f34d01a8b7f58030a3761d737ef8856533f`.
- To play them: `cmake --build build --target hint_games`, then
  `GODOT=/path/to/godot build/hint_games build/rsframerate`. It takes less than 20 minutes, and
  exit code 1 is expected.

- **The last three without a hint,** looked at for 0.2.9. The lift now has one, because it does the
  same at every rate when it is counted in drawn frames. The two figures that stop for a timer had an
  allowance of 0 frames. With that the games without the mistake are `DIFFERENT` too, because the value goes
  further than the allowance between two physics steps. That is a mistake in the games. The report
  says so now, and in one of the two it finds the lost step behind it. The new hint was added to the
  lists of the three mistakes with 0 frames. The SHA-256 of the file is now
  `d98cb444f979592bdddceb1aa67bd94e110b9a858f1587194285aa323de7d0e3`.
- All eight games again with 0.2.9: 48 right hints, none wrong, none missing for a kind that has one, and
  the gem that the game shows at every rate. That is no new result, because the games are used up.

### New games for the hints

The plan was written on 26 December 2026, before the first run. There is a new hint: a value that falls
behind by a little at several moments, and moves as it should in between. The first eight games were used to build
it, so they say nothing about it.

- **Games:** six new ones in `tests/hint_games.cpp`, numbers 9 to 14, with 35 mistakes. The SHA-256 of the file is
  `6929a87599aca7c1eb34cdcf6ae779d40597cb25ca037c5927704a1a17209474`. Until the plan was written only the games
  without a mistake were played, and nothing was found in them.
- **How:** all of them are played once with the program from the commit with this plan. Mistakes in the games
  themselves can be corrected, and each correction is written down.
- **Good enough:** as before. At least 9 of 10 hints are right, and at least 8 of 10 mistakes of a kind that has a
  hint get one.

What came out:

| | New games, played once |
|---|---|
| Mistakes | 35 |
| Right hint | 30 |
| Wrong hint | 0 |
| No hint, and the report has a sentence for it | 1 |
| No hint, and that is fine | 2 |
| Not found | 2 |

- Nothing was found in the games without a mistake. **Both goals were reached:** 30 of 30 hints are right, and one of the
  mistakes with a hint of its own got none.
- **The new hint** came twice and was right both times, for a ghost that rests or turns at each wall.
- **No hint:** a gun that loads in drawn frames and starts again from zero. 0.3 s are a whole number of frames at all rates but
  144, where it takes 1.9% longer, and the hint needed 2%. Now it needs 1%.
- **Not found:** a flight and an interest rate that are calculated in drawn frames. Both stay inside the two frames that are
  allowed. That is a mistake in the games, not in the tool.
- The first eight games again, with that change: 49 right hints, none wrong and none missing. Two lists of right hints
  got longer by the new one, because a ball that turns around at a wall loses up to a frame there.

### Sixth group

The plan was written on 26 December 2026, before the first run. The tool is the one from
that commit (af47cd2), which also moves changes of `Engine.time_scale`.

- **Projects:** Godot 4 games with a license whose last change was between December 2022 and
  May 2023, from 24 searches on GitHub. The searches for all groups since the third asked for
  changes after May 2023, so nothing from there can come up again, and the names in the first
  two groups are taken out by hand. The rest goes as in the fifth group: order of the SHA-256
  of the names, no scenes that Godot itself can't load, no games in which nothing moves with
  the keys, the first 45 that are left.
- **Scenarios, values, false alarms, hints and misses:** as in the fifth group, with the same
  keys. The mistakes on purpose are half a fixed step per drawn frame and half the delta time
  of a drawn frame in a physics step.
- **Slow motion:** in copies of the projects without a finding, a script sets
  `Engine.time_scale` to 0.1 in physics step 71 and a timer sets it back after 0.3 s. In a
  second scenario it does so again in step 129, with 0. All values that `scan` calls the same
  without it are watched, with 0.2.6 and with the change. What is `DIFFERENT` is a false
  alarm, unless the code depends on the frame rate after the slow motion.
- **Mistakes in slow motion:** in at least 20 of these copies, a slow motion that lasts for
  six drawn frames, and one next to which a value gets a fixed step per drawn frame.
- **Good enough:** in the group at most 2 false alarms, at most 1 miss, and at least 8 of 10
  hints right. With slow motion at least 9 of 10 scenarios with a false alarm in 0.2.6 have
  none any more, no new one, and every mistake found that moves a value by more than the
  allowance.

What came out, with 0.2.6 and with 0.2.7:

- 650 projects from the searches, 225 of them Godot 4 with a main scene and without native
  code. The 45 are among the first 80 in the order of the names. In the others nothing moved
  with the keys, or they were a shader, an editor plugin and the like. The SHA-256 of the 45
  scenario files in a row is
  `38bf310e1ba6148002b0c34b310a6efeddd401f01b6e3a83ce6425b57d90ae68`.

| Result | 0.2.6 | 0.2.7 |
|---|---|---|
| Scenarios, one for each project | 45 | 45 |
| No finding | 33 | 33 |
| Different, and the code depends on the frame rate | 10 | 11 |
| False alarm | 0 | 0 |
| `NOT CHECKED` | 2 | 1 |

- With idle code, timers, tweens and animations tied to physics steps in a copy, all rates
  agree in the eleven. In one of them that also needed a fixed time in place of an animation
  of drawn pictures, which can't follow physics steps.
- The scenario that changed: a random node was missing in some runs, and 0.2.6 gave up
  on all values because of it. 0.2.7 compares the others and finds a score that is one lower
  at 30 FPS, because the game skips its first drawn frame.
- `NOT CHECKED` in both: a generator with a new seed in every run. The report names it.
- **Hints:** four scenarios had one. Three describe what the code does. The fourth, for the
  score, only says that one thing went another way. Four are too few for the goal of 8 in 10.
- **Misses: none.** 33 mistakes in 33 projects, 18 a fixed step per drawn frame and 15 the
  delta time of a drawn frame in a physics step. Seven did not move the value by more than
  the allowance. 25 of the other 26 were `DIFFERENT`. The last one is in a game that depends
  on random numbers, and was `NOT CHECKED`.
- **Slow motion:** 66 scenarios in 33 projects. In one a position is not a number any more once
  the time scale is 0, so that one is `NOT CHECKED`.

| | 0.2.6 | Changes moved | 0.2.7 |
|---|---|---|---|
| Scenarios with a finding | 48 | 8 | 0 |
| Values in them | 160 | 12 | 0 |

- So moving the changes alone missed the goal of 9 in 10. The twelve values that were left
  were already up to two frames behind before the slow motion, which is allowed. At a tenth of
  the speed the same distance is 20 frames. Since then the allowed frames count in the time of
  the game. The 0 is from the same scenarios after that change, not from new ones.
- **Mistakes in slow motion:** 99, three in each of the 33 projects. One kind was added, a fixed
  step in each drawn frame only while the game is slow. 18 did not move a value by more than the
  allowance. 78 of the other 81 were `DIFFERENT`. Three were `NOT CHECKED`, all in the game with
  random numbers.
- Real slow motion was not in the 45 scenarios. The game of the third group in which this false
  alarm was first seen was not tried again.

### Restarts

The plan was written on 26 December 2026, before the first run (commit 29c90d8). The idea: the probe writes down
when a new scene began. If a value is different and the scene did not change at the same
moments, the reference rate runs once more with the changes at the moments of the other
rate. If nothing is left of the difference, the value is `SAME`, with a note.

- **Projects:** Godot 4 games with a license and `reload_current_scene` in a script, from
  searches on GitHub, in the order of the SHA-256 of their names. They may have been used
  in an earlier group. The first 40 are taken in which the keys of the fifth group move
  something that is the same at every rate, and in which a restart works.
- **Restarts:** a script in a copy calls `reload_current_scene()` in physics step 71, while
  the key for "right" is held. In a second scenario it does so again in step 129, while
  "left" is held. All values that `scan` calls the same without a restart are watched.
- **False alarms:** each value that is `DIFFERENT` with a restart, unless the code depends on
  the frame rate after it. Counted with 0.2.5 and with the change.
- **Mistakes on purpose:** in at least 25 of the projects, all with the restart in step 71: a
  fixed step per drawn frame in the new scene, one step there that is multiplied by the
  delta time of a drawn frame, and a restart after a number of drawn frames.
- **Good enough:** at least 9 of 10 scenarios with a false alarm in 0.2.5 have none any more,
  no new one, and every mistake found that moves a value by more than the allowance.

What came out:

- 461 projects from 16 searches, 90 of them restart a level in a script. In 54 the keys
  move something that is the same at every rate. In five of those a watched node was gone
  after the restart, because it only appears by chance or late. They don't count.

| | First 40 projects | The other 9 |
|---|---|---|
| Scenarios | 80 | 18 |
| With a finding, 0.2.5 | 66 (195 values) | 13 (71 values) |
| With a finding, 0.2.6 | 2 (3 values) | 3 (7 values) |

- The first try only moved the scene changes, and 47 of the first 40 projects' scenarios
  still had a finding. Almost all of them were one thing: at 240 FPS three frames show the
  new scene before its first physics step, and at 60 FPS none does. The probe now writes
  down what a scene begins with. That left 5, and 6 in the other nine projects.
- Three more changes came out of those, so the nine are not new projects any more either:
  what happens in the last two frames of a scene doesn't count, one run may have another
  scene change that the other one just misses, and the faster of the two rates runs again
  instead of always the reference. With 120 physics steps a second, 60 FPS can't move a
  restart by one step.
- The five that are left: in two an attack or an enemy follows timers and drawn frames, and
  all rates agree when those are tied to physics steps in a copy. One is the known slow
  motion on a hit. In the last two, both in one game, something pushes the player a physics
  step earlier at 144 and 240 FPS, and the reason was not found. Those three count as false
  alarms.
- **Mistakes on purpose:** 112 in 28 projects, a fourth kind was added: the delta time of a
  drawn frame in a physics step. 12 did not move the value by more than the allowance,
  mostly because the game sets it again in every frame. 8 are in two games where the value
  depends on random numbers, and are `NOT CHECKED`. The other 92 were `DIFFERENT`.
- Without a restart put in, 693 values in the 54 projects got the same answer as with
  0.2.5. The one exception only changed while no scene was loaded, and is `NEVER MOVED` now.
- The three games in which this kind of false alarm was first seen were not tried again.

### Fifth group

The plan was written on 26 December 2026, before the first run at four rates (commit
5bba8d7):

- **Projects:** the 117 of the 223 downloads above that were not used there, minus those
  that turn out to be in an earlier group. They are taken in the order of the SHA-256 of
  their names. Left out: scenes that Godot itself can't load, and games where nothing moves
  with the keys below. The first 45 that are left are used.
- **Scenarios:** one for each project, 3 seconds, Godot 4.8, the default allowance. One rule
  presses the keys in all of them: an action for "right" from 0.5 to 1.5 s, "jump" or "up"
  at 1 s, "shoot" or "attack" at 1.5 s, "left" from 2 to 2.5 s. It is the main scene, or
  the scene where most values move when the main scene is a menu.
- **Values:** up to four, picked from a list of everything that moves at 30 and 60 FPS that
  doesn't show what differs: the player, something that moves by itself, a node that comes
  later, and a number that the player sees. Rotations get `1% radians`.
- **False alarms:** a finding is right when the code explains it and all rates agree after
  that code is tied to physics steps in a copy. Every other finding is a false alarm. A hint
  is right when it describes what the code does.
- **Misses, counted on their own:** one mistake on purpose in at least 25 projects without
  a finding, half of them a wrong delta time and half a fixed step per frame. It is a miss
  when the mistake changes a watched value by more than the allowance at one rate and not
  at another, and the report says `SAME`.
- **Good enough:** at most 2 false alarms, at most 1 miss, at least 8 of 10 hints right.
  Each kind of wrong answer gets a test that fails before it is fixed.

What came out, with 0.2.4 and the new scan, and again with the fixes in 0.2.5:

- 16 of the first 45 projects were in an earlier group or had a name like one there. They
  were replaced by the next ones before anybody looked at a result. One more was left out
  because it is a launcher and not a game. The SHA-256 of the 45 scenario files in a row is
  `4e60e2c6099ece036165427a5ae3d36ec12035fd2f63999eb34c81d571bf6fde`.

| Result | Before | 0.2.5 |
|---|---|---|
| Scenarios, one for each project | 45 | 45 |
| No finding | 33 | 34 |
| Different, and the code depends on the frame rate | 8 | 8 |
| False alarm | 2 | 1 |
| `NOT CHECKED` | 2 | 2 |
| Scenarios with a right hint, of those with a hint | 3 of 5 | 5 of 5 |

- With idle code, timers, tweens and animations tied to physics steps in a copy, all rates
  agree in the eight. In three of them a wait starts again only in the frame after the last
  one ended, one counts frames, one moves and turns around in drawn frames, and in three a
  drawn frame decides when a key counts, something appears or a figure lands.
- One false alarm was new: a score went up in the very last frame at two rates. At the
  others it would have been one frame later, but the run was over. Fixed. The rule above
  called that finding right, because all rates agreed in the copy too. Reading the code
  showed that it wasn't.
- The other false alarm is the known one: a level restarts while a key is held. All
  of that game runs in physics steps. Its hint named a hit or a collision and now names the restart.
- The other wrong hint: a difference that shrinks with the frame time was only explained
  with delta time. Steps that each wait for the next frame look the same.
- So the goals for false alarms and misses were reached at once, the one for hints was not. The
  5 of 5 are the same scenarios after the fixes, not new ones.
- `NOT CHECKED`: one project loads a level on another thread, and in one the values only
  change while the game starts.
- **Misses: none.** 54 mistakes on purpose in 27 projects, 51 of them reached a watched
  value, in 26 projects. 50 were `DIFFERENT`. The last one only changed how a figure lands
  in the first 0.07 s, and that was `NOT CHECKED`. 31 were a fixed step per frame, 16 a
  wrong delta time and 4 a fixed number instead of delta time, so not half and half as
  planned. In eleven of them the step was small, a few allowances over the whole scenario.
- One of the mistakes showed a wrong answer that no scenario had: a shot that appears at
  another place at every rate and then stands still in that direction was `NOT CHECKED`, as
  if only the start of the game were different.

### Fourth group

The plan was written on 26 December 2026, before the first run at four rates (commit
5154aaf).

- **Projects:** from 20 searches on GitHub for GDScript games with a license, changed
  after August 2023, smaller than 60 MB, and not in an earlier group. Sorted by stars,
  without editors, plugins, card games and the like. 230 were downloaded. Left out:
  Godot 3, C# and native extensions, and games where nothing moves in a scenario of three
  seconds with a few keys.
- **Scenarios:** 53 in 51 projects, with 0.2.2, Godot 4.8 and the default allowance.
  Rotations get `1% radians`, as `scan` suggests. The values were picked from a list of
  everything that moves, made at 30 and 60 FPS, without looking at which ones differ. In
  two of the projects that list already failed, because the probe script did not load. The
  names stay out of the repository. The SHA-256 of all scenario files in a row is
  `16d94d3ec8cc635d0569f46717ea18ac631e5e73b4884a65bde718e65c937160`.
- **Right or wrong:** a finding is right when the code explains it and all rates agree
  after that code is tied to physics steps in a copy. Everything else is a false alarm. A
  hint is right when it describes what the code does.
- **Mistakes on purpose:** one each in at least 20 of the projects without a finding.
- **Good enough:** at most 3 false alarms, at least 8 of 10 hints right, and every mistake
  found that changes a watched value by more than the allowance. Each kind of wrong answer
  gets a test that fails before it is fixed.

The result with 0.2.2, and again with the fixes that came out of it:

| Result | 0.2.2 | 0.2.3 |
|---|---|---|
| Scenarios | 53 | 53 |
| No finding | 41 | 42 |
| Different, and the code depends on the frame rate | 7 | 8 |
| False alarm | 1 | 0 |
| `NOT CHECKED` | 3 | 2 |
| Nothing moved | 1 | 1 |
| Scenarios with a right hint, of those with a hint | 4 of 5 | 5 of 5 |

- All seven findings are right. With idle code, timers, tweens and animations tied to
  physics steps in a copy, all rates agree. Four change a value in every frame without delta
  time, and in four a drawn frame decides in which physics step a jump, a walk or a
  landing begins.
- The false alarm: a game pauses itself in its first frame, because the mouse can't be
  captured without a window. Before that two physics steps fit in at 30 FPS, one at 60 and
  none at 240. That is `NOT CHECKED` now. The hint there was wrong too.
- `NOT CHECKED` with 0.2.2: in two projects the probe did not load, because they turn
  GDScript warnings into errors. One of them has no finding now, the other one is the
  eighth right finding. The third game calls `randomize()`, so its enemies are somewhere
  else in every run and hit the player at another time. When two runs happen to agree, it
  is `DIFFERENT`. That is right too, its speed changes by a fixed step per frame.
- In the scenario where nothing moved, the ball leaves its place in the scene tree at
  0.5 s. The report now says that it was last seen then.
- 28 mistakes on purpose, in 28 projects. Two of them did not reach a watched value. 25 of
  the other 26 were `DIFFERENT`. The last one sent a position to infinity at 30 FPS, and
  the run was `NOT CHECKED` for that reason.
- The mistakes showed two more wrong hints. A wrong delta time in a physics step was
  called a one-time change, and a jump that lasted 26 ms longer was called an event one
  frame late. Both are fixed.

### One event on another frame

Added in 0.2.2, `findOneEvent` in `src/compare.cpp`. It only writes a hint and never
changes a verdict. Tried on 26 December 2026 with Godot 4.8 in seven of Godot's own demo
projects, all without a finding before the changes:

- A level restart put into five of them, at 2 or 3 moments while a key is held and at 2
  or 3 when the key goes down: 24 scenarios, all `DIFFERENT`. In 19 the report named one
  event. In one it said that the difference shrinks with the frame time, and in 4 it gave
  no reason. Three of those 4 are in one game.
- 18 mistakes put in on purpose, mostly the wrong delta time or none, were all found. One
  value got the new hint although it was wrong there: the mistake was in the jump, and
  the hint stood under the horizontal position. The reason: with the wrong delta time the
  player jumps higher at 240 FPS, comes down on the edge of a wall at 2.0 s and is pushed
  aside. So there was one event, but it followed from the height, which was wrong from
  1.07 s on. Since 0.2.3 the hint names the value that was different first.
- 0.2.1 gave the same verdicts and numbers in all 50 scenarios.
- 300 made-up runs for each kind of motion: the hint came for 93% of the restarts and
  late stops that were `DIFFERENT`, and for 5% of the runs with a speed that is off by
  1 to 20%. The program for these runs is not in the repository.

### False alarms

Measured with Godot 4.8, hand-picked values and the default allowance. The first two
groups were measured with 0.1.0 and the fixes after it, on 25 December 2026, and not
again since. The third has only projects that were not used before. Its values were
chosen before the first run, which was made with 0.2.0. In that run nothing moved in two
of its scenarios, so one was dropped and one got another value.

| Result | First | Second | Third, 0.2.0 | Third, 0.2.1 |
|---|---|---|---|---|
| Scenarios | 42 | 17 | 47 | 47 |
| Projects | 38 | 15 | 46 | 46 |
| No finding | 34 | 10 | 30 | 30 |
| Different, and the code depends on the frame rate | 8 | 5 | 8 | 8 |
| False alarm | 0 | 1 | 2 | 2 |
| `NOT CHECKED` | 0 | 1 | 7 | 7 |

A finding counts as right when all rates agree after the code in question is tied to
physics steps in a copy. In the third group that was tried for seven of the eight. One
value out of 34 was left, a vertical speed in a game with 240 physics steps a second. It
has spikes that fall between the frames of the slower rates. In the eighth game, a timer
ends slow motion, and the step in which it starts is subtracted without the time scale. The slow motion then lasts 0.07 s at 30 FPS and 0.36 s at 240.

The false alarms:

- Second group and third group, one each: a level restarts while a key is held. The
  restart waits for the next frame, and the player walks one physics step (1/60 s)
  further.
- Third group, 0.2.0: an enemy with a random speed. Two timers fell into one frame at
  some rates, so the enemies got their numbers in another order. Fixed in 0.2.1, the
  value is now `NOT CHECKED`.
- Third group, 0.2.1: slow motion on a hit starts one physics step later at 30 FPS, and
  that step lasts 0.1 s. 0.2.0 could not read this scenario at all. Without the slow
  motion all rates agree.

`NOT CHECKED` in the third group with 0.2.1: three games have a random number
generator with a new seed in every run, two values
depend on random numbers, one game reads the measured frame rate, and one physics scene
gives another result every time, for a reason that was not found. With 0.2.0 two of the
seven were games with slow motion, which was a mistake in the probe.

A game that calls `randomize()` can get another answer for single values when the tool is
started again. In one scenario two speeds went from `DIFFERENT` to `NOT CHECKED`, while
the positions stayed `DIFFERENT`.

One result of the first group was unclear before: a fight that went another way at
30 FPS. An attack there ends with an animation that follows the drawn frames, and one
physics step decides whether the enemy touches the player. With the animation tied to
physics steps in a copy, all rates agree, so the finding is right.

21 mistakes put on purpose into copies of the first groups were all found: the wrong
delta time in physics code, no delta time, movement in the wrong callback, and
damping by a fixed factor. So were 18 in the third group, with 0.2.1: the wrong delta
time in physics code, and a fixed step in every frame.

## Decisions

- Only values the user picks can fail. Comparing every value in a scene gave far too
  many false alarms (animated bones, smoothed cameras, one or two frames of delay).
- A value that never moves is reported as `NEVER MOVED`. If nothing moved, the exit
  code is 2.
- The hint about random numbers never changes a verdict. The probe looks for the next two
  random numbers among the first million that follow from its own seed. If they are not
  there and the two runs differ in them, the game set another seed.
- Without that proof only files with `RandomNumberGenerator.new()` and without `.seed =`
  are named, and the text says "may".
- The random seed is set in `_init` of the start script, before the autoloads exist, and
  once more before the scene loads.
- Settings that the chosen engine ignores are errors.
- `src/windows.manifest` makes Windows take every path as UTF-8 (Windows 10 1903 or newer;
  older versions ignore it).
- Every rate runs twice. If the two runs disagree, the value is `NOT CHECKED`.
- In Godot the second run waits 2 ms per frame. Values that read the real clock then
  differ between the two runs and don't pass for frame rate bugs.
- After a difference in a Godot scenario the reference rate runs with three other seeds.
  They explain a difference when they change the value no later and at least half as much.
  The seeds are not used on every run, because that would cost three runs for nothing.
- A change of `Engine.time_scale` is moved to the physics step where it came at the slower
  rate, and the game has to ask for the same changes in that run, no further away than one
  frame of each rate. If a scale lasts for the same number of drawn frames at both rates, the
  game counts frames, and nothing is moved.
- The probe sets the time scale after the timers, the tweens and the calls that wait. That is
  the last moment before Godot reads it. While it holds a change back, the number is off by
  one part in 10^12, so that it sees when the game asks for the same one.
- A fade asks for other scales at every rate. Those are not moved: the game often reads the
  last scale to get the next one, so a wrong fade would pass for a right one.
- In slow motion the allowed frames count in game time, but never less than in real time.
- A new seed at every physics step mixes up the numbers of timers, which fall into different steps
  at different rates. So it is only used as proof in runs of its own, and only when nothing is left of a
  difference. What differs there is not a finding.
- Three ways to deal are not three chances for a wrong `SAME`: each has to agree at all rates in two deals of its own.
- The third way to deal goes by the place in the source and the object. An object is known by its path in the tree without the
  numbers that Godot gives, and by how many with the same path came before it. From Godot 4.5 on the callers belong to the
  place, because a helper function is often used in every drawn frame and for a decision. A static function has no object, so
  everything that calls it shares its numbers.
- With one number for each place it doesn't matter how often or in which order a game draws, so static functions and Godot before 4.5
  are no problem there. The numbers come from the middle of the range, between 0.35 and 0.65. Otherwise `randf() < 2 * delta` would often
  come true at 30 FPS and never at 240, and that is a right way to write a chance. The price is that rare things don't happen in those runs. In
  physics steps the second question of a step gets another number than the first one, because the steps are the same at every rate.
- Those runs count only when the scene and the time scale change at the same moments at every rate, and when the game uses no script
  whose random numbers the tool can't replace, such as one inside a scene file.
- "Nothing left of the difference" with held numbers is no reason for `SAME`. A chance in every drawn frame may be one that never comes true there.
- Eight runs at each of two rates stand apart by chance once in 6435 times, when nothing in the game depends on the rate. The value at the end
  is compared, and it was chosen before the first run.
- A game that hangs is played once. The others of the same kind would take as long.
- What draws numbers in every drawn frame can't be dealt by the order, because then the count of frames would matter. So only
  the part after the last `_process` goes by the order, and only when it draws anything.
- In a drawn frame the seed belongs to the stretch of time that one frame of the slowest rate takes.
  A timer mostly ends in the same stretch at every rate.
- Godot takes `Engine.time_scale` for delta when a frame begins, before any script runs.
  The probe looks at the scale at several points and takes the one that fits a frame.
- A constant offset after a restart is only allowed when another run proves that the moment
  of the restart is the whole reason. Allowing the offset itself would also hide a dash or a
  jump that is multiplied by delta time.
- When slow motion begins at the same moment in two runs at one rate and ends at different ones, the
  report names the real clock and doesn't look for generators in the source. The second run waits 2 ms
  per frame, so what the clock ends is over after fewer frames.
- For fixed seeds the scripts are changed in memory, by the first autoload. Earlier the names of the other
  autoloads aren't known yet, and later their `_ready` has already run. `randomize()` can't be
  replaced from outside, and setting the seed again after each `_ready` is too late for a script that draws a
  number right behind it.
- Before the scripts are changed, the scripts of the autoloads and the scene are loaded, in the order of the game. An autoload
  that is a scene is left to Godot. When the tool had loaded it before, Godot could not make it.
- A project with a method called `randomize` keeps every call of that name, because the text of a script
  doesn't show which one is meant.
- What two runs already agreed on is not judged again with fixed seeds, unless that shows a difference.
- "One event" needs a lead over the reference that was the same until then. The middle values of
  four stretches before the event may differ by 0.3 of what is left after it, and a quarter of a frame.
- That run is made at the faster of the two rates, because only that one can move a scene
  change by a single physics step. It has to change the scene as often as the slower one,
  and no change may be further away than the allowed frames.
- Setting a seed with `seed()` is not looked for in the source. The probe sees when the
  global random numbers don't follow from its own seed.
- The hint for several moments looks at the time by which a run is behind, which is the distance divided by the
  speed. It has to be the same in stretches of at least four samples and to change by 0.4 of a frame or more between
  them, always in the same direction. It is only used when no other hint fits.
- The hint for waits needs one wait that explains the steps at every rate: at least four equal
  steps, no step in every frame, and each mean time between them no more than one frame longer.
- A value that is partly right only gets the hint for a fixed step per frame when its changes
  lie on a line over the frame rate in three stretches in a row. For delta time that is applied
  twice this is not possible, because a coarse calculation gives the same line.
- A constant offset after one event gets a hint instead. The run has to be ahead or behind
  by the same time from one moment on, because the distance alone grows while a player
  speeds up. 1.25 frames of the slower rate is the limit for "a frame early or late".
  Above that the report only says that one thing went another way.
- A value that stands still after two frames is not a finding, but it isn't `SAME` either.
  A constant that is wrong from the start would look like that. It doesn't make the other
  parts of a vector `NOT CHECKED`.
- The probe is loaded by a second script without any warnings. That one turns warnings off
  while it loads the probe, and the project gets its own setting back.
- The files of a release come from the artifacts of the CI run. A script in the GitHub tab
  can read them there, check their SHA-256 and put them into the release form.
- `release.yml` downloads the Windows and macOS files of a release and runs them once. It
  is started by hand after publishing.
- `frame=` is required. Without it nothing shows that the game ran at the rate it was
  asked for.
- Output that stops in the middle of an `rsfr` line makes the run unusable, because a
  cut number still reads as a number.
- The default allowance is 1% of the range at the reference rate and 2 frames of the
  slower rate. With 1 frame, a scene restart in one real project was a false alarm.
- The last two frames of the reference don't count when the other run is ahead there. The
  reference may get to the same value within the allowed frames, but nobody sees that. A
  value that lasts for less than eight frames is compared to its end.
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
- The scan looks at nodes when they come into the tree. A node that takes the path of an
  older one goes on with its values, because `[watch]` does the same.
- Input times must fall on a frame at every rate. With the default rates that is a
  multiple of 1/6 second.
- The Godot probe spends one frame with a shorter physics step before it loads the
  scene. Without it, rounding moves physics ticks to the next frame at 144 FPS only.
- A string in the source holds no more than 16380 bytes, because MSVC takes no longer ones. Two next to each other count
  as two.
- No source file may be called `process.h`. It hides the Windows header of that name
  and breaks `<thread>`.

- Inside a log line only `rsfr t=` counts, after a space, `:`, `]` or `|`. A line that
  just mentions rsfr is not an error.
- There is no `engine = unreal`. The options fit into `command`, and pressing buttons
  would need a plugin that can't be compiled here.

## Next

1. Unreal with a line that the game prints itself, from `UE_LOG` and from a Blueprint.
   That needs a machine with the engine.
2. Nothing else. What is left out on purpose is in [PLAN.md](../PLAN.md).

Main versions come one after the other, and each has one large new feature. Fixes and checks come out with a small number.

### Plan for 3.0.0: play once, compare at every rate

Decided on 1 January 2027 before the code. Looked up before that: there are more recorders for Godot than before, and all
play back in the same game at one frame rate. None was found that writes a scenario for several.

- `rsframerate record FOLDER` starts the game with a window, in a copy as `project` does. Somebody plays, and closes it. Then the tool prints a scenario with what was pressed
  and the values that moved, and plays it at 60 and 240 FPS.
- `[input]` learns keys, mouse buttons and the place of the mouse, because many games don't use actions. In the 30 games above, 231 of 396 scenes stood still.
- Input is put on frames of 60 FPS, so a recorded scenario has `rates = 60 240`. The default rates only share every sixth of a second.
- First open question: does a recording lead to the same place when it is played again at 60 FPS? Random numbers and the real clock can change it. The tool has to compare
  the replay with what it recorded, and say so when they part.

How it is going to work, decided before the code:

- The game is recorded with the same fixed step that it is played with later, 60 FPS, and waits for the real clock after every frame. A machine that is too slow
  gives slow motion and no other steps. So the steps of the replay are the same ones.
- Only what the window of the game is given by the system is written down, and keys only while that window has the focus. Keys that go into a text field
  of the game are not written at all. Nothing else is read: no keyboard hook, no list of pressed keys, no game controller.
- The recorded values are compared with a replay at 60 FPS. The report says how many of them come out the same, and when the first one parts.
- After that it goes on like `project` with a single scene.

The measurement, written on 1 January 2027 before any run:

- **Games:** Godot 4 games from GitHub that were never used here, found with other words (platformer, shooter, roguelike, survival, puzzle, arcade, fps) and put in the order of
  SHA-256. Every game of the earlier search is left out. The first 10 are for building, the next 20 are only played when it is finished.
- **Who plays:** a script with real key and mouse events of an X server, 15 seconds in the main scene: clicks on the screen, then WASD, arrows, space and mouse travel. Each game has its own
  random order.
- **The open question:** in how many games does everything that moved end at the same place in the replay, and does the tool say so in the others?
- **Mistakes:** in each game where a script of the main scene does something in every frame, one mistake is put into it and the game is recorded again with the same player, because the saved scenario only
  watches what it found before. Found: that script is named. The mistake is `* delta` replaced by a fixed number in `_process`, or a fixed step for the position or the rotation there.
- **False alarms:** every finding in the unchanged games is read in the code.
- **Keys of others:** while a recording runs, keys are typed into another window. None of them may be in the output or in any file of the tool.
- **Good enough:** at least 70% of the recordings in which something moved lead to the same place, every other one is reported, at least 70% of the mistakes that change something are found, and no
  more than one finding in ten is wrong.

What changed against this plan while it was built with the first 10 games:

- Mouse movement is one event for each frame of 60 FPS and comes at the same moment at every rate. Spread over the frames in between, a click could come before the mouse is there.
- A game that asks where the mouse is gets the place of that moment in a window, before the event comes. So the place at the end of each frame is written down too.
- The scripts of the game get the mouse mode that they asked for, in memory. Without that no first-person game looks around in a replay.
- A variable that holds the time of a frame, and scripts in `addons`, no longer make a finding, in `project` too.
- The games with 3D scenes were drawn at 480 by 270, because there is no graphics card here. Some still ran at 4 to 10 FPS, so less than 15 seconds were recorded.

What came out with the next 20 games, on 1 January 2027, each recorded once:

- **The open question:** in 17 games something moved. In 14 every value was at the same place at the end of the replay, in 13 of them all the time. That is 82%. The other three were reported. In one all nodes were gone
  one frame earlier, in the others single objects went another way. All three ran in slow motion. Why they part was not looked into.
- **Findings in the unchanged games:** two, and both are right after reading the code: an animation that goes on after ten drawn frames, and a speed that grows by a part of itself in every frame.
- **Mistakes:** ten games had a script that could be changed. In two the change had no effect in the played time. The other eight were found.
- **Keys of others:** `tests/other_keys.py` types into two windows. None of the keys for the other one was in the output or in a file of the tool.
- **What it leaves behind:** run 11 of `harmless` passed on all three systems. Runs 7 to 10 failed on Windows. Three times the folder of a recording stayed in the temporary one, because with a window Godot
  writes a shader cache whose names are longer than Windows allows for most programs. The tool removes such files now.
- After the measurement the last tenth of a second of a recording was cut off. In one game the script had clicked on its button to quit, and the scenario was over too soon. Five of the games were recorded again with that.
- Nobody has played by hand, and a real graphics card was not used. Games with a server or several players were not looked for.

### Plan for 2.0.0: a whole project without a scenario

Looked up on 31 December 2026, with web searches and no questions to anybody:

- **Recording input for Godot 4 exists several times,** in addons that are kept up. They store their own format for a replay in the same game. None was found that
  writes a scenario for several frame rates, so it would still be useful here, but the gap is smaller.
- **Starting every scene exists too,** in scripts that look for errors in the log. None was found that plays the scenes at several frame rates and
  compares what happens. The usual advice for these bugs is to switch the frame rate in a menu and look.
- The first thing somebody has to do here is to write a scenario: which scene, which buttons, which values. A project with 40 scenes needs 40 of them. That
  is the largest step before the first answer, so it comes first.

How it is going to work, decided before the code:

- `rsframerate project FOLDER` lists the scenes of a project, plays each one for a short time at a slow and at a fast rate, twice each, and presses the project's own
  actions at fixed moments. Actions that begin with `ui_` are left out, because they mostly leave the scene.
- It looks at what a scan looks at. What differs between two runs at one rate is left out and counted.
- The report has one part for each script and not for each scene, because one mistake shows in every scene that uses the script. It names the script with the line,
  the values and the scenes. The search from 1.0.0 finds the script.
- Every scene is in the report. A scene that can't be loaded, that leaves at once, that has an error or in which nothing moves is listed as not judged, with the reason.
- It prints a scenario for each finding that can be saved and played again. It writes no file on its own.
- `--seconds`, `--scenes` with a pattern and `--jobs` make it shorter. The time that is left is printed, because a large project takes long.

The measurement, written before any run:

- **Projects:** Godot 4 games from GitHub as for 1.0.0, in the same order, the next ones after those that were used there. The first 10 are for building the
  feature, the next 30 are only played when it is finished.
- **How many scenes are judged:** the share of scenes with at least one value that moves and can be compared, and the reasons for the others.
- **Mistakes:** the same script as for 1.0.0 puts one mistake at a time into a script that does something in one of the scenes, up to three in each game. Found: a finding that
  the project did not have before, which names the changed file.
- **False alarms:** up to 40 findings in the unchanged games are read in the code, chosen by the order of the SHA-256 of project and value.
- **Good enough:** at least 70% of the mistakes that change something in the played time are found, and at most 10% of the findings that were read are false. If that
  isn't reached, it stays 1.x until it is.

What changed against this plan while it was built with the first 10 games:

- Actions with a name like `pause`, `quit` or `menu` are not pressed either. After them nothing else can be seen.
- Everything happens in a copy of the project. Somebody who writes a scenario picks a scene. Here every scene runs, and one may be an editor for levels that
  writes into `res://`. The copy is also why the tool can import the project itself.
- When a scene is paused, the button with the focus is pressed and it plays again. Five of the levels in one game were behind such a menu.
- `--scenes` may be there several times.

What came out of the first 30 games, on 31 December 2026: 11 findings in 7 games, and the code at each was read. Nine were right and two were not, both in one game, so
**18% were false, which was not good enough.** In both something began one drawn frame earlier at the fast rate. The mistakes were not played
with that version. Two rules were added after that:

- A finding needs more than one event, more than what two frames at 30 FPS allow, and more than another order in the first frames. For the last one the
  script is held only in the first two frames of the slow rate. When that is enough, the value is listed as harmless.
- Values without a script are listed once for each property of a script.

So it was measured again with the next 30 games in the same order and with the same limits, on 1 January 2027:

- **Scenes:** 396 scenes, 137 judged. In 231 nothing moved, 18 have no script values and no body, 5 left before their first frame, 2 moved differently in every run, 2 could not
  be loaded and one stayed paused. Menus, parts of a level and games that read keys directly are most of them.
- **False alarms:** four findings in three games, all right after reading the code: a cooldown and a loop that wait for the next frame, and the delta time of a frame in
  a physics step, twice. Four are too few to say much about the 10%. With the first 30 games it is 13 of 14, but the new rules were made with those.
- **Mistakes:** 84 in 25 games, and 72 in 24 of them changed a value in the played time. **68 of the 72 were found, which is 94%,** each time with the changed
  script alone. Of the other four, one timer was given up as not in a script, two in one game ended the search without an answer, and one value depends on random numbers. In five games no
  judged scene had a script that does something in every frame, or there was no new one to change.
- A mistake was played in up to six of the scenes that use the script, and not in the whole project again, to save time.
- **Time:** a project took 42 seconds in the middle and 5.4 minutes at most, on two processor cores with two runs at once.
- After that only the folder for temporary files during the import was changed. The editor starts Java when it finds one, and that left a folder behind on Windows (run 5 of `harmless`).

### Plan for 1.0.0: which script is it?

Today the report says that `health` is different and what kind of mistake that looks like. In a project with 50 scripts the search only
begins there. The copies of games that were used to confirm findings show the way: when the guilty code runs in fixed steps, the difference is gone.
The tool can do that itself, because it already changes scripts in memory.

- For a Godot value that is `DIFFERENT`, play again with the `_process` of one script at a time running at a fixed step, the same at every rate.
  With many scripts, half of them at a time first.
- When the difference goes away with one script and stays with the others, the report names its file and the line of the function.
- When no single script explains it, the report says so and names none. A wrong name costs more time than no name.
- Nothing is written into the project, and the verdicts don't change.

A first try by hand, on 31 December 2026, with one made-up game of three scripts: a speed with a fixed factor in `a.gd`, a node in `b.gd` that moves with it, and
a counter in `c.gd` with a fixed step of its own. With `a.gd` in fixed steps the speed and the position were `SAME`, with `b.gd` or `c.gd` alone nothing changed, and the
counter needed `a.gd` and `c.gd` together. So the answer can be more than one script.

What was open then: a frame's delta time in `_physics_process` and `create_timer()` are held too, and `Timer` nodes are not. Scripts inside a scene file work. Input comes
at its own moments, also between two fixed steps, and what a held script does with it waits for the next one.

How it is going to work, decided on 31 December 2026 before the code:

- The fixed step is one frame of the slowest rate. A script that is held does nothing in most drawn frames of a fast rate, and gets the longer delta
  time in the others. At the slowest rate nothing changes, so the first runs of the scenario already show what has to come out.
- `_process`, `get_process_delta_time()`, `process_frame`, `Engine.get_process_frames()` and `create_timer()` of a script are held together. They are what
  a script can count drawn frames with. `_physics_process` runs the same steps at every rate, so it only matters when it uses one of them.
- First all scripts are held. When the difference stays, the reason is somewhere else, and no name is given. Otherwise a search by halves looks for the
  smallest set of scripts that is enough.
- A name is only given when the difference also comes back as soon as all scripts but this one are held.

The measurement, written on 31 December 2026 before any run:

- **Projects:** Godot 4 games from GitHub with a license that allows changes, in the order of the SHA-256 of `owner/name`. Left out: C# and native
  code, more than 100 MB, scenes that can't be loaded, and games where no value moves. The first 10 are for building the feature, the next 30 are
  only played when it is finished.
- **Scenarios:** 3 seconds, 30 60 144 240 FPS, all actions of the project pressed one after the other. Up to six moving values that are `SAME` in the original are watched.
- **Mistakes:** a script puts them in, up to four in each game and one at a time, into scripts that are in use: a step without delta time, delta time that is
  always 1/60, a smoothing with a fixed factor per frame, delta time of a frame in a physics step, a loop that waits for `process_frame`, and one that waits
  for a short `create_timer()`. The kind and the script are drawn with a fixed seed.
- **Counted:** every changed game with a value that is `DIFFERENT` now. Right: the changed file and no other is named. Missing: no name. Wrong: another file
  is named, alone or too. If a wrong name turns out to be right, for example because the other script has a mistake of its own, it is counted separately.
- **Good enough:** at least 80% right and at most 2% wrong. If that isn't reached, it stays 0.x until it is.

What came out of the first 30 games, on 31 December 2026: 94 changed games with a difference, from 24 of them. In two others no script does anything in
that scene, and in four no mistake moved a watched value. **80 were right, 3 wrong and 11 without a name, so it was not good enough.** In all three wrong ones the changed file was named, with a second one next to it.
The run had begun once before. It was stopped after 11 changed games, because a script and the one it extends were named together, and that was changed first.

Two rules changed after that, so these games no longer count:

- A difference counts as gone when less than a tenth of it is left. Four of the 11 without a name were looked at, and all four had such a rest, from rounding to other frames.
- The project's own class names can't get in the way any more. With a class called `Dealer`, `Probe` or `Steps` a part of the tool did not start.

So the same is measured again with 30 new games, the next ones in the same order, and with the same limits. This was written before their first run with a mistake.

What came out of these, on 31 December 2026: 91 changed games with a difference, from 25 of them. **82 were right and none wrong.** In one two scripts
were named because each is enough, and the changed one is one of them. Eight have no name. Four of those are one game with random numbers that the
tool can't replace. That is good enough by the limits above. Half of the changed games took no more than 19 runs with the search, and the longest took 69.
Without the search it takes 8 runs, and 11 or more when something is different.

The same 60 games also have values that depend on the frame rate without any change. Up to four of them were watched in 39 games. 29 values
were `DIFFERENT`, in 11 games. 18 got a name, and 11 did not. The code at the named lines was read, and it does something there
that counts drawn frames or waits for one. No copy with a repair was made, so this is weaker than the numbers above.

Changed after the second round, without another one: file names with `'`, `$` or `%s` in them.

## Working on it

    cmake -B build && cmake --build build
    GODOT=/path/to/godot ctest --test-dir build --output-on-failure

Bugs found in other projects don't go into this repository, its commit messages or its
CI logs before the owners know about them.
