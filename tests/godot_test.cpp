// SPDX-License-Identifier: GPL-3.0-or-later
//
// Builds a small Godot project in a temporary folder and checks it.
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>
#include <string>

#include "check.h"
#include "child_process.h"

namespace fs = std::filesystem;

namespace {

// The warning that counts as an error here is meant for the project, not for the probe.
constexpr const char* kProject = R"(config_version=5
[application]
config/name="rsframerate test"
run/main_scene="res://main.tscn"
[autoload]
Early="*res://early.gd"
Music="*res://music.tscn"
[physics]
common/physics_ticks_per_second=50
[input]
turn={"deadzone":0.5,"events":[]}
walk={"deadzone":0.5,"events":[]}
[debug]
gdscript/warnings/unsafe_call_argument=2
)";

// Loaded before the scene. It draws a random number before anything else happens, and it
// changes the physics rate, as a settings script does.
constexpr const char* kEarly = R"(extends Node
var luck := randf()

func _ready() -> void:
	Engine.physics_ticks_per_second = 60
)";

constexpr const char* kScene = R"([gd_scene load_steps=2 format=3]
[ext_resource type="Script" path="res://player.gd" id="1"]
[node name="Main" type="Node2D"]
[node name="Player" type="Node2D" parent="."]
script = ExtResource("1")
[node name="Second Player" type="Node2D" parent="."]
script = ExtResource("1")
)";

constexpr const char* kPlayer = R"(extends Node2D
var turned := 0.0
var turned_right := 0.0
var look := 0.0
var look_wrong := 0.0
var walked := Vector2()
var home: Node
var since_home := 0.0
var clock := 0
var dice := 0.0
var saves := 0
var label := "x"

func _ready() -> void:
	dice = randf()
	home = get_tree().current_scene
	saves = 1 if FileAccess.file_exists("user://save") else 0
	FileAccess.open("user://save", FileAccess.WRITE).store_line("x")
	create_tween().tween_property(self, "rotation", 1.0, 1.0)

func _input(event: InputEvent) -> void:
	if event is InputEventMouseMotion:
		look += event.relative.x
		look_wrong += event.relative.x * get_process_delta_time()

func _process(delta: float) -> void:
	clock = Time.get_ticks_msec()
	if clock % 2:  # another count of random numbers in every run, but not another seed
		randi()
	if home:
		since_home += delta
	if Input.is_action_pressed("turn"):
		turned += 0.02
		turned_right += 1.2 * delta

func _physics_process(delta: float) -> void:
	if Input.is_action_pressed("walk"):
		position.x += 200.0 * delta
		walked += Vector2.from_angle(look * 0.01) * 200.0 * delta
)";

// Slow motion on a hit, as many games have it. It starts in a collision signal, which
// comes before the physics steps of a frame, and a timer ends it after every _process.
constexpr const char* kSlow = R"(extends Node2D
var time := 0.0
var body := CharacterBody2D.new()

func _ready() -> void:
	for node: Node in [Area2D.new(), body]:
		var shape := CollisionShape2D.new()
		shape.shape = CircleShape2D.new()
		node.add_child(shape)
		add_child(node)
	body.position.x = -100
	get_child(0).body_entered.connect(hit)

func hit(_body: Node2D) -> void:
	Engine.time_scale = 0.1
	await get_tree().create_timer(0.3, true, false, true).timeout
	Engine.time_scale = 1.0

func _physics_process(delta: float) -> void:
	body.position.x += 150 * delta

func _process(delta: float) -> void:
	time += delta
)";

// A figure runs into something and turns around, twice. Each time everything is slow for a moment. Godot
// reads the time scale once per frame. At 30 FPS the hit is in the first of two physics
// steps, so the second one still has full speed there. "%s" ends the slow motion.
constexpr const char* kHit = R"(extends Node2D
var spin := 0.0
var slow := 0
var way := 1.0

func hit() -> void:
	way = -way
	Engine.time_scale = %s
	slow = 1
	%s

func _physics_process(delta: float) -> void:
	position.x += way * 600.0 * delta
	if position.x > 225.0 and way > 0.0 or position.x < 45.0 and way < 0.0:
		hit()

func _process(_delta: float) -> void:
	if slow > 0:
		spin += 0.01
		slow += 1
		if slow == %s:
			Engine.time_scale = 1.0
			slow = 0
)";

// A shot leaves when a timer ends, and that is a drawn frame. So it is a little behind at
// some rates, and in slow motion it takes much longer to get as far.
constexpr const char* kShot = R"(extends Node2D
var flying := false
var flown := 0.0
var steps := 0

func _ready() -> void:
	get_tree().create_timer(0.29).timeout.connect(func(): flying = true)

func _process(_delta: float) -> void:
	steps += 1

func _physics_process(delta: float) -> void:
	if flying:
		flown += 60.0 * delta
		position.x = pingpong(flown, 20.0)
	if Engine.get_physics_frames() % 60 == 0:
		Engine.time_scale = 0.05
		get_tree().create_timer(0.3, true, false, true).timeout.connect(func(): Engine.time_scale = 1.0)
)";

// One of the nodes is only there at 30 FPS.
constexpr const char* kSometimes = R"(extends Node2D
func _process(delta: float) -> void:
	if delta > 0.03 and not has_node("Enemy"):
		var enemy := Node2D.new()
		enemy.name = "Enemy"
		add_child(enemy)

func _physics_process(delta: float) -> void:
	position.x += 60.0 * delta
	if has_node("Enemy"):
		(get_node("Enemy") as Node2D).position.x += 1.0
)";

// Two timers go off at 0.51 and 0.52 s and each picks a speed. At 30 FPS both fall
// into one frame, and the later one, which was started first, gets the first number.
constexpr const char* kDice = R"(extends Node2D
var first := 0.0
var second := 0.0
var steps := 0.0
var speeds := [0.0, 0.0]

func _ready() -> void:
	get_tree().create_timer(0.52).timeout.connect(func(): speeds[1] = randf_range(50, 500))
	get_tree().create_timer(0.51).timeout.connect(func(): speeds[0] = randf_range(50, 500))

func _physics_process(delta: float) -> void:
	first += speeds[0] * delta
	second += speeds[1] * delta

func _process(_delta: float) -> void:
	steps += 0.1
)";

constexpr const char* kRandomize = R"(extends Node2D
var speed := 0.0

func _ready() -> void:
	randomize()
	speed = randf_range(50, 500)

func _physics_process(delta: float) -> void:
	position.x += speed * delta
)";

// Next to a new seed in every run there is a real mistake, and a value that follows the clock.
constexpr const char* kUnlucky = R"(extends Node2D
var speed := 0.0
var spun := 0.0
var waited := 0.0
var began := Time.get_ticks_msec()

func _ready() -> void:
	randomize()
	speed = randf_range(50, 500)

func _physics_process(delta: float) -> void:
	position.x += speed * delta

func _process(_delta: float) -> void:
	spun += speed * 0.01
	waited = (Time.get_ticks_msec() - began) * speed
)";

// It asks an autoload, and that one picks a seed before any scene is there. Its own method
// with the same name must stay as it is.
constexpr const char* kAsks = R"(extends Node2D
var speed := 0.0

func _ready() -> void:
	speed = Early.fate + Early.randomize()

func _physics_process(delta: float) -> void:
	position.x += speed * delta
)";

constexpr const char* kFate = R"(extends Node
var rng := RandomNumberGenerator.new()
var fate := rng.randf_range(50, 500)

func randomize() -> float:
	return 5.0
)";

// A generator of its own gets a new seed in every run even without randomize().
constexpr const char* kGenerator = R"(extends Node2D
var rng := RandomNumberGenerator.new()
var speed := rng.randf_range(50, 500)
var gone := Node.new()

func _ready() -> void:
	gone.free()

func _physics_process(delta: float) -> void:
	position.x += speed * delta
)";

// The camera shakes for a while, and that takes numbers from the global generator in every
// drawn frame. So the boss gets others for its next goal.
constexpr const char* kShake = R"(extends Node2D
var boss := 0.0
var goal := 0.0
var shake := 0.0
var time := 0.0
var walked := 0.0

func _physics_process(delta: float) -> void:
	walked += 100.0 * delta
	boss = move_toward(boss, goal, 200.0 * delta)
	if Engine.get_physics_frames() % 30 == 0:
		goal = randf_range(-100.0, 100.0)

func _process(delta: float) -> void:
	time += delta
	if time > 0.3 and time < 0.8:
		shake = randf_range(-5.0, 5.0)
)";

// A Timer goes off between the nodes, and a chain of waits falls behind at slow rates. Both draw
// numbers next to a shake.
constexpr const char* kWaves = R"(extends Node2D
var goal := 0.0
var shake := 0.0
var wave := 0.0

func _ready() -> void:
	var timer := Timer.new()
	timer.timeout.connect(func(): goal += randf_range(10.0, 100.0) * randf())
	add_child(timer)
	timer.start(0.41)
	for i in 6:
		await get_tree().create_timer(0.21).timeout
		wave += randf_range(10.0, 100.0)

func _process(_delta: float) -> void:
	shake = randf_range(-5.0, 5.0)
)";

// Nothing here draws a number in every frame, but reading "damage" does.
constexpr const char* kGetter = R"(extends Node2D
var goal := 0.0
var boss := 0.0
var damage: float:
	get: return 10.0 * randf_range(0.8, 1.2)

func _physics_process(delta: float) -> void:
	boss = move_toward(boss, goal, 200.0 * delta)
	if Engine.get_physics_frames() % 30 == 0:
		goal = randf_range(-100.0, 100.0)
)";

// Here the drawn frame itself is the mistake: each one may let an enemy in.
constexpr const char* kChance = R"(extends Node2D
var enemies := 0

func _process(_delta: float) -> void:
	if randf() < 0.1:
		enemies += 1
)";

// Bots that decide in drawn frames, next to a camera shake.
constexpr const char* kBots = R"(extends Node2D
var shake := 0.0

func _process(_delta: float) -> void:
	shake = randf_range(-5, 5)
)";

constexpr const char* kBot = R"(extends Node2D
var wait := randf_range(0.05, 0.3)
var speed := pace()
var way := Vector2.ZERO
var ways: Array[Vector2] = [Vector2(40, 0), Vector2(0, 60), Vector2(-90, 10), Vector2(20, -70)]
var gold := 0
var aim := Vector2.ZERO
var flicker := Vector2.ZERO
var unlucky := 0  # with a chance in every drawn frame, so this one is a mistake

