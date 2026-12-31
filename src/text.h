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

// The ways in which printf and Godot write what is no finite number, such as -inf, nan(ind) or 1e999.
inline bool isNotFinite(std::string_view s) {
    if (!s.empty() && (s.front() == '-' || s.front() == '+')) s.remove_prefix(1);
    std::string low;
    for (const char c : s) low += c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
    if (low == "inf" || low == "infinity" || low == "nan" || low.starts_with("nan(")) return true;
    if (low.empty() || low.find_first_not_of("0123456789+-.e") != std::string::npos) return false;
    char* end = nullptr;
    const double v = std::strtod(low.c_str(), &end);
    return end == low.c_str() + low.size() && !std::isfinite(v);
}

// Text that is not from this program, for one line of a message. Without line breaks nothing in it can look like a line of
// its own, and without the codes for colours it can't change the terminal.
inline std::string plain(std::string_view s, std::size_t most = 300) {
    std::string out;
    for (std::size_t i = 0; i < s.size(); ++i) {
        if (out.size() >= most) return out + "...";
        const auto c = static_cast<unsigned char>(s[i]);
        if (c == 0x1b && i + 1 < s.size() && s[i + 1] == '[') {
            const auto end = s.find_first_not_of("0123456789;:?<=>", i + 2);
            if (end != std::string_view::npos && s[end] >= '@' && s[end] <= '~') {
                i = end;
                continue;
            }
        }
        // The two bytes that begin with C2 up to 9F are control characters too.
        const bool high = c == 0xc2 && i + 1 < s.size() && static_cast<unsigned char>(s[i + 1]) >= 0x80 && static_cast<unsigned char>(s[i + 1]) < 0xa0;
        if (high) ++i;
        out += c == '\t' ? ' ' : c < 0x20 || c == 0x7f || high ? '?' : s[i];
    }
    return out;
}

// Short form for messages.
inline std::string word(double v) {
    char buf[64];
    std::snprintf(buf, sizeof buf, "%.6g", std::abs(v) < 1e-12 ? 0.0 : v);
    return buf;
}

}  // namespace rsfr
