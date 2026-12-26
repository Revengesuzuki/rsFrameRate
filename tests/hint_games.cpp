// SPDX-License-Identifier: GPL-3.0-or-later
//
// Small games, each with known frame rate mistakes put in one at a time. Checks
// whether the hint in the report describes the mistake. Started by hand, not by ctest:
//
//     GODOT=/path/to/godot hint_games path/to/rsframerate [first game] [last game] [clean]
//
// With "clean" only the games without a mistake are played.
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "child_process.h"

namespace fs = std::filesystem;

namespace {

// Names from the JSON report. A mistake can have two right hints, and "" is no hint.
const std::string kWithRate = "with rate", kAgainst = "against rate", kShrinks = "shrinks with frame time",
                  kWaits = "waits for frames", kLate = "one late event", kOnce = "one-time change", kOnceDelta = "one-time change with delta",
                  kWithin = "within a frame", kSeveral = "several events";

struct Mistake {
    std::string name, from, to, watch;
    std::vector<std::string> right;
    std::string allow = "";
    std::string drawn = "";  // what goes into _process
};

struct Game {
    std::string name, input, script, watch;
    std::vector<Mistake> mistakes;
};

const std::vector<Game> kGames = {
    {"platformer", "1/2 = press right\n1 = press jump\n7/6 = release jump\n5/2 = release right\n", R"(extends Node2D
var x := 0.0
var y := 0.0
var vx := 0.0
var vy := 0.0
var stamina := 100.0
var camera := 0.0
var coins := 0
var stunned := false

func _physics_process(delta: float) -> void:
	var side := Input.get_axis("left", "right")
	if stunned: side = 0.0
	vx = move_toward(vx, side * 200.0, 1200.0 * delta)
	move(delta)
	stamina -= absf(vx) * delta * 0.1
	camera = lerpf(camera, x, 0.1)
	collect()

func move(delta: float) -> void:
	vy += 900.0 * delta
	if Input.is_action_just_pressed("jump"): jump()
	x += vx * delta
	y += vy * delta
	if y >= 0.0:
		y = 0.0
		vy = 0.0

func jump() -> void:
	vy = -400.0

func collect() -> void:
	if coins == 0 and absf(x - 121.0) < 2.0: coins = 1

func _process(delta: float) -> void:
	pass
)", "x y stamina camera coins",
     {{"wind per drawn frame", "\tpass\n", "\tx += 0.4\n", "x", {kWithRate}},
      {"wind with delta twice", "\tpass\n", "\tx += 2000.0 * delta * delta\n", "x", {kAgainst}},
      {"stamina with the frame's delta", "stamina -= absf(vx) * delta", "stamina -= absf(vx) * get_process_delta_time()",
       "stamina", {kAgainst}},
      {"dash times delta", "\tvy = -400.0\n", "\tvy = -400.0\n\tx += 3000.0 * get_process_delta_time()\n", "x", {kOnceDelta}},
      {"jump in drawn frames", "\tmove(delta)\n\tstamina", "\tstamina", "y", {kShrinks, ""}},
      {"camera per drawn frame", "\tcamera = lerpf(camera, x, 0.1)\n", "", "camera", {kWithRate, ""}},
      {"coin only seen in drawn frames", "\tcollect()\n", "", "coins", {kOnce}},
      {"stun that ends with a timer", "\tvy = -400.0\n",
       "\tvy = -400.0\n\tstunned = true\n\tvx = 0.0\n\tawait get_tree().create_timer(0.24).timeout\n\tstunned = false\n", "x",
       {kLate, kWithin}, "x = 1 0 frames\n"}}},

