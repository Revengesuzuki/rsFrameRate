// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <string>

#include "config.h"

namespace rsfr {

// Runs a Godot scenario, records everything that looks like game state and
// returns [watch] lines for the values that moved. Throws when the scene can't
// be scanned.
std::string scan(Config config);

}  // namespace rsfr
