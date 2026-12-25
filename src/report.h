// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <string>

#include "compare.h"

namespace rsfr {

std::string asText(const Report& report);
std::string asJson(const Report& report, const std::string& scenario);

}  // namespace rsfr