    {"shooter", "1/2 = press fire\n5/2 = release fire\n1/2 = mouse 300 0 over 2\n", R"(extends Node2D
var shots := 0
var cooldown := 0.0
var heat := 0.0
var aim := 0.0
var kick := 0.0
var bullet := -1.0
var health := 100

func _input(event: InputEvent) -> void:
	if event is InputEventMouseMotion: aim += event.relative.x * 0.2

func _physics_process(delta: float) -> void:
	fire(delta)
	if Input.is_action_pressed("fire"): heat += 30.0 * delta
	if bullet >= 0.0: bullet += 900.0 * delta
	hit()

func fire(delta: float) -> void:
	cooldown -= delta
	if cooldown <= 0.0 and Input.is_action_pressed("fire"):
		cooldown = 0.1
		shots += 1
		kick += 2.0
		if bullet < 0.0: bullet = 0.0

func hit() -> void:
	if absf(bullet - 495.0) < 9.0: health = 60

func _process(delta: float) -> void:
	pass
)", "shots heat aim kick bullet health",
     {{"cooldown in drawn frames", "\tfire(delta)\n\tif Input", "\tif Input", "shots", {kWaits, kShrinks}},
      {"heat per drawn frame", "heat += 30.0 * delta", "pass", "heat", {kWithRate}},
      {"kick times delta", "\t\tkick += 2.0\n", "\t\tkick += 120.0 * get_process_delta_time()\n", "kick", {kAgainst, kOnceDelta}},
      {"mouse times delta", "event.relative.x * 0.2", "event.relative.x * 12.0 * get_process_delta_time()", "aim", {kAgainst}},
      {"bullet with the frame's delta", "bullet += 900.0 * delta", "bullet += 900.0 * get_process_delta_time()", "bullet", {kAgainst}},
      {"hit only seen in drawn frames", "\thit()\n", "", "health", {kOnce}}}},

    {"racer", "1/2 = press right\n1 = press jump\n7/6 = release jump\n3/2 = press left\n2 = release left\n", R"(extends Node2D
var speed := 0.0
var way := 0.0
var fuel := 50.0
var heading := 0.0
var gear := 1

func _physics_process(delta: float) -> void:
	drive(delta)
	fuel -= 3.0 * delta
	if Input.is_action_pressed("left"): heading += 1.5 * delta
	if Input.is_action_just_pressed("jump"): boost()

func drive(delta: float) -> void:
	if Input.is_action_pressed("right"): speed += (300.0 * gear - 2.0 * speed) * delta
	way += speed * delta

func boost() -> void:
	way += 60.0

func _process(delta: float) -> void:
	pass
)", "speed way fuel heading",
     {{"fuel per drawn frame", "\tpass\n", "\tfuel -= 0.05\n", "fuel", {kWithRate}},
      {"steering with the frame's delta", "heading += 1.5 * delta", "heading += 1.5 * get_process_delta_time()", "heading", {kAgainst}},
      {"engine in drawn frames", "\tdrive(delta)\n\tfuel", "\tfuel", "way", {kShrinks, ""}, "way = 0.2% 0 frames\n"},
      {"brake per drawn frame", "\tpass\n", "\tspeed *= 0.99\n", "speed", {kWithRate, ""}},
      {"boost times delta", "way += 60.0", "way += 3600.0 * get_process_delta_time()", "way", {kOnceDelta}},
      {"gear after a timer", "way += 60.0", "await get_tree().create_timer(0.21).timeout\n\tway += 60.0", "way", {kLate, kWithin, ""}, "way = 1% 0 frames\n"}}},

    {"farm", "1/2 = press fire\n2/3 = release fire\n", R"(extends Node2D
var hunger := 0.0
var gold := 0
var plant := 1.0
var lift := 0.0
var going := false
var wait := 0.0

func _physics_process(delta: float) -> void:
	hunger += 1.2 * delta
	plant += 0.5 * plant * delta
	wait += delta
	if wait >= 0.0999:
		wait -= 0.1
		gold += 1
	if Input.is_action_just_pressed("fire"): start()
	if going: lift += 100.0 * delta

func start() -> void:
	going = true

func _process(delta: float) -> void:
	pass
)", "hunger gold plant lift",
     {{"hunger per drawn frame", "\tpass\n", "\thunger += 0.02\n", "hunger", {kWithRate}},
      {"plant with delta twice", "\tpass\n", "\tplant += 30.0 * delta * delta\n", "plant", {kAgainst, kShrinks}},
      {"gold after timers in a row", "\tif Input.is", "\tgold = paid\n\tif Input.is", "gold", {kWaits, kShrinks}},
      {"gold every ten drawn frames", "\tpass\n", "\tif Engine.get_process_frames() % 10 == 0: gold += 1\n", "gold", {kWithRate}},
      {"lift waits for ten drawn frames", "\tgoing = true\n",
       "\tfor i in 10: await get_tree().process_frame\n\tgoing = true\n", "lift", {kShrinks}},
      {"lift counts 30 drawn frames", "\tgoing = true\n",
       "\tfor i in 30: await get_tree().process_frame\n\tgoing = true\n", "lift", {kShrinks}}}},

    {"pong", "1/2 = press left\n1 = release left\n3/2 = press right\n2 = release right\n", R"(extends Node2D
var ball := 0.0
var way := 150.0
var paddle := 0.0
var spin := 0.0
var points := 0
var tired := 0.0

func _physics_process(delta: float) -> void:
	roll(delta)
	paddle += Input.get_axis("left", "right") * 240.0 * delta
	tired += absf(Input.get_axis("left", "right")) * 5.0 * delta
	spin += 2.0 * delta

func roll(delta: float) -> void:
	ball += way * delta
	if absf(ball) > 100.0:
		ball = 100.0 * signf(ball)
		way = -way
		points += 1
		bounce()

func bounce() -> void:
	pass

func _process(delta: float) -> void:
	pass
)", "ball paddle spin points tired",
     {{"paddle per drawn frame", "240.0 * delta", "240.0 * 0.0", "paddle", {kWithRate}},
      {"spin with the frame's delta", "spin += 2.0 * delta", "spin += 2.0 * get_process_delta_time()", "spin", {kAgainst}},
      {"ball in drawn frames", "\troll(delta)\n\tpaddle", "\tpaddle", "ball", {kShrinks, kLate, kSeveral, ""}, "ball = 1% 1 frame\n"},
      {"ball waits for a frame at each wall", "\tpass\n\nfunc _process", "\tvar old := way\n\tway = 0.0\n\tfor i in 3: await get_tree().process_frame\n\tway = old\n\nfunc _process",
       "ball", {kShrinks, kSeveral, ""}},
      {"spin jumps times delta at the first wall", "\tpass\n\nfunc _process",
       "\tif points == 1: spin += 60.0 * get_process_delta_time()\n\nfunc _process", "spin", {kOnceDelta}},
      {"tired with delta twice", "\tpass\n", "\ttired += 60.0 * delta * delta\n", "tired", {kAgainst, kShrinks}}}},

    {"runner", "1 = press jump\n7/6 = release jump\n2 = press jump\n13/6 = release jump\n", R"(extends Node2D
var way := 0.0
var speed := 180.0
var height := 0.0
var up := 0.0
var score := 0.0
var lives := 3
var gems := 0
var shield := 10.0

func _physics_process(delta: float) -> void:
	way += speed * delta
	score += 10.0 * delta
	fly(delta)
	if lives == 3 and way > 270.0 and height < 5.0: stumble()
	gem()

func fly(delta: float) -> void:
	if Input.is_action_just_pressed("jump"): up = 300.0
	up -= 1000.0 * delta
	height = maxf(height + up * delta, 0.0)
	if height == 0.0: up = 0.0

func stumble() -> void:
	lives = 2

func gem() -> void:
	if gems == 0 and absf(way - 401.0) < 1.6: gems = 1

func _process(delta: float) -> void:
	pass
)", "way height score lives gems shield",
     {{"score per drawn frame", "\tpass\n", "\tscore += 1\n", "score", {kWithRate}},
      {"speed grows per drawn frame", "\tpass\n", "\tspeed += 0.3\n", "way", {kWithRate, ""}},
      {"jump in drawn frames", "\tfly(delta)\n\tif lives", "\tif lives", "height", {kShrinks, ""}},
      {"gem only seen in drawn frames", "\tgem()\n", "", "gems", {kOnce}},
      {"stumble stops for a timer", "\tlives = 2\n", "\tlives = 2\n\tspeed = 0.0\n\tawait get_tree().create_timer(0.31).timeout\n\tspeed = 180.0\n",
       "way", {kLate, kWithin}, "way = 1 0 frames\n"},
      {"stumble throws back times delta", "\tlives = 2\n", "\tlives = 2\n\tway -= 2400.0 * get_process_delta_time()\n", "way", {kOnceDelta}},
      {"shield per drawn frame after the stumble", "\tpass\n", "\tif lives < 3: shield -= 0.02\n", "shield", {kWithRate}}}},

    {"asteroids", "1/2 = press jump\n3/2 = release jump\n1 = press fire\n2 = release fire\n1/2 = press right\n1 = release right\n", R"(extends Node2D
var turn := 0.0
var push := 0.0
var way := 0.0
var energy := 40.0
var shots := 0
var ready_at := 0.0
var time := 0.0

func _physics_process(delta: float) -> void:
	time += delta
	turn += Input.get_axis("left", "right") * 3.0 * delta
	if Input.is_action_pressed("jump"): push += 100.0 * delta
	glide(delta)
	energy -= 4.0 * delta
	if Input.is_action_pressed("fire") and time > ready_at: shoot()

func glide(delta: float) -> void:
	push -= push * 0.5 * delta
	way += push * delta

func shoot() -> void:
	ready_at = time + 0.24
	shots += 1

func _process(delta: float) -> void:
	pass
)", "turn push way energy shots",
     {{"turn with the frame's delta", "3.0 * delta", "3.0 * get_process_delta_time()", "turn", {kAgainst}},
      {"push per drawn frame", "\tpass\n", "\tif Input.is_action_pressed(\"jump\"): push += 1.0\n", "push", {kWithRate}},
      {"drag per drawn frame", "\tpass\n", "\tpush *= 0.985\n", "push", {kWithRate, ""}},
      {"energy with delta twice", "\tpass\n", "\tenergy -= 100.0 * delta * delta\n", "energy", {kAgainst, kShrinks}},
      {"shots wait for a timer each", " and time > ready_at: shoot()", " and ready_at == 0.0: shoot()", "shots", {kWaits, kShrinks, ""}},
      {"recoil times delta, once", "\tshots += 1\n", "\tshots += 1\n\tif shots == 1: way -= 900.0 * get_process_delta_time()\n", "way", {kOnceDelta}},
      {"energy per shot times delta", "\tshots += 1\n", "\tshots += 1\n\tenergy -= 60.0 * get_process_delta_time()\n", "energy", {kAgainst, kOnceDelta, kShrinks}}}},

    {"elevator", "1/2 = press fire\n2/3 = release fire\n2 = press fire\n13/6 = release fire\n", R"(extends Node2D
var floor_y := 0.0
var goal := 0.0
var door := 0.0
var bell := 0
var lamp := 0.0
var load_kg := 0.0

func _physics_process(delta: float) -> void:
	if Input.is_action_just_pressed("fire"): call_lift()
	ride(delta)
	lamp += 0.7 * delta
	load_kg += 8.0 * delta

func ride(delta: float) -> void:
	floor_y = move_toward(floor_y, goal, 120.0 * delta)
	door = lerpf(door, goal, 0.05)

func call_lift() -> void:
	goal += 90.0
	bell += 1

func _process(delta: float) -> void:
	pass
)", "floor_y door bell lamp load_kg",
     {{"ride per drawn frame", "goal, 120.0 * delta)", "goal, 0.0)", "floor_y", {kWithRate}},
      {"door per drawn frame", "\tdoor = lerpf(door, goal, 0.05)\n", "", "door", {kWithRate, ""}},
      {"lift waits for eight drawn frames", "\tgoal += 90.0\n", "\tfor i in 8: await get_tree().process_frame\n\tgoal += 90.0\n", "floor_y", {kShrinks, ""}},
      {"lamp flickers with delta twice", "\tpass\n", "\tlamp += 20.0 * delta * delta\n", "lamp", {kAgainst, kShrinks}},
      {"load grows with the frame's delta", "load_kg += 8.0 * delta", "load_kg += 8.0 * get_process_delta_time()", "load_kg", {kAgainst}},
      {"load jumps times delta on the second call", "\tbell += 1\n", "\tbell += 1\n\tif bell == 2: load_kg += 300.0 * get_process_delta_time()\n", "load_kg", {kOnceDelta}},
      {"load counts drawn frames", "\tpass\n", "\tload_kg = maxf(load_kg, 0.2 * Engine.get_process_frames())\n", "load_kg", {kWithRate, ""}}}},

    // From here on they were written for the version after 0.2.9.
    {"tower", "", R"(extends Node2D
var angle := 0.0
var goal := 2.0
var charge := 0.0
var shots := 0
var smoke := 0.0
var enemy := 0.0
var hp := 100.0
var burning := false

func _physics_process(delta: float) -> void:
	enemy += 70.0 * delta
	angle = move_toward(angle, goal, 0.8 * delta)
	load_gun(delta)
	smoke = move_toward(smoke, 0.0, 0.4 * delta)
	if enemy > 50.0: burning = true
	if burning: hp -= 12.0 * delta

func load_gun(delta: float) -> void:
	charge += delta
	if charge >= 0.2999:
		charge -= 0.3
		shoot()

func shoot() -> void:
	shots += 1
	smoke += 0.5

func _process(delta: float) -> void:
	pass
)", "angle shots smoke enemy hp",
     {{"turret turns per drawn frame", "goal, 0.8 * delta)", "goal, 0.0)", "angle", {kWithRate}, "", "\tangle = move_toward(angle, goal, 0.013)\n"},
      {"gun loads in drawn frames from zero", "\tload_gun(delta)\n\tsmoke", "\tsmoke", "shots", {kWaits, kShrinks}, "",
       "\tcharge += delta\n\tif charge >= 0.3:\n\t\tcharge = 0.0\n\t\tshoot()\n"},
      {"fire burns with the frame's delta", "12.0 * delta", "12.0 * get_process_delta_time()", "hp", {kAgainst}},
      {"smoke fades by a factor per drawn frame", "0.4 * delta)", "0.0)", "smoke", {kWithRate, ""}, "", "\tsmoke *= 0.98\n"},
      {"every shot pushes the enemy back times delta", "\tsmoke += 0.5\n", "\tsmoke += 0.5\n\tenemy -= 300.0 * get_process_delta_time()\n", "enemy",
       {kShrinks, kAgainst}},
      {"fire starts after more than 20 drawn frames", "burning = true", "pass", "hp", {kShrinks}, "",
       "\tif enemy > 50.0:\n\t\tshots += 1\n\t\tif shots > 25: burning = true\n"}}},

    {"fisher", "1/2 = press fire\n5/2 = release fire\n1 = press jump\n7/6 = release jump\n", R"(extends Node2D
var line := 0.0
var time := 0.0
var fish := 0.0
var tension := 0.0
var bait := 5.0

func _physics_process(delta: float) -> void:
	time += delta
	fish = 40.0 * sin(time * 2.0)
	tension += (absf(fish) - tension) * 4.0 * delta
	if Input.is_action_pressed("fire"): line += 55.0 * delta
	bait -= 0.6 * delta
	if Input.is_action_just_pressed("jump"): yank()

func yank() -> void:
	line += 25.0

func _process(delta: float) -> void:
	pass
)", "line fish tension bait",
     {{"tension smoothed per drawn frame", "* 4.0 * delta", "* 0.0", "tension", {kWithRate, ""}, "", "\ttension = lerpf(tension, absf(fish), 0.07)\n"},
      {"fish swims by the drawn frame", "\ttime += delta\n", "", "fish", {kWithRate, ""}, "", "\ttime += 0.0166\n"},
      {"reel with delta twice", "line += 55.0 * delta", "pass", "line", {kAgainst}, "",
       "\tif Input.is_action_pressed(\"fire\"): line += 3300.0 * delta * delta\n"},
      {"yank times delta", "line += 25.0", "line += 1500.0 * get_process_delta_time()", "line", {kOnceDelta}},
      {"bait lost per drawn frame", "0.6 * delta", "0.0", "bait", {kWithRate}, "", "\tbait -= 0.01\n"}}},

    {"lander", "1/2 = press jump\n3/2 = release jump\n1 = press left\n5/2 = release left\n", R"(extends Node2D
var height := 60.0
var up := 0.0
var fuel := 30.0
var tilt := 0.0
var dust := 0.0
var landed := 0

func _physics_process(delta: float) -> void:
	fly(delta)
	if Input.is_action_pressed("jump"): fuel -= 9.0 * delta
	tilt += Input.get_axis("left", "right") * 1.2 * delta
	if landed > 0: dust += 5.0 * delta

func fly(delta: float) -> void:
	up -= 60.0 * delta
	if Input.is_action_pressed("jump"): up += 90.0 * delta
	height += up * delta
	if height <= 0.0: touch()

func touch() -> void:
	height = 0.0
	up = 0.0
	landed += 1

func _process(delta: float) -> void:
	pass
)", "height fuel tilt dust",
     {{"flight in drawn frames", "\tfly(delta)\n\tif", "\tif", "height", {kShrinks, ""}, "height = 0.5% 1 frame\n", "\tfly(delta)\n"},
      {"fuel per drawn frame", "fuel -= 9.0 * delta", "pass", "fuel", {kWithRate}, "", "\tif Input.is_action_pressed(\"jump\"): fuel -= 0.15\n"},
      {"tilt with the frame's delta", "1.2 * delta", "1.2 * get_process_delta_time()", "tilt", {kAgainst}},
      {"gust per drawn frame", "\tpass\n", "\theight += 0.1\n", "height", {kWithRate, ""}},
      {"dust with delta twice", "dust += 5.0 * delta", "pass", "dust", {kAgainst}, "", "\tif landed > 0: dust += 300.0 * delta * delta\n"}}},

    {"snake", "", R"(extends Node2D
var head := 0
var wait := 0.0
var length := 3
var hunger := 0.0
var crawl := 0.0
var glow := 0.0
var held := 0

func _physics_process(delta: float) -> void:
	step(delta)
	hunger += 2.0 * delta
	if held <= 0: crawl += 45.0 * delta
	glow += 0.9 * delta
	eat()

func step(delta: float) -> void:
	wait += delta
	if wait >= 0.1499:
		wait -= 0.15
		move()

func move() -> void:
	head += 10

func eat() -> void:
	if length == 3 and absf(crawl - 70.0) < 0.4: length = 4

func _process(delta: float) -> void:
	pass
)", "head length hunger crawl glow",
     {{"steps after timers that start again", "\tstep(delta)\n", "", "head", {kWaits, kShrinks}, "", "\twait += delta\n\tif wait >= 0.15:\n\t\twait = 0.0\n\t\tmove()\n"},
      {"a step every nine drawn frames", "\tstep(delta)\n", "", "head", {kWithRate}, "", "\tif Engine.get_process_frames() % 9 == 0: move()\n"},
      {"hunger with the frame's delta", "2.0 * delta", "2.0 * get_process_delta_time()", "hunger", {kAgainst}},
      {"crawl rests for three drawn frames at some steps", "\thead += 10\n", "\thead += 10\n\tif head % 40 == 0: held = 3\n", "crawl", {kSeveral, kShrinks, ""}, "",
       "\theld -= 1\n"},
      {"glow grows per drawn frame", "0.9 * delta", "0.0", "glow", {kWithRate}, "", "\tglow += 0.015\n"},
      {"food only seen in drawn frames", "\teat()\n", "", "length", {kOnce}, "", "\teat()\n"}}},

    {"tycoon", "1 = press fire\n7/6 = release fire\n", R"(extends Node2D
var money := 50.0
var loan := 100.0
var served := 0
var wait := 0.0
var queue := 0.0
var fame := 1.0

func _physics_process(delta: float) -> void:
	money += 6.0 * delta
	loan += loan * 1.2 * delta
	queue += 3.0 * delta
	fame += 0.2 * delta
	wait += delta
	if wait >= 0.1999:
		wait -= 0.2
		serve()
	if Input.is_action_just_pressed("fire"): sell()

func serve() -> void:
	served += 1

func sell() -> void:
	money += 40.0

func _process(delta: float) -> void:
	pass
)", "money loan served queue fame",
     {{"interest in drawn frames", "\tloan += loan * 1.2 * delta\n", "", "loan", {kShrinks}, "", "\tloan += loan * 1.2 * delta\n"},
      {"interest by a factor per drawn frame", "\tloan += loan * 1.2 * delta\n", "", "loan", {kWithRate, ""}, "", "\tloan *= 1.02\n"},
      {"tips times delta for each customer", "\tserved += 1\n", "\tserved += 1\n\tmoney += 120.0 * get_process_delta_time()\n", "money", {kShrinks, kAgainst}},
      {"queue grows per drawn frame", "3.0 * delta", "0.0", "queue", {kWithRate}, "", "\tqueue += 0.05\n"},
      {"fame with delta twice", "0.2 * delta", "0.0", "fame", {kAgainst}, "", "\tfame += 12.0 * delta * delta\n"},
      {"the sale is worth more at some rates", "money += 40.0", "money += 40.0 if get_process_delta_time() < 0.03 else 34.0", "money", {kOnce}}}},

    {"ghost", "1/2 = press right\n5/2 = release right\n", R"(extends Node2D
var x := 0.0
var way := 1.0
var rest := 0.0
var turns := 0
var fear := 0.0
var alpha := 1.0
var player := 0.0

func _physics_process(delta: float) -> void:
	walk(delta)
	fear += 2.5 * delta
	alpha -= alpha * 0.8 * delta
	player += Input.get_axis("left", "right") * 80.0 * delta

func walk(delta: float) -> void:
	if rest > 0.0:
		rest -= delta
		return
	x += 90.0 * way * delta
	if absf(x) > 45.1: turn()

func turn() -> void:
	x = 45.0 * signf(x)
	way = -way
	turns += 1
	rest = 0.0999

func _process(delta: float) -> void:
	pass
)", "x fear alpha player",
     {{"rest ends with a timer", "\trest = 0.0999\n", "\trest = 99.0\n\tawait get_tree().create_timer(0.1).timeout\n\trest = 0.0\n", "x", {kSeveral, kShrinks, ""}, "x = 1% 1 frame\n"},
      {"walk in drawn frames", "\twalk(delta)\n", "", "x", {kSeveral, kShrinks, ""}, "x = 1% 1 frame\n", "\twalk(delta)\n"},
      {"fear near the wall per drawn frame", "\tpass\n", "\tif absf(x) > 30.0: fear += 0.05\n", "fear", {kWithRate, ""}},
      {"ghost fades by a factor per drawn frame", "alpha * 0.8 * delta", "0.0", "alpha", {kWithRate, ""}, "", "\talpha *= 0.99\n"},
      {"fright times delta at the second turn", "\tturns += 1\n", "\tturns += 1\n\tif turns == 2: fear += 90.0 * get_process_delta_time()\n", "fear", {kOnceDelta}},
      {"player walks with the frame's delta", "80.0 * delta", "80.0 * get_process_delta_time()", "player", {kAgainst}},
      {"player stops for six drawn frames at each turn", "\tturns += 1\n", "\tturns += 1\n\tset_physics_process(false)\n\tfor i in 6: await get_tree().process_frame\n\tset_physics_process(true)\n",
       "player", {kSeveral, kShrinks, ""}}}},
};

