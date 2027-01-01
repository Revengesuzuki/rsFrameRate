# Plan

What is done and how it was measured is in [docs/STATUS.md](docs/STATUS.md).

## Main versions

Each has one large new feature that was tried with real projects. They come out only when the tests pass on Linux, Windows and macOS, the packed program ran
in a clean folder, and `tests/harmless.py` passed.

- 1.0.0: names the script behind a difference. Released.
- 2.0.0: plays a whole project without a scenario. Released.
- 3.0.0: next. Chosen after 2.0.0 is out, see "Next" in the status.

## 3.1

Known and not harmful:

- A script that calls `move_and_slide()` in `_process` can't be held completely, because Godot takes the frame time for the movement itself. Then the
  velocity gets a name and the position may not.
- `rsframerate project` presses only actions. Games that read keys or the mouse directly mostly stand still.
- A scene that waits for a parent or for data from another scene moves nothing on its own, and is listed as not judged.
- Something that begins one drawn frame earlier can make a thrown object fly another way. When that lasts, it can still be named.
- A value that differs because of random numbers in the script gets no name in a whole project, and then it is only in the list at the end.
- The action has no input for `project` yet.
- After `kill -9` a copy of the project stays in the temporary folder.
- Closing the console window on Windows by hand was not tried.
