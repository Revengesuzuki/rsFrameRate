// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <map>
#include <set>
#include <string>
#include <vector>

#include "compare.h"
#include "config.h"
#include "recording.h"

namespace rsfr {

// Runs a Godot scenario, records everything that looks like game state and
// returns [watch] lines for the values that moved. Throws when the scene can't
// be scanned.
std::string scan(Config config);

// The parts of it that `project` needs too.

struct Moved {
    std::string path;   // Player:position
    std::string group;  // the same for every node that has this script
    Finding finding;    // the worst component of a vector
};
struct Sorted {
    std::size_t found = 0;
    int unreliable = 0;
    std::vector<Moved> moved;  // Same or Different, the most interesting first
};

// The group of every value in a scan. Angles get their allowance in `config`.
std::map<std::string, std::string> scannedGroups(const std::vector<Recording>& runs, Config& config);
Sorted sortValues(const Report& report, const std::map<std::string, std::string>& groups);
// Lower is more interesting. Below 2 it is more than a coarse calculation or one event a frame later.
int rank(const Finding& finding);
// Player:position becomes player, Player:health becomes player_health. `used` holds the names that are taken.
std::string shortName(const std::string& path, std::set<std::string>& used);

}  // namespace rsfr