// What a mistake moves out of a physics step has to go on in the drawn frame.
std::string drawnPart(const Game& game, const Mistake& m) {
    if (!m.drawn.empty()) return m.drawn;
    const std::string call = game.name == "platformer" ? (m.name == "jump in drawn frames" ? "move(delta)"
                                                          : m.name == "camera per drawn frame" ? "camera = lerpf(camera, x, 0.1)"
                                                          : m.name == "coin only seen in drawn frames" ? "collect()" : "")
                             : game.name == "shooter" ? (m.name == "cooldown in drawn frames" ? "fire(delta)"
                                                         : m.name == "heat per drawn frame" ? "if Input.is_action_pressed(\"fire\"): heat += 0.5"
                                                         : m.name == "hit only seen in drawn frames" ? "hit()" : "")
                             : m.name == "engine in drawn frames" ? "drive(delta)"
                             : m.name == "paddle per drawn frame" ? "paddle += Input.get_axis(\"left\", \"right\") * 4.0"
                             : m.name == "ball in drawn frames" ? "roll(delta)"
                             : game.name == "runner" && m.name == "jump in drawn frames" ? "fly(delta)"
                             : m.name == "gem only seen in drawn frames" ? "gem()"
                             : m.name == "ride per drawn frame" ? "floor_y = move_toward(floor_y, goal, 2.0)"
                             : m.name == "door per drawn frame" ? "door = lerpf(door, goal, 0.05)" : "";
    if (call.empty()) return "";
    return "\t" + call + "\n";
}

