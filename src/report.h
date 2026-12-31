// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <string>

#include "compare.h"

namespace rsfr {

// Why two runs disagree, when random numbers or the real clock are the likely reason. Otherwise nothing.
std::vector<std::string> disagreementNote(const Report& report);

// The lines of the text report about a value that is different, without the scripts.
std::string describe(const Report& report, const Finding& finding);
// How the search for the script ended, as in the JSON report.
const char* searchName(const Finding& finding);

std::string asText(const Report& report);
std::string asJson(const Report& report, const std::string& scenario);

}  // namespace rsfr