func _process(delta: float) -> void:
	wait -= delta
	if wait <= 0.0:
		wait += 0.37
		var next: Vector2 = ways.pick_random()
		way = next * speed
		ways.shuffle()
		aim = pick(ways)
		gold += int(ways[0].x) + randi() % 20 + randi_range(1, 5)
	flicker = pick(ways)
	position += way * delta
	if randf() < 0.1:
		unlucky += 1

func pick(from: Array[Vector2]) -> Vector2:
	return from.pick_random()

static func pace() -> float:
	return randf_range(0.5, 1.5)
)";

// Every goal is random, and "figure" goes there by a fixed part of the way in each drawn frame. That is
// a mistake whatever the numbers are. "fair" uses the length of the frame, and so does the chance of
// "lucky". "unlucky" has the same chance in every drawn frame, however long it is.
constexpr const char* kGlide = R"(extends Node2D
var goal := 0.0
var figure := 0.0
var fair := 0.0
var lucky := 0
var unlucky := 0
var shake := 0.0
var wait := 0.2
var cards := range(5)

func _process(delta: float) -> void:
	if delta > 0.0: cards.shuffle()
	shake = roll(-5.0, 5.0)
	wait -= delta
	if wait <= 0.0:
		wait += 0.37
		while true:  # with the same number every time this would never end
			var next := roll(-100.0, 100.0)
			if absf(next - goal) > 20.0:
				goal = next
				break
	figure = lerpf(figure, goal, 0.05)
	fair = lerpf(fair, goal, 1.0 - exp(-3.0 * delta))
	if randf() < 4.0 * delta:
		lucky += 1
	if randf() < 0.05:
		unlucky += 1

static func roll(low: float, high: float) -> float:
	return randf_range(low, high)
)";

// "slip" only has a mistake when a random number is small. "walk" goes to a random place as it should.
constexpr const char* kSlip = R"(extends Node2D
var slip := 0.0
var walk := 0.0
var goal := 0.0
var bad := false

func _physics_process(_delta: float) -> void:
	if Engine.get_physics_frames() == 40:
		bad = randf() < 0.3
		goal = randf_range(20.0, 60.0)

func _process(delta: float) -> void:
	rotation = randf()
	slip += 1.0 if bad else 60.0 * delta
	walk = move_toward(walk, goal, 50.0 * delta)
)";

// A chance in every drawn frame that comes true once. What it changes looks the same afterwards, only later.
constexpr const char* kOnce = R"(extends Node2D
var awake := false
var goal := 0.0
var wait := 0.3

func _process(delta: float) -> void:
	if not awake and randf() < 0.08:
		awake = true
	wait -= delta
	if wait <= 0.0:
		wait += 0.4
		goal = randf_range(-100.0, 100.0)
)";

// A chance in every drawn frame that only makes nodes. No variable counts them.
constexpr const char* kCrowd = R"(extends Node2D
func _process(_delta: float) -> void:
	if randf() < 0.1:
		$Crowd.add_child(Node2D.new())
)";

// This one needs a number from one sixth of the range.
constexpr const char* kSixth = R"(extends Node2D
var slip := 0.0
var bad := false

func _physics_process(_delta: float) -> void:
	if Engine.get_physics_frames() == 40:
		bad = int(randf_range(0.0, 6.0)) == 4

func _process(delta: float) -> void:
	rotation = randf()
	slip += 1.0 if bad else 60.0 * delta
)";

// A game that hangs with one random number in five, next to a chance that uses delta time rightly.
constexpr const char* kTrap = R"(extends Node2D
var lucky := 0

func _process(delta: float) -> void:
	if randf() < 4.0 * delta:
		lucky += 1

func _physics_process(_delta: float) -> void:
	if Engine.get_physics_frames() == 40:
		var luck := randf()
		while luck > 0.8:
			pass
)";

// And this one needs two short waits in a row.
constexpr const char* kPair = R"(extends Node2D
var way := 0.0
var last := 0.0
var speed := 0.0
var wait := 0.2

func _process(delta: float) -> void:
	rotation = randf()
	wait -= delta
	if wait <= 0.0:
		wait += 0.4
		last = speed
		speed = randf_range(0.0, 60.0)
	way += 1.0 if last > 0.0 and last < 10.0 and speed < 10.0 else speed * delta
)";

// The same mistake with numbers that the tool can't replace.
constexpr const char* kLoose = R"(extends Node2D
var goal := 0.0
var figure := 0.0
var wait := 0.2

func _process(delta: float) -> void:
	var _shake := number(make())
	wait -= delta
	if wait <= 0.0:
		wait += 0.37
		goal = 100.0 * number(make())
	figure = lerpf(figure, goal, 0.05)

func make() -> RandomNumberGenerator:
	var one := RandomNumberGenerator.new()
	one.seed = randi()
	return one

func number(from) -> float:
	return from.randf()
)";

// Reading "luck" draws the number that "figure" goes to.
constexpr const char* kMeter = R"(extends Node2D
var goal := 0.0
var figure := 0.0
var luck: float:
	get:
		if goal == 0.0:
			goal = randf_range(10.0, 100.0)
		return goal

func _process(_delta: float) -> void:
	figure = lerpf(figure, goal, 0.05)
)";

// Hangs in the middle of the scenario, or crashes when Godot quits, because the thread still runs.
constexpr const char* kStuck = R"(extends Node2D
var long_way := 0.0
var time := 0.0

func _process(delta: float) -> void:
	long_way += delta * PI
	time += delta
	while time > 0.8:
		pass
)";
constexpr const char* kThread = R"(extends Node2D
var worker := Thread.new()

func _ready() -> void:
	worker.start(func():
		while true:
			OS.delay_msec(1))

func _physics_process(delta: float) -> void:
	position.x += 100.0 * delta
	if position.x > 90.0:
		position.y = INF
	if position.x > 50.0:
		rotation = NAN
)";

// One generator for the shake and for the decisions.
constexpr const char* kShaker = R"(extends Node2D
var rng := RandomNumberGenerator.new()
var shake := 0.0
var wait := 0.21
var way := 0.0
var kind := 0

func _process(delta: float) -> void:
	shake = rng.randf_range(-5, 5)
	wait -= delta
	if wait <= 0.0:
		wait += 0.37
		way = self.rng.randf_range(-50, 50)
		kind += rng.rand_weighted(PackedFloat32Array([1.0, 3.0, 2.0, 5.0]))
)";

constexpr const char* kRenamed = R"(extends Node2D
var n := 0
var wasp: Node2D

func _ready():
	add()

func add():
	wasp = Node2D.new()
	wasp.name = "Wasp"
	wasp.set_script(load("res://wasp.gd"))
	add_child(wasp)

func _physics_process(_delta):
	n += 1
	if n == 20:
		wasp.name = "Old"
		add()
)";

// The hive needs the scene of the bee, and the bee needs the hive. That only works when Godot
// comes to the hive first. Music is an autoload with a scene, and only Godot may load that one.
constexpr const char* kHive = R"(class_name Hive extends Node2D
const BEE := preload("res://bee.tscn")
var flown := 0.0
var bee: Bee

func _ready() -> void:
	bee = BEE.instantiate()
	add_child(bee)

func _physics_process(_delta: float) -> void:
	flown = bee.position.x
)";

constexpr const char* kBee = R"(class_name Bee extends Node2D
var hive: Hive
var speed := 0.0

func _ready() -> void:
	randomize()
	hive = get_parent()
	speed = randf_range(50, 500) * Music.tempo

func _physics_process(delta: float) -> void:
	position.x += speed * delta
)";

// Nothing in the scene holds this one, so only the source shows it.
constexpr const char* kLocal = R"(extends Node2D
var speed := 0.0

# RandomNumberGenerator.new() in a comment is not one.
func _ready() -> void:
	var rng := RandomNumberGenerator.new()
	speed = rng.randf_range(50, 500)

func _physics_process(delta: float) -> void:
	position.x += speed * delta
)";

constexpr const char* kSeeded = R"(extends Node2D
var speed := 0.0

func _ready() -> void:
	var rng := RandomNumberGenerator.new()
	rng.seed = 5
	speed = rng.randf_range(50, 500)
)";

// The clock gives a new seed in every run, too. Written down in between or not.
constexpr const char* kClock = R"(extends Node2D
var speed := 0.0

func _ready() -> void:
	var rng := RandomNumberGenerator.new()
	rng.seed = Time.get_ticks_usec()
	speed = rng.randf_range(50, 500)
	var now := hash(Time.get_ticks_usec())
	rng.set_seed(now)

func fixed(now: int) -> void:
	var rng := RandomNumberGenerator.new()
	rng.seed = now

func _physics_process(delta: float) -> void:
	position.x += speed * delta
)";

