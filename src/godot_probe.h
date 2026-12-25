// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

namespace rsfr {

// Written to a temporary folder and passed to Godot with --script, so nothing
// is added to the project. Godot only takes scripts here, not C++.
inline constexpr const char* kGodotProbe = R"gd(extends SceneTree

class Probe extends Node:
	var cfg: Dictionary
	var out: FileAccess
	var fps := 0
	var n := 0
	var t := 0.0
	var scale := 1.0
	var next := 0
	var mice := []
	var checked := {}

	func fail(text: String) -> void:
		out.store_line("error " + text)
		out.close()
		set_process(false)
		get_tree().quit(3)

	func start() -> void:
		var path: String = cfg.scene
		if path.is_empty():
			path = ProjectSettings.get_setting("application/run/main_scene", "")
		var packed = load(path) if not path.is_empty() else null
		if not packed is PackedScene:
			fail("can't load the scene '%s'" % path)
			return
		seed(int(cfg.seed))
		var scene = packed.instantiate()
		get_tree().root.add_child(scene)
		get_tree().current_scene = scene
		# Last in every frame, so it sees what the game left behind.
		process_priority = 0x7fffffff
		process_mode = Node.PROCESS_MODE_ALWAYS
		get_tree().root.move_child(self, -1)
		send_input()
		set_process(true)

	func send_input() -> void:
		while next < cfg.input.size() and n >= roundi(cfg.input[next].t * fps):
			var e = cfg.input[next]
			next += 1
			if e.kind == "mouse":
				var frames := maxi(1, roundi(e.seconds * fps))
				mice.append({"left": frames, "step": Vector2(e.x, e.y) / frames})
				continue
			if not InputMap.has_action(e.action):
				fail("the project has no input action '%s'" % e.action)
				return
			var press := InputEventAction.new()
			press.action = e.action
			press.pressed = e.kind == "press"
			press.strength = 1.0 if press.pressed else 0.0
			Input.parse_input_event(press)
		for m in mice:
			if m.left > 0:
				m.left -= 1
				var move := InputEventMouseMotion.new()
				move.relative = m.step
				move.screen_relative = m.step
				Input.parse_input_event(move)

	func text_of(name: String, v) -> String:
		match typeof(v):
			TYPE_BOOL, TYPE_INT, TYPE_FLOAT:
				return " %s=%s" % [name, JSON.stringify(v, "", false, true)]
			TYPE_VECTOR2, TYPE_VECTOR2I:
				return text_of(name + ".x", v.x) + text_of(name + ".y", v.y)
			TYPE_VECTOR3, TYPE_VECTOR3I:
				return text_of(name + ".x", v.x) + text_of(name + ".y", v.y) + text_of(name + ".z", v.z)
		return ""

	func sample() -> String:
		var line := ""
		for w in cfg.watch:
			var path := NodePath(w.path)
			var from: Node = get_tree().root if path.is_absolute() else get_tree().current_scene
			if from == null:
				continue
			var node := from.get_node_or_null(NodePath(str(path.get_concatenated_names()) if not path.is_absolute() else "/" + str(path.get_concatenated_names())))
			if node == null:
				continue
			var v = node.get_indexed(NodePath(":" + str(path.get_concatenated_subnames())))
			var text := text_of(w.name, v)
			if text.is_empty() and not checked.has(w.name):
				fail("%s: '%s' is not a number, bool or vector" % [w.name, w.path])
				return ""
			checked[w.name] = true
			line += text
		return line

	func _process(delta: float) -> void:
		n += 1
		if scale > 0.0:
			t += delta / scale
		else:
			t += 1.0 / fps
		scale = Engine.time_scale
		var line := sample()
		if not is_processing():
			return
		out.store_line("rsfr t=%s frame=%d%s" % [JSON.stringify(t, "", false, true), n, line])
		if n >= roundi(cfg.seconds * fps):
			for w in cfg.watch:
				if not checked.has(w.name):
					fail("%s: no node at '%s'" % [w.name, w.path])
					return
			out.store_line("done")
			out.close()
			get_tree().quit(0)
			set_process(false)
			return
		send_input()
		# The second run is slowed down. A value that reads the real clock then
		# differs between the two runs instead of looking like a frame rate bug.
		if cfg.delay > 0:
			OS.delay_usec(int(cfg.delay))

func _initialize() -> void:
	var args := OS.get_cmdline_user_args()
	var probe := Probe.new()
	probe.name = "RsFrameRateProbe"
	probe.cfg = JSON.parse_string(FileAccess.get_file_as_string(args[0]))
	probe.fps = int(probe.cfg.fps)
	probe.out = FileAccess.open(args[1], FileAccess.WRITE)
	probe.set_process(false)
	root.add_child(probe)
	# Spend one frame with a slightly shorter physics step. The remainder keeps
	# physics ticks off the frame boundary, where rounding would move a tick to
	# the next frame at some rates (144) but not at others.
	Engine.physics_jitter_fix = 0.0
	var ticks := Engine.physics_ticks_per_second
	Engine.physics_ticks_per_second = probe.fps + 1
	var tween := create_tween()
	tween.tween_callback(func():
		Engine.physics_ticks_per_second = ticks
		probe.start())
)gd";

}  // namespace rsfr
