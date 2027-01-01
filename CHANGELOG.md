# Changelog

## 3.1.0 - 1 January 2027

Only repairs. The input lines for double clicks and repeated keys are there because a recording lost both.

- Without `window =` a Godot game saw a window of 64 by 64 pixels. Now it is the size from the project settings, for autoloads too. Results can change in a game that
  looks at the size, for example one that keeps the player on the screen.
- `record` said that the replay leads to the same place when a value stood still while you played and moved in the replay. It counts such a value now.
- `record` keeps what you played when the game crashes.
- A recording has double clicks, keys that repeat while they are held, and keys that were already held when the game began. Letters, digits and the space key have their text in a replay, for
  games that read what was typed.
- When a replay goes another way and the game uses a `VisibleOnScreenNotifier`, the report says that this may be the reason.
- `record --save a --json a` wrote the report over the scenario. That is refused now. `--json` looks again at the end whether the file is one of its own reports.
- On Windows `project` and `record` stopped when a path in the copy got longer than 260 characters.
- Two versions of the action in one job: the second one stopped with an error of CMake.
- `rsframerate project` without a folder, `--help` behind a command and `--json` without a file get the right answer.

## 3.0.0 - 1 January 2027

- New: `rsframerate record FOLDER` opens a copy of a Godot game in a window. You play, and it writes a scenario with your keys, clicks and mouse movements,
  compares 60 and 240 FPS, and names the scripts that depend on the frame rate. In 20 open source games that a script played it found all 8 mistakes that were put in one at a
  time and changed a value. It named two places in the unchanged games, and the code is wrong in both.
- It plays the recording again at 60 FPS first and says whether that leads to the same place. In 14 of the 17 games in which something moved it did, and in the other three the report says where they part.
- Only the input of the game's own window is recorded, and nothing that goes into a text field.
- `[input]` knows keys, mouse buttons and the place of the mouse, and `[run]` knows the size of the window. In scenarios with them a game can capture the mouse without a window.
- `project` no longer names a script because a variable holds the time of a frame, or because of something that only happens in an addon. Both are in the list at the end.

## 2.0.0 - 1 January 2027

- New: `rsframerate project FOLDER` plays every scene of a Godot project without a scenario. It presses the actions of the input map, compares 60 and
  240 FPS, and names the scripts that depend on the frame rate, with the line, the values and the scenes. Below each one is a scenario that shows it
  again. In 30 open source games it found 68 of 72 mistakes that were put in one at a time and changed something in the
  played time. It named four places in the unchanged games, and the code is wrong in all four. 137 of their 396 scenes could be judged.
- It works in a copy in the temporary folder, so the game can't write into the project, and the project doesn't have to be imported first.
- Every scene that could not be judged is in the report with the reason. When a scene is paused behind a menu, the button with the focus is pressed.
- `--scenes`, `--seconds`, `--jobs`, `--godot` and `--json` go with it. Scenarios, their results and the action are as before.

## 1.0.1 - 31 December 2026

- Links in a Godot project that lead back into it sent the search for the script around in circles until the timeout. The same happened with
  random numbers that are dealt again or get fixed seeds. Every folder is read once on each way now.
- On Windows, Ctrl+C and a closed console left the folder `rsframerate-...` in the temporary folder, with the output of the runs. It is removed
  now, as on Linux and macOS.
- On macOS the game went on when the tool itself was killed with `kill -9`. It ends too now, within a second.
- `scan` looked for the scripts behind the differences and did not show them. It leaves those runs out now, which are up to 60.
- On Linux and macOS only you can look into the temporary folder of a run.

## 1.0.0 - 31 December 2026

- New: the report names the script behind a difference in a Godot game, with the line. For that the tool plays the scenario again and
  lets some scripts do what they do in drawn frames only as often as the slowest rate draws one. A script is named when the
  difference goes away with it and stays with all the others. When nothing shows that, no script is named. In 91 mistakes put into 25
  open source games the right script was named 82 times, together with a second one once, and never a wrong one alone.
- `find_script = no` under `[run]` turns that search off. It takes up to 60 more runs when something is different.
- `--json` has `search` and `scripts` for every value that is different.
- A project with a class called `Dealer` can be played with fixed seeds and dealt random numbers now. With one called `Probe` nothing worked.
- Random numbers in a script with an apostrophe in its file name are replaced too.

