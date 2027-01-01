# Plan

What is done and how it was measured is in [docs/STATUS.md](docs/STATUS.md).

## Main versions

Each has one large new feature that was tried with real projects. They come out only when the tests pass on Linux, Windows and macOS, the packed program ran
in a clean folder, and `tests/harmless.py` passed.

- 1.0.0: names the script behind a difference. Released.
- 2.0.0: plays a whole project without a scenario. Released.
- 3.0.0: records somebody who plays, and compares that at two frame rates. Released.

## 3.1

Known and not harmful:

- A script that calls `move_and_slide()` in `_process` can't be held completely, because Godot takes the frame time for the movement itself. Then the
  velocity gets a name and the position may not.
- `rsframerate project` presses only actions. Games that read keys or the mouse directly mostly stand still. `record` is for them.
- Without `window =` a Godot game sees a window of 64 by 64 pixels in 4.8, and one that keeps the player inside may hold it there. `project` and `scan` should use the size from the project.
- `record` leaves out game controllers, touch, double clicks, repeated keys, and keys that were held before the game began.
- After a crash while somebody plays, the recording is lost.
- The place of the mouse can be one frame off in a replay when a slow game asks for it in the middle of a frame.
- A report of `record` does not say that a `VisibleOnScreenNotifier2D` is the reason when a replay goes another way.
- A scene that waits for a parent or for data from another scene moves nothing on its own, and is listed as not judged.
- Something that begins one drawn frame earlier can make a thrown object fly another way. When that lasts, it can still be named.
- A value that differs because of random numbers in the script gets no name in a whole project, and then it is only in the list at the end.
- The action has no input for `project` yet.
- After `kill -9` a copy of the project stays in the temporary folder.
- Closing the console window on Windows by hand was not tried.