// Mistakes in several scripts, to see whether the right one is named.
const std::vector<std::pair<std::string, std::string>> kCauses = {
    {"a.gd", R"(extends Node
var speed := 100.0
func _process(_delta):
	speed *= 0.99
)"},
    {"b.gd", R"(extends Node2D
func _process(delta: float) -> void:
	position.x += get_node("../A").speed * delta
)"},
    {"c.gd", R"(extends Node
var n := 0
func _process(_delta): n += 1
)"},
    {"base.gd", R"(extends Node
var energy := 0.0
func _process(delta: float) -> void:

	# comment
	energy += 0.1
)"},
    {"e.gd", R"(extends "res://base.gd"
var own := 0.0
func _process(delta: float) -> void:
	super(delta)
	own += delta
)"},
    {"f.gd", R"(extends Node
var push := 0.0
func _physics_process(_delta):
	push += 10 * get_process_delta_time()
)"},
    {"g.gd", R"(extends Node
var n := 0
var m := 0
var k := 0
func _ready():
	other()
	while true:
		await get_tree().process_frame
		n += 1
func other():
	while true:
		await get_tree().create_timer(0.05).timeout
		m += 1
func _process(_d):
	if Engine.get_process_frames() % 7 == 0:
		k += 1
)"},
    {"h.gd", R"(extends Node
var sum := 0.0
var t := 0
func _physics_process(_delta):
	sum = $"../C".n + $"../G".n * 3
func _on_timer_timeout():
	t += 1
)"},
    {"i.gd", R"(extends Node
var flag := false
func _process(_delta): flag = true
)"},
    {"j.gd", R"(extends Node
var called := 0

func _process(_delta):
	if $"../Flag".flag:
		$"../Flag".flag = false
		called += 1
)"},
    {"it's 100%s $1.gd", R"(extends Node
var odd := 0.0
func _process(_delta):
	odd += 0.1 + get_process_delta_time()
)"},
    {"main.tscn", R"([gd_scene load_steps=10 format=3]
[ext_resource type="Script" path="res://it's 100%s $1.gd" id="10"]
[ext_resource type="Script" path="res://i.gd" id="8"]
[ext_resource type="Script" path="res://j.gd" id="9"]
[ext_resource type="Script" path="res://a.gd" id="1"]
[ext_resource type="Script" path="res://b.gd" id="2"]
[ext_resource type="Script" path="res://c.gd" id="3"]
[ext_resource type="Script" path="res://e.gd" id="4"]
[ext_resource type="Script" path="res://f.gd" id="5"]
[ext_resource type="Script" path="res://g.gd" id="6"]
[ext_resource type="Script" path="res://h.gd" id="7"]
[sub_resource type="GDScript" id="GDScript_1"]
script/source = "extends Node
var x := 0
func _process(_delta):
	x += 2
"
[node name="Main" type="Node2D"]
[node name="A" type="Node" parent="."]
script = ExtResource("1")
[node name="B" type="Node2D" parent="."]
script = ExtResource("2")
[node name="C" type="Node" parent="."]
script = ExtResource("3")
[node name="E" type="Node" parent="."]
script = ExtResource("4")
[node name="F" type="Node" parent="."]
script = ExtResource("5")
[node name="G" type="Node" parent="."]
script = ExtResource("6")
[node name="H" type="Node" parent="."]
script = ExtResource("7")
[node name="I" type="Node" parent="."]
script = SubResource("GDScript_1")
[node name="Flag" type="Node" parent="."]
script = ExtResource("8")
[node name="J" type="Node" parent="."]
script = ExtResource("9")
[node name="K" type="Node" parent="."]
script = ExtResource("10")
[node name="T" type="Timer" parent="."]
wait_time = 0.01
autostart = true
[connection signal="timeout" from="T" to="H" method="_on_timer_timeout"]
)"},
};

std::string oneNode(const std::string& script) {
    return "[gd_scene load_steps=2 format=3]\n[ext_resource type=\"Script\" path=\"res://" + script +
           "\" id=\"1\"]\n[node name=\"Main\" type=\"Node2D\"]\nscript = ExtResource(\"1\")\n";
}

std::string hitScript(const std::string& scale, const std::string& end, const std::string& frames = "-1") {
    std::string s = kHit;
    for (const std::string& part : {scale, end, frames}) s.replace(s.find("%s"), 2, part);
    return s;
}

// The level restarts while a key is held. At 30 FPS one more physics step runs before
// the restart, and the player ends up one step behind.
constexpr const char* kRestart = R"(extends Node2D
static var lives := 2
var speed := 0.0

func _physics_process(delta: float) -> void:
	speed = 200.0 if Input.is_action_pressed("walk") else 0.0
	position.x += speed * delta
	if lives == 2 and position.x > 61.0:
		lives = 1
		get_tree().reload_current_scene()
)";

// The same with 120 physics steps a second. At 60 FPS the restart can't come at every step
// then, so this one comes later there than at 144 and 240.
constexpr const char* kRestartFast = R"(extends Node2D
static var lives := 2

func _ready() -> void:
	Engine.physics_ticks_per_second = 120

func _physics_process(delta: float) -> void:
	if Input.is_action_pressed("walk"):
		position.x += 200.0 * delta
	if lives == 2 and position.x > 61.0:
		lives = 1
		get_tree().reload_current_scene()
)";

// The same restart, and next to it what must not hide behind it: a dash at the start of the
// new level that is multiplied by the delta time of a drawn frame, and a speed per frame.
// The mouse moves on over the restart.
constexpr const char* kRestartBugs = R"(extends Node2D
static var lives := 2
var look := 0.0
var dash := 0.0
var spin := 0.0
var fresh := true

func _input(event: InputEvent) -> void:
	if event is InputEventMouseMotion:
		look += event.relative.x

func _process(delta: float) -> void:
	if lives == 1:
		if fresh:
			dash += 600.0 * delta
			fresh = false
		if Input.is_action_pressed("walk"):
			spin += 0.02

func _physics_process(delta: float) -> void:
	if Input.is_action_pressed("walk"):
		position.x += 200.0 * delta
	if lives == 2 and position.x > 61.0:
		lives = 1
		get_tree().reload_current_scene()
)";

// Here the restart itself depends on the frame rate.
constexpr const char* kRestartFrames = R"(extends Node2D
static var lives := 2
var frames := 0

func _process(_delta: float) -> void:
	frames += 1
	if lives == 2 and frames == 50:
		lives = 1
		get_tree().reload_current_scene()

func _physics_process(delta: float) -> void:
	if Input.is_action_pressed("walk"):
		position.x += 200.0 * delta
)";

// A start screen that puts the next scene into the tree by hand and leaves.
constexpr const char* kSplash = R"(extends Node2D
func _ready() -> void:
	get_tree().root.add_child.call_deferred(load("res://attack.tscn").instantiate())
	get_tree().current_scene = null
	queue_free()
)";

// Nodes that come later: one stays, one leaves and comes back under the same name, one
// moves to another parent. The second of two with the same name gets a name from Godot.
constexpr const char* kSpawner = R"(extends Node2D
var step := 0

func spawn(title: String, script: String = "late") -> void:
	var node := Node2D.new()
	node.name = title
	node.set_script(load("res://enemies/%s.gd" % script))
	add_child(node)

func _physics_process(_delta: float) -> void:
	step += 1
	if step == 30:
		spawn("Boss")
		spawn("Boss")
		spawn("Mover")
	if step == 60:
		var mover: Node = $Mover
		remove_child(mover)
		$Boss.add_child(mover)
	if step == 40 or step == 80:
		spawn("Wave", "wave")
	if step == 60:
		$Wave.queue_free()
)";

constexpr const char* kLate = R"(extends Node2D
var spun := 0.0

func _process(_delta: float) -> void:
	spun += 0.1

func _physics_process(delta: float) -> void:
	position.x += 100.0 * delta
)";

// The attack begins when a tween ends, and that follows the drawn frames. At 30 FPS it
// begins one physics step earlier, and the player is still there.
constexpr const char* kAttack = R"(extends Node2D
var health := 100.0
var attacking := false

func _ready() -> void:
	create_tween().tween_callback(func(): attacking = true).set_delay(0.62)

func _physics_process(delta: float) -> void:
	position.x += 200.0 * delta
	if attacking and position.x < 125.0:
		attacking = false
		health -= 10.0
)";

constexpr const char* kScenario = R"([run]
engine = godot
seconds = 2
[watch]
turned = Player:turned
turned_right = Player:turned_right
look = Player:look
look_wrong = Player:look_wrong
clock = Player:clock
dice = Player:dice
luck = /root/Early:luck
saves = Player:saves
player = Player:position
walked = Player:walked
since_home = Player:since_home
tween = /root/Main/Player:rotation
[input]
1/2 = press turn
1/2 = press walk
1/2 = mouse 600 0 over 1
3/2 = release turn
3/2 = release walk
)";

std::string output;

int run(const std::vector<std::string>& command, const fs::path& dir) {
    output.clear();
    const auto r = rsfr::runProcess(command, dir, {}, 240, [](std::string_view l) {
        output += std::string(l) + "\n";
    });
    return r.started ? r.exitCode : -1;
}

bool has(const std::string& part) {
    if (output.find(part) != std::string::npos) return true;
    std::printf("missing '%s'\n", part.c_str());
    return false;
}

}  // namespace