## 0.2.17 - 31 December 2026

- The names of files and values and what a game prints can't look like a line of the report any more. A line break in them becomes `?`, and codes for
  colours are left out. In the action nothing that comes from the game counts as a command for GitHub. A scenario called `::error::x.rsfr` made an error
  message there.
- A game that reports other names in every line, or very many, could fill the memory. A run now holds no more than 256 MB of values. A scenario may have
  1 MB, so one that is a link to `/dev/zero` is refused.
- Many lines within one frame kept the comparison busy for hours, and so did a long run that is always a little behind, or thousands of vectors with a part
  that can't be compared. Now that takes seconds. The answers are the same.
- The import in the action wrote the settings of the Godot editor, a key for test builds and a cache into the home folder. On a machine of your own that
  could change an editor that you use. They go to the temporary folder of the job now.
- On Linux the games also end when the tool itself is killed with `kill -9`, and on Linux and macOS when it is ended with Ctrl+\.
- A scan leaves out nodes with a line break in their name.

## 0.2.16 - 31 December 2026

- Two values with the same name in one line are refused now, and the report names them. Before, only the last one counted, so a difference in the first
  one stayed hidden. In a Godot scenario `player = Player:position` next to `player.x = Player:speed` does that.
- The tool works when it is started with stdin, stdout and stderr closed. The output of the game got lost then, and the answer was `NOT CHECKED`.

## 0.2.15 - 31 December 2026

If you use an earlier version, please update, above all when the action checks pull requests from people you don't know.

- Security: the action ran CMake in the folder of the project. Files of that project could change how the tool was built. Now it works in the runner's
  temporary folder, where the project has no say. All versions with the action are affected, up to 0.2.14.
- The action can be used more than once in a job with `godot-version`. The second time failed before.
- A program without a folder in its name, such as `godot`, is looked up in the `PATH` and nowhere else. Before, a file of the project with the same
  name could be started instead, on Windows or with an empty or relative folder in the `PATH`. For one next to the scenario write `./arena`.
- A value beyond 1e100 counts as infinite and is `NOT CHECKED`. Two values near the largest possible number and far apart were `SAME`.
- Moments that are more than 1000000 frames apart, or later than 1e10 seconds, are refused. They could keep the comparison busy without an end and fill the memory.
- Ctrl+C also ends the tool while it compares, and not only while a game runs.
- When the program that starts the tool ignores `SIGCHLD`, a game that crashed at its end was taken for a good one.

## 0.2.14 - 31 December 2026

- Something that a chance in every drawn frame switches on once can be `DIFFERENT` now, although all runs end alike. The tool compares when the value
  first changes, over 8 or 16 seeds at the slowest and the fastest rate. The report says when that was, and the JSON report has `firstChange`.
- `SAME (random numbers dealt again)` was often wrong when a mistake needs two rare numbers in a row, such as two short waits. Before this answer the
  tool now takes twelve more deals instead of six. In half of them all numbers of a place come from the same part of the range.
- The six deals gave whole numbers, such as `randi_range(1, 6)`, without covering their range. The ones by place did not cover any range.
- When a run with other random numbers doesn't end within `timeout`, a value that these runs should have explained was reported as `DIFFERENT`. It is
  `NOT CHECKED` now, with the reason.
- `--json FILE` no longer replaces a file that is not an older report. `rsframerate --json a.rsfr b.rsfr`, with the name of the report left out, destroyed the
  first scenario.

## 0.2.13 - 31 December 2026

- `SAME (random numbers dealt again)` takes six more deals now, each at the reference rate and the fastest rate that was different. Two deals
  often agree by luck when a mistake only shows with some random numbers. When one of the new ones differs, the value is `NOT CHECKED`. For each question
  they take a number from another sixth of the range.
- A chance that is taken in every drawn frame and only comes true once, such as an enemy that wakes up, is no longer `SAME`. The tool gave
  all drawn frames in a stretch of time the same numbers, so the enemy woke up at the same moment at every rate. In the six new deals such a line has numbers of its own.
- `Enemies:child_count` watches how many nodes there are in `Enemies`. A game that makes enemies too often at a fast rate mostly shows it only
  there. A scan lists it for nodes with a script and for plain ones.
