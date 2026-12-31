// SPDX-License-Identifier: GPL-3.0-or-later
#include "scan.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <map>
#include <set>
#include <stdexcept>
#include <vector>

#include "compare.h"
#include "judge.h"
#include "report.h"
#include "runner.h"
#include "text.h"

namespace rsfr {
namespace {

constexpr int kPerGroup = 3;  // lines for values that only differ in the node

}  // namespace

// Player:position becomes player, Player:health becomes player_health.
std::string shortName(const std::string& path, std::set<std::string>& used) {
    const auto colon = path.rfind(':');
    std::string node = path.substr(0, colon);
    node = node.substr(node.rfind('/') + 1);
    const std::string property = path.substr(colon + 1);
    std::string raw = node == "." ? property : property == "position" ? node : node + "_" + property;
    std::string name;
    for (const unsigned char c : raw) {
        if (std::isalnum(c) || c >= 0x80) name += static_cast<char>(std::tolower(c));
        else if (!name.empty() && name.back() != '_') name += '_';
    }
    while (!name.empty() && name.back() == '_') name.pop_back();
    if (name.empty() || name == "t" || name == "frame") name = "value_" + name;
    std::string unique = name;
    for (int i = 2; !used.insert(unique).second; ++i) unique = name + "_" + std::to_string(i);
    return unique;
}

int rank(const Finding& f) {
    switch (f.verdict) {
        case Finding::Different:
            switch (f.growth) {
                case Growth::Shrinks:
                case Growth::Late: return 2;
                case Growth::Unclear:
                case Growth::Once: return 1;
                default: return 0;
            }
        case Finding::Same: return 3;
        case Finding::Still: return 4;
        case Finding::NotChecked: break;
    }
    return 5;
}

namespace {

std::string numbers(const std::vector<double>& v) {
    std::string out;
    for (const double x : v) out += " " + word(x);
    return out;
}

}  // namespace

std::map<std::string, std::string> scannedGroups(const std::vector<Recording>& runs, Config& config) {
    std::map<std::string, std::string> groups;
    for (const auto& run : runs) groups.insert(run.scanned.begin(), run.scanned.end());
    for (const auto& [path, group] : groups)
        if (path.ends_with(":rotation"))
            config.allow.try_emplace(path, parseAllowance("1% radians"));
    return groups;
}

Sorted sortValues(const Report& report, const std::map<std::string, std::string>& groups) {
    // One for each property. A vector is as bad as its worst component,
    // and a component that stands still doesn't matter when another one moves.
    std::map<std::string, Moved> byPath;
    for (const auto& f : report.findings) {
        std::string path = f.name;
        if (!groups.contains(path)) path = path.substr(0, path.rfind('.'));
        const auto group = groups.find(path);
        if (group == groups.end()) continue;
        auto [it, added] = byPath.try_emplace(path, Moved{path, group->second, f});
        if (added) continue;
        Finding& worst = it->second.finding;
        if (worst.verdict == Finding::NotChecked) continue;
        if (f.verdict == Finding::NotChecked || rank(f) < rank(worst)) worst = f;
    }
    Sorted out;
    out.found = byPath.size();
    for (auto& [path, c] : byPath) {
        if (c.finding.verdict == Finding::NotChecked) ++out.unreliable;
        else if (c.finding.verdict != Finding::Still) out.moved.push_back(std::move(c));
    }
    std::stable_sort(out.moved.begin(), out.moved.end(), [](const Moved& a, const Moved& b) {
        return rank(a.finding) < rank(b.finding);
    });
    return out;
}

std::string scan(Config config) {
    if (config.engine != Config::Godot) throw std::runtime_error("scan needs engine = godot");
    config.scan = true;
    config.watch.clear();

    auto runs = runAll(config);
    const auto groups = scannedGroups(runs, config);
    const Report report = judge(config, runs);
    if (!report.problems.empty()) throw std::runtime_error(report.problems.front());
    const auto [found, unreliable, moved] = sortValues(report, groups);

    std::string rates;
    for (const int r : config.rates) rates += (rates.empty() ? "" : "/") + std::to_string(r);
    std::string out = "# " + std::to_string(found) + " values found, " +
                      std::to_string(moved.size()) + " of them moved.\n";
    if (unreliable > 0)
        out += "# " + std::to_string(unreliable) +
               " left out: they change from run to run, depend on random numbers, or don't exist at every rate.\n";
    for (const auto& line : disagreementNote(report)) out += "# " + line + "\n";
    if (moved.empty()) return out + "# Nothing to watch. Does the scenario need [input]?\n";

    out += "[watch]\n";
    std::set<std::string> used;
    std::map<std::string, int> shown, hidden;
    std::string angles;
    bool anyDifferent = false, sameTitle = false;
    for (const auto& c : moved) {
        const bool different = c.finding.verdict == Finding::Different;
        const std::string key = c.group + (different ? "!" : "");
        if (++shown[key] > kPerGroup) {
            ++hidden[key];
            continue;
        }
        if (different && !anyDifferent)
            out += "# The frame rate changes these. The numbers are for " + rates + " FPS.\n";
        if (!different && !sameTitle) {
            out += "# These are the same at every rate.\n";
            sameTitle = true;
        }
        anyDifferent = anyDifferent || different;
        const std::string name = shortName(c.path, used);
        if (different && !c.finding.atFirst.empty())
            out += "# at " + word(c.finding.at.t) + " s:" + numbers(c.finding.atFirst) + "\n";
        out += name + " = " + plain(c.path, 1000) + "\n";
        if (c.path.ends_with(":rotation")) angles += name + " = 1% radians\n";
    }
    for (const auto& [key, n] : hidden) {
        const auto like = std::find_if(moved.begin(), moved.end(), [&](const Moved& c) {
            return c.group + (c.finding.verdict == Finding::Different ? "!" : "") == key;
        });
        out += "# " + std::to_string(n) + " more like " + plain(like->path, 1000) + "\n";
    }
    if (!angles.empty()) out += "\n[allow]\n" + angles;
    return out;
}

}  // namespace rsfr