void writeProject(const fs::path& dir) {
    fs::remove_all(dir);
    fs::create_directories(dir);
    std::ofstream(dir / "project.godot") << kProject;
    std::ofstream(dir / "main.tscn") << kScene;
    std::ofstream(dir / "player.gd") << kPlayer;
    std::ofstream(dir / "slow.gd") << kSlow;
    std::ofstream(dir / "slow.tscn") << oneNode("slow.gd");
    const std::string wait = "get_tree().create_timer(0.3, true, false, true).timeout.connect(func(): Engine.time_scale = 1.0)";
    const std::vector<std::pair<std::string, std::string>> hits = {
        {"hit", hitScript("0.05", wait)},
        {"hit_stop", hitScript("0.0", wait)},
        {"hit_frames", hitScript("0.05", "pass", "5")},  // as many drawn frames at every rate
        {"hit_frame", hitScript("0.05", "pass", "3")},
        {"hit_clock", hitScript("0.05", "var end := Time.get_ticks_msec() + 40\n"
                                        "\twhile Time.get_ticks_msec() < end: await get_tree().process_frame\n"
                                        "\tEngine.time_scale = 1.0")},
        {"hit_rate", hitScript("0.05 if get_process_delta_time() > 0.01 else 0.3", wait)}};
    for (const auto& [name, script] : hits) {
        std::ofstream(dir / (name + ".gd")) << script;
        std::ofstream(dir / (name + ".tscn")) << oneNode(name + ".gd");
    }
    std::ofstream(dir / "shot.gd") << kShot;
    std::ofstream(dir / "shot.tscn") << oneNode("shot.gd");
    std::ofstream(dir / "sometimes.gd") << kSometimes;
    std::ofstream(dir / "sometimes.tscn") << oneNode("sometimes.gd");
    std::ofstream(dir / "shake.gd") << kShake;
    std::ofstream(dir / "shake.tscn") << oneNode("shake.gd");
    std::ofstream(dir / "waves.gd") << kWaves;
    std::ofstream(dir / "waves.tscn") << oneNode("waves.gd");
    std::ofstream(dir / "getter.gd") << kGetter;
    std::ofstream(dir / "getter.tscn") << oneNode("getter.gd");
    std::ofstream(dir / "chance.gd") << kChance;
    std::ofstream(dir / "chance.tscn") << oneNode("chance.gd");
    std::ofstream(dir / "sixth.gd") << kSixth;
    std::ofstream(dir / "sixth.tscn") << oneNode("sixth.gd");
    std::ofstream(dir / "trap.gd") << kTrap;
    std::ofstream(dir / "trap.tscn") << oneNode("trap.gd");
    std::ofstream(dir / "pair.gd") << kPair;
    std::ofstream(dir / "pair.tscn") << oneNode("pair.gd");
    std::ofstream(dir / "slip.gd") << kSlip;
    std::ofstream(dir / "slip.tscn") << oneNode("slip.gd");
    std::ofstream(dir / "once.gd") << kOnce;
    std::ofstream(dir / "once.tscn") << oneNode("once.gd");
    std::string rare = kOnce;
    rare.replace(rare.find("0.08"), 4, "0.02");
    std::ofstream(dir / "rare.gd") << rare;
    std::ofstream(dir / "rare.tscn") << oneNode("rare.gd");
    std::ofstream(dir / "crowd.gd") << kCrowd;
    std::ofstream(dir / "count.gd") << "extends Node2D\nvar child_count := 7\n";
    std::ofstream(dir / "crowd.tscn") << "[gd_scene load_steps=3 format=3]\n"
                                         "[ext_resource type=\"Script\" path=\"res://crowd.gd\" id=\"1\"]\n"
                                         "[ext_resource type=\"Script\" path=\"res://count.gd\" id=\"2\"]\n"
                                         "[node name=\"Main\" type=\"Node2D\"]\nscript = ExtResource(\"1\")\n"
                                         "[node name=\"Crowd\" type=\"Node2D\" parent=\".\"]\n"
                                         "[node name=\"Own\" type=\"Node2D\" parent=\".\"]\nscript = ExtResource(\"2\")\n";
    std::ofstream(dir / "glide.gd") << kGlide;
    std::ofstream(dir / "glide.tscn") << oneNode("glide.gd");
    std::ofstream(dir / "loose.gd") << kLoose;
    std::ofstream(dir / "loose.tscn") << oneNode("loose.gd");
    std::ofstream(dir / "meter.gd") << kMeter;
    std::ofstream(dir / "meter.tscn") << oneNode("meter.gd");
    std::ofstream(dir / "stuck.gd") << kStuck;
    std::ofstream(dir / "stuck.tscn") << oneNode("stuck.gd");
    std::ofstream(dir / "renamed.gd") << kRenamed;
    std::ofstream(dir / "renamed.tscn") << oneNode("renamed.gd");
    std::ofstream(dir / "wasp.gd") << "extends Node2D\nfunc _physics_process(delta):\n\tposition.x += 60 * delta\n";
    std::ofstream(dir / "thread.gd") << kThread;
    std::ofstream(dir / "thread.tscn") << oneNode("thread.gd");
    std::ofstream(dir / "bots.gd") << kBots;
    std::ofstream(dir / "bot.gd") << kBot;
    std::ofstream(dir / "hive.gd") << kHive;
    std::ofstream(dir / "music.gd") << "extends Node2D\nvar tempo := 2.0\n";
    std::ofstream(dir / "music.tscn") << oneNode("music.gd");
    std::ofstream(dir / "hive.tscn") << oneNode("hive.gd");
    std::ofstream(dir / "bee.gd") << kBee;
    std::ofstream(dir / "bee.tscn") << oneNode("bee.gd");
    std::ofstream(dir / "shaker.gd") << kShaker;
    std::ofstream(dir / "shaker.tscn") << oneNode("shaker.gd");
    std::string bots = "[gd_scene load_steps=3 format=3]\n[ext_resource type=\"Script\" path=\"res://bots.gd\" id=\"1\"]\n"
                       "[ext_resource type=\"Script\" path=\"res://bot.gd\" id=\"2\"]\n"
                       "[node name=\"Main\" type=\"Node2D\"]\nscript = ExtResource(\"1\")\n";
    for (const std::string name : {"A", "B", "C"})
        bots += "[node name=\"" + name + "\" type=\"Node2D\" parent=\".\"]\nscript = ExtResource(\"2\")\n";
    std::ofstream(dir / "bots.tscn") << bots;
    std::ofstream(dir / "dice.gd") << kDice;
    std::ofstream(dir / "dice.tscn") << oneNode("dice.gd");
    std::ofstream(dir / "restart.gd") << kRestart;
    std::ofstream(dir / "restart.tscn") << oneNode("restart.gd");
    std::ofstream(dir / "restart_fast.gd") << kRestartFast;
    std::ofstream(dir / "restart_fast.tscn") << oneNode("restart_fast.gd");
    std::ofstream(dir / "restart_bugs.gd") << kRestartBugs;
    std::ofstream(dir / "restart_bugs.tscn") << oneNode("restart_bugs.gd");
    std::ofstream(dir / "restart_frames.gd") << kRestartFrames;
    std::ofstream(dir / "restart_frames.tscn") << oneNode("restart_frames.gd");
    std::ofstream(dir / "early.gd") << kEarly;
    std::ofstream(dir / "randomize.gd") << kRandomize;
    std::ofstream(dir / "randomize.tscn") << oneNode("randomize.gd");
    std::ofstream(dir / "unlucky.gd") << kUnlucky;
    std::ofstream(dir / "unlucky.tscn") << oneNode("unlucky.gd");
    std::ofstream(dir / "generator.gd") << kGenerator;
    std::ofstream(dir / "generator.tscn") << oneNode("generator.gd");
    fs::create_directories(dir / "enemies");
    std::ofstream(dir / "enemies" / "local.gd") << kLocal;
    std::ofstream(dir / "local.tscn") << oneNode("enemies/local.gd");
    std::ofstream(dir / "seeded.gd") << kSeeded;
    std::ofstream(dir / "clock.gd") << kClock;
    std::ofstream(dir / "clock.tscn") << oneNode("clock.gd");
    std::ofstream(dir / "splash.gd") << kSplash;
    std::ofstream(dir / "splash.tscn") << oneNode("splash.gd");
    std::ofstream(dir / "spawner.gd") << kSpawner;
    std::ofstream(dir / "spawner.tscn") << oneNode("spawner.gd");
    std::ofstream(dir / "enemies" / "late.gd") << kLate;
    std::ofstream(dir / "enemies" / "wave.gd") << kLate;
    for (const std::string name : {"Probe", "Dealer", "Steps"})
        std::ofstream(dir / (name + "_of_the_game.gd")) << "class_name " + name + "\nextends Node\n";
    fs::create_directories(dir / "cause");
    for (auto [name, text] : kCauses) {
        for (std::size_t at = 0; (at = text.find("res://", at)) != std::string::npos; at += 12) text.insert(at + 6, "cause/");
        if (name == "c.gd")  // as an editor on Windows writes it
            for (std::size_t at = 0; (at = text.find('\n', at)) != std::string::npos; at += 2) text.insert(at, "\r");
        std::ofstream(dir / "cause" / name, std::ios::binary) << text;
    }
    std::ofstream(dir / "attack.gd") << kAttack;
    std::ofstream(dir / "attack.tscn") << oneNode("attack.gd");
}

// All files with their permissions and content.
std::map<std::string, std::string> filesIn(const fs::path& folder) {
    std::map<std::string, std::string> listed;
    for (const auto& e : fs::recursive_directory_iterator(folder)) {
        std::ostringstream content;
        if (e.is_regular_file()) content << std::ifstream(e.path(), std::ios::binary).rdbuf();
        listed[e.path().lexically_relative(folder).generic_string()] =
            std::to_string(static_cast<int>(e.status().permissions())) + (e.is_regular_file() ? " " + content.str() : " folder");
    }
    return listed;
}

// A project that was never imported, and nobody wrote a scenario for it.
void wholeProject(const std::string& tool, const std::string& godot) {
    const fs::path dir = fs::temp_directory_path() / "rsframerate whole project";
    fs::remove_all(dir);
    const auto write = [&](const std::string& name, const std::string& text) {
        fs::create_directories((dir / name).parent_path());
        std::ofstream(dir / name, std::ios::binary) << text;
    };
    const auto scene = [&](const std::string& name, const std::string& script) {
        write(name, "[gd_scene load_steps=2 format=3]\n[ext_resource type=\"Script\" path=\"res://" + script +
                        "\" id=\"1\"]\n[node name=\"Main\" type=\"Node2D\"]\n[node name=\"Thing\" type=\"Node2D\" parent=\".\"]\nscript = ExtResource(\"1\")\n");
    };
    write("project.godot", "config_version=5\n[application]\nconfig/name=\"whole\"\n[input]\nboost={\n\"deadzone\": 0.5,\n\"events\": []\n}\n"
                           "\"two words\"={\n\"deadzone\": 0.5,\n\"events\": []\n}\npause_game={\n\"deadzone\": 0.5,\n\"events\": []\n}\n"
                           "ui_accept={\n\"deadzone\": 0.5,\n\"events\": []\n}\n");
    write("things/heals.gd", "extends Node2D\nvar health := 1.0\n\nfunc _process(_delta):\n\thealth += 0.25\n");
    write("things/right.gd", "extends Node2D\nvar health := 1.0\n\nfunc _process(delta):\n\thealth += 15.0 * delta\n");
    // Only shows when the action is pressed. It also writes into the project, which has to stay as it is.
    write("things/boost.gd", "extends Node2D\n\nfunc _ready():\n\tFileAccess.open(\"res://made.txt\", FileAccess.WRITE).store_line(\"x\")\n\n"
                             "func _process(_delta):\n\tif Input.is_action_pressed(\"boost\"):\n\t\tposition.x += 3.0\n");
    write("things/quits.gd", "extends Node2D\n\nfunc _ready():\n\tget_tree().quit()\n");
    write("things/still.gd", "extends Node2D\nvar health := 1.0\n");
    scene("levels/one.tscn", "things/heals.gd");
    scene("levels/two.tscn", "things/heals.gd");
    scene("levels/right.tscn", "things/right.gd");
    scene("levels/boost.tscn", "things/boost.gd");
    scene("levels/quits.tscn", "things/quits.gd");
    scene("levels/still.tscn", "things/still.gd");
    write("levels/broken.tscn", "this is no scene\n");
    scene("addons/other/demo.tscn", "things/heals.gd");
    scene("hidden/old.tscn", "things/heals.gd");
    write("hidden/.gdignore", "");

    const fs::path home = fs::temp_directory_path() / "rsframerate home", temp = fs::temp_directory_path() / "rsframerate temp";
    for (const auto& folder : {home, temp}) {
        fs::remove_all(folder);
        fs::create_directories(folder);
    }
    std::vector<std::pair<std::string, std::string>> elsewhere;
    for (const char* name : {"HOME", "USERPROFILE", "APPDATA", "LOCALAPPDATA", "XDG_CONFIG_HOME", "XDG_DATA_HOME", "XDG_CACHE_HOME"}) elsewhere.emplace_back(name, home.string());
    for (const char* name : {"TMPDIR", "TEMP", "TMP"}) elsewhere.emplace_back(name, temp.string());
    const auto before = filesIn(dir);
    const auto play = [&](std::vector<std::string> options) {
        std::vector<std::string> command = {tool, "project", "--godot", godot, "--seconds", "1"};
        command.insert(command.end(), options.begin(), options.end());
        command.push_back(dir.string());
        output.clear();
        const auto r = rsfr::runProcess(command, dir.parent_path(), elsewhere, 400, [&](std::string_view l) { output += std::string(l) + "\n"; });
        CHECK(filesIn(dir) == before && filesIn(home).empty() && filesIn(temp).empty());
        return r.exitCode;
    };
    CHECK(play({"--json", (dir.parent_path() / "rsframerate whole.json").string()}) == 1);
    const auto at = [&](const std::string& text) { return output.find(text); };
    CHECK(has("7 scenes, 4 judged\n"));
    CHECK(has("\nres://things/heals.gd, line 4\nin res://levels/one.tscn, res://levels/two.tscn\n"));
    CHECK(at("res://things/heals.gd, line") == output.rfind("res://things/heals.gd, line"));
    CHECK(has("\nres://things/boost.gd, line 6\nin res://levels/boost.tscn\n"));
    for (const char* absent : {"res://things/right.gd", "res://addons/", "res://hidden/"}) CHECK(at(absent) == std::string::npos);
    CHECK(has("not judged, nothing moved:\n        res://levels/still.tscn\n"));
    CHECK(has("the game quit before the scenario was over:\n        res://levels/quits.tscn\n"));
    CHECK(has("can't load the scene 'res://levels/broken.tscn':\n"));
    CHECK(has("they belong to addons: 1 scene\n") && has("pressed: boost\n") && has("not pressed: two words, pause_game\n"));
    CHECK(has("2 places in the scripts"));
    if (failures) std::puts(output.c_str());
    fs::remove(dir.parent_path() / "rsframerate whole.json");

    // The scenario that it prints shows the same thing.
    const auto begin = at("[run]\n");
    const std::string printed = output.substr(begin, output.find("\n\n", output.find("[input]", begin)) - begin) + "\n";
    CHECK(play({"--scenes", "s/right"}) == 0 && has("1 scene, 1 judged\n") && has("No script was found"));
    CHECK(play({"--scenes", "still"}) == 2 && has("No scene could be judged"));
    CHECK(play({"--scenes", "nowhere"}) == 2 && has("no scene of the project fits"));
    run({godot, "--headless", "--path", dir.string(), "--import"}, dir);
    write("again.rsfr", printed);
    CHECK(run({tool, "again.rsfr"}, dir) == 1 && has("DIFFERENT    ") && has("Look at this script:\n      res://things/"));
    if (failures) std::puts((printed + output).c_str());
    for (const auto& folder : {dir, home, temp}) fs::remove_all(folder);
}

