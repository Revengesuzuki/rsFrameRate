// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <set>
#include <utility>
#include <vector>

#include "config.h"
#include "recording.h"

namespace rsfr {

// Lets the editor of Godot import `project`, which writes into it. The settings of the user stay out of it.
void importProject(const std::string& godot, const std::filesystem::path& project, double timeout);

// Runs the scenario twice at every rate. A run that failed carries its error.
std::vector<Recording> runAll(const Config& config);

// Opens the game in a window and lets somebody play until the window is closed or `seconds` are over. It has the
// fixed step of the reference rate and waits for the clock. Everything that moves is recorded, and the input.
// Without `window` there is only what the game sends to itself.
Recording runLive(const Config& config, bool window);

// A single run at the reference rate.
Recording runOnce(const Config& config);

// One more run for each of `rates` and the reference rate, at the faster of the two. Every
// change of the scene or of the time scale comes when it did at the slower one. Only for Godot.
std::vector<Recording> runMovedChanges(const Config& config, const std::vector<Recording>& runs,
                                      const std::vector<int>& rates);

// Three more runs at the reference rate, each with another random seed. Only Godot
// scenarios have a seed that can be set from outside.
std::vector<Recording> runOtherSeeds(const Config& config);

// One more run at every rate. Each step begins with random numbers of its own, so it does not
// matter how many were drawn before. `deal` is 0 or higher, and each one gives other numbers.
// See Recording::repeat for the kinds.
std::vector<Recording> runDealt(const Config& config, int deal);

// More deals with other numbers. Each of `deals` is one of the first kDealWays and a rate, which plays next to
// the reference rate. `again` is 0 or higher.
std::vector<Recording> runMoreDeals(const Config& config, int again, const std::set<std::pair<int, int>>& deals);

// One run for each of `plays`, a rate and the scripts that are held in it. With `sameNumbers` every place in the
// scripts gives the same random number again and again.
std::vector<Recording> runHeld(const Config& config, const std::vector<std::pair<int, Held>>& plays, bool sameNumbers);

// `count` more runs with other seeds at the slowest and at the fastest rate, from number `first` on.
std::vector<Recording> runMoreSeeds(const Config& config, int first, int count);

}  // namespace rsfr
