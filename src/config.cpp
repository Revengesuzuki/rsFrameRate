// SPDX-License-Identifier: GPL-3.0-or-later
#include "config.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <numeric>
#include <set>
#include <sstream>

#include "text.h"

namespace rsfr {
namespace {

[[noreturn]] void fail(int line, const std::string& what) {
    throw ConfigError("line " + std::to_string(line) + ": " + what);
}

double number(std::string_view s, int line) {
    // 1/6 is easier to read than 0.166667 and is exact.
    if (const auto slash = s.find('/'); slash != std::string_view::npos) {
        const std::string_view rest = s.substr(slash + 1);
        if (rest.find('/') != std::string_view::npos) fail(line, "expected one / in a fraction");
        const double below = number(rest, line);
        if (below == 0) fail(line, "division by zero");
        const double v = number(s.substr(0, slash), line) / below;
        if (!std::isfinite(v)) fail(line, "'" + plain(s) + "' is not a number");
        return v;
    }
    const auto v = toNumber(s);
    if (!v) fail(line, "'" + plain(s) + "' is not a number");
    return *v;
}

double positive(std::string_view s, int line) {
    const double v = number(s, line);
    if (v <= 0) fail(line, "must be greater than 0");
    return v;
}

int whole(std::string_view s, int line, int low, int high) {
    const double v = number(s, line);
    if (v != std::floor(v) || v < low || v > high)
        fail(line, "'" + plain(s) + "' must be a whole number from " + std::to_string(low) +
                       " to " + std::to_string(high));
    return static_cast<int>(v);
}

InputEvent parseInput(double t, std::string_view text, int line) {
    InputEvent e;
    e.t = t;
    const auto w = splitWords(text);
    if (w.size() == 2 && (w[0] == "press" || w[0] == "release")) {
        e.kind = w[0] == "press" ? InputEvent::Press : InputEvent::Release;
        e.action = w[1];
    } else if (w.size() == 5 && w[0] == "mouse" && w[3] == "over") {
        e.kind = InputEvent::Mouse;
        e.x = number(w[1], line);
        e.y = number(w[2], line);
        e.seconds = positive(w[4], line);
    } else if (w.size() == 6 && w[0] == "mouse" && w[3] == "at") {
        e.kind = InputEvent::MouseAt;
        e.x = number(w[1], line);
        e.y = number(w[2], line);
        e.atX = number(w[4], line);
        e.atY = number(w[5], line);
    } else if ((w.size() == 3 || (w.size() == 4 && w[0] == "press" && w[3] == "twice")) && (w[0] == "press" || w[0] == "release") && w[1] == "button") {
        e.kind = w[0] == "release" ? InputEvent::ButtonUp : w.size() == 4 ? InputEvent::ButtonDownTwice : InputEvent::ButtonDown;
        e.action = w[2];
        if (std::find(std::begin(kMouseButtons), std::end(kMouseButtons), e.action) == std::end(kMouseButtons)) {
            std::string all;
            for (const char* b : kMouseButtons) all += (all.empty() ? "" : ", ") + std::string(b);
            fail(line, "'" + plain(e.action) + "' is no mouse button; there are " + all);
        }
    } else if (w.size() >= 3 && (w[0] == "press" || w[0] == "release" || w[0] == "repeat") && w[1] == "key") {
        e.kind = w[0] == "press" ? InputEvent::KeyDown : w[0] == "release" ? InputEvent::KeyUp : InputEvent::KeyAgain;
        bool label = false;
        for (std::size_t i = 2; i < w.size(); ++i) {
            if (w[i] == "as" && !label && !e.action.empty()) {
                label = true;
                continue;
            }
            std::string& name = label ? e.label : e.action;
            name += (name.empty() ? "" : " ") + w[i];
        }
        if (label && e.label.empty()) fail(line, "expected the name of a key after 'as'");
    } else {
        fail(line, "expected 'press ACTION', 'press key KEY', 'press button BUTTON', the same with 'release', 'mouse X Y over SECONDS' or 'mouse X Y at X Y'");
    }
    return e;
}

// An event that lands between two frames at one rate but not at another would
// make the runs differ by itself.
void requireFrameBoundary(double t, const std::vector<int>& rates, int line) {
    int common = 0;
    for (const int r : rates) common = std::gcd(common, r);
    const double n = t * common;
    if (std::abs(n - std::round(n)) < 1e-6) return;
    fail(line, word(t) + " s is not on a frame at every rate; use multiples of 1/" +
                   std::to_string(common) + " s, the nearest is " +
                   std::to_string(static_cast<long long>(std::llround(n))) + "/" +
                   std::to_string(common));
}

}  // namespace

Allowance parseAllowance(std::string_view text, int line) {
    Allowance a;
    bool size = false;
    const auto words = splitWords(text);
    if (words.empty()) fail(line, "empty allowance");
    for (std::size_t i = 0; i < words.size(); ++i) {
        const std::string& w = words[i];
        if (w == "radians") a.period = 2 * std::acos(-1.0);
        else if (w == "degrees") a.period = 360;
        else {
            const bool percent = w.ends_with('%');
            const double v = number(percent ? w.substr(0, w.size() - 1) : w, line);
            if (v < 0) fail(line, "an allowance can't be negative");
            if (i + 1 < words.size() && (words[i + 1] == "frame" || words[i + 1] == "frames")) {
                if (percent) fail(line, "frames can't be a percentage");
                a.frames = v;
                ++i;
                continue;
            }
            if (!size) a.amount = a.percent = 0;
            size = true;
            (percent ? a.percent : a.amount) = v;
        }
    }
    return a;
}

const Allowance& Config::allowanceFor(const std::string& value) const {
    static const Allowance standard;
    if (const auto it = allow.find(value); it != allow.end()) return it->second;
    // player.position.x falls back to player.position and then to player
    for (auto dot = value.rfind('.'); dot != std::string::npos && dot > 0; dot = value.rfind('.', dot - 1))
        if (const auto it = allow.find(value.substr(0, dot)); it != allow.end()) return it->second;
    if (const auto it = allow.find("*"); it != allow.end()) return it->second;
    return standard;
}

bool Config::hasDevices() const {
    return std::any_of(input.begin(), input.end(), [](const InputEvent& e) { return e.kind > InputEvent::Mouse; });
}

std::vector<std::string> splitCommand(std::string_view s) {
    std::vector<std::string> out;
    std::string cur;
    bool quoted = false, open = false;
    for (const char c : s) {
        if (c == '"') {
            quoted = !quoted;
            open = true;
        } else if (!quoted && (c == ' ' || c == '\t')) {
            if (open) out.push_back(std::exchange(cur, {}));
            open = false;
        } else {
            cur += c;
            open = true;
        }
    }
    if (quoted) throw ConfigError("a quote is not closed in the command");
    if (open) out.push_back(cur);
    return out;
}

Config parseConfig(std::string_view text, const std::filesystem::path& dir) {
    Config c;
    c.dir = dir;

    std::string section;
    std::set<std::string> seen;
    std::vector<std::pair<double, int>> boundaries;  // times to check once the rates are known
    std::vector<std::pair<double, int>> inputs;
    std::map<std::string, int> set;  // the lines of [run]
    bool referenceSet = false;
    int lineNo = 0;

    if (text.starts_with("\xEF\xBB\xBF")) text.remove_prefix(3);  // some Windows editors add it
    std::istringstream in{std::string(text)};
    for (std::string raw; std::getline(in, raw);) {
        ++lineNo;
        const std::string_view line = trim(raw);
        if (line.empty() || line.front() == '#') continue;

        if (line.front() == '[') {
            if (line.back() != ']') fail(lineNo, "missing ]");
            section = line.substr(1, line.size() - 2);
            if (section != "run" && section != "watch" && section != "input" && section != "allow")
                fail(lineNo, "unknown section [" + plain(section) + "]");
            continue;
        }

        const auto eq = line.find('=');
        if (eq == std::string_view::npos) fail(lineNo, "expected 'name = value'");
        const std::string key{trim(line.substr(0, eq))};
        const std::string_view value = trim(line.substr(eq + 1));
        if (key.empty() || value.empty()) fail(lineNo, "expected 'name = value'");
        if (section.empty()) fail(lineNo, "'" + plain(key) + "' is outside a section");
        // Two actions can start at the same moment, so [input] may repeat a time.
        if (section != "input" && !seen.insert(section + "\n" + key).second)
            fail(lineNo, "'" + plain(key) + "' is set twice");

        if (section == "run") set[key] = lineNo;
        if (section == "allow") {
            c.allow[key] = parseAllowance(value, lineNo);
        } else if (section == "watch") {
            if (value.find(':') == std::string_view::npos)
                fail(lineNo, "expected node path:property, like Player:health");
            if (key.find_first_of(" \t") != std::string::npos || key == "t" || key == "frame")
                fail(lineNo, "'" + plain(key) + "' can't be used as a value name");
            c.watch.emplace_back(key, value);
        } else if (section == "input") {
            const double t = number(key, lineNo);
            if (t < 0) fail(lineNo, "input before the start");
            c.input.push_back(parseInput(t, value, lineNo));
            boundaries.emplace_back(t, lineNo);
            inputs.emplace_back(t, lineNo);
            if (c.input.back().kind == InputEvent::Mouse)
                boundaries.emplace_back(t + c.input.back().seconds, lineNo);
        } else if (key == "engine") {
            if (value == "command") c.engine = Config::Command;
            else if (value == "godot") c.engine = Config::Godot;
            else fail(lineNo, "engine must be 'command' or 'godot'");
        } else if (key == "rates") {
            c.rates.clear();
            for (const auto& w : splitWords(value)) c.rates.push_back(whole(w, lineNo, 1, 10000));
            std::sort(c.rates.begin(), c.rates.end());
            c.rates.erase(std::unique(c.rates.begin(), c.rates.end()), c.rates.end());
            if (c.rates.size() < 2) fail(lineNo, "at least two different rates are needed");
        } else if (key == "reference") {
            c.reference = whole(value, lineNo, 1, 10000);
            referenceSet = true;
        } else if (key == "timeout") {
            c.timeout = positive(value, lineNo);
            if (c.timeout > 1e6) fail(lineNo, "must be at most 1000000");
        }
        else if (key == "jobs") c.jobs = whole(value, lineNo, 1, 64);
        else if (key == "command") c.command = splitCommand(value);
        else if (key == "godot") c.godot = value;
        else if (key == "project") c.project = std::string(value);
        else if (key == "scene") c.scene = value;
        else if (key == "seconds") {
            c.seconds = positive(value, lineNo);
            boundaries.emplace_back(c.seconds, lineNo);
        } else if (key == "window") {
            const auto w = splitWords(value);
            if (w.size() != 2) fail(lineNo, "window needs a width and a height");
            c.width = whole(w[0], lineNo, 1, 16384);
            c.height = whole(w[1], lineNo, 1, 16384);
        } else if (key == "seed") c.seed = whole(value, lineNo, 0, 2147483647);
        else if (key == "find_script") {
            if (value != "yes" && value != "no") fail(lineNo, "find_script must be 'yes' or 'no'");
            c.findScript = value == "yes";
        }
        else fail(lineNo, "unknown setting '" + plain(key) + "'");
    }

    if (std::find(c.rates.begin(), c.rates.end(), c.reference) == c.rates.end()) {
        if (referenceSet) throw ConfigError("the reference rate is not in the list of rates");
        c.reference = c.rates.front();
    }
    if (c.engine == Config::Command) {
        for (const char* key : {"project", "godot", "scene", "seconds", "window", "seed", "find_script"})
            if (const auto it = set.find(key); it != set.end())
                fail(it->second, "'" + it->first + "' only works with engine = godot");
        if (c.command.empty()) throw ConfigError("[run] needs a command");
        if (std::none_of(c.command.begin(), c.command.end(), [](const std::string& w) {
                return w.find("{fps}") != std::string::npos;
            }))
            throw ConfigError("the command has no {fps}, so every run would use the same frame rate");
        if (!c.watch.empty() || !c.input.empty())
            throw ConfigError("[watch] and [input] only work with engine = godot");
    } else {
        if (const auto it = set.find("command"); it != set.end())
            fail(it->second, "'command' only works with engine = command");
        if (c.seconds <= 0) throw ConfigError("[run] needs seconds for engine = godot");
        if (c.seconds * c.rates.back() > kMostFrames)
            fail(set.at("seconds"), "that is more than " + std::to_string(kMostFrames) + " frames at " + std::to_string(c.rates.back()) + " FPS");
        for (const auto& [t, line] : boundaries) requireFrameBoundary(t, c.rates, line);
        for (const auto& [t, line] : inputs)
            if (t > c.seconds - 1e-6) fail(line, "the scenario is over by then");
        std::stable_sort(c.input.begin(), c.input.end(),
                         [](const InputEvent& a, const InputEvent& b) { return a.t < b.t; });
    }
    return c;
}

Config loadConfig(const std::filesystem::path& file) {
    // Linux opens a folder like a file.
    if (std::filesystem::is_directory(file)) throw ConfigError("that is a folder");
    std::ifstream in(file, std::ios::binary);
    if (!in) throw ConfigError("can't open the file");
    // A file such as /dev/zero has no end.
    std::string all(kLargestScenario + 1, '\0');
    in.read(all.data(), static_cast<std::streamsize>(all.size()));
    if (in.bad()) throw ConfigError("can't read the file");
    all.resize(static_cast<std::size_t>(in.gcount()));
    if (all.size() > kLargestScenario) throw ConfigError("the file is larger than 1 MB");
    auto dir = std::filesystem::absolute(file).parent_path();
    return parseConfig(all, dir);
}

}  // namespace rsfr