// Somebody plays a game. Here the game sends the keys to itself, and only while it is recorded.
void recordedProject(const std::string& tool, const std::string& godot) {
    const fs::path dir = fs::temp_directory_path() / "rsframerate recorded project", temp = fs::temp_directory_path() / "rsframerate temp 2";
    for (const auto& folder : {dir, temp}) {
        fs::remove_all(folder);
        fs::create_directories(folder);
    }
    const auto write = [&](const std::string& name, const std::string& text) { std::ofstream(dir / name, std::ios::binary) << text; };
    write("project.godot", "config_version=5\n[application]\nconfig/name=\"recorded\"\nrun/main_scene=\"res://main.tscn\"\n[autoload]\nHands=\"*res://hands.gd\"\n");
    write("main.tscn", "[gd_scene load_steps=2 format=3]\n[ext_resource type=\"Script\" path=\"res://player.gd\" id=\"1\"]\n[node name=\"Main\" type=\"Node2D\"]\n"
                       "[node name=\"Player\" type=\"Node2D\" parent=\".\"]\nscript = ExtResource(\"1\")\n"
                       "[node name=\"Seen\" type=\"VisibleOnScreenNotifier2D\" parent=\".\"]\n"
                       "[node name=\"Go\" type=\"Button\" parent=\".\"]\noffset_right = 100.0\noffset_bottom = 100.0\n"
                       "[node name=\"Secret\" type=\"LineEdit\" parent=\".\"]\noffset_top = 200.0\noffset_right = 100.0\noffset_bottom = 300.0\n");
    write("player.gd", R"(extends Node2D
var walked := 0.0
var heat := 0.0
var look := 0.0
var aim := Vector2()
var clicks := 0
var shifted := 0
var wheel := 0
var luck := 0.0
var clock := 0.0
var early := 0
var echoes := 0
var twice := 0
var typed := 0
var wide := 0.0

func _ready() -> void:
	randomize()
	Input.mouse_mode = Input.MOUSE_MODE_CAPTURED
	get_node("../Go").pressed.connect(func(): clicks += 1)

func _physics_process(delta: float) -> void:
	if Input.is_physical_key_pressed(KEY_D):
		walked += 100.0 * delta
		luck = randf()
	if Input.is_physical_key_pressed(KEY_K):
		early += 1
	if get_viewport_rect().size.x > 500.0 and get_node("/root/Hands").get_meta("width") > 500:
		wide += delta
	if FileAccess.file_exists("res://clock"):
		clock = Time.get_ticks_msec()

func _process(_delta: float) -> void:
	aim = get_global_mouse_position()
	if Input.is_mouse_button_pressed(MOUSE_BUTTON_RIGHT):
		heat += 0.5
	if FileAccess.file_exists("res://crash") and is_live() and walked > 20.0:
		OS.crash("as the test wants")

func _input(event: InputEvent) -> void:
	if event is InputEventMouseMotion and (Input.mouse_mode == Input.MOUSE_MODE_CAPTURED or is_live()):
		look += event.relative.x
	if event is InputEventKey and event.pressed and event.keycode == KEY_J and event.shift_pressed:
		shifted += 1
	if event is InputEventMouseButton and event.pressed and event.button_index == MOUSE_BUTTON_WHEEL_UP:
		wheel += 1
	if event is InputEventMouseButton and event.double_click:
		twice += 1
	if event is InputEventKey and event.pressed and event.keycode != KEY_Z:  # that one is not recorded
		echoes += int(event.echo)
		typed += event.unicode

static func is_live() -> bool:
	return JSON.parse_string(FileAccess.get_file_as_string(OS.get_cmdline_user_args()[0])).live
)");
    write("hands.gd", R"(extends Node

# The size has to be right for autoloads too. K is held before the scene is there.
func _ready() -> void:
	set_meta("width", get_window().size.x)
	if preload("res://player.gd").is_live():
		key(KEY_K, KEY_K, true)

func key(physical: int, code: int, down: bool, echo := false) -> void:
	var event := InputEventKey.new()
	event.physical_keycode = physical
	event.keycode = code
	event.pressed = down
	event.shift_pressed = Input.is_key_pressed(KEY_SHIFT)
	event.echo = echo
	if down and code < 128:
		event.unicode = code if event.shift_pressed else code + 32
	Input.parse_input_event(event)

func button(index: int, down: bool, at: Vector2, twice := false) -> void:
	var event := InputEventMouseButton.new()
	event.double_click = twice
	event.button_index = index
	event.pressed = down
	event.position = at
	event.global_position = at
	Input.parse_input_event(event)

func move(way: Vector2, at: Vector2) -> void:
	var event := InputEventMouseMotion.new()
	event.relative = way
	event.position = at
	event.global_position = at
	Input.parse_input_event(event)

func _process(_delta: float) -> void:
	if get_tree().current_scene == null or not preload("res://player.gd").is_live():
		return
	set_meta("n", get_meta("n", 0) + 1)  # a variable would be one of the values
	match get_meta("n"):
		8: key(KEY_K, KEY_K, false)
		10: key(KEY_D, KEY_D, true)
		12: move(Vector2(10, 5), Vector2(300, 400))
		14: move(Vector2(-4, 0), Vector2(296, 400)); move(Vector2(-3, 0), Vector2(293, 400))
		20: key(KEY_D, KEY_D, true, true)
		31: key(KEY_D, KEY_D, false)
		32: button(MOUSE_BUTTON_LEFT, true, Vector2(50, 50))
		33: button(MOUSE_BUTTON_LEFT, false, Vector2(50, 50))
		34: button(MOUSE_BUTTON_RIGHT, true, Vector2(50, 50))
		40: key(KEY_SHIFT, KEY_SHIFT, true)
		41: key(KEY_J, KEY_J, true); key(KEY_J, KEY_J, false)
		42: key(KEY_Q, KEY_A, true); button(MOUSE_BUTTON_WHEEL_UP, true, Vector2(50, 50)); button(MOUSE_BUTTON_WHEEL_UP, false, Vector2(50, 50))
		43: key(KEY_Q, KEY_A, false); key(KEY_SHIFT, KEY_SHIFT, false)
		44: button(MOUSE_BUTTON_LEFT, true, Vector2(50, 50), true)
		45: button(MOUSE_BUTTON_LEFT, false, Vector2(50, 50))
		50: button(MOUSE_BUTTON_RIGHT, false, Vector2(50, 50))
		51: get_node("/root/Main/Secret").grab_focus()
		52: key(KEY_Z, KEY_Z, true)
		53: key(KEY_Z, KEY_Z, true, true)
		54: get_node("/root/Main/Secret").release_focus()
		55:
			var pad := InputEventJoypadButton.new()
			pad.pressed = true
			Input.parse_input_event(pad)
		56: key(KEY_Z, KEY_Z, true, true)
		57: key(KEY_Z, KEY_Z, false)
		60: key(KEY_X, KEY_X, true)
		88: button(MOUSE_BUTTON_LEFT, true, Vector2(50, 250))  # the button to quit
		90: get_tree().quit()
)");
    std::vector<std::pair<std::string, std::string>> elsewhere;
    for (const char* name : {"TMPDIR", "TEMP", "TMP"}) elsewhere.emplace_back(name, temp.string());
    const auto before = filesIn(dir);
    const auto record = [&](std::vector<std::string> options) {
        std::vector<std::string> command = {tool, "record", "--no-window", "--godot", godot, "--jobs", "2"};
        command.insert(command.end(), options.begin(), options.end());
        command.push_back(dir.string());
        output.clear();
        const auto r = rsfr::runProcess(command, temp.parent_path(), elsewhere, 400, [&](std::string_view l) { output += std::string(l) + "\n"; });
        CHECK(filesIn(temp).empty());
        return r.exitCode;
    };
    CHECK(record({}) == 1);
    CHECK(filesIn(dir) == before);
    CHECK(has("rates = 60 240\nseconds = 84/60\nwindow = ") || has("rates = 60 240\nseconds = 83/60\nwindow = "));
    CHECK(has("\n10/60 = press key D\n12/60 = mouse 10 5 at 300 400\n14/60 = mouse -7 0 at 293 400\n20/60 = repeat key D\n31/60 = release key D\n32/60 = mouse 0 0 at 50 50\n32/60 = press button left\n"));
    CHECK(has("\n41/60 = press key J\n41/60 = release key J\n42/60 = press key Q as A\n42/60 = press button wheel_up\n42/60 = release button wheel_up\n"));
    CHECK(has("\n0 = press key K\n8/60 = release key K\n") && has("\n44/60 = press button left twice\n45/60 = release button left\n"));
    CHECK(output.find("key Z") == std::string::npos && output.find("88/60") == std::string::npos);
    CHECK(has("Not recorded: a game controller\n") && has("Not recorded: keys that went into a text field\n"));
    CHECK(has("Played again at 60 FPS, all ") && output.find("SO THIS IS NOT") == std::string::npos);
    CHECK(has("\nres://player.gd, line 33\n") && has("DIFFERENT    player_heat\n"));
    for (const char* name : {"walked", "look", "aim", "clicks", "shifted", "wheel", "luck", "early", "echoes", "twice", "typed"}) CHECK(has("\nplayer_" + std::string(name) + " = Player:" + name + "\n"));
    if (failures) std::puts(output.c_str());

    // What it prints is a scenario that finds the same thing without a window.
    const std::string printed = output.substr(output.find("[run]\n"), output.find("\n\nRecorded ") - output.find("[run]\n")) + "\n";
    run({godot, "--headless", "--path", dir.string(), "--import"}, dir);
    write("again.rsfr", printed);
    CHECK(run({tool, "again.rsfr"}, dir) == 1 && has("DIFFERENT    player_heat\n") && has("SAME         player_look"));
    for (const char* name : {"walked", "clicks", "shifted", "wheel", "early", "echoes", "twice", "typed"}) CHECK(has("SAME         player_" + std::string(name)));
    if (failures) std::puts((printed + output).c_str());

    // Without a window Godot would take one of 64 by 64 pixels.
    write("size.rsfr", "[run]\nengine = godot\ngodot = " + godot + "\nseconds = 1\nrates = 60 240\n[watch]\nwide = Player:wide\n");
    CHECK(run({tool, "size.rsfr"}, dir) == 0 && has("SAME         wide"));

    // What came before a crash is kept.
    write("crash", "");
    CHECK(record({}) == 0);
    CHECK(has("The game ended too soon: ") && has("\n10/60 = press key D\n"));
    if (failures) std::puts(output.c_str());
    fs::remove(dir / "crash");

    // A game that goes by the real clock comes out another way, and that has to be said.
    write("clock", "");
    const fs::path saved = dir / "mine.rsfr";
    CHECK(record({"--save", saved.string(), "--json", (dir / "mine.json").string()}) == 1);
    CHECK(has("SO THIS IS NOT QUITE WHAT YOU PLAYED") && has("uses a VisibleOnScreenNotifier") && has("        Player:clock at ") && has("The scenario is in "));
    CHECK(fs::file_size(saved) > 500 && fs::file_size(dir / "mine.json") > 500);
    if (failures) std::puts(output.c_str());
    write("mine.rsfr", "mine\n");
    CHECK(record({"--save", saved.string()}) == 2 && has("--save replaces no file") && fs::file_size(saved) == 5);
    CHECK(record({"--save", (dir / "one").string(), "--json", (dir / "." / "one").string()}) == 2 && has("need two files"));
    CHECK(record({"--scene", "res://nowhere.tscn"}) == 2 && has("the recording can't be used: can't load the scene"));
    for (const auto& folder : {dir, temp}) fs::remove_all(folder);
}

