// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstddef>
#include <filesystem>
#include <map>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace rsfr {

// Of one run. A game that never ends would fill the memory otherwise.
constexpr int kMostFrames = 1000000;
// For the values of one run, in bytes. The runs that play one after the other share kMostBytesTogether.
constexpr std::size_t kMostBytes = std::size_t{256} << 20, kMostBytesTogether = std::size_t{2} << 30;
// Of a scenario, in bytes.
constexpr std::size_t kLargestScenario = 1 << 20;
// Seconds. From there on the time between two frames gets lost in the rounding.
constexpr double kLatest = 1e10;
// Beyond that a value counts as infinite, or the distance between two of them would be.
constexpr double kLargest = 1e100;

// How far a value may be from the reference run before it counts.
struct Allowance {
    double amount = 0;   // in the value's own unit
    double percent = 1;  // of the range the value covers in the reference run
    double frames = 2;   // timing slack, in frames of the slower rate
    double period = 0;   // 0, or the full turn of an angle
};

struct InputEvent {
    enum Kind { Press, Release, Mouse };
    double t = 0;
    Kind kind = Press;
    std::string action;
    double x = 0, y = 0;    // mouse travel in pixels
    double seconds = 0;     // how long the mouse travel takes
};

struct Config {
    enum Engine { Command, Godot };

    std::filesystem::path dir;  // relative paths and the game start here
    Engine engine = Command;
    std::vector<int> rates{30, 60, 144, 240};
    int reference = 60;
    double timeout = 120;  // wall-clock seconds for one run
    int jobs = 1;

    std::vector<std::string> command;  // {fps} is replaced

    std::string godot = "godot";
    std::filesystem::path project = ".";
    std::string scene;  // empty: the project's main scene
    double seconds = 0;
    long long seed = 1;
    std::vector<std::pair<std::string, std::string>> watch;  // name, node path:property
    std::vector<InputEvent> input;
    bool scan = false;  // record everything instead of [watch]
    bool findScript = true;  // look for the script behind a difference
    bool fixSeeds = false;  // new seeds in the game's scripts are the same in every run
    std::set<std::string> keep;  // when not empty, a run only holds these values. A scan has thousands

    std::map<std::string, Allowance> allow;  // "*" replaces the default

    const Allowance& allowanceFor(const std::string& value) const;
};

struct ConfigError : std::runtime_error {
    using std::runtime_error::runtime_error;
};

// "0.5", "2%", "1 frame", "radians", "degrees", in any order.
Allowance parseAllowance(std::string_view text, int line = 0);

Config parseConfig(std::string_view text, const std::filesystem::path& dir);
Config loadConfig(const std::filesystem::path& file);

// Splits a command line on spaces. Double quotes group words.
std::vector<std::string> splitCommand(std::string_view s);

}  // namespace rsfr
