// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

namespace rsfr {

// These scripts are written to a temporary folder and passed to Godot with --script, so
// nothing is added to the project. Godot only takes scripts here, not C++.

// A project can turn every GDScript warning into an error, and that counts for the probe
// too. So this one has no warnings, and it loads the probe while warnings are off.
inline constexpr const char* kGodotStart = R"gd(extends SceneTree

var key: String = "debug/gdscript/warnings/enable"
var before: Variant = ProjectSettings.get_setting(key, true)

# Before the autoloads are created, because they may draw random numbers too.
func _init() -> void:
	seed(OS.get_cmdline_user_args()[3].to_int())
	if OS.get_cmdline_user_args().size() < 5:
		return
	# The script that changes the others has to be the first autoload. Only then can it load
	# scripts that name the others, and none of them has started yet.
	stop_warnings()
	var others: Dictionary = {}
	for p: Dictionary in ProjectSettings.get_property_list():
		var setting: String = p["name"]
		if setting.begins_with("autoload/"):
			others[setting] = ProjectSettings.get_setting(setting)
	for setting: String in others:
		ProjectSettings.set_setting(setting, null)
	ProjectSettings.set_setting("autoload/RsFrameRateSeeds", OS.get_cmdline_user_args()[4])
	for setting: String in others:
		ProjectSettings.set_setting(setting, others[setting])

func stop_warnings() -> void:
	ProjectSettings.set_setting(key, false)
	# Without it newer versions see the change only in the next frame.
	var _sent: Error = ProjectSettings.emit_signal("settings_changed")

func _initialize() -> void:
	stop_warnings()
	var _later: int = root.tree_entered.connect(set_window)
	var script: GDScript = load(OS.get_cmdline_user_args()[2])
	ProjectSettings.set_setting(key, before)
	var probe: Object = script.call("new")
	var _nothing: Variant = probe.call("begin", self)

# Without a window Godot takes a size of 64 by 64 pixels when the root comes into the tree. This comes right after that
# and before the autoloads.
func set_window() -> void:
	if DisplayServer.get_name() != "headless":
		return
	var settings: Dictionary = JSON.parse_string(FileAccess.get_file_as_string(OS.get_cmdline_user_args()[0]))
	var window: Array = settings["window"]
	var size: Vector2i = Vector2i(int(str(window[0])), int(str(window[1])))
	if size.x == 0:
		for side: int in 2:
			var name: String = ["width", "height"][side]
			size[side] = ProjectSettings.get_setting("display/window/size/window_%s_override" % name, 0)
			if size[side] <= 0:
				size[side] = ProjectSettings.get_setting("display/window/size/viewport_" + name, 64)
	root.size = size
)gd";

// Changes the scripts of the game in memory, never on the disk. With "seeds" every new seed that a
// script asks for comes from the global random numbers instead, and those start from the same seed in
// every run. With a deal, every place in the source that draws a global random number gets numbers of
// its own, for each object that comes there. From the third deal on a place gives the same number again and again.
// With deal -1 that is only so for a place that draws in one drawn frame after the other.
inline constexpr const char* kGodotScripts = R"gd(extends Node

class RsFrameRateMouse extends RefCounted:
	# Without a window the mouse can't be captured, and a game that asks for that would leave the recorded
	# mouse alone. So its scripts ask this instead.
	var mode := 0
	func set_mode(to: int) -> void:
		mode = to