int main(int argc, char** argv) {
    // CI gives this project to the action, with the values that are right.
    if (argc == 3 && std::string(argv[1]) == "--project") {
        const fs::path dir = argv[2];
        writeProject(dir);
        std::string text = kScenario;
        for (const std::string line : {"turned = Player:turned\n", "look_wrong = Player:look_wrong\n",
                                       "clock = Player:clock\n"})
            text.erase(text.find(line), line.size());
        std::ofstream(dir / "right.rsfr") << text;
        return 0;
    }
    const char* godot = std::getenv("GODOT");
    if (argc < 2 || !godot) {
        std::puts("skipped: set GODOT to a Godot 4 binary");
        return 77;
    }
    const std::string tool = fs::absolute(argv[1]).string();
    if (argc == 3 && std::string(argv[2]) == "whole") {
        wholeProject(tool, godot);
        if (failures == 0) std::puts("ok");
        return failures == 0 ? 0 : 1;
    }
    if (argc == 3 && std::string(argv[2]) == "recorded") {
        recordedProject(tool, godot);
        if (failures == 0) std::puts("ok");
        return failures == 0 ? 0 : 1;
    }
    const fs::path dir = fs::temp_directory_path() / "rsframerate godot t\u00eb\u015ft";
    writeProject(dir);
    auto scenario = [&](std::string text) {
        text.insert(text.find('\n') + 1, "godot = " + std::string(godot) + "\n");
        // The search costs many runs, so only the tests for it have it.
        if (text.find("find_script") == std::string::npos) text.insert(text.find('\n') + 1, "find_script = no\n");
        // Two at a time, or it takes too long on GitHub's Macs. Not where the real clock is a part of the game.
        if (text.find("jobs") == std::string::npos && text.find("clock") == std::string::npos) text.insert(text.find('\n') + 1, "jobs = 2\n");
        std::ofstream(dir / "test.rsfr") << text;
        return run({tool, "test.rsfr"}, dir);
    };

    CHECK(scenario(kScenario) == 2 && has("never imported"));
    CHECK(has("t\u00eb\u015ft\" --import"));  // there are spaces in it
    run({godot, "--headless", "--path", dir.string(), "--import"}, dir);

    CHECK(scenario(kScenario) == 1);
    CHECK(has("DIFFERENT    turned\n"));
    CHECK(has("SAME         turned_right"));
    CHECK(has("SAME         look\n"));
    CHECK(has("DIFFERENT    look_wrong"));
    CHECK(has("NOT CHECKED  clock: two runs at 30 FPS already disagree"));
    CHECK(has("NEVER MOVED  dice"));   // the seed is fixed
    CHECK(has("NEVER MOVED  luck"));   // for autoloads too
    CHECK(output.find("randomize()") == std::string::npos && output.find("new seed in every run.") == std::string::npos);
    CHECK(has("NEVER MOVED  saves"));  // user:// starts empty
    CHECK(has("SAME         player.x"));
    CHECK(has("SAME         walked.x") && has("SAME         walked.y"));
    CHECK(has("SAME         since_home"));  // current_scene is set in _ready
    CHECK(has("SAME         tween"));
    if (failures) std::puts(output.c_str());

    // The lines a scan prints can go straight into the scenario.
    std::string text = kScenario;
    const auto watch = text.find("[watch]"), input = text.find("[input]");
    const std::string head = text.substr(0, watch), keys = text.substr(input);
    scenario(head + keys);
    CHECK(run({tool, "scan", "test.rsfr"}, dir) == 0);
    const std::string found = output;
    CHECK(has("\nplayer_turned = Player:turned\n") && has("player = Player:position"));
    CHECK(has("second_player_turned = Second Player:turned"));
    CHECK(has("player_rotation = 1% radians"));
    CHECK(has("left out") && found.find(":clock") == std::string::npos);
    CHECK(found.find(":dice") == std::string::npos);  // never moves
    CHECK(found.find("Player:turned\n") < found.find("same at every rate"));
    CHECK(found.find("Player:turned_right") > found.find("same at every rate"));
    if (failures) std::puts(found.c_str());
    CHECK(scenario(head + found + keys) == 1);
    CHECK(has("DIFFERENT    player_turned\n") && has("SAME         second_player_turned_right"));
    CHECK(has(" 0 not checked"));

#ifdef __linux__  // Windows can't start a shell script, and GitHub's Macs are slow
    // A scan does not name scripts, so it must not play the runs for that.
    std::ofstream(dir / "count.sh") << "#!/bin/sh\necho x >> count.txt\nexec \"" + std::string(godot) + "\" \"$@\"\n";
    fs::permissions(dir / "count.sh", fs::perms::owner_all);
    std::vector<int> played;
    for (const std::string find : {"yes", "no"}) {
        fs::remove(dir / "count.txt");
        std::ofstream(dir / "test.rsfr") << "[run]\nengine = godot\ngodot = ./count.sh\nseconds = 1\nrates = 60 240\nfind_script = " + find +
                                                "\n[input]\n1/2 = press turn\n";
        CHECK(run({tool, "scan", "test.rsfr"}, dir) == 0 && has("Player:turned\n"));
        std::ifstream in(dir / "count.txt");
        played.push_back(0);
        for (std::string line; std::getline(in, line);) ++played.back();
    }
    CHECK(played[0] > 0 && played[0] == played[1]);
#endif

    const std::string start = "[run]\nengine = godot\nseconds = 1\n[watch]\n";
    CHECK(scenario(start + "a = Player:turnt\n") == 2 && has("'Player:turnt' is not a number"));
    CHECK(scenario(start + "a = Player:label\n") == 2 && has("is not a number, bool or vector"));
    CHECK(scenario(start + "a = Enemy:health\n") == 2 && has("no node at 'Enemy:health'"));
    CHECK(scenario(start + "a = Player:turned\n[input]\n0 = press jump\n") == 2 &&
          has("no input action 'jump'"));

    const std::string scene = "[run]\nengine = godot\nseconds = 2\njobs = 3\nscene = res://";
    const std::string two = "[run]\nengine = godot\nseconds = 2\njobs = 3\nrates = 60 240\nscene = res://";  // half the runs
    CHECK(scenario(scene + "slow.tscn\n[watch]\ntime = .:time\n") == 0 && has("SAME         time"));

    // Other numbers in another order are not a frame rate bug. Next to them one is.
    CHECK(scenario(scene + "dice.tscn\n[watch]\nfirst = .:first\nsecond = .:second\nsteps = .:steps\n") == 1);
    CHECK(has("SAME         first (random numbers dealt again)"));
    CHECK(has("SAME         second (random numbers dealt again)"));
    CHECK(has("DIFFERENT    steps"));

    scenario(two + "dice.tscn\n");
    CHECK(run({tool, "scan", "test.rsfr"}, dir) == 0 && has("steps = .:steps"));
    CHECK(has("first = .:first"));
    scenario(two + "shake.tscn\n");
    CHECK(run({tool, "scan", "test.rsfr"}, dir) == 0 && has("walked = .:walked"));
    CHECK(output.find(".:shake") == std::string::npos && has("depend on random numbers"));

    // Nodes that are not there in the first frame.
    scenario(scene + "spawner.tscn\n");
    CHECK(run({tool, "scan", "test.rsfr"}, dir) == 0);
    CHECK(has("\nboss_spun = Boss:spun\n") && has("\nboss = Boss:position\n") && has("\nwave = Wave:position\n"));
    CHECK(has("Boss/Mover:position\n") && has("Mover:position\n") && output.find('@') == std::string::npos);
    const std::string late = output;
    CHECK(scenario(scene + "spawner.tscn\n" + late) == 1);
    CHECK(has("DIFFERENT    boss_spun") && has("SAME         boss.x") && has("SAME         wave.x"));
    if (failures) std::puts((late + output).c_str());

    // Random numbers that are drawn in every drawn frame shift the others.
    CHECK(scenario(two + "shake.tscn\n[watch]\nboss = .:boss\nshake = .:shake\nwalked = .:walked\n") == 2);
    CHECK(has("SAME         boss (random numbers dealt again)") && has("SAME         walked\n"));
    CHECK(has("NOT CHECKED  shake: it depends on random numbers") && has("some are drawn in every drawn frame"));
    CHECK(output.find("getter") == std::string::npos);
    scenario(two + "getter.tscn\n[watch]\nboss = .:boss\ndamage = .:damage\n");
    CHECK(has("SAME         boss (random numbers dealt again)") && has("Reading damage takes random numbers"));
    CHECK(output.find("camera shake") == std::string::npos && output.find("Reading boss") == std::string::npos);
    scenario(two + "waves.tscn\n[watch]\ngoal = .:goal\nwave = .:wave\n[allow]\nwave = 1% 6 frames\n");
    CHECK(has("SAME         goal (random numbers dealt again)") && has("SAME         wave (random numbers dealt again)"));
    CHECK(scenario(two + "chance.tscn\n[watch]\nenemies = .:enemies\n") != 0);
    CHECK(output.find("dealt again") == std::string::npos);

    // A decision in a drawn frame gets the same number at every rate, a chance in each one does not.
    scenario(two + "bots.tscn\n[watch]\na = A:way\nc = C:way\ngold = B:gold\naim = B:aim\nunlucky = A:unlucky\n");
    CHECK(has("SAME         a.x (random numbers dealt again)") && has("SAME         a.y (random numbers dealt again)"));
    CHECK(has("SAME         c.x (random numbers dealt again)") && has("SAME         gold (random numbers dealt again)"));
    CHECK(output.find("SAME         unlucky") == std::string::npos);
    // The same function draws in every drawn frame too. Older versions don't tell who called it.
    const bool aims = has("SAME         aim.x (random numbers dealt again)");
    run({godot, "--version"}, dir);
    CHECK(aims == !(output.starts_with("4.3") || output.starts_with("4.4")));
    // What is left with one number for each place is not about the numbers.
    CHECK(scenario(two + "glide.tscn\n[watch]\nfigure = .:figure\nfair = .:fair\nlucky = .:lucky\nunlucky = .:unlucky\nshake = .:shake\n") == 1);
    CHECK(has("DIFFERENT    figure (random numbers held still)") && has("DIFFERENT    unlucky\n") && has("2 different"));
    CHECK(has("NOT CHECKED  lucky: ") && has("8 runs with other random numbers"));
    if (failures) std::puts(output.c_str());
    // The number of nodes in a node can be watched, unless a script has a variable of that name.
    CHECK(scenario(two + "crowd.tscn\n[watch]\ncrowd = Crowd:child_count\nmain = .:child_count\nown = Own:child_count\n") == 1);
    CHECK(has("DIFFERENT    crowd\n") && has("So the rate matters whatever the numbers are"));
    CHECK(has("NEVER MOVED  main") && has("NEVER MOVED  own"));
    if (failures) std::puts(output.c_str());
    scenario("[run]\nengine = godot\nseconds = 2\njobs = 3\nrates = 60 240\nscene = res://crowd.tscn\n");
    CHECK(run({tool, "scan", "test.rsfr"}, dir) == 0 && has("\ncrowd_child_count = Crowd:child_count\n"));
    if (failures) std::puts(output.c_str());
    // In a deal all drawn frames in a stretch of time get the same numbers, and so the chance comes at the same moment.
    CHECK(scenario(two + "once.tscn\n[watch]\nawake = .:awake\ngoal = .:goal\n") == 2);
    CHECK(has("NOT CHECKED  awake: ") && has("SAME         goal"));
    if (failures) std::puts(output.c_str());
    // A smaller chance comes much later at a slow rate, and the runs with other seeds show that.
    CHECK(scenario("[run]\nengine = godot\nseconds = 2\njobs = 3\nrates = 30 240\nscene = res://rare.tscn\n[watch]\nawake = .:awake\ngoal = .:goal\n") == 1);
    CHECK(has("DIFFERENT    awake\n") && has("other random numbers it first changed after ") && has("SAME         goal"));
    if (failures) std::puts(output.c_str());
    // Two deals agree by luck, and more of them don't.
    CHECK(scenario(two + "slip.tscn\n[watch]\nslip = .:slip\nwalk = .:walk\n") == 2);
    CHECK(has("NOT CHECKED  slip: it depends on random numbers, and with some of them on the frame rate too"));
    CHECK(has("SAME         walk (random numbers dealt again)"));
    // With this seed eight independent deals all missed it. Six of them share the range now.
    CHECK(scenario(two + "sixth.tscn\nseed = 2\n[watch]\nslip = .:slip\n") == 2);
    // Two rare numbers in a row. Six deals with numbers that don't depend on each other missed that with this seed.
    CHECK(scenario(two + "pair.tscn\nseed = 3\n[watch]\nway = .:way\n") == 2);
    if (failures) std::puts(output.c_str());
    // It only hangs in one of the runs that would show whether the rate matters. So nobody knows.
    CHECK(scenario(two + "trap.tscn\nseed = 6\ntimeout = 20\n[watch]\nlucky = .:lucky\n") == 2);
    CHECK(has("NOT CHECKED  lucky: with other random numbers a run did not end within 20 s"));
    if (failures) std::puts(output.c_str());
    CHECK(scenario(two + "loose.tscn\n[watch]\nfigure = .:figure\n") == 2 && has("NOT CHECKED  figure: it depends on random numbers"));
    if (failures) std::puts(output.c_str());
    CHECK(scenario(two + "shaker.tscn\n[watch]\nway = .:way\nkind = .:kind\n") == 0);
    CHECK(has("SAME         kind (seeds fixed, random numbers dealt again)"));
    CHECK(has("SAME         way (seeds fixed, random numbers dealt again)"));
    if (failures) std::puts(output.c_str());

    // The temporary folder has another name each time, and that must not change the numbers.
    scenario(two + "meter.tscn\n[watch]\nluck = .:luck\nfigure = .:figure\n");
    CHECK(has("DIFFERENT    figure (random numbers held still)"));
    const std::string meter = output;
    run({tool, "test.rsfr"}, dir);
    CHECK(output == meter);

    // What the game wrote until it hung is cut in the middle of a line, but that is not the reason.
    CHECK(scenario("[run]\nengine = godot\nseconds = 1\ntimeout = 5\nrates = 240 60\nreference = 240\nscene = res://stuck.tscn\n"
                   "[watch]\na = .:long_way\nb = .:long_way\nc = .:long_way\n") == 2);
    CHECK(has("60 FPS: still running after 5 s") && has("240 FPS: not played"));
    // When the game crashes after the scenario was over, that changes nothing.
    CHECK(scenario("[run]\nengine = godot\nseconds = 1\nscene = res://thread.tscn\n[watch]\nplayer = .:position\nturn = .:rotation\n") == 2);
    CHECK(has("SAME         player.x") && has("NOT CHECKED  player.y: not a finite number at 30 FPS from ") && has("NOT CHECKED  turn: not a finite number"));
    if (failures) std::puts(output.c_str());

    // A node gets another name, and a new one has the old name then.
    CHECK(scenario("[run]\nengine = godot\nseconds = 1\nrates = 60 240\nscene = res://renamed.tscn\n") == 2);
    CHECK(run({tool, "scan", "test.rsfr"}, dir) == 0 && has("\nwasp = Wasp:position\n"));
    // Two watched values with one name. The first one is right, and the second one hid it.
    CHECK(scenario("[run]\nengine = godot\nseconds = 1\nrates = 60 240\nscene = res://renamed.tscn\n[watch]\nwasp = Wasp:position\nwasp.x = .:n\n") == 2);
    CHECK(has("NOT CHECKED  60 FPS: 'wasp.x' is there twice"));

    // Why two runs disagree.
    const std::string enemy = "[watch]\nenemy = .:position\n";
    const std::string few = "[run]\nengine = godot\nseconds = 1\njobs = 3\nrates = 30 60 240\nscene = res://";
    CHECK(scenario(few + "randomize.tscn\n" + enemy) == 0);
    CHECK(has("SAME         enemy.x (seeds fixed)") && has("randomize()"));
    CHECK(scenario(few + "hive.tscn\n[watch]\nflown = .:flown\n") == 0 && has("SAME         flown (seeds fixed)"));
    CHECK(scenario(few + "generator.tscn\n" + enemy) == 0);
    CHECK(has("SAME         enemy.x (seeds fixed)") && has(".:rng starts from a new seed in every run"));
    CHECK(output.find("local.gd") == std::string::npos);
    CHECK(scenario(few + "local.tscn\n" + enemy) == 0);
    CHECK(has("SAME         enemy.x (seeds fixed)") && has("res://enemies/local.gd:6\n"));
    CHECK(output.find("seeded.gd") == std::string::npos);
    CHECK(output.find("clock.gd:14") == std::string::npos);
    CHECK(scenario(few + "unlucky.tscn\n" + enemy + "spun = .:spun\nwaited = .:waited\n") == 1);
    CHECK(has("SAME         enemy.x (seeds fixed)") && has("DIFFERENT    spun (seeds fixed)") && has("NOT CHECKED  waited: two runs at "));
    CHECK(scenario(few + "clock.tscn\n[watch]\nenemy = .:position\n") == 2);
    CHECK(has("The game takes a seed from the clock:\n    res://clock.gd:6\n    res://clock.gd:9\n"));
    CHECK(output.find("randomize()") == std::string::npos);
    CHECK(scenario(scene + "hit_clock.tscn\n[watch]\nplayer = .:position\n") == 2);
    CHECK(has("NOT CHECKED  player.x") && has("the game may look at the real clock to end it") && output.find("may be the reason") == std::string::npos);
    scenario(scene + "hit_clock.tscn\n");
    CHECK(run({tool, "scan", "test.rsfr"}, dir) == 0 && has("# So the game may look at the real clock to end it"));
    scenario(few + "generator.tscn\n");
    CHECK(run({tool, "scan", "test.rsfr"}, dir) == 0 && has("# .:rng starts from a new seed"));
    CHECK(has("same at every rate.\nposition = .:position\n"));

    // A restart waits for the end of the drawn frame. That alone is not a finding.
    const std::string walk = "[input]\n1/2 = press walk\n3/2 = release walk\n";
    CHECK(scenario(scene + "restart.tscn\n[watch]\nplayer = .:position\nspeed = .:speed\n" + walk) == 0);
    CHECK(has("SAME         speed"));  // 0 before the first step, and only fast rates draw a frame there
    CHECK(has("SAME         player.x") && has("At 30 FPS the scene changed at 0.833333 s, at 60 FPS at 0.816667 s"));
    CHECK(scenario(scene + "restart_fast.tscn\n[watch]\nplayer = .:position\n[input]\n1/2 = press walk\n4/3 = release walk\n") == 0);
    CHECK(has("SAME         player.x (scene change moved)") && has("At 240 FPS the scene changed at"));
    CHECK(scenario(scene + "restart_bugs.tscn\n[watch]\nplayer = .:position\nlook = .:look\ndash = .:dash\n"
                           "spin = .:spin\n" + walk + "1/2 = mouse 600 0 over 1\n") == 1);
    CHECK(has("SAME         player.x") && has("SAME         look") && has("DIFFERENT    dash") && has("DIFFERENT    spin"));
    CHECK(scenario(scene + "restart_frames.tscn\n[watch]\nplayer = .:position\n" + walk) == 1);
    CHECK(has("DIFFERENT    player.x"));

    // The same for slow motion. What else depends on the frame rate stays a finding.
    const std::string figure = "\n[watch]\nplayer = .:position\nspin = .:spin\n";
    for (const std::string name : {"hit", "hit_stop"}) {
        CHECK(scenario(scene + name + ".tscn" + figure) == 1);
        CHECK(has("SAME         player.x (time scale change moved)") && has("DIFFERENT    spin"));
        CHECK(has("At 240 FPS the time scale changed at 0.666667 s, at 60 FPS at 0.683333 s"));
    }
    for (const std::string name : {"hit_frames", "hit_frame", "hit_rate"})
        CHECK(scenario(scene + name + ".tscn" + figure) == 1 && has("DIFFERENT    player.x"));

    CHECK(scenario(scene + "shot.tscn\n[watch]\nshot = .:position\nsteps = .:steps\n") == 1);
    CHECK(has("SAME         shot.x") && has("DIFFERENT    steps"));

    // A node that some runs don't have must not take the other values with it.
    CHECK(scenario(scene + "sometimes.tscn\n[watch]\nplayer = .:position\nenemy = Enemy:position\n") == 2);
    CHECK(has("SAME         player.x") && has("NOT CHECKED  enemy.x: never reported at 60 FPS"));

    // Without such a proof one event on another frame stays a finding.
    CHECK(scenario(scene + "attack.tscn\n[watch]\nhealth = .:health\n") == 1);
    CHECK(has("DIFFERENT    health") && has("From about 0.6 s on it is 10 lower at 30 FPS"));
    CHECK(scenario("[run]\nengine = godot\nseconds = 1\ntimeout = 5\njobs = 4\nscene = res://splash.tscn\n"
                   "[watch]\nplayer = .:position\n") == 2);
    CHECK(has("30 FPS: the scene left before its first frame"));
    if (failures) std::puts(output.c_str());

    // Which script is it? The answer is a set that takes the difference away, and only when the others don't.
    // GitHub's Macs take three times as long for a run, so there it is only a part.
#ifdef __APPLE__
    const bool everything = false;
#else
    const bool everything = true;
#endif
    CHECK(scenario("[run]\nengine = godot\nfind_script = yes\nseconds = 1\nrates = 60 240\nscene = res://cause/main.tscn\n"
                   "[watch]\nb = B:position\nenergy = E:energy\nwaits = G:m\ninner = I:x\n" +
                   std::string(everything ? "speed = A:speed\nc = C:n\ncalled = J:called\nodd = K:odd\nown = E:own\npush = F:push\n"
                                            "frames = G:n\nsum = H:sum\ntimer = H:t\n" : "")) == 1);
    const auto part = [&](const std::string& name) {
        const auto at = output.find("DIFFERENT    " + name + "\n");
        if (at == std::string::npos) return std::string();
        auto end = output.find("\nDIFFERENT ", at);
        end = std::min({end, output.find("\nSAME ", at), output.find("\nNOT ", at), output.find("\nNEVER ", at)});
        return output.substr(at, end - at);
    };
    const auto names = [&](const std::string& name, const std::string& scripts) {
        const std::string shown = part(name);
        const bool right = shown.find(scripts) != std::string::npos;
        if (!right) std::puts(shown.c_str());
        return right;
    };
    const std::string one = "Look at this script:\n      res://cause/", all = "    When only ";
    CHECK(names("b.x", one + "a.gd, line 3\n" + all) && names("waits", one + "g.gd, line 12\n" + all));
    CHECK(names("inner", one + "main.tscn::GDScript_1, line 3\n" + all));
    CHECK(names("energy", one + "base.gd, line 3\n" + all));  // and not e.gd, which calls it with super()
    if (everything) {
        CHECK(names("speed", one + "a.gd, line 3\n" + all) && names("frames", one + "g.gd, line 8\n" + all));
        CHECK(names("c", one + "c.gd, line 3\n" + all) && names("push", one + "f.gd, line 4\n" + all));
        CHECK(names("odd", one + "it's 100%s $1.gd, line 3\n" + all));
        CHECK(names("called", "one of them may call the other:\n      res://cause/i.gd, line 3\n      res://cause/j.gd, line 4\n"));
        CHECK(names("sum", "it takes all of them:\n      res://cause/c.gd, line 3\n      res://cause/g.gd, line 8\n" + all));
        CHECK(names("timer", "No script is named, because it stays"));
        CHECK(has("SAME         own"));
    }
    if (failures) std::puts(output.c_str());

    // Nothing stays behind: not in the project with its .godot, not in the home folder and not in the temporary one.
    const fs::path home = fs::temp_directory_path() / "rsframerate home", temp = fs::temp_directory_path() / "rsframerate temp";
    for (const auto& folder : {home, temp}) {
        fs::remove_all(folder);
        fs::create_directories(folder);
    }
    std::vector<std::pair<std::string, std::string>> elsewhere;
    for (const char* name : {"HOME", "USERPROFILE", "APPDATA", "LOCALAPPDATA", "XDG_CONFIG_HOME", "XDG_DATA_HOME", "XDG_CACHE_HOME"}) elsewhere.emplace_back(name, home.string());
    for (const char* name : {"TMPDIR", "TEMP", "TMP"}) elsewhere.emplace_back(name, temp.string());
    std::ofstream(dir / "test.rsfr") << "[run]\nengine = godot\ngodot = " + std::string(godot) + "\nseconds = 0.5\nrates = 60 240\nscene = res://cause/main.tscn\n"
                                        "[watch]\nspeed = A:speed\n";
    const auto before = filesIn(dir);
    for (const std::vector<std::string>& command : {std::vector<std::string>{tool, "test.rsfr"}, {tool, "scan", "test.rsfr"}}) {
        std::string printed;
        rsfr::runProcess(command, dir, elsewhere, 240, [&](std::string_view l) { printed += std::string(l) + "\n"; });
        CHECK(printed.find("speed") != std::string::npos);
    }
    CHECK(filesIn(dir) == before && filesIn(home).empty() && filesIn(temp).empty());
    for (const auto& [name, content] : filesIn(home)) std::puts(("left in the home folder: " + name).c_str());
    for (const auto& [name, content] : filesIn(temp)) std::puts(("left in the temporary folder: " + name).c_str());
    for (const auto& [name, content] : filesIn(dir))
        if (!before.contains(name) || before.at(name) != content) std::puts(("changed in the project: " + name).c_str());
    fs::remove_all(home);
    fs::remove_all(temp);

#ifndef __APPLE__  // harmless.py does that there
    // Links back into the project may not lead the search for scripts around in circles.
    std::error_code noLinks;  // Windows does not let everybody make them
    for (const char* name : {"circle", "circle2"}) fs::create_directory_symlink(dir, dir / name, noLinks);
    if (!noLinks) {
        CHECK(scenario("[run]\nengine = godot\nfind_script = yes\nseconds = 1\ntimeout = 30\nrates = 60 240\n[watch]\nturned = Player:turned\n"
                       "[input]\n1/2 = press turn\n") == 1);
        CHECK(has("Look at this script:\n      res://player.gd, line"));
        for (const char* name : {"circle", "circle2"}) fs::remove(dir / name);
    }
#endif

    // Seeds are fixed in autoloads too, and a method of the game with the same name is left alone.
    std::ofstream(dir / "early.gd") << kFate;
    std::ofstream(dir / "asks.gd") << kAsks;
    std::ofstream(dir / "asks.tscn") << oneNode("asks.gd");
    CHECK(scenario(few + "asks.tscn\n" + enemy) == 0 && has("SAME         enemy.x (seeds fixed)"));
    if (failures) std::puts(output.c_str());

    fs::remove_all(dir);
    if (failures == 0) std::puts("ok");
    return failures == 0 ? 0 : 1;
}
