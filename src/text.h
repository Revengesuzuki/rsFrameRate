// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace rsfr {

inline std::string_view trim(std::string_view s) {
    const auto a = s.find_first_not_of(" \t\r\n");
    if (a == std::string_view::npos) return {};
    return s.substr(a, s.find_last_not_of(" \t\r\n") - a + 1);
}

inline std::vector<std::string> splitWords(std::string_view s) {
    std::vector<std::string> out;
    while (!(s = trim(s)).empty()) {
        const auto end = s.find_first_of(" \t\r\n");
        out.emplace_back(s.substr(0, end));
        if (end == std::string_view::npos) break;
        s.remove_prefix(end);
    }
    return out;
}

// The whole text must be one finite decimal number. The program never calls
// setlocale, so strtod always expects a dot. from_chars is missing for double
// in the libc++ that ships with older Xcode.
inline std::optional<double> toNumber(std::string_view s) {
    if (s.empty() || s.find_first_not_of("0123456789+-.eE") != std::string_view::npos)
        return std::nullopt;
    const std::string copy(s);
    char* end = nullptr;
    const double v = std::strtod(copy.c_str(), &end);
    if (end != copy.c_str() + copy.size() || !std::isfinite(v)) return std::nullopt;
    return v;
}

// Short form for messages.
inline std::string word(double v) {
    char buf[64];
    std::snprintf(buf, sizeof buf, "%.6g", std::abs(v) < 1e-12 ? 0.0 : v);
    return buf;
}

}  // namespace rsfr
