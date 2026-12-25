// SPDX-License-Identifier: GPL-3.0-or-later
//
// Builds a small Godot project in a temporary folder and checks it.
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>

#include "check.h"
#include "child_process.h"

namespace fs = std::filesystem;

namespace {

constexpr const char* kProject = R"(config_version=5
[application]
config/name="rsframerate test"
run/main_scene="res://main.tscn"
[input]
turn={"deadzone":0.5,"events":[]}
walk={"deadzone":0.5,"events":[]}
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
    const fs::path dir = fs::temp_directory_path() / "rsframerate godot test";
    writeProject(dir);
    auto scenario = [&](std::string text) {
        text.insert(text.find('\n') + 1, "godot = " + std::string(godot) + "\n");
        std::ofstream(dir / "test.rsfr") << text;
        return run({tool, "test.rsfr"}, dir);
    };

    CHECK(scenario(kScenario) == 2 && has("never imported"));
    run({godot, "--headless", "--path", dir.string(), "--import"}, dir);

    CHECK(scenario(kScenario) == 1);
    CHECK(has("DIFFERENT    turned\n"));
    CHECK(has("SAME         turned_right"));
    CHECK(has("SAME         look\n"));
    CHECK(has("DIFFERENT    look_wrong"));
    CHECK(has("NOT CHECKED  clock: two runs at 30 FPS already disagree"));
    CHECK(has("NEVER MOVED  dice"));   // the seed is fixed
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

    const std::string start = "[run]\nengine = godot\nseconds = 1\n[watch]\n";
    CHECK(scenario(start + "a = Player:turnt\n") == 2 && has("'Player:turnt' is not a number"));
    CHECK(scenario(start + "a = Player:label\n") == 2 && has("is not a number, bool or vector"));
    CHECK(scenario(start + "a = Enemy:health\n") == 2 && has("no node at 'Enemy:health'"));
    CHECK(scenario(start + "a = Player:turned\n[input]\n0 = press jump\n") == 2 &&
          has("no input action 'jump'"));

    fs::remove_all(dir);
    if (failures == 0) std::puts("ok");
    return failures == 0 ? 0 : 1;
}