// Two mistakes need a loop or a timer next to the script.
std::string extraPart(const Mistake& m) {
    if (m.name == "gold after timers in a row")
        return "\nvar paid := 0\n\nfunc _ready() -> void:\n\twhile true:\n\t\tawait get_tree().create_timer(0.1).timeout\n\t\tpaid += 1\n";
    return "";
}

std::string replaced(std::string text, const std::string& from, const std::string& to, bool last) {
    const auto at = last ? text.rfind(from) : text.find(from);
    if (at == std::string::npos) {
        std::printf("not in the script: %s\n", from.c_str());
        std::exit(3);
    }
    return text.replace(at, from.size(), to);
}

std::string mistaken(const Game& game, const Mistake& m) {
    std::string s = replaced(game.script, m.from, m.to, m.from == "\tpass\n");
    if (const auto call = drawnPart(game, m); !call.empty()) s = replaced(s, "\tpass\n", call, true);
    if (m.name == "shots wait for a timer each")
        s = replaced(s, "ready_at = time + 0.24\n",
                     "ready_at = 1.0\n\tget_tree().create_timer(0.1).timeout.connect(func(): ready_at = 0.0)\n", false);
    return s + extraPart(m);
}

std::vector<std::string> split(const std::string& s) {
    std::vector<std::string> out(1);
    for (const char c : s)
        if (c == ' ') out.emplace_back();
        else out.back() += c;
    return out;
}