- `seed` in the scenario also changes the numbers of the deals and the held ones. Before, they were the same with every seed.

## 0.2.12 - 27 December 2026

- A value that changes with the frame rate and with another seed can be `DIFFERENT` now. The tool plays two more games in which every
  line of the scripts that draws a random number gives the same one again and again. If the rates still differ, the
  answer has the note `(random numbers held still)`. Before, it was `NOT CHECKED`.
- A chance in every drawn frame, such as `if randf() < 0.01`, is found by playing the slowest and the fastest rate with eight seeds each. The
  report says between which numbers the value ended. The JSON report has `spread`.
- The same runs take a `DIFFERENT` back when only the random numbers were behind it, for example with a rare chance that uses delta time rightly.
- A value that is the same when the random numbers are dealt again has to be the same with held numbers too. Two deals can agree by luck.
- `rand_weighted()`, and `shuffle()` behind an `if` on the same line, get numbers of their own too when the numbers are dealt again.
- When a run doesn't end within `timeout`, the others are not played. Before, a game that hangs took eight times as long.
- Ctrl+C and `kill` end the games too and remove the temporary files. Before, the games went on in the background on Linux and macOS.
- A game that prints without end no longer fills the memory: a line is cut after 1 MB, and a run holds no more than 1000000 lines with values.
- A value that becomes infinite or no number at all is `NOT CHECKED` by itself, with the moment. Before, the other values were lost with it.
- A Godot game that crashes while it quits is compared, because the scenario was over by then. When one hangs, the report no longer
  blames a line that was cut in the middle.
- Scans need less memory, 174 MB instead of 214 MB in a test with 400 nodes, although they play more often now.
- When a random number was drawn while the tool itself was reading a value or starting something, the name of its temporary folder went into
  the number. So two calls of the tool could give different answers in 0.2.11. Fixed.
- A folder in place of a scenario file, a fraction with many slashes and numbers that are too large get a message of their own.

## 0.2.11 - 27 December 2026

- A third way to deal random numbers again, for bots that decide in drawn frames: every place in the scripts that draws one
  gets numbers of its own, for each object and from Godot 4.5 on for each caller. It also covers generators that a script makes itself. The scripts are only
  changed in memory.
- When a value ended at one rate before it began at another, the program never came to an end. Fixed.
- Something that is there for no longer than the allowed frames, at the start or the end, may be missing at another rate. A coin
  that is picked up at once was `DIFFERENT` when another one with the same name came later.
- With fixed seeds the scripts of the autoloads and the scene are loaded before the other scripts, as in the game. Before, two files that
  need each other could fail to load, and the runs still disagreed.
- The packages have the pictures of the readme.

## 0.2.10 - 27 December 2026

- A Godot game that picks a new seed in every run can be compared now, with `randomize()` or with a
  `RandomNumberGenerator`. When two runs disagree because of that, the tool plays again and gives them
  the same seeds in every run. The answers from there have the note `(seeds fixed)`. The scripts are only
  changed in memory. The JSON report has `seedsFixed`.
- Random numbers that a `Timer` or a chain of waits draws are the same at every rate when they are dealt again. Before,
  such a value stayed `NOT CHECKED` next to a camera shake.
- New hint for a value that falls behind, or gets ahead, by a little at several moments and moves as it should in
  between, such as a ball that waits for the next frame at each wall. The JSON report calls it `several events`.
- The hint for waits also comes when only one rate rounds the wait up, and by less than 2%.

## 0.2.9 - 26 December 2026

- A value that only gets other random numbers at another rate can be `SAME` now. It was
  `NOT CHECKED`, or even `DIFFERENT`. When the game uses the global ones, the tool plays again with random
  numbers of its own for each step, the same ones at every rate. If nothing is left of the difference
  in two such deals, the value is `SAME` with a note.
- The report says when a Godot game takes more global random numbers at a higher rate, for example
  because a camera shake draws some in every drawn frame. It also says when reading a watched value
  draws them.
- New hint for something that does the same at every rate when it is counted in drawn frames, such as
  a lift that is soon at the top or smoothing by a fixed factor.
- When less than one frame is allowed and the value goes further than the allowance in that time, the
  report says so. A later event behind that still gets its hint.
- The JSON report has `drawnNumbers`, `readsRandomNumbers`, `randomNumbers`, `eventRate` and the
  growth `within a frame`.

