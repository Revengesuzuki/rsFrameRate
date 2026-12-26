// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <string>

#include "compare.h"

namespace rsfr {

// Why two runs disagree, when random numbers or the real clock are the likely reason. Otherwise nothing.
std::vector<std::string> disagreementNote(const Report& report);

std::string asText(const Report& report);
std::string asJson(const Report& report, const std::string& scenario);

}  // namespace rsfr