std::string field(const std::string& line, const std::string& key) {
    const auto at = line.find("\"" + key + "\":\"");
    if (at == std::string::npos) return "";
    const auto from = at + key.size() + 4;
    return line.substr(from, line.find('"', from) - from);
}

// Plays one script and gives back a line of JSON for each value.
std::vector<std::string> play(const std::string& tool, const std::string& godot, const fs::path& dir, const Game& game,
                              const std::string& script, const std::string& watch, const std::string& allow) {
    std::ofstream(dir / "game.gd") << script;
    std::ofstream config(dir / "game.rsfr");
    config << "[run]\nengine = godot\ngodot = " << godot << "\nseconds = 3\n[watch]\n";
    for (const auto& w : split(watch)) config << w << " = .:" << w << "\n";
    config << "[input]\n" << game.input;
    if (!allow.empty()) config << "[allow]\n" << allow;
    config.close();
    rsfr::runProcess({tool, "--json", "out.json", "game.rsfr"}, dir, {}, 300, [](std::string_view) {});
    std::ifstream in(dir / "out.json");
    std::vector<std::string> out;
    for (std::string line; std::getline(in, line);)
        if (line.rfind("{\"name\"", 0) == 0) out.push_back(line);
    fs::remove(dir / "out.json");
    return out;
}

}  // namespace