## 0.2.8 - 26 December 2026

- New hint for a counter that goes up in equal steps, such as shots or coins: when each wait
  is rounded up to the next drawn frame, the report shows the time between two steps.
- A fixed step per drawn frame gets its hint also when another part of the value is right.
  Before, the value had to grow by nothing else.
- A wait for a number of drawn frames gets the hint about waiting for frames.
- The hint for a difference that shrinks with the length of a frame also names delta time
  that is multiplied once too often next to a part that is right.
- A value that loses a little at several moments, such as a ball at each wall, is no longer
  explained with one event.
- When two runs disagree because the game ends its slow motion by the real clock, the report says
  so. The JSON report has it as `clockedScale`.
- `hint_games` in the build folder, not built unless asked for: small games with known mistakes
  that show whether the hints are right.

## 0.2.7 - 26 December 2026

- Godot takes `Engine.time_scale` when a drawn frame begins, so slow motion on a hit can
  start or end one physics step later at another rate. That alone is no longer a finding.
  The tool plays the scenario again with the change at the same physics step, and if nothing
  is left of the difference, the value is `SAME` with a note. Slow motion that lasts for a
  number of drawn frames stays `DIFFERENT`.
- In slow motion the allowed frames count in the time of the game. A shot that left one
  frame late, which is allowed, was a finding as soon as the game slowed down.
- A watched node that only some runs have makes its own values `NOT CHECKED`. The other
  values are compared. Before, the whole scenario stopped there.
- The JSON report has `timeScaleChanges` and `timeScaleMoved`.

## 0.2.6 - 26 December 2026

- A level restart in a Godot game waits for the end of a drawn frame, so a player who holds
  a key can end up one physics step behind at another rate. That alone is no longer a
  finding. The tool plays the scenario again with the restart at the same moment, and if
  nothing is left of the difference, the value is `SAME` with a note. The same goes for every
  other scene change. Differences with another reason stay `DIFFERENT`.
- What a new scene begins with counts at every rate. Before, only fast rates drew a frame
  before its first physics step, and a speed that starts at 0 could be a finding.
- What only happens in the last two frames before a scene change is not a finding any more.
- When two runs disagree, the report also lists lines of the source that take a seed from the
  clock, directly or through a variable.
- The JSON report has `sceneChanges`, `sceneChangeMoved` and `clockSeeds`.

## 0.2.5 - 26 December 2026

- `scan` also lists nodes that appear after the first frame, such as enemies and shots.
- A value that belongs to a node that appears later, and then stands still at another place
  at every rate, is `DIFFERENT`. It was `NOT CHECKED`.
- A value that changes in the last two frames of a scenario is no longer a finding when
  another rate would have changed it one or two frames later.
- After a level restart the report also names one event a frame early or late when the
  player only walks for a moment afterwards. It used to name a hit or a collision, and
  could give a wrong time.
- A difference that shrinks with the length of a frame can also come from an action that
  waits for the next frame again and again. The report says so.

## 0.2.4 - 26 December 2026

- When two runs of a Godot scenario disagree, the report says if random numbers are the
  likely reason: the game calls `randomize()`, or a `RandomNumberGenerator` has no seed.
- A physics rate that an autoload sets in `_ready` is kept. Before, the game ran with the
  one from the project settings, and that could look like a frame rate bug.
- Random numbers that an autoload draws before the scene loads are the same in every run.
- `scan` leaves out values that only depend on random numbers. It listed them as values
  that the frame rate changes.
- An input event at or after the end of the scenario is an error. It never happened, and
  nothing said so.
- `seconds`, `scene`, `seed`, `project` and `godot` without `engine = godot` are an error
  instead of being ignored. So is `command` with it.
- An allowance for `player` also counts for `player.position.x`. It was accepted before
  but had no effect.
- `--json` writes valid JSON when a game prints bytes that are not UTF-8. It also has the
  value, the closest reference value and the delay that the text report shows.
- A value that has another constant at every rate no longer gets the reason that it changes
  in the first two frames.
- A scene that puts another one in its place by hand before the first frame is reported at
  once. The runs used to wait for the timeout.
- Scenario files that start with a byte order mark work. On Windows, so do folders with
  letters that the system's code page doesn't have.
- The command to import a project can be copied when its folder has spaces.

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
