# Plan

What is done and how it was measured is in [docs/STATUS.md](docs/STATUS.md).

## Main versions

Each has one large new feature that was tried with real projects. They come out only when the tests pass on Linux, Windows and macOS, the packed program ran
in a clean folder, and `tests/harmless.py` passed.

- 1.0.0: names the script behind a difference. Released.
- 2.0.0: plays a whole project without a scenario. Released.
- 3.0.0: records somebody who plays, and compares that at two frame rates. Released.

- 3.1.0: repairs only.

Nothing more is planned. What the program can't do is under "Known limits" in the [readme](README.md#known-limits). These would be new features, and they are left out on purpose: game controllers and touch in
a recording, keys and the mouse in `project`, and an input of the action for `project`.