int main(int argc, char** argv) {
    const char* godot = std::getenv("GODOT");
    if (argc < 2 || !godot) {
        std::puts("usage: GODOT=/path/to/godot hint_games path/to/rsframerate [first game] [last game] [clean]");
        return 2;
    }
    const std::string tool = fs::absolute(argv[1]).string();
    const std::size_t first = argc > 2 ? std::stoul(argv[2]) : 1, last = argc > 3 ? std::stoul(argv[3]) : kGames.size();
    const fs::path dir = fs::temp_directory_path() / ("rsframerate hints " + std::to_string(first));
    fs::create_directories(dir);
    std::ofstream(dir / "project.godot")
        << "config_version=5\n[application]\nrun/main_scene=\"res://main.tscn\"\n[input]\n"
           "left={\"deadzone\":0.5,\"events\":[]}\nright={\"deadzone\":0.5,\"events\":[]}\n"
           "jump={\"deadzone\":0.5,\"events\":[]}\nfire={\"deadzone\":0.5,\"events\":[]}\n";
    std::ofstream(dir / "main.tscn") << "[gd_scene load_steps=2 format=3]\n[ext_resource type=\"Script\" "
                                        "path=\"res://game.gd\" id=\"1\"]\n[node name=\"Game\" type=\"Node2D\"]\n"
                                        "script = ExtResource(\"1\")\n";
    std::ofstream(dir / "game.gd") << kGames[0].script;
    rsfr::runProcess({godot, "--headless", "--path", dir.string(), "--import"}, dir, {}, 60, [](std::string_view) {});
    int right = 0, wrong = 0, none = 0, silent = 0, missed = 0, alarms = 0;
    for (std::size_t g = first; g <= last && g <= kGames.size(); ++g) {
        const Game& game = kGames[g - 1];
        const auto clean = play(tool, godot, dir, game, game.script, game.watch, "");
        if (clean.size() != split(game.watch).size()) std::printf("%s: no result for every value\n", game.name.c_str()), ++alarms;
        for (const auto& line : clean)
            if (field(line, "verdict") != "same" && field(line, "verdict") != "still")
                std::printf("%s without a mistake: %s\n", game.name.c_str(), line.c_str()), ++alarms;
        if (argc > 4) continue;
        for (const Mistake& m : game.mistakes) {
            const auto lines = play(tool, godot, dir, game, mistaken(game, m), m.watch, m.allow);
            const std::string line = lines.empty() ? "" : lines.front(), verdict = field(line, "verdict");
            const std::string hint = field(line, "growth");
            const bool fits = std::find(m.right.begin(), m.right.end(), hint) != m.right.end();
            const char* result = verdict != "different" ? (++missed, "NOT FOUND")
                                 : !hint.empty()        ? (fits ? (++right, "right") : (++wrong, "WRONG"))
                                 : fits                 ? (++silent, "no hint")
                                                        : (++none, "NO HINT");
            std::printf("%-10s %-42s %-9s %s\n", game.name.c_str(), m.name.c_str(), result,
                        hint.empty() ? verdict.c_str() : hint.c_str());
            std::fflush(stdout);
        }
    }
    std::printf("hints: %d right, %d wrong. No hint: %d of a kind that has one, %d of another kind. "
                "Not found: %d. False alarms: %d\n", right, wrong, none, silent, missed, alarms);
    return wrong + none + missed + alarms > 0;
}
