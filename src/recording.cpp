// SPDX-License-Identifier: GPL-3.0-or-later
#include "recording.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <optional>
#include <set>

#include "config.h"
#include "text.h"

namespace rsfr {

std::string_view rsfrPart(std::string_view line) {
    if (line.starts_with("rsfr ")) return line;
    // Further into the line only "rsfr t=" counts, and only as a word of its own, so
    // that a log line that mentions rsfr is not taken for a broken one.
    for (auto at = line.find("rsfr t="); at != std::string_view::npos; at = line.find("rsfr t=", at + 1)) {
        const char before = at == 0 ? ' ' : line[at - 1];
        if (before == ' ' || before == '\t' || before == ':' || before == ']' || before == '|')
            return line.substr(at);
    }
    return {};
}

bool readLine(std::string_view line, Recording& into, std::string& error) {
    line = rsfrPart(line);
    if (line.empty()) return true;
    const auto words = splitWords(line.substr(5));

    std::optional<double> t, frame;
    std::vector<std::pair<std::string, double>> found;
    std::vector<std::string> broken;
    std::set<std::string> names;
    for (const auto& word : words) {
        const auto eq = word.rfind('=');
        if (eq == std::string::npos || eq == 0) {
            error = "expected name=number, got '" + plain(word) + "'";
            return false;
        }
        const std::string name = word.substr(0, eq);
        const std::string text = word.substr(eq + 1);
        if (!names.insert(name).second) {
            error = "'" + plain(name) + "' is there twice";
            return false;
        }
        double v = 0;
        if (text == "true") v = 1;
        else if (text == "false") v = 0;
        else if (const auto n = toNumber(text)) v = *n;
        else if (isNotFinite(text) && name != "t" && name != "frame") {
            broken.push_back(name);
            continue;
        } else {
            error = "'" + plain(text) + "' is not a " + (isNotFinite(text) ? "finite " : "") + "number (" + plain(name) + ")";
            return false;
        }
        if (std::abs(v) > kLargest && name != "t" && name != "frame") {
            broken.push_back(name);
            continue;
        }
        if (name == "t") t = v;
        else if (name == "frame") frame = v;
        else found.emplace_back(name, v);
    }
    if (!t) {
        error = "line has no t=";
        return false;
    }
    if (std::abs(*t) > kLatest) {
        error = "t is too large (" + word(*t) + ")";
        return false;
    }

    auto add = [&](Series& s, double v) {
        if (!s.empty() && *t < s.back().t) {
            error = "time went backwards at t=" + word(*t);
            return false;
        }
        // Printed twice for the same moment: the later one counts.
        if (!s.empty() && *t == s.back().t) s.back().v = v;
        else s.push_back({*t, v});
        return true;
    };
    if (into.lines++ >= kMostFrames) {
        error = "more than " + std::to_string(kMostFrames) + " lines";
        return false;
    }
    // What a new name takes besides its own length, more or less.
    constexpr std::size_t kEntry = 200;
    const auto fits = [&](std::size_t bytes) {
        if (bytes > into.room) {
            error = "too many values for one run";
            return false;
        }
        into.room -= bytes;
        return true;
    };
    if (frame && !add(into.frames, *frame)) return false;
    for (const auto& [name, v] : found) {
        if (!fits(sizeof(Sample) + (into.values.contains(name) ? 0 : kEntry + name.size()))) return false;
        if (!add(into.values[name], v)) return false;
    }
    for (const auto& name : broken) {
        if (!into.notFinite.contains(name) && !fits(kEntry + name.size())) return false;
        into.notFinite.try_emplace(name, *t);
    }
    return true;
}

bool ranAtRate(const Recording& run, std::string& why) {
    if (run.frames.size() < 2) {
        why = "no frame= counter in the output, so the frame rate can't be confirmed";
        return false;
    }
    const auto& a = run.frames.front();
    const auto& b = run.frames.back();
    const double seconds = b.t - a.t;
    const double frames = b.v - a.v;
    if (seconds <= 0) {
        why = "game time did not advance";
        return false;
    }
    // Some values may be there before or after the counter.
    double first = a.t, last = b.t;
    for (const auto& [name, s] : run.values) {
        first = std::min(first, s.front().t);
        last = std::max(last, s.back().t);
    }
    if ((last - first) * run.rate > 1.01 * kMostFrames) {
        why = "more than " + std::to_string(kMostFrames) + " frames";
        return false;
    }
    if (std::abs(frames - seconds * run.rate) > 1.5) {
        char buf[160];
        std::snprintf(buf, sizeof buf, "asked for %d FPS but the game ran at %.1f (%g frames in %.3f s)",
                      run.rate, frames / seconds, frames, seconds);
        why = buf;
        return false;
    }
    return true;
}

bool sameScales(const Recording& a, const Recording& b) {
    for (std::size_t i = 0; i < std::min(a.timeScales.size(), b.timeScales.size()); ++i)
        if (std::abs(a.timeScales[i].scale - b.timeScales[i].scale) > 1e-9) return false;
    return true;
}

double valueAt(const Series& s, double t) {
    const auto it = std::lower_bound(s.begin(), s.end(), t,
                                     [](const Sample& x, double when) { return x.t < when; });
    if (it == s.begin()) return s.front().v;
    if (it == s.end()) return s.back().v;
    const Sample& hi = *it;
    const Sample& lo = *(it - 1);
    return lo.v + (hi.v - lo.v) * (t - lo.t) / (hi.t - lo.t);
}

}  // namespace rsfr
