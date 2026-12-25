// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace rsfr {

struct Sample {
    double t = 0;
    double v = 0;
};
using Series = std::vector<Sample>;

// Everything one run of the game printed.
struct Recording {
    int rate = 0;
    int repeat = 0;
    std::map<std::string, Series> values;
    Series frames;      // the frame counter, used to prove the rate
    std::map<std::string, std::string> scanned;  // node path:property, and its group
    std::string error;  // set when the run can't be used

    double lastTime() const { return frames.empty() ? 0 : frames.back().t; }
};

// Reads one output line. Lines that don't start with "rsfr " are the game's own
// and are skipped. Returns false when an rsfr line is malformed.
bool readLine(std::string_view line, Recording& into, std::string& error);

// Does the frame counter advance at the rate we asked for?
bool ranAtRate(const Recording& run, std::string& why);

// Linear interpolation, clamped at both ends. The series must not be empty.
double valueAt(const Series& s, double t);

}  // namespace rsfr
