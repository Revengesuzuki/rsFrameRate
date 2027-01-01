<picture><source media="(prefers-color-scheme: light)" srcset="docs/images/art/banner-light.webp"><img width="100%" src="docs/images/art/banner-dark.webp" alt="rsFrameRate. Your game works at 60 FPS. Does it at 144? A stopwatch with a film reel for a face."></picture>

You test on one machine, at one frame rate. A line like `health += 0.25` in the
update loop looks fine there, and heals four times as fast for a player with a
240 Hz screen. rsFrameRate plays the same scenario at 30, 60, 144 and 240 FPS,
compares the numbers your game reports, and shows the first one that drifts:

```
DIFFERENT    health
                        30 FPS      60 FPS     144 FPS     240 FPS
    at 0.025 s           40.25      40.375        40.9        41.5
    at the end            62.5          85         100         100
    First at 240 FPS: 41.5. The closest 60 FPS gets around that moment is 40.875, and 0.4475 is allowed.
    From 0.0333333 to 0.33 s it changes 8.00 times as much at 240 FPS as at 30.
    That is what a fixed step per frame looks like, without delta time.
SAME         shots
```

That output comes from [examples/turret.cpp](examples/turret.cpp), a small game
loop with two mistakes left in on purpose.

<picture><source media="(prefers-color-scheme: light)" srcset="docs/images/art/how-light.webp"><img width="100%" src="docs/images/art/how-dark.webp" alt="Three steps. You test your game at one frame rate. The same scenario plays at 30, 60, 144 and 240 FPS. You see the first number that drifts."></picture>

## Is it for you?

You need a way to run the game with a fixed time step. Godot 4 has that built in.
One command plays every scene of a project, and another one lets you play yourself and repeats it at
another frame rate. For your own C++ engine you add one
command line option and one `printf`, and the game has to play by itself.

It does not measure performance, and it only judges what happened while it played.

## Get it

<picture><source media="(prefers-color-scheme: light)" srcset="docs/images/art/install-light.webp"><img align="right" width="110" src="docs/images/art/install-dark.webp" alt=""></picture>