# Makes the scripts in `names` do everything that belongs to a drawn frame only as often as the slowest rate
# draws one, and with its delta time. What they do in physics steps stays as it is.
class RsFrameRateSteps extends RefCounted:
	signal frame
	var fps := 0
	var slow := 0
	var names := {}  # paths, or places as in `used`
	var others := false  # all but those
	var start := false  # only in the first two frames of the slowest rate
	var used := {}  # path, a tab and the line, for everything that a script did in a drawn frame
	var running := false  # since the scene began
	var n := 0  # drawn frames since then, with the one that is on its way
	var turn := true  # is it one in which the held scripts do something?
	var first := 0  # Engine.get_process_frames() at the beginning
	var longer := {}  # for objects, the last frame in which they got the longer delta time
	var timers := []

	func holds(path: String, line: int) -> bool:
		var place := "%s\t%d" % [path.replace("\n", "?").replace("\t", "?"), line]
		used[place] = true
		return (names.has(path) or names.has(place)) != others and not (start and n * slow > 2 * fps)

	func begin() -> void:
		running = true
		first = Engine.get_process_frames()

	func next_frame() -> void:
		if not running:
			return
		n += 1
		turn = turns(n) > turns(n - 1)
		if turn:
			frame.emit()

	func turns(frames: int) -> int:
		return floori(float(frames) / fps * slow + 1e-4)

	# For _process. Less than 0 when it has to wait for its turn.
	func delta_for(object: Object, path: String, line: int, delta: float) -> float:
		var hold := holds(path, line) and running
		if hold and not turn:
			return -1.0
		var id := object.get_instance_id()
		if longer.get(id, 0) == n:  # super() hands on what is already longer
			return delta if hold else delta * slow / fps
		if not hold:
			return delta
		longer[id] = n
		return delta * fps / slow

	func frame_time(path: String, line: int, delta: float) -> float:
		return delta * fps / slow if holds(path, line) and running else delta

	func frames(path: String, line: int, count: int) -> int:
		return first + turns(n) if holds(path, line) and running else count

	func frame_of(path: String, line: int, other):
		return frame if holds(path, line) and other is Signal and other.get_object() is SceneTree else other

	func timer(path: String, line: int, tree, seconds, always = true, in_physics = false, unscaled = false):
		var made = tree.create_timer(seconds, always, in_physics, unscaled)
		if holds(path, line) and tree is SceneTree and not in_physics:
			timers.append({"timer": made, "left": float(seconds), "always": always, "unscaled": unscaled})
		return made

	# After the last _process and before Godot looks at the timers. Those of the held scripts go on
	# by a long step at every turn, so that they end where they would at the slowest rate.
	func move_timers(tree: SceneTree, delta: float) -> void:
		if not running:
			return
		var on := []
		for t in timers:
			if tree.paused and not t.always:
				on.append(t)
				continue
			var step := 1.0 / fps if t.unscaled else delta
			if turn:
				t.left -= 1.0 / slow if t.unscaled else delta * fps / slow
			if t.left > 0.0:
				t.timer.time_left = t.left + step
				on.append(t)
			else:
				t.timer.time_left = 0.0
		timers = on

)gd" R"gd(# Holds the random numbers of each place and object.
class RsFrameRateDealer extends RefCounted:
	var deal := 0
	var extra := ""  # makes other numbers for the same kind of deal
	var names := {}
	var known := {}  # how many objects had the same place in the tree
	var numbers := {}
	# In the last two deals, as soon as the scene has begun. It no longer matters then how often or in
	# which order something draws.
	var held := false
	var part := 0  # goes up with every part of a frame
	var counted := true  # does the same happen in this part at every rate?
	var taken := {}  # how often a place was asked in the last part
	var frame := 0  # drawn frames so far
	var moment := []  # what the numbers of this part of the frame go by
	var asked := {}  # how often each place was asked, with deal -1 in this part of the frame
	var often := {}  # with deal -1: how many drawn frames in a row a place was asked, and the last one
	var seeds := {}  # for each sixth of the range, see seeds_of
	var loose := []  # scripts with random numbers that could not be replaced
	var left := RegEx.create_from_string("(?<!func |as RandomNumberGenerator\\)\\.)\\b(?:randf|randi|randf_range|randi_range|randfn|rand_weighted|pick_random|shuffle)\\s*\\(")

	func draws(text: String) -> bool:
		for line in text.split("\n"):
			if left.search(line.get_slice("#", 0)) != null:
				return true
		return false

	# The same object has to get the same name at every rate. Numbers like the one in @Enemy@2
	# depend on what else came into the tree.
	func name_of(object: Object) -> String:
		if object == null:
			return ""
		var id := object.get_instance_id()
		if not names.has(id):
			var place := ""
			if object is Node and object.is_inside_tree():
				place = RegEx.create_from_string("@\\d+").sub(str(object.get_path()), "", true)
			if deal > 2:  # nor on what came there without a place in the tree
				var script = object.get_script()
				place = "%s %s" % [script.resource_path if script != null else "", place]
				if place.ends_with(" "):
					return place
			known[place] = known.get(place, 0) + 1
			names[id] = "%s %d" % [place, known[place]]
		return names[id]

	# A function like pick(list) may be called in every drawn frame and for a decision. So a place
	# is also where it was called from.
	func of(object: Object, place: String) -> RandomNumberGenerator:
		if Engine.has_method("capture_script_backtraces"):  # since Godot 4.5
			for trace in Engine.call("capture_script_backtraces"):
				for i in trace.get_frame_count():
					# Not those of the tool. Their folder has another name every time.
					if trace.get_frame_file(i).begins_with("res://"):
						place += " %s:%d" % [trace.get_frame_file(i), trace.get_frame_line(i)]
		var key := [object.get_instance_id() if object != null else 0, place]
		if held:
			return still(object, place, key)
		var again := extra.get_slice(" ", 1).to_int()  # 0 in the first deals
		if again > 0 and not is_often(key):
			return spread_out(object, place, key, again)
		if not numbers.has(key):
			var own := RandomNumberGenerator.new()
			own.seed = hash([deal, extra, name_of(object), place]) * 0x9E3779B97F4A7C1
			numbers[key] = own
		return numbers[key]

	# Independent numbers easily leave out the small part of the range in which a mistake shows. In six deals together
	# each question gets one number from every sixth of the range. A mistake may need two rare numbers in a row, and so in the first
	# six all numbers of a place come from the same sixth. In the next six each question has a sixth of its own. So has the ninth
	# one in the same part of a frame, for a loop that waits for a number that is far from the last one.
	func spread_out(object: Object, place: String, key: Array, again: int) -> RandomNumberGenerator:
		var times: int = asked.get(key, 0)
		asked[key] = times + 1
		var where := [name_of(object), place]
		# With the deals by place it is the first, second and so on question there, whenever it comes.
		var question := [where, times] if deal > 0 else [where, times, moment]
		var last: Array = taken.get(key, [-1, 0])
		taken[key] = [part, last[1] + 1 if last[0] == part else 0]
		var sixth := posmod(hash(question if again > 6 or taken[key][1] >= 8 else where) + again, 6)
		var list := seeds_of(sixth)
		var own := RandomNumberGenerator.new()
		own.seed = list[(hash([deal, extra, question]) if deal > 0 else randi()) % list.size()]
		return own

	# Seeds whose first number is in that sixth. Whole numbers come from the rest of a division, so a die and a number
	# out of a hundred have to be in it too.
	func seeds_of(sixth: int) -> Array:
		if not seeds.has(sixth):
			var list := []
			var own := RandomNumberGenerator.new()
			var i := 0
			while list.size() < 64:
				i += 1
				var number := hash([deal, extra, sixth, i]) * 0x9E3779B97F4A7C1
				own.seed = number
				if int(own.randf() * 6.0) != sixth:
					continue
				own.seed = number
				var whole := own.randi()
				if whole % 6 == sixth and whole % 100 * 6 / 100 == sixth:
					own.seed = number
					list.append(number)
			seeds[sixth] = list
		return seeds[sixth]

	# The global numbers go by the time, so that a decision gets the same one at every rate. A chance that is taken in
	# every drawn frame would then come true at the same moment too.
	func is_often(key: Array) -> bool:
		var row: Array = often.get(key, [0, -2])
		if not counted and row[0] < 3 and row[1] != frame:
			row = [row[0] + 1 if row[1] == frame - 1 else 1, frame]
			often[key] = row
		return row[0] >= 3

	# In a physics step the second question gets another number than the first one, because the steps are
	# the same at every rate. In a drawn frame it only does after 50, for a loop that waits for another one.
	func still(object: Object, place: String, key: Array) -> RandomNumberGenerator:
		var last: Array = taken.get(key, [-1, 0])
		var times: int = last[1] + 1 if last[0] == part else 0
		taken[key] = [part, times]
		var own := RandomNumberGenerator.new()
		var from := hash([deal, extra, name_of(object), place, times if counted or times >= 50 else 0])
		# From the middle, or a chance that fits the length of a frame would come true at slow rates only.
		for i in 1000:
			var number := hash([from, i]) * 0x9E3779B97F4A7C1
			own.seed = number
			if absf(own.randf() - 0.5) < 0.15:
				own.seed = number
				break
		return own

	# For reduce(), and takes one number however long the array is.
	func picker(object: Object, place: String) -> Callable:
		var own := RandomNumberGenerator.new()
		own.seed = of(object, place).randi()
		var seen := [1]
		return func(kept, other):
			seen[0] += 1
			return other if own.randi() % seen[0] == 0 else kept

	func shuffle(object: Object, place: String, list: Array) -> void:
		var own := RandomNumberGenerator.new()
		own.seed = of(object, place).randi()
		for i in range(list.size() - 1, 0, -1):
			var j := own.randi() % (i + 1)
			var other = list[i]
			list[i] = list[j]
			list[j] = other

var kept := []  # or the project would load them again

func _init() -> void:
	var args := OS.get_cmdline_user_args()
	# In the order of the game, because two files that need each other can't be loaded in any order.
	# Godot itself has to be the first one that loads an autoload which is a scene.
	for p in ProjectSettings.get_property_list():
		if p.name.begins_with("autoload/") and ProjectSettings.get_setting(p.name) != args[4]:
			var path := str(ProjectSettings.get_setting(p.name)).trim_prefix("*")
			if path.get_extension() == "gd":
				kept.append(load(path))
	var scene: String = JSON.parse_string(FileAccess.get_file_as_string(args[0])).scene
	if scene.is_empty():
		scene = ProjectSettings.get_setting("application/run/main_scene", "")
	if not scene.is_empty():
		kept.append(load(scene))
	var texts := {}
	var defined := {}  # methods of the project that are called like one of Godot
	var own := {}  # variables that hold a generator
	for path in scripts("res://"):
		texts[path] = FileAccess.get_file_as_string(path)
		for m in RegEx.create_from_string("func\\s+(rand\\w+|pick_random|shuffle)\\b").search_all(texts[path]):
			defined[m.get_string(1)] = true
		for m in RegEx.create_from_string("\\bvar\\s+(\\w+)\\s*:?\\s*=?\\s*RandomNumberGenerator\\b").search_all(texts[path]):
			own[m.get_string(1)] = true
	var changes := {}
	var settings: Dictionary = JSON.parse_string(FileAccess.get_file_as_string(args[0]))
	if settings.devices:
		Engine.set_meta("rsframerate_mouse", RsFrameRateMouse.new())
		var mouse := "Engine.get_meta('rsframerate_mouse')"
		changes["(?<![\\w.])Input\\s*\\.\\s*mouse_mode(\\s*=(?!=))"] = mouse + ".mode$1"
		changes["(?<![\\w.])Input\\s*\\.\\s*(?:mouse_mode\\b|get_mouse_mode\\s*\\(\\s*\\))"] = "(" + mouse + ".mode as Input.MouseMode)"
		changes["(?<![\\w.])Input\\s*\\.\\s*set_mouse_mode\\s*\\("] = mouse + ".set_mode("
	if args[5] == "seeds":
		changes["\\bRandomNumberGenerator\\s*\\.\\s*new\\s*\\(\\s*\\)"] = \
			"(str_to_var('Object(RandomNumberGenerator,\"seed\":%d)' % randi()) as RandomNumberGenerator)"
		if not defined.has("randomize"):
			changes["\\.\\s*randomize\\s*\\(\\s*\\)"] = ".set_seed(randi())"
			changes["\\brandomize\\s*\\(\\s*\\)"] = "pass"
	var deal := args[6].to_int()
	if deal != 0:
		var dealer := RsFrameRateDealer.new()
		dealer.deal = deal
		dealer.extra = args[7]
		Engine.set_meta("rsframerate", dealer)
	var draw := RegEx.create_from_string("(?<![\\w.$%%])(?<!func )((?:\\w+\\.)*(?:%s)\\.)?" % ("|".join(own.keys()) if not own.is_empty() else "-") +
		"(randf|randi|randf_range|randi_range|randfn|rand_weighted)\\s*\\(" +
		"|\\.\\s*(pick_random)\\s*\\(\\s*\\)|(^\\s*|[:;]\\s*)([\\w.$\\[\\]]+)\\.(shuffle)\\s*\\(\\s*\\)")
	var inner := {}
	if settings.steps != null:
		var steps := RsFrameRateSteps.new()
		steps.fps = int(settings.fps)
		steps.slow = int(settings.slowest)
		steps.others = settings.steps.others
		steps.start = settings.steps.start
		for path in settings.steps.names:
			steps.names[path] = true
		Engine.set_meta("rsframerate_steps", steps)
		for script in inner_scripts("res://"):
			inner[script.resource_path] = script
			texts[script.resource_path] = script.source_code
	for path in texts:
		var text: String = texts[path]
		for pattern in changes:
			text = RegEx.create_from_string(pattern).sub(text, changes[pattern], true)
		if deal != 0:
			text = with_places(text, path, defined, draw)
		if deal > 2 and Engine.get_meta("rsframerate").draws(text):
			Engine.get_meta("rsframerate").loose.append(path)
		if settings.steps != null:
			text = with_steps(text, path)
		if text == texts[path]:
			continue
		var script = inner[path] if inner.has(path) else load(path)
		if not script is GDScript:
			continue
		script.source_code = text
		if script.reload(true) != OK:
			script.source_code = texts[path]
			script.reload(true)
			if deal > 2 and Engine.get_meta("rsframerate").draws(texts[path]):
				Engine.get_meta("rsframerate").loose.append(path)
		kept.append(script)

# The numbers are counted for each place, so that it doesn't matter what others draw in between.
func with_places(text: String, path: String, defined: Dictionary, draw: RegEx) -> String:
	var lines := text.split("\n")
	var fixed := -1  # how far the static function is indented that this line is in
	for i in lines.size():
		var line := lines[i]
		var bare := line.strip_edges()
		var indent := line.length() - line.strip_edges(true, false).length()
		if not bare.is_empty() and not bare.begins_with("#") and indent <= fixed:
			fixed = -1
		if bare.begins_with("static "):
			fixed = indent
		var found := draw.search_all(line)
		found.reverse()
		for m in found:
			var place := "%s, '%s:%d:%d')" % ["null" if fixed >= 0 else "self", path.c_escape(), i, m.get_start()]
			var dealer := "Engine.get_meta('rsframerate').call("
			var other := ""
			if not m.get_string(2).is_empty() and (not defined.has(m.get_string(2)) or not m.get_string(1).is_empty()):
				other = "(" + dealer + "'of', " + place + " as RandomNumberGenerator)." + m.get_string(2) + "("
			elif not m.get_string(3).is_empty() and not defined.has("pick_random"):
				other = ".reduce(" + dealer + "'picker', " + place + ")"
			elif not m.get_string(6).is_empty() and not defined.has("shuffle"):
				other = m.get_string(4) + dealer + "'shuffle', " + place.trim_suffix(")") + ", " + m.get_string(5) + ")"
			if not other.is_empty():
				line = line.substr(0, m.get_start()) + other + line.substr(m.get_end())
		lines[i] = line
	return "\n".join(lines)

# Scripts that have no file of their own. Without changing them here a mistake there has no name.
func inner_scripts(folder: String) -> Array:
	var found := []
	for file in files(folder, "tscn"):
		if not 'type="GDScript"' in FileAccess.get_file_as_string(file):
			continue
		var packed = load(file)
		if packed is PackedScene:
			kept.append(packed)
			for v in packed._bundled.get("variants", []):
				if v is GDScript and "::" in v.resource_path:
					found.append(v)
	return found

)gd" R"gd(# Everything a script can count drawn frames with goes through RsFrameRateSteps.
func with_steps(text: String, path: String) -> String:
	var lines := text.split("\n")
	var head := RegEx.create_from_string("^(\\s*)func\\s+_process\\s*\\(\\s*(\\w+)[^)]*\\)\\s*(?:->\\s*\\w+\\s*)?:(.*)$")
	var up := RegEx.create_from_string("^super(?:\\s*\\.\\s*_process)?\\s*\\(")
	var steps := "Engine.get_meta('rsframerate_steps').call("
	var object := "((?:[\\w$%]+(?:\\(\\))?\\.)*"
	var uses := [
		["(?<![\\w.$%])" + object + "get_process_delta_time\\s*\\(\\s*\\))", "frame_time", ")"],
		["(?<![\\w.$%])(Engine\\.get_(?:process_frames|frames_drawn)\\s*\\(\\s*\\))", "frames", ")"],
		["(?<![\\w.$%])" + object.replace(")*", ")+") + "process_frame)\\b(?!\\s*\\()", "frame_of", ")"],
		["(?<![\\w.$%])" + object.replace(")*", ")*?") + "[\\w]+(?:\\(\\))?)\\.create_timer\\s*\\(", "timer", ", "]]
	var searches := []
	for use in uses:
		searches.append(RegEx.create_from_string(use[0]))
	var gates := {}  # goes in front of these lines
	for i in lines.size():
		var place := "'%s', %d, " % [path.c_escape(), i + 1]
		var line := lines[i]
		if not line.strip_edges().begins_with("#"):
			for k in uses.size():
				line = searches[k].sub(line, "(".repeat(int(k < 3)) + steps + "'" + uses[k][1] + "', " + place.replace("$", "$$") + "$1" + uses[k][2] + ")".repeat(int(k < 3)), true)
		var m := head.search(line)
		if m != null:
			var rest := m.get_string(3).strip_edges()
			var gate := m.get_string(2) + " = " + steps + "'delta_for', self, " + place + m.get_string(2) + ")"
			var stop := "if %s < 0.0: " % m.get_string(2) + "%sreturn"
			if rest.is_empty() or rest.begins_with("#"):
				for j in range(i + 1, lines.size()):
					var bare := lines[j].strip_edges()
					if not bare.is_empty() and not bare.begins_with("#"):
						var space := lines[j].substr(0, lines[j].length() - lines[j].strip_edges(true, false).length())
						# The script that this one extends has a mistake or not on its own, so it goes on.
						var calls := ""
						for k in range(j, lines.size()):
							if not lines[k].strip_edges().is_empty() and not lines[k].begins_with(space):
								break
							if up.search(lines[k].trim_prefix(space)) != null:
								calls = "super(get_process_delta_time()); "
						gates[j] = space + gate + "\n" + space + stop % calls + "\n"
						break
			else:
				var space := "\n" + m.get_string(1) + "\t"
				line = line.substr(0, m.get_start(3)) + space + gate + space + stop % ("super(get_process_delta_time()); " if up.search(rest) != null else "") + space + rest
		lines[i] = gates.get(i, "") + line
	return "\n".join(lines)

# The Engine would keep them for too long. Godot 4.3 then crashes when it quits.
func _ready() -> void:
	get_tree().root.set_meta("rsframerate_scripts", kept)
	queue_free()

func scripts(folder: String) -> Array:
	return files(folder, "gd")

# `inside` holds the real places of the folders around this one, because a link may lead back into one of them.
func files(folder: String, kind: String, inside: Array = []) -> Array:
	var found := []
	if FileAccess.file_exists(folder.path_join(".gdignore")):
		return found
	if inside.is_empty():
		inside = [ProjectSettings.globalize_path(folder).trim_suffix("/")]
	var here := DirAccess.open(folder)
	for file in DirAccess.get_files_at(folder):
		if file.get_extension() == kind:
			found.append(folder.path_join(file))
	for next in DirAccess.get_directories_at(folder):
		if next.begins_with("."):
			continue
		var place: String = inside[-1].path_join(next)
		if here != null and here.is_link(next):
			var target := here.read_link(next).replace("\\", "/")
			place = (target if target.is_absolute_path() else inside[-1].path_join(target)).simplify_path().trim_suffix("/")
		if not inside.any(func(other: String): return (other + "/").begins_with(place + "/")):
			found.append_array(files(folder.path_join(next), kind, inside + [place]))
	return found
)gd";

