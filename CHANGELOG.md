# Changelog

## 0.2.3 - 26 December 2026

- Godot projects that turn GDScript warnings into errors can be checked. Before, the
  script that plays the scenario did not load there.
- A value that only changes in the first two frames is `NOT CHECKED` instead of
  `DIFFERENT`. It happens when a game pauses itself as soon as it starts.
- When a node disappears before the end at every rate, its values say when they were last
  seen.
- A value that kept a constant distance after one event also names the value that was
  different before it. In a game with a wrong jump the hint only pointed to the wall that
  the player hit afterwards.
- "One event a frame early or late" is only said when one frame is enough to explain the
  distance.
- A value that changes faster at low frame rates gets a better explanation. It is mostly
  the delta time of a frame in a physics step, not a one-time change.

## 0.2.2 - 26 December 2026

- When a value keeps a constant distance after one event, the report says so and gives
  the approximate time. Examples are a level restart or an animation that ends one frame
  later, and a hit that only one frame rate sees. The value stays `DIFFERENT`.
- A single jump multiplied by delta time gets its own explanation. Before, the report
  called it a coarse calculation and suggested to allow it.

## 0.2.1 - 25 December 2026

- A Godot value that depends on random numbers is no longer reported as a frame rate
  bug. After a difference the scenario runs with three other seeds, and a value that
  they change about as much is `NOT CHECKED`.
- Scenarios with slow motion work, for example the short stop many games make on a hit.
  Before, the report said the game did not run at the rate it was asked for.

## 0.2.0 - 25 December 2026

- An `rsfr` line is also found behind the date and category that an engine's log puts in
  front of it. That makes scenarios with packaged Unreal games possible, and the readme
  has the options for them.
- Godot scenes are loaded the way the game itself changes scenes. In 0.1.0 a script
  that uses `current_scene` in `_ready` did not find it, and in one game the player
  never moved.
- Turning with the mouse while walking no longer looks like a frame rate bug.

## 0.1.0 - 25 December 2026

First release.

- Plays a scenario at 30, 60, 144 and 240 FPS, twice at each rate, and compares the
  values the game reports.
- Works with any program that takes the frame rate as an option and prints `rsfr`
  lines, and with Godot 4.3 or newer without changing the project.
- Presses input actions and moves the mouse in Godot scenarios.
- An allowance per value: an amount, a percentage, a number of frames, or an angle.
- Text and JSON reports with the first difference, the values at every rate, and a hint
  when the difference follows the frame rate or shrinks with the length of a frame.
- `rsframerate scan` lists the values of a Godot scene that are worth watching.
- A GitHub Action that can download Godot and writes the report into the job summary.
- Programs for Linux x64, Windows x64 and macOS on ARM.

Unreal, Unity and Godot 3 are not supported.