[Releases](https://github.com/Revengesuzuki/rsFrameRate/releases) have a zip for
Linux x64, Windows x64 and macOS on ARM. The program is `bin/rsframerate`, and it
needs nothing else installed. It is not signed, so macOS or Windows may warn about a
downloaded copy.

To build it you need CMake 3.20 and a C++20 compiler:

```
cmake -B build
cmake --build build
./build/rsframerate examples/turret.rsfr
```

## A C++ game

<picture><source media="(prefers-color-scheme: light)" srcset="docs/images/art/use-light.webp"><img align="right" width="110" src="docs/images/art/use-dark.webp" alt=""></picture>

Give the game an option for the frame rate. With it, every update gets
`1.0 / fps` as delta time, however long the frame really took. After each update
print one line and flush it before you quit:

```cpp
std::printf("rsfr t=%.9f frame=%d health=%g x=%g\n", time, frame, health, x);
```

`t` is game time in seconds, `frame` counts updates. Everything after that is
yours. Other output is ignored. If your logger puts a date or a category in front of
the line, that is fine as long as `t=` comes first.

```ini
# arena.rsfr
[run]
command = build/arena --headless --scenario bots --fps {fps}
```

`{fps}` becomes 30, 60, 144 and 240. The command starts in the folder of the
`.rsfr` file, without a shell.

## A Godot 4 project

Godot 4.3 or newer. Start with the whole project, for which you don't have to write anything:

```
rsframerate project --godot /path/to/godot my-game
```

It plays every scene for three seconds at 60 and 240 FPS, twice each, and presses the actions of your
input map one after the other. Then it looks closer at what differs, and names the scripts:

```
res://enemies/boss.gd, line 4
in res://levels/castle.tscn, res://levels/cave.tscn
DIFFERENT    boss_health
                        60 FPS     240 FPS
    at 0.025 s          40.075        40.3
    at the end              49          76
```

Below each one is a scenario that shows it again. Save it as a `.rsfr` file in the project folder, and you can
check your repair with it, or keep it as a test. The next part is about these files.

- Everything happens in a copy of the project in the temporary folder, which is removed at the end. The copy needs as
  much space as the project without its `.git`. You don't have to import the project first.
- The code of your game does run, in every scene. What it does outside of the project, such as a request to a server, is not held back.
- The report lists every scene that was not judged, with the reason. A menu mostly has nothing that moves. When a scene
  is paused until somebody presses a button, the tool presses the one with the focus.
- Actions with `pause`, `menu`, `quit`, `exit`, `escape`, `restart`, `reset`, `reload` or `fullscreen` in the name are not pressed. Neither
  is what doesn't fit into the time. The report names them. Keys and the mouse are not used, only actions. To use them, play yourself, see below.
- Scenes in `addons` are left out.
- `--scenes levels/` plays only the scenes with that in their path. `*` and `?` work too, and it may be there several times.
- `--seconds 5` plays longer, `--jobs 4` at the same time, and `--json FILE` writes the results for scripts.
- Exit code 1 means that a script was named, 0 that none was, and 2 that no scene could be judged. Small differences and those without a script
  are listed at the end and don't count.

### Play it yourself

Most of a game only happens when somebody plays it. So do that, once:

```
rsframerate record --godot /path/to/godot --save jump.rsfr my-game
```

The game opens in a window. Play the part that you want to check and close it, or wait for 60 seconds. The tool then plays the same
keys, clicks and mouse movements again at 60 and 240 FPS and names the scripts, like `project` does. What you did is in the
scenario:

```ini
[input]
1/2 = press key D
7/6 = mouse 12 -3 at 512 300
7/6 = press button left
73/60 = release button left
3/2 = release key D
```

Keep the file, and `rsframerate jump.rsfr` plays it again after every change to your code, without a window.

- **The report says whether the replay leads to the same place.** It compares every value that moved while you played with a replay at the same 60 FPS. When
  they part, for example because the game goes by the real clock, it says which one, when, and that the result may miss what you saw.
- Only what the system gives to the window of the game is recorded. Keys that you press in another program don't come there.
- Keys that go into a `LineEdit` or `TextEdit` are left out, because they may be a password. A text field that a game draws by itself is not recognized, so
  don't type one there. Game controllers and touch screens are not recorded, and the report says so if you used one.
- It all happens in a copy, as with `project`. Your save games are not there, and the game starts like on the first day.
- When the game crashes, you get what was recorded until then.
- When your machine can't draw 60 FPS, the game is in slow motion while you play. The steps stay the same.
- `--scene res://levels/arena.tscn` starts there and not in the main scene. `--seconds 120` gives you more time, up to 600. Without `--save` the scenario is printed.
  `--save` never replaces a file. `--jobs` and `--json` work as above, and so does the exit code.
- Short recordings of one thing are easier to read. After a minute of a fight everything depends on everything.

### A scenario of your own

A file says which scene, which buttons and which values matter. That finds what only happens later in a level, and
it compares four rates.

```ini
[run]
engine = godot
godot = /path/to/godot
scene = res://levels/arena.tscn
seconds = 3

[watch]
health = Player:health
player = Player:position
score = /root/Global:score

[input]
1/2 = press move_right
1/2 = mouse 300 0 over 1
3/2 = release move_right
```

Paths start at the scene root, or at the tree root with a leading slash. Numbers,
bools and 2D or 3D vectors work. `Enemies:child_count` is the number of nodes in `Enemies`,
for a game that makes them while it runs. Actions are the ones from your input map.

Keys and the mouse work too: `press key Space`, `press button left` and `mouse 12 -3 at 512 300`, each with `release` where that makes sense. Keys have
the names that Godot uses, and stand for the place on a US keyboard. `press key Q as A` is what somebody with a French keyboard gets there. The mouse moves by
the first two numbers and is at the other two in the window after that. The buttons are `left`, `right`, `middle`, `wheel_up`, `wheel_down`, `wheel_left`, `wheel_right`, `extra1` and `extra2`.
`press button left twice` is the second click of a double click, and `repeat key Down` is what a held key sends again and again.

Input times must fall on a frame at every rate. With the default rates that means
multiples of 1/6 second, and the tool tells you the nearest one if you miss.

The tool adds nothing to the project. A few small scripts go to a temporary folder and are
passed to Godot with `--script`. Each run gets its own empty `user://`, so your
save games stay out of it. For a scenario the project has to be imported once
(`godot --headless --import`).

### Don't know what to watch?

Leave `[watch]` out and let the tool look for itself:

```
rsframerate scan arena.rsfr
```

It plays the scenario at every rate, records script variables, positions and
velocities, and prints `[watch]` lines for the ones that moved. The ones that depend
on the frame rate come first:

```ini
[watch]
# The frame rate changes these. The numbers are for 30/60/144/240 FPS.
# at 0.516667 s: 0.01 0.02 0.048 0.08
player_turned = Player:turned
# These are the same at every rate.
player = Player:position
```

Take the lines that matter to a player and leave out the rest. A scan never fails
because of what it finds, since many of those differences are harmless. Nodes
that appear later are listed too. When several have the same name, only the first one
is, because Godot gives the others a name like `@Enemy@2`.

### Which script is it?

When a value is `DIFFERENT`, the tool goes on and looks for the script behind it:

```
DIFFERENT    enemy.x
    ...
    Look at this script:
      res://enemies/boss.gd, line 12
    When only it does that part as often as at 30 FPS, the difference is gone. When only the others do, it stays.
```

It plays the scenario at the fastest rate again and lets some scripts do what they do in drawn frames only
as often as the slowest rate draws one. That covers `_process`, `get_process_delta_time()`, `process_frame`,
`Engine.get_process_frames()` and `create_timer()`. When the difference goes away with one script, and stays
with all the others, that script is named. The line is where it does this, so the mistake is there or
in something that is called from there. The scripts are changed in memory, never on the disk, and the
other answers in the report stay the same.

Sometimes it takes two or three scripts, or each of two is enough because they work together. The report
says so. It names none when the difference stays although all scripts are held, for example because of a
`Timer` node, or when a chance in every drawn frame is the reason. The search takes up to 60
more runs, mostly about 10. `find_script = no` under `[run]` turns it off.

## An Unreal game

Unreal can already run with a fixed step and without a window. The game has to do two
things itself: play the scenario, and write the `rsfr` line to its log once per frame.

```ini
[run]
command = Linux/MyGame.sh -nullrhi -nosound -unattended -UseFixedTimeStep -FPS={fps} -seconds=5
```

`-seconds=5` closes the game after five seconds of game time. Don't leave out
`-UseFixedTimeStep`: with `-FPS` alone the game follows the real clock. Unreal's own
frame counter also runs while the game is paused, so for `frame` count the frames in
which game time moves.

This was tried with packaged Development builds on Linux, see below. The lines came from
a script outside the game. **A game that writes them itself, with `UE_LOG` or from a
Blueprint, has not been tried**, because that needs a machine with the engine. Neither
have the editor, Shipping builds and Windows. There is no `[watch]`, `[input]` or `scan`
for Unreal.

<picture><source media="(prefers-color-scheme: light)" srcset="docs/images/art/divider-light.webp"><img width="100%" src="docs/images/art/divider-dark.webp" alt=""></picture>

## Settings

All of these go under `[run]`, and all but the first have a default.

| | |
|---|---|
| `command` | The game and its options. Quotes group words. A name without a folder is only looked up in the `PATH`. |
| `rates = 30 60 144 240` | The frame rates to play at, two or more. |
| `reference = 60` | The one the others are compared with. Without 60 in `rates` it is the lowest. |
| `timeout = 120` | Seconds of real time until a run is stopped. The others are not played then. |
| `jobs = 1` | Runs at the same time. |

With `engine = godot` there is no `command`, and `seconds` has no default:

| | |
|---|---|
| `seconds` | Length of the scenario in game time. |
| `scene` | The project's main scene, unless you name another one. |
| `project = .` | The folder with `project.godot`. |
| `godot = godot` | The program, looked up in the `PATH`. |
| `window = 1152 648` | The size of the window that the game sees. Without it, that is the size in the project settings. |
| `seed = 1` | For the game's random numbers. |
| `find_script = yes` | Look for the script behind a difference. |

## On GitHub Actions

<picture><source media="(prefers-color-scheme: light)" srcset="docs/images/art/action-light.webp"><img align="right" width="110" src="docs/images/art/action-dark.webp" alt=""></picture>

```yaml
- uses: actions/checkout@v5
- uses: Revengesuzuki/rsFrameRate@v3.1.0
  with:
    scenarios: tests/*.rsfr
    godot-version: "4.8"    # leave it out for a C++ game
    godot-project: .
```

The step fails when a value depends on the frame rate or could not be checked, and
the full report goes into the job summary. The permission `contents: read` is enough.
With `godot-version` the scenario doesn't need a `godot =` line. The action then downloads that
Godot from its releases on GitHub and imports the project, which writes the folder `.godot` and
`.uid` and `.import` files into the checkout. Nothing else uses the network.
[rsFrameRate-example](https://github.com/Revengesuzuki/rsFrameRate-example)
uses it for a small C++ game and a small Godot project.

## How much difference is allowed

By default a value may be off by 1% of the range it covers at 60 FPS, and may
arrive two frames early or late, counted at the slower of the two rates. Change
that per value:

```ini
[allow]
ammo = 0
player = 0.5
heading = 1% radians
health = 2% 1 frame
* = 3%
```

`player` also covers `player.x` and `player.y`. A plain number is in the value's own
unit. `radians` and `degrees` are for angles
that jump from one end to the other. Moving under gravity in a variable step gives
slightly different jumps at each rate; whether 3% is fine is your call. When the
difference shrinks with the length of a frame, which is typical for that case, the
report says so.

A Godot game that restarts its level gets the new scene when the drawn frame is over. At
30 FPS that can be one physics step later than at 60, and a player who holds a key ends
up one step behind. When a value is different and the scene changed at another moment,
the tool plays the scenario once more with the change at the same moment. If nothing is
left of the difference, the answer is `SAME`:

```
SAME         player.x (scene change moved)
    At 30 FPS the scene changed at 0.833333 s, at 60 FPS at 0.816667 s.
    A new scene waits for the end of a drawn frame. When it comes at the same moment,
    the marked values are the same.
```

A change that comes later than the allowed frames stays a finding, and so does everything
else that is different after it.

Slow motion works the same way, for example the short stop that many games make on a hit.
Godot takes `Engine.time_scale` when a drawn frame begins, so at 30 FPS one more physics
step can run at full speed. The note in the report is `(time scale change moved)`. While
the game is slow, the two allowed frames last longer too, because they count in the time of
the game: at a tenth of the speed they are 20 frames.

A value can also end up a fixed distance away after another kind of event: an animation
ends one frame later, and the player stands one step further on. That stays `DIFFERENT`,
but the report says about when it happened, and which other value was
different before it:

```
    From about 1.0 s on it is 5 lower at 30 FPS, and that stays so.
    The value moves that far in about 17 ms. One event a frame early or
    late leaves that behind, such as a restart or the end of an animation.
```

It is a guess from the numbers. A speed that is off by a few percent for a moment can
look the same.

## What the answers mean

| | |
|---|---|
| `DIFFERENT` | The value left the allowed range, in both runs at that rate. |
| `SAME` | It moved, and stayed inside. |
| `NEVER MOVED` | It kept one value all the time, so it proves nothing. |
| `NOT CHECKED` | Two runs at the same rate already disagree, only some of them have the value, it depends on random numbers or stands still after the first two frames, the game crashed, or it did not run at the rate it was asked for. The reason is printed. |

`(last seen at 0.5 s)` behind a name means that the value was gone after that at every
rate, for example because the node was freed. The rest of the run says nothing about it.

Exit code 1 means something is different. 2 means something could not be checked,
or no value moved at all. 0 means everything was compared and at least one value
moved. `--json FILE` writes the same results for scripts. It replaces an older report
or an empty file, but no other one.

<picture><source media="(prefers-color-scheme: light)" srcset="docs/images/art/divider-light.webp"><img width="100%" src="docs/images/art/divider-dark.webp" alt=""></picture>

## Where it has been tried

<picture><source media="(prefers-color-scheme: light)" srcset="docs/images/art/measured-light.webp"><img align="right" width="110" src="docs/images/art/measured-dark.webp" alt=""></picture>

- Linux x64 (Ubuntu 24.04), GCC 13, with Godot 4.3, 4.5 and 4.8.
- C++ games: the example here, and Extreme Tux Racer and Chromium B.S.U. with a
  small patch that gives them a fixed step.
- 249 scenarios in 240 open source Godot projects, with hand-picked values and the
  default allowance. 183 had no finding. In 48 the code really depends on the frame
  rate. Four were false alarms, see the known limits below. 13 could not be checked, eight
  of them because of random numbers, and in one nothing moved.
- 142 frame rate mistakes put into copies of those projects on purpose. 139 were found.
  The other three were `NOT CHECKED`: one sent a value to infinity, one only mattered
  while the game started, and one was in a game that depends on random numbers.
- 91 mistakes put into 25 open source Godot games by a script, one at a time, to see which script version 1.0.0 names. In 82
  it was the changed one and no other. In one two scripts were named, and the right one was one of them. Eight times
  there was no name. A round before that, with 24 other games and 94 mistakes, had 80 right, 3 with a second name and
  11 without one, and the search was changed after it.
- `rsframerate project` in 30 open source Godot games with 396 scenes. 137 scenes could be judged, and in most others nothing moved. It named four places, all
  rightly. Of 72 mistakes put into copies, one at a time, it found 68. In the 30 games before, two of eleven places were wrong, and the rules were changed after that.
- `rsframerate record` in 20 open source Godot games, with a script that played each for 15 seconds with real key and mouse events. In 17 something moved. In 14 of them every value
  was at the same place at the end of the replay, and in the other three the report said that it was not. It named two places, both rightly. Ten mistakes were put into copies. Eight of them changed a
  value, and all eight were found. No person has played for these numbers, and it was Linux only, with Godot 4.8 and a slow software renderer.
- 98 scenarios with a restart put into 49 Godot projects while a key is held. 79 had a
  finding with version 0.2.5. Five have one now: two are right, and three are false alarms.
- 66 scenarios with slow motion put into 33 Godot projects. 48 had a finding with version
  0.2.6 and none has one now. One could not be checked, because a position stops being a
  number there when the time scale is 0. 81 frame rate mistakes next to the slow motion moved a value by more
  than the allowance. 78 were found, and three were `NOT CHECKED` because of random numbers.
- 88 known mistakes in 14 small games made for this, to see whether the hint in the report
  describes them. In the last six games, which were played once, all 30 hints were right.
  One mistake of a kind that has a hint got none, and two were smaller than what is allowed.
- 24 Godot games that pick a new seed in every run. Two runs disagreed on 41 values with version 0.2.9.
  Now 22 of them are `SAME`, and 21 of those were confirmed in copies of the games. Two don't move, and 17 still can't be
  checked. In 14 of those two runs disagree for another reason too, such as the real clock.
- 30 more games of that kind with version 0.2.11, and 77 values on which two runs disagree. 57 are `SAME`, and 55 of those were
  confirmed in copies. Four are `DIFFERENT`, all of them rightly. Eight don't move, and eight can't be checked.
- 26 Godot games in which random numbers got in the way, with version 0.2.12. 0.2.11 gave up on 32 values there because of them. Now 14 of
  these are `DIFFERENT` with held numbers. For all of them the code explains it, and the difference is gone in copies in which
  that code runs in physics steps. 7 values in these games are `SAME` after the numbers were dealt again, but three of those
  differ in at least one of two copies with fixed numbers, so they are probably wrong. 17 still can't be checked.
- 21 more Godot games in which 0.2.12 or 0.2.13 without its six new deals says `SAME (random numbers dealt again)`. 0.2.12 said so about 27 values,
  and 6 of the 22 that could be judged were wrong in copies with fixed numbers. Version 0.2.13 says it about 10, and 2 of 9 were wrong.
  In 0.2.14 it takes twelve such deals instead of six, but that was mostly tried with made-up games. So this answer is still the least certain one.
- 10 Godot games with a chance in every drawn frame, such as `if randf() > 0.9999` before a shot. In three of them the number of enemies or shots, or the score,
  is `DIFFERENT`, and not any more in copies that take the chance in physics steps. In the other seven the chance only switches something
  or shakes it, and the values were `NOT CHECKED` with 0.2.13.
- 25 Godot games that draw random numbers in `_process`, most of them used before, with version 0.2.14. Six values in four of them are `DIFFERENT` because something
  is switched on sooner at a fast rate, and 0.2.13 gave up on those. All six are right: the difference is gone in copies that take the chance in physics steps.
- 19 made-up games, most of them with 12 seeds each. In the 7 with a mistake all values were `DIFFERENT`, in the 12 without one none was.
- 13 Godot games with a camera shake next to other random numbers. Of 16 values that should get an answer 11 get one now, and
  none got one with version 0.2.9. 9 of the 16 are from the games that this was built with.
- 12 Godot games with slow motion of their own. Five had no finding, and in one the code depends
  on the frame rate. In six a value could not be checked: two end the slow motion by the real clock,
  and four depend on random numbers. There was no false alarm.
- One packaged Unreal 5.8 game, a simulator with public builds. A script outside the
  game moved it forward and had it print the lines into its log. A falling box came out
  the same at every rate, and a counter that the script raised by a fixed step per frame
  was found. The options above also work in a packaged Unreal 4.27 game.

The tests, with Godot 4.8, also pass on Windows (Server 2022, MSVC) and macOS 15
(ARM). The games above were only tried on Linux. A recording in a real window was tried with a small game on Linux and Windows. **On macOS
nobody has opened the window of `record` yet.** There it is only tested without one. Unity and Godot 3 are not supported.

## Known limits

<picture><source media="(prefers-color-scheme: light)" srcset="docs/images/art/limits-light.webp"><img align="right" width="110" src="docs/images/art/limits-dark.webp" alt=""></picture>

- A Godot game that waits for real time (`Time.get_ticks_msec`, threads, the
  network) can't be compared. The second run is slowed down to expose this, and
  such values end up as `NOT CHECKED`. A C++ game has to avoid the real clock
  itself.
- Some games end a hit stop by the real clock too. The report says when that is the likely reason.
  `create_timer(0.1, true, false, true)` ignores the time scale and can be compared.
- Godot runs headless, where the mouse can't be captured. In a scenario with keys, mouse buttons or `mouse X Y at X Y`, such as a recorded one, `.gd` files get
  the mode that they asked for all the same. For that they are changed in memory, never on the disk. In other scenarios code that checks for
  `MOUSE_MODE_CAPTURED` will ignore the mouse input, and a game that pauses without it stands still.
- Nothing is on the screen without a window, so `VisibleOnScreenNotifier2D` and the 3D one never report anything. A game that removes its bullets that way plays
  another way in the replay of a recording. The report says that they part, and that this may be the reason.
- The last tenth of a second is not in a recording, because many games have a button to quit. When a slow game asks where the mouse is in the middle of a frame, the
  answer in the replay can be from one frame later or earlier.
- `record` compares what was there while you played. A node that only comes in the replay is not counted itself, but mostly the `child_count` of the node above it shows it.
- When a game sends keys to itself with `Input.parse_input_event`, they are in the recording too, and the replay gets them twice.
- When `record` says that the game was slower than usual and that this changes nothing, that is true for the steps of the game. The place of the mouse can still be one frame off.
- A script that calls `move_and_slide()` in `_process` can't be held completely in the search for the script, because Godot takes the frame time for the movement itself.
  Then the velocity gets a name and the position may not.
- `rsframerate project` presses only actions, and the action on GitHub plays only scenarios. A scene that waits for another scene to begin it moves nothing on its own and is listed as not judged.
- A level restart is only recognized when the game changes the scene, with
  `reload_current_scene()` for example. A game that puts its nodes back by itself in a
  drawn frame can still give a false alarm. So can animations and timers that follow the
  drawn frames after a restart.
- `rsframerate project` sees three seconds of each scene. What takes longer, or needs a key that is no action, stays unseen, so no finding
  is no proof. If the tool is ended with `kill -9`, the copy stays in the temporary folder, in `rsframerate-...`.
- Slow motion that fades in or out asks for another time scale in every frame. Such changes
  can't be moved, and one physics step more or less before them can move a landing. While
  the game is slow, a difference that disappears again right after it is easy to miss.
- A run with more than 1000000 lines or about 16 million numbers is not compared. Without that a game that prints without
  end would fill the memory. With more than four rates it is fewer numbers.
- One hit more or less can change the rest of a fight. Short scenarios with one
  thing to test are easier to read than a whole level.
- A game that calls `randomize()` gets other numbers in every run, and so does every
  `RandomNumberGenerator` without a seed of its own. When two runs of a Godot game disagree because of
  that, the tool plays again with the same seeds in every run, and marks what comes out with
  `(seeds fixed)`. For that it changes `.gd` files in memory, never on the disk. Scripts inside a scene
  file, compiled ones and seeds from the clock stay as they are, and the value is `NOT CHECKED`. The
  report then says what the likely reason is.
- Another frame rate can change the order in which a game draws its random numbers, and
  then an enemy gets another speed. A camera shake that draws some in every drawn frame is
  enough, unless it has a generator of its own. When a Godot value differs, the tool therefore plays
  the scenario more often. Until a value is `SAME` that way it takes 51 times or more instead of 8 with the default rates:
  - with other seeds, to see whether they change the value as much as the rate does;
  - with the same random numbers for each step, or for each place in the scripts, at every rate. If
    nothing is left of the difference in 14 such deals, the value is `SAME (random numbers dealt again)`. A line that draws in every
    drawn frame has numbers of its own in the last twelve;
  - with one number for each place that comes again and again. If the rates still differ, the value is
    `DIFFERENT (random numbers held still)`;
  - with eight seeds at the slowest and the fastest rate. If the value always ends higher at one of them, it is
    `DIFFERENT`. That is how a chance in every drawn frame shows, such as `if randf() < 0.01`. When it only switches
    something on once, all runs end the same way. Then the moment of the first change is compared, with eight more seeds
    if eight are not enough to tell.

  When none of this gives an answer, the value is `NOT CHECKED`. Rare things may not happen at all in these runs.

## License

<picture><source media="(prefers-color-scheme: light)" srcset="docs/images/art/license-light.webp"><img align="right" width="110" src="docs/images/art/license-dark.webp" alt=""></picture>

GPL-3.0-or-later. Keep the [NOTICE](NOTICE) file, with the name Revengesuzuki,
in copies and changed versions.
