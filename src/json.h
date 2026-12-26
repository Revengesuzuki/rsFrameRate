// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdio>
#include <string>
#include <string_view>

namespace rsfr {

// The length of the UTF-8 character that starts at `i`, or 0 when there is none.
inline std::size_t utf8Length(std::string_view s, std::size_t i) {
    const auto byte = [&](std::size_t k) { return k < s.size() ? static_cast<unsigned char>(s[k]) : 0u; };
    const unsigned a = byte(i), b = byte(i + 1);
    if (a < 0x80) return 1;
    const std::size_t n = a >= 0xC2 && a <= 0xDF ? 2 : a >= 0xE0 && a <= 0xEF ? 3 : a >= 0xF0 && a <= 0xF4 ? 4 : 0;
    // Too long a spelling, half of a UTF-16 pair, or past the last character.
    if ((a == 0xE0 && b < 0xA0) || (a == 0xED && b > 0x9F) || (a == 0xF0 && b < 0x90) || (a == 0xF4 && b > 0x8F)) return 0;
    for (std::size_t k = 1; k < n; ++k)
        if ((byte(i + k) & 0xC0) != 0x80) return 0;
    return n;
}

// Bytes that are not UTF-8 become U+FFFD, because a game can print anything.
inline std::string jsonString(std::string_view s) {
    std::string out = "\"";
    for (std::size_t i = 0, n = 0; i < s.size(); i += n) {
        const char c = s[i];
        n = utf8Length(s, i);
        if (n != 1) {
            out += n == 0 ? std::string_view("\xEF\xBF\xBD") : s.substr(i, n);
            n = n == 0 ? 1 : n;
        } else if (c == '"' || c == '\\') {
            out += '\\';
            out += c;
        } else if (static_cast<unsigned char>(c) < 0x20) {
            char buf[8];
            std::snprintf(buf, sizeof buf, "\\u%04x", static_cast<unsigned>(c));
            out += buf;
        } else {
            out += c;
        }
    }
    return out + '"';
}

inline std::string exact(double v) {
    char buf[40];
    std::snprintf(buf, sizeof buf, "%.17g", v);
    return buf;
}

}  // namespace rsfr
