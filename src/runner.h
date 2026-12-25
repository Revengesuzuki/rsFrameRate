// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <vector>

#include "config.h"
#include "recording.h"

namespace rsfr {

// Runs the scenario twice at every rate. A run that failed carries its error.
std::vector<Recording> runAll(const Config& config);

}  // namespace rsfr
