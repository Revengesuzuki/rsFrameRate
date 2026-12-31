// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "compare.h"
#include "config.h"

namespace rsfr {

// Looks for the scripts behind every Different in a Godot scenario, and writes them into the findings. The
// verdicts stay as they are.
void findCauses(const Config& config, Report& report);

}  // namespace rsfr
