// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <vector>

#include "compare.h"
#include "config.h"
#include "recording.h"

namespace rsfr {

// Compares the runs of a scenario. For Godot it plays more when random numbers may be
// behind a difference, and looks for the reason when two runs disagree.
Report judge(const Config& config, std::vector<Recording>& runs);

}  // namespace rsfr