// In pieces, because MSVC takes no more than 16380 bytes in one.
inline constexpr const char* kGodotProbe = R"gd(extends RefCounted

# A class of the game may have any short name, and two with the same one are an error.
class RsFrameRateProbe extends Node:
	var cfg: Dictionary
	var out: FileAccess
	var fps := 0
	var n := 0
	var t := 0.0
	var scales := [1.0]  # what Engine.time_scale was at different points of this frame
	var started := false
	var waited := 0  # frames without a scene before it starts
	var next := 0
	var mice := []
	var physics_moves := true
	var ticks := 60  # physics steps per second in the project
	var checked := {}
	var found := {}  # for a scan: the nodes and what to read there
	var ids := {}  # short names for node path:property
	var changes := 0  # how often another scene began
	var shift := 0  # frames that the scenario is ahead of the game, when cfg.scenes moves the changes
	var written := 0.0
	var base := 1.0  # Engine.time_scale before the scenario
	var wanted := 1.0  # the Engine.time_scale that the game asked for last
	var placed := 1.0  # the one that is set, see place_scale
	var listening := false
	var arrived := []  # nodes that came into the tree since the last frame
	var reads := {}  # values that draw random numbers when they are read
	var steps := 0  # physics steps since the scene began
	var late := 0  # with cfg.deal 3 and 4: frames so far in which something after the last _process drew numbers
	var expected := -1  # the first number of that part, until it is over
	var dealer: Object  # when places have numbers of their own, see kGodotScripts
	var steps_of: Object  # when some scripts are held, see RsFrameRateSteps in kGodotScripts
	var timers := {}  # with cfg.deal: how many timers had the same place in the tree
	var recorder: RefCounted  # when somebody plays
	var down := {}  # keys and mouse buttons of the scenario that are held
	var hand := Vector2()  # where its mouse is in the window

	# This comes after the _ready of every autoload, and those may set the physics rate.
	func _ready() -> void:
		# Spend the first frames with a slightly shorter physics step. The remainder keeps
		# physics ticks off the frame boundary, where rounding would move a tick to
		# the next frame at some rates (144) but not at others.
		Engine.physics_jitter_fix = 0.0
		ticks = Engine.physics_ticks_per_second
		if cfg.live:
			recorder = RsFrameRateRecorder.new()
			recorder.listen(self, get_tree().root)
		Engine.physics_ticks_per_second = fps + 1

	# Godot 4.3 crashes when it quits and the Engine still holds a script.
	func _exit_tree() -> void:
		if Engine.has_meta("rsframerate"):
			Engine.remove_meta("rsframerate")
		if steps_of != null:
			Engine.remove_meta("rsframerate_steps")
		if Engine.has_meta("rsframerate_mouse"):
			Engine.remove_meta("rsframerate_mouse")
		if started and recorder != null and out.is_open():  # the window was closed, or the game quit
			recorder.end()
			out.store_line("done")
			out.close()

	func fail(text: String) -> void:
		out.store_line("error " + text)
		out.close()
		set_process(false)
		get_tree().quit(3)

	func start() -> void:
		if Engine.get_version_info().hex < 0x040300:
			fail("Godot 4.3 or newer is needed")
			return
		if OS.get_cmdline_user_args().size() > 4 and not get_tree().root.has_meta("rsframerate_scripts"):
			fail("the scripts of the game could not be changed in memory")
			return
		var path: String = cfg.scene
		if path.is_empty():
			path = ProjectSettings.get_setting("application/run/main_scene", "")
		var packed = load(path) if not path.is_empty() else null
		if not packed is PackedScene:
			fail("can't load the scene '%s'" % path)
			return
		if cfg.window[0] > 0:
			get_tree().root.size = Vector2i(cfg.window[0], cfg.window[1])
		if cfg.live:
			out.store_line("plays " + packed.resource_path)
			recorder.begin()
		base = Engine.time_scale
		wanted = base
		placed = base
		seed(int(cfg.seed))
		# The way a game does it. Scripts can then use current_scene in _ready.
		get_tree().change_scene_to_packed(packed)
		if Engine.has_meta("rsframerate"):
			dealer = Engine.get_meta("rsframerate")
		if cfg.steps != null:
			steps_of = Engine.get_meta("rsframerate_steps")
			get_tree().process_frame.connect(steps_of.next_frame)
		if cfg.deal > 6:
			get_tree().node_added.connect(look_inside)
		get_tree().node_added.connect(scene_added)
		get_tree().physics_frame.connect(frame_began)
		get_tree().process_frame.connect(frame_began)
		if cfg.deal > 0:
			get_tree().physics_frame.connect(func(): steps += 1; deal("step", steps))
			get_tree().process_frame.connect(func(): deal("frame", stretch(1)))
			process_physics_priority = 0x7fffffff
			for timer in get_tree().root.find_children("*", "Timer", true, false):
				deal_timer(timer)
			get_tree().node_added.connect(deal_timer)
		# Last in every frame, so it sees what the game left behind.
		process_priority = 0x7fffffff
		process_mode = Node.PROCESS_MODE_ALWAYS
		send_input()

	# Game time starts here, at the same point of a physics step at every rate.
	func scene_added(node: Node) -> void:
		if node != get_tree().current_scene:
			return
		if n == 0:
			Engine.physics_ticks_per_second = ticks
			if steps_of != null:
				steps_of.begin()
			if cfg.deal > 6:
				node.ready.connect(func(): dealer.held = true, CONNECT_ONE_SHOT)
			return
		# A new scene begins when a drawn frame is over. What counts is the last physics step
		# before it, because the next one is the first that the scene sees.
		var at := step_time(n)
		out.store_line("scene " + JSON.stringify(at + float(shift) / fps, "", false, true))
		if changes < cfg.scenes.size():
			shift = roundi((float(cfg.scenes[changes]) - at) * fps)
			# The hand is where it is at the other rate, and the last move is still on its way.
			for m in mice:
				m.done = mouse_part(m, roundi(float(n + shift) / fps * cfg.like), int(cfg.like)) + m.last
			send_input()
		changes += 1
		# What the scene begins with. Only fast rates draw a frame before its first physics step.
		node.ready.connect(write_line, CONNECT_ONE_SHOT)

	# With cfg.deal every part of a frame begins with random numbers of its own, so that the
	# ones that were drawn before it don't matter.
	func deal(part: String, number: int) -> void:
		if cfg.deal > 0:
			# Seeds that are close to each other give similar first numbers.
			seed(hash([int(cfg.deal), cfg.extra, part, number]) * 0x9E3779B97F4A7C1)
		if dealer != null:
			dealer.part += 1
			dealer.moment = [part, number]
			if dealer.deal < 0:
				dealer.asked.clear()
			dealer.frame += int(part == "frame")
			dealer.counted = not part in ["frame", "late", "read"]

	# What comes after the last _process: timers, tweens and calls that wait. In the first two deals
	# the moment decides about the numbers. A chain of waits gets there later at slow rates, so in the
	# other two it is how often something was drawn there before.
	func deal_late() -> void:
		if cfg.deal < 3:
			deal("late", stretch())
			return
		deal("late", late)
		expected = randi()
		deal("late", late)

	func late_over() -> void:
		if expected >= 0 and randi() != expected:
			late += 1
		expected = -1

	# A Timer goes off in another drawn frame at every rate, and between other nodes. So each
	# time it does it begins with numbers of its own, before anything that waits for it.
	func deal_timer(node: Node) -> void:
		if not node is Timer or node.has_meta("rsframerate"):
			return
		node.set_meta("rsframerate", true)
		var place := RegEx.create_from_string("@\\d+").sub(str(node.get_path()), "", true)
		timers[place] = timers.get(place, 0) + 1
		var part := "%s %d" % [place, timers[place]]
		var times := [0]
		var others: Array = node.timeout.get_connections()
		for c in others:
			node.timeout.disconnect(c.callable)
		node.timeout.connect(func(): times[0] += 1; deal(part, times[0]))
		for c in others:
			node.timeout.connect(c.callable, c.flags)

	# A timer that begins in a frame counts that one too, so it ends less than a frame before
	# its time. That is mostly in the same frame of the slowest rate.
	func stretch(ahead := 0) -> int:
		return floori(float(n + ahead) / fps * cfg.slowest + 1e-4)

	# The collisions of the next step come before its signal, and they may draw numbers too.
	func _physics_process(_delta: float) -> void:
		deal("hits", steps)

)gd" R"gd(	# The end of the last physics step in the first `frames` frames.
	func step_time(frames: int) -> float:
		var steps := float(Engine.physics_ticks_per_second)
		return floorf(float(frames) / fps * steps + 1e-4) / steps

	# This is the last thing in a frame. Godot takes time_scale for a whole frame when it
	# begins, so a change always waits until here. With cfg.scales it comes at the physics
	# step where it came at the other rate, and not when the game asks for it.
	func place_scale() -> void:
		late_over()
		deal("hits", steps)
		if not is_processing():
			return
		var at := step_time(n + shift)
		if Engine.time_scale != placed:
			if Engine.time_scale != wanted:  # some games ask for the same one in every frame
				wanted = Engine.time_scale
				out.store_line("scale %s %s %s" % [JSON.stringify(at, "", false, true),
					JSON.stringify(float(n + shift) / fps, "", false, true), JSON.stringify(wanted, "", false, true)])
		placed = wanted
		if not cfg.scales.is_empty():
			placed = base
			for change in cfg.scales:
				if at > change[0] - 1e-4:
					placed = change[1]
			if placed != wanted:
				placed *= 1.0 + 1e-12  # so that the game can't ask for the same number unseen
		if Engine.time_scale != placed:
			Engine.time_scale = placed

	# Godot takes time_scale for delta when the frame begins. No script runs at that
	# moment: timers change it after the last _process, collisions before the first
	# signal. So the one that fits is picked from the values around it.
	func frame_began() -> void:
		scales.append(Engine.time_scale)

	func unscaled(delta: float) -> float:
		for scale in scales:
			if scale == 0.0 or absf(delta / scale * fps - 1.0) < 1e-3:
				return 1.0 / fps
		return delta / scales[0]

	func send_input() -> void:
		while next < cfg.input.size() and n + shift >= roundi(cfg.input[next].t * fps):
			var e = cfg.input[next]
			next += 1
			if e.kind == "mouse":
				mice.append({"start": n + shift, "seconds": e.seconds, "way": Vector2(e.x, e.y), "done": 0.0, "last": 0.0})
				continue
			if e.kind in ["key down", "key up", "key again", "button down", "button down twice", "button up", "mouse at"]:
				Input.parse_input_event(device_event(e))
				continue
			if not InputMap.has_action(e.action):
				fail("the project has no input action '%s'" % e.action)
				return
			var press := InputEventAction.new()
			press.action = e.action
			# Up to Godot 4.3 an action lets go when another one arrives from the
			# same device.
			press.device = InputMap.get_actions().find(StringName(e.action))
			press.pressed = e.kind == "press"
			press.strength = 1.0 if press.pressed else 0.0
			Input.parse_input_event(press)
		for m in mice:
			if m.done < 1.0:
				var part := mouse_part(m, n + shift + 1, fps)
				var move := InputEventMouseMotion.new()
				move.relative = m.way * (part - m.done)
				move.screen_relative = move.relative
				m.last = part - m.done
				m.done = part
				Input.parse_input_event(move)

	func key_code(text: String) -> int:
		return text.substr(1).to_int() if text.length() > 1 and text.begins_with("#") else OS.find_keycode_from_string(text)

	func device_event(e: Dictionary) -> InputEvent:
		var event: InputEventWithModifiers
		if e.kind.begins_with("key"):
			event = InputEventKey.new()
			event.physical_keycode = key_code(e.action)
			event.keycode = key_code(e.label)
			event.key_label = event.keycode
			event.pressed = e.kind != "key up"
			event.echo = e.kind == "key again"
			if event.physical_keycode == KEY_NONE:
				fail("there is no key '%s'" % e.action)
			elif event.pressed:
				down[event.keycode] = true
			else:
				down.erase(event.keycode)
		else:
			if e.kind == "mouse at":
				hand = Vector2(e.at[0], e.at[1])
				event = InputEventMouseMotion.new()
				event.relative = Vector2(e.x, e.y)
				event.screen_relative = event.relative
			else:
				event = InputEventMouseButton.new()
				event.button_index = ["left", "right", "middle", "wheel_up", "wheel_down", "wheel_left", "wheel_right", "extra1", "extra2"].find(e.action) + 1
				event.pressed = e.kind != "button up"
				event.double_click = e.kind == "button down twice"
				if event.pressed:
					down[e.action] = 1 << (event.button_index - 1)
				else:
					down.erase(e.action)
			event.position = hand
			event.global_position = hand
			for button in down:
				if button is String:
					event.button_mask |= down[button]
		event.shift_pressed = down.has(KEY_SHIFT)
		event.ctrl_pressed = down.has(KEY_CTRL)
		event.alt_pressed = down.has(KEY_ALT)
		event.meta_pressed = down.has(KEY_META)
		# Some games read the letter that was typed.
		if event is InputEventKey and event.pressed and not (event.ctrl_pressed or event.alt_pressed or event.meta_pressed):
			if event.keycode >= KEY_A and event.keycode <= KEY_Z:
				event.unicode = event.keycode + (0 if event.shift_pressed else 32)
			elif event.keycode == KEY_SPACE or event.keycode >= KEY_0 and event.keycode <= KEY_9 and not event.shift_pressed:
				event.unicode = event.keycode
		return event

	func mouse_part(m: Dictionary, frame: int, rate: int) -> float:
		return clampf((mouse_time(frame, rate) - float(m.start) / fps) / m.seconds, 0.0, 1.0)

	# Where the mouse is during a frame, as game time. A real hand moves on during
	# the frame, so the middle is right: of the frame, or of the physics step when
	# the player moves there. Otherwise each rate would walk a different curve.
	func mouse_time(frame: int, rate: int) -> float:
		var end := float(frame) / rate
		if not physics_moves:
			return end - 0.5 / rate
		var steps := float(Engine.physics_ticks_per_second)
		var last := floorf(end * steps + 1e-4)
		var before := floorf((end - 1.0 / rate) * steps + 1e-4)
		if last > before:
			end = (last + before + 1.0) / 2.0 / steps
		return end - 0.5 / steps

	func text_of(name: String, v) -> String:
		match typeof(v):
			TYPE_BOOL, TYPE_INT, TYPE_FLOAT:
				if v is float and not is_finite(v):
					return " %s=%s" % [name, "nan" if is_nan(v) else "inf"]
				return " %s=%s" % [name, JSON.stringify(v, "", false, true)]
			TYPE_VECTOR2, TYPE_VECTOR2I:
				return text_of(name + ".x", v.x) + text_of(name + ".y", v.y)
			TYPE_VECTOR3, TYPE_VECTOR3I:
				return text_of(name + ".x", v.x) + text_of(name + ".y", v.y) + text_of(name + ".z", v.z)
		return ""

	# Many games only show in the number of nodes how much they make.
	func value_of(node: Node, property: String):
		if property == "child_count" and not property in node:
			return node.get_child_count()
		return node.get_indexed(NodePath(":" + property))

	func path_of(node: Node) -> String:
		var scene := get_tree().current_scene
		if scene != null and (node == scene or scene.is_ancestor_of(node)):
			return str(scene.get_path_to(node))
		return str(node.get_path())

	# Bones and nodes without a name of their own are left out, and everything below them. A line break would end the line.
	func is_named(node: Node) -> bool:
		while node != null:
			if node == self or node is PhysicalBone3D or str(node.name).begins_with("@") or "\n" in node.name:
				return false
			node = node.get_parent()
		return true

	# Script variables, and where things with a script or a body are.
	func find_values(node: Node) -> void:
		found.erase(node.get_instance_id())  # it may have moved to another place
		var script = node.get_script()
		var names := []
		if script != null or node is PhysicsBody2D or node is PhysicsBody3D:
			if node is Node2D or node is Node3D:
				names = ["position", "rotation"]
			if node is CharacterBody2D or node is CharacterBody3D:
				names.append("velocity")
		if node is Range:
			names.append("value")
		# Plain nodes often hold what the game makes.
		if script != null or node.get_class() in ["Node", "Node2D", "Node3D"]:
			names.append("child_count")
		if script != null:
			for p in node.get_property_list():
				if p.usage & PROPERTY_USAGE_SCRIPT_VARIABLE and not names.has(p.name):
					names.append(p.name)
		if names.is_empty() or not is_named(node):
			return
		var path := path_of(node)
		var group: String = script.resource_path if script != null else node.get_class()
		var values := []
		for p in names:
			if text_of("v", value_of(node, p)).is_empty():
				continue
			var value := "%s:%s" % [path, p]
			# A node that takes the place of another one goes on with its values, as in [watch].
			if not ids.has(value):
				ids[value] = "v%d" % ids.size()
				out.store_line("value %s\t%s:%s\t%s" % [ids[value], group, p, value])
			values.append([p, ids[value]])
		if not values.is_empty():
			found[node.get_instance_id()] = [node, values]

	func sample_all() -> String:
		if not listening:
			listening = true
			arrived = get_tree().root.find_children("*", "", true, false)
			get_tree().node_added.connect(func(node: Node): arrived.append(node))
		for node in arrived:
			if is_instance_valid(node) and node.is_inside_tree():
				find_values(node)
		arrived.clear()
		var texts := {}  # when a node was renamed and a new one has its name, the new one counts
		for key in found.keys():
			var node = found[key][0]
			if not is_instance_valid(node):
				found.erase(key)
			elif node.is_inside_tree():
				for f in found[key][1]:
					var v = value_of(node, f[0])
					if not typeof(v) in [TYPE_FLOAT, TYPE_VECTOR2, TYPE_VECTOR3] or is_finite(v if v is float else v.length()):
						texts[f[1]] = text_of(f[1], v)
		return "".join(texts.values())

	# Two runs disagree when the game picks a new seed in each. The seed of the global
	# random numbers can't be read, so this looks for the next two numbers among those
	# that follow from the seed they started with.
	func write_seeds() -> void:
		var last := [randi(), randi()]
		var same := RandomNumberGenerator.new()
		same.seed = int(cfg.seed)
		var before := same.randi()
		for i in 1000000:
			var number := same.randi()
			if before == last[0] and number == last[1]:
				last = []
				out.store_line("drawn %d" % i)
				break
			before = number
		out.store_line("seed \t%s" % str(last))
		for node in get_tree().root.find_children("*", "", true, false):
			if node == self or node.get_script() == null:
				continue
			for p in node.get_property_list():
				if p.usage & PROPERTY_USAGE_SCRIPT_VARIABLE:
					var v = node.get(p.name)
					if typeof(v) == TYPE_OBJECT and is_instance_valid(v) and v is RandomNumberGenerator:
						out.store_line("seed %s:%s\t%d" % [path_of(node), p.name, v.seed])

	# Does the game hold this script? Two that always do are Godot and this function.
	func used(path: String) -> bool:
		if "::" in path:
			return true
		if not ResourceLoader.has_cached(path):
			return false
		var script: Resource = load(path)
		return script.get_reference_count() > 2 + get_tree().root.get_meta("rsframerate_scripts").count(script)

	# Those are not changed, because they are not in a file of their own.
	func look_inside(node: Node) -> void:
		var script = node.get_script()
		if script is GDScript and "::" in script.resource_path and dealer.draws(script.source_code) and not script.resource_path in dealer.loose:
			dealer.loose.append(script.resource_path)

	func sample() -> String:
		if cfg.scan:
			return sample_all()
		var line := ""
		for w in cfg.watch:
			var path := NodePath(w.path)
			var from: Node = get_tree().root if path.is_absolute() else get_tree().current_scene
			if from == null:
				continue
			var node := from.get_node_or_null(NodePath(str(path.get_concatenated_names()) if not path.is_absolute() else "/" + str(path.get_concatenated_names())))
			if node == null:
				continue
			deal("read", 0)
			var v = value_of(node, str(path.get_concatenated_subnames()))
			# A getter that draws a random number shifts those of the game each time it is read.
			if cfg.deal > 0 and not reads.has(w.name):
				var next_number := randi()
				deal("read", 0)
				if randi() != next_number:
					reads[w.name] = true
					out.store_line("reads " + w.name)
			var text := text_of(w.name, v)
			if text.is_empty() and not checked.has(w.name):
				fail("%s: '%s' is not a number, bool or vector" % [w.name, w.path])
				return ""
			checked[w.name] = true
			line += text
		return line

	func write_line() -> void:
		var line := sample()
		if cfg.deal > 0:
			deal_late()
		var now := t + float(shift) / fps
		if is_processing() and now >= written:
			out.store_line("rsfr t=%s frame=%d%s" % [JSON.stringify(now, "", false, true), n + shift, line])
			written = now

	func _process(delta: float) -> void:
		if not started:  # the count begins with the scene
			var scene := get_tree().current_scene
			if scene == null:
				waited += 1
				if waited > 100:
					fail("the scene left before its first frame; name the one it switches to")
				return
			started = true
			get_tree().root.move_child(self, -1)
			var bodies: Array = scene.find_children("*", "CharacterBody3D", true, false)
			bodies += scene.find_children("*", "CharacterBody2D", true, false)
			if bodies.any(func(b): return b.is_processing()):
				physics_moves = bodies.any(func(b): return b.is_physics_processing())
		if recorder != null:
			recorder.frame_over()
		n += 1
		t += unscaled(delta)
		scales = [Engine.time_scale]
		if steps_of != null:
			steps_of.move_timers(get_tree(), delta)
		write_line()
		if not is_processing():
			return
		if n + shift >= roundi(cfg.seconds * fps):
			for w in cfg.watch:
				if not checked.has(w.name):
					out.store_line("missing " + w.name)
			if recorder != null:
				recorder.end()
			elif cfg.deal == 0:
				write_seeds()
			if dealer != null:
				for path in dealer.loose:
					if used(path):
						out.store_line("loose " + path)
			if cfg.scan and get_tree().paused:
				out.store_line("paused")
			if steps_of != null:
				for place in steps_of.used:
					out.store_line("step " + place)
			out.store_line("done")
			out.close()
			get_tree().quit(0)
			set_process(false)
			return
		send_input()
		# Timers and tweens come after every _process, and calls that wait come after those.
		get_tree().create_timer(0.0, true, false, true).timeout.connect(func(): place_scale.call_deferred())
		# The second run is slowed down. A value that reads the real clock then
		# differs between the two runs instead of looking like a frame rate bug.
		if cfg.delay > 0:
			OS.delay_usec(int(cfg.delay))
		if recorder != null:
			recorder.wait()

)gd" R"gd(# Writes down what the window of the game gets while somebody plays. It asks the system for nothing: no key that goes to another
# program comes here. Keys that are typed into a text field of the game are left out, because they may be a name or a password.
class RsFrameRateRecorder extends RefCounted:
	const BUTTONS := ["left", "right", "middle", "wheel_up", "wheel_down", "wheel_left", "wheel_right", "extra1", "extra2"]
	var probe: Node
	var root: Window
	var held := {}  # the text behind "press", for what is held now, and what asks Godot if it is
	var hand := Vector2(-1, -1)
	var way := Vector2()
	var moved := false
	var size := Vector2i()
	var left_out := {}
	var hidden := {}  # keys that began in a text field and are still held
	var on := false  # before that it only remembers what is held
	var began := 0  # the real time when the scene began, in microseconds
	var due := 0  # when the next frame may begin

	func listen(from: Node, window: Window) -> void:
		probe = from
		root = window
		root.window_input.connect(seen)

	func begin() -> void:
		on = true
		look()
		move()
		for what in held.keys():
			if held[what].call():
				write("press " + what)
			else:
				held.erase(what)
		for node in root.find_children("*", "", true, false):
			came(node)
		root.get_tree().node_added.connect(came)
		DisplayServer.window_set_vsync_mode(DisplayServer.VSYNC_DISABLED)

	# Those do nothing in the replay, because nothing is on a screen there.
	func came(node: Node) -> void:
		if (node is VisibleOnScreenNotifier2D or node is VisibleOnScreenNotifier3D) and not left_out.has("notifier"):
			left_out["notifier"] = true
			probe.out.store_line("notifier")

	func write(text: String) -> void:
		if not on:
			return
		probe.out.store_line("input %d %s" % [probe.n, text])

	func without(what: String) -> void:
		if on and not left_out.has(what):
			left_out[what] = true
			probe.out.store_line("without " + what)

	func change(what: String, pressed: bool, asks := Callable(), twice := false) -> void:
		if pressed == held.has(what):
			return
		move()
		if pressed:
			held[what] = asks
		else:
			held.erase(what)
		write(("press " if pressed else "release ") + what + (" twice" if twice else ""))

	# All mouse events since the last frame or the last button are one.
	func move() -> void:
		if moved:
			write("mouse %s %s at %s %s" % [number(way.x), number(way.y), number(hand.x), number(hand.y)])
		moved = false
		way = Vector2()

	# A game that asks where the mouse is gets the place of this moment, and the event only comes before the next
	# frame. In the replay both come from the event.
	func look() -> void:
		if not root.has_focus() or Input.mouse_mode == Input.MOUSE_MODE_CAPTURED or DisplayServer.get_name() == "headless":
			return
		var place := Vector2(DisplayServer.mouse_get_position() - DisplayServer.window_get_position())
		if place.distance_to(hand) > 1.5 and Rect2(Vector2(), root.size).has_point(place):
			hand = place
			moved = true

	func number(x: float) -> String:
		return JSON.stringify(x, "", false, true).trim_suffix(".0")

	func seen(event: InputEvent) -> void:
		if event is InputEventMouseMotion:
			way += event.relative
			hand = event.position
			moved = true
		elif event is InputEventMouseButton:
			if event.position != hand:
				hand = event.position
				moved = true
			if event.button_index >= 1 and event.button_index <= BUTTONS.size():
				change("button " + BUTTONS[event.button_index - 1], event.pressed, Input.is_mouse_button_pressed.bind(event.button_index), event.double_click)
		elif event is InputEventKey:
			var what := "key " + key_name(event.physical_keycode if event.physical_keycode != KEY_NONE else event.keycode)
			if event.physical_keycode != KEY_NONE and event.keycode != event.physical_keycode and event.keycode != KEY_NONE:
				what += " as " + key_name(event.keycode)
			if not event.pressed:
				hidden.erase(what)
				change(what, false)
			elif event.echo and held.has(what):  # one that is not held was pressed before the window was there
				move()
				write("repeat " + what)
			elif hidden.has(what) or typing():
				hidden[what] = true
				without("keys that went into a text field")
			elif root.has_focus() or DisplayServer.get_name() == "headless":
				change(what, true, Input.is_physical_key_pressed.bind(event.physical_keycode) if event.physical_keycode != KEY_NONE else Input.is_key_pressed.bind(event.keycode))
		elif event is InputEventJoypadButton or event is InputEventJoypadMotion and absf(event.axis_value) > 0.5:
			without("a game controller")
		elif event is InputEventScreenTouch:
			without("touches")

	func key_name(code: int) -> String:
		var text := OS.get_keycode_string(code)
		return text if OS.find_keycode_from_string(text) == code and not " as " in text and not text.begins_with("#") else "#%d" % code

	func typing() -> bool:
		var views := root.find_children("*", "Viewport", true, false)
		views.append(root)
		for view in views:
			var field: Control = view.gui_get_focus_owner()
			if field != null and (field is LineEdit or field is TextEdit) and field.editable and field.is_visible_in_tree():
				return true
		return false

	func frame_over() -> void:
		# Godot lets go of everything a moment after another window got the focus, and there is no event for that.
		for what in held.keys():
			if not held[what].call():
				change(what, false)
		look()
		move()
		if root.size != size:
			size = root.size
			probe.out.store_line("window %d %d %d" % [probe.n, size.x, size.y])

	# The steps of the game are always the same, so it is only held back here. When a frame takes too long the
	# game is slower for a moment.
	func wait() -> void:
		var now := Time.get_ticks_usec()
		if began == 0:
			began = now
			due = now
		due += 1000000 / probe.fps
		if now < due:
			OS.delay_usec(due - now)
		elif now > due + 100000:
			due = now
		if probe.n % 10 == 0:
			probe.out.flush()  # or a crash would take all of it

	func end() -> void:
		probe.out.store_line("took %f" % ((Time.get_ticks_usec() - began) / 1e6))

# The rest is not part of a class.
func begin(tree: SceneTree) -> void:
	var args := OS.get_cmdline_user_args()
	var root := tree.root
	var probe := RsFrameRateProbe.new()
	probe.name = "RsFrameRateProbe"
	probe.cfg = JSON.parse_string(FileAccess.get_file_as_string(args[0]))
	probe.fps = int(probe.cfg.fps)
	probe.out = FileAccess.open(args[1], FileAccess.WRITE)
	root.add_child(probe)
	# Navigation maps are updated on other threads, so paths would change from
	# one run to the next. Older versions don't have these methods.
	for option in ["map", "region"]:
		var path: String = "navigation/world/%s_use_async_iterations" % option
		if ProjectSettings.has_setting(path):
			ProjectSettings.set_setting(path, false)
	for pair in [[NavigationServer2D, root.world_2d], [NavigationServer3D, root.world_3d]]:
		if pair[0].has_method("map_set_use_async_iterations"):
			pair[0].call("map_set_use_async_iterations", pair[1].navigation_map, false)
	var tween := tree.create_tween()
	tween.tween_callback(probe.start)
)gd";

}  // namespace rsfr
