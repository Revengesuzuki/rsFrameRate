// SPDX-License-Identifier: GPL-3.0-or-later
#include "judge.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <regex>
#include <set>
#include <string>

#include "cause.h"
#include "runner.h"
#include "temp_dir.h"
#include "text.h"

namespace fs = std::filesystem;

namespace rsfr {
namespace {

// The probe knows this number too. The first six and the next six each cover the whole range for every place, so that a mistake
// that shows in a sixth of it can't stay hidden.
constexpr int kDealsAgain = 12;

struct Lines {
    std::vector<std::string> generators, clocks;
};

// Lines that set the seed of a generator or a noise from the clock, directly or through a
// variable. seed() is not one of them, because the probe sees what that one does.
class ClockSeeds {
public:
    bool add(const std::string& line) {
        static const std::regex set(R"(\.(?:seed\s*=(?!=)|set_seed\s*\()(.*))");
        static const std::regex keep(R"(^(\s*)(var\s+)?(\w+)\s*(?::\s*\w*\s*)?=(?!=))");
        if (line.starts_with("func ") || line.starts_with("static func ")) locals.clear();
        const bool clock = line.find("Time.get_") != std::string::npos || line.find("OS.get_ticks") != std::string::npos;
        std::smatch m;
        if (line.find("seed") != std::string::npos && std::regex_search(line, m, set)) {
            if (clock) return true;
            const std::string value = m[1];
            return uses(value, locals) || uses(value, members);
        }
        if (clock && std::regex_search(line, m, keep))
            (m[1].length() > 0 && m[2].matched ? locals : members).insert(m[3]);
        return false;
    }

private:
    static bool uses(const std::string& text, const std::set<std::string>& names) {
        static const std::regex word(R"([A-Za-z_]\w*)");
        for (std::sregex_iterator it(text.begin(), text.end(), word), end; it != end; ++it)
            if (names.contains(it->str())) return true;
        return false;
    }
    std::set<std::string> locals, members;
};

// Places in the project's scripts that make a generator. One in a local or static
// variable can't be found while the game runs. A file that sets a seed is left out,
// unless the seed comes from the clock.
Lines randomLines(const fs::path& folder) {
    const fs::path project = longPath(folder);
    std::vector<fs::path> files;
    std::error_code ignored;
    fs::recursive_directory_iterator it(project, fs::directory_options::skip_permission_denied, ignored), end;
    for (; it != end; it.increment(ignored)) {
        const fs::path& path = it->path();
        if (path.filename().string().starts_with('.')) {
            it.disable_recursion_pending();
            continue;
        }
        if (path.extension() == ".gd" && it->is_regular_file(ignored)) files.push_back(path);
    }
    std::sort(files.begin(), files.end());
    Lines out;
    for (const fs::path& path : files) {
        const std::string name = "res://" + path.lexically_relative(project).generic_string() + ":";
        std::vector<std::string> made;
        ClockSeeds clock;
        bool seeded = false;
        int number = 0;
        std::ifstream in(path, std::ios::binary);
        for (std::string line; std::getline(in, line);) {
            const std::string place = name + std::to_string(++number);
            line.resize(std::min({line.find('#'), line.size(), std::size_t{1000}}));
            if (clock.add(line)) out.clocks.push_back(place);
            std::erase_if(line, [](char c) { return c == ' ' || c == '\t'; });
            seeded = seeded || line.find(".seed=") != std::string::npos;
            if (line.find("RandomNumberGenerator.new()") != std::string::npos) made.push_back(place);
        }
        if (!seeded) out.generators.insert(out.generators.end(), made.begin(), made.end());
    }
    return out;
}

Report judgeRuns(const Config& all, std::vector<Recording>& runs) {
    Report report = compareRuns(all, runs);
    // From here on only the values with a difference matter, and the other parts of their vectors.
    Config config = all;
    for (const Finding& f : report.findings)
        if (f.verdict == Finding::Different || (f.verdict == Finding::NotChecked && !f.runsDisagree)) {
            config.keep.insert(f.name);
            const auto dot = f.name.size() < 2 ? 0 : f.name.size() - 2;
            if (f.name.substr(dot) == ".x" || f.name.substr(dot) == ".y" || f.name.substr(dot) == ".z")
                for (const char* part : {".x", ".y", ".z"}) config.keep.insert(f.name.substr(0, dot) + part);
        }
    // With other random numbers a game may never end, and then the next ones may not either.
    const auto hung = [&] { return std::any_of(runs.begin(), runs.end(), [](const Recording& r) { return r.hung; }); };
    if (config.engine != Config::Godot) return report;
    if (const auto rates = movedChanges(config, runs); report.count(Finding::Different) > 0 && !rates.empty()) {
        for (auto& r : runMovedChanges(config, runs, rates)) runs.push_back(std::move(r));
        report = compareRuns(config, runs);
    }
    if (report.count(Finding::Different) > 0) {
        for (auto& r : runOtherSeeds(config)) runs.push_back(std::move(r));
        report = compareRuns(config, runs);
        // Two deals, because one may just miss what the rate changes. The second one only when
        // the first one explains something, and the next way only when something is left.
        const auto count = [&](bool Finding::*what) {
            return std::count_if(report.findings.begin(), report.findings.end(), [&](const Finding& f) { return f.*what; });
        };
        const bool draws = std::any_of(runs.begin(), runs.end(), [](const Recording& r) { return r.repeat < 2 && r.drawn > 0; });
        if (draws || count(&Finding::random) > 0)
            for (int deal = 0; deal < 6 && !hung(); ++deal) {
                const auto before = count(&Finding::dealt);
                if (deal > 0 && deal % 2 == 0 && report.count(Finding::Different) == 0 && count(&Finding::random) == before) break;
                for (auto& r : runDealt(config, deal)) runs.push_back(std::move(r));
                report = compareRuns(config, runs);
                if (deal % 2 == 0 && count(&Finding::dealt) == before) ++deal;
            }
        // Only now, because these runs cost as much as a pair of deals and only matter for what is left.
        if (count(&Finding::open) + count(&Finding::dealt) > 0 && !hung())
            for (const int deal : {kHeld - kDealt, kHeld - kDealt + 1}) {
                for (auto& r : runDealt(config, deal)) runs.push_back(std::move(r));
                if (std::any_of(runs.begin(), runs.end(), [](const Recording& r) { return r.repeat >= kHeld && (!r.error.empty() || !r.loose.empty()); })) break;
                report = compareRuns(config, runs);
            }
        // Two deals may agree by luck. Two rates are enough to look for numbers with which they don't.
        for (int again = 0; again < kDealsAgain && !hung(); ++again) {
            std::set<std::pair<int, int>> deals;
            for (const Finding& f : report.findings)
                if (f.dealt) deals.insert({f.deal, f.doubtful});
            if (deals.empty()) break;
            for (auto& r : runMoreDeals(config, again, deals)) runs.push_back(std::move(r));
            report = compareRuns(config, runs);
        }
        // Eight seeds, and for some values eight more.
        for (int played = 0; !hung();) {
            int missing = 0;
            for (const Finding& f : report.findings)
                if (f.open) missing = std::max(missing, runsMissing(f.name, config, runs));
            // The second time only for all eight. A run with an error is not played again.
            if (missing == 0 || played >= 2 * kSpreadRuns - 1 || (played > 0 && missing < kSpreadRuns)) break;
            for (auto& r : runMoreSeeds(config, played, missing)) runs.push_back(std::move(r));
            played += missing;
            report = compareRuns(config, runs);
        }
        // What was still open then stays open.
        if (hung())
            for (Finding& f : report.findings)
                if (f.verdict == Finding::Different && f.open) {
                    Finding unknown;
                    unknown.name = f.name;
                    unknown.random = unknown.open = true;
                    unknown.reason = "with other random numbers a run did not end within " + word(config.timeout) + " s, so nothing shows that the frame rate matters";
                    f = std::move(unknown);
                }
        sortFindings(config, report);
    }
    if (report.runsDisagree() && report.newSeeds.empty() && !report.clockedScale) {
        auto lines = randomLines((config.dir / config.project).lexically_normal());
        report.generators = std::move(lines.generators);
        report.clockSeeds = std::move(lines.clocks);
    }
    return report;
}

// What two runs with the same seeds say about the values on which the others disagreed. What
// the others are sure about stays, and a difference is always worth more.
void addFixedSeeds(const Config& config, Report& report, const Report& fixed) {
    bool any = false;
    for (const Finding& f : fixed.findings) {
        const auto old = std::find_if(report.findings.begin(), report.findings.end(), [&](const Finding& o) { return o.name == f.name; });
        if (old == report.findings.end() || f.runsDisagree) continue;
        if (f.verdict == Finding::NotChecked && !old->runsDisagree) continue;
        if (old->verdict != Finding::NotChecked && (old->verdict == Finding::Different || f.verdict != Finding::Different)) continue;
        *old = f;
        old->seedsFixed = any = true;
    }
    if (!any) return;
    if (!fixed.sceneChanges.empty()) report.sceneChanges = fixed.sceneChanges;
    if (!fixed.timeScales.empty()) report.timeScales = fixed.timeScales;
    report.drawn = fixed.drawn;
    report.reads = fixed.reads;
    sortFindings(config, report);
}

}  // namespace

Report judge(const Config& config, std::vector<Recording>& runs) {
    Report report = judgeRuns(config, runs);
    if (report.runsDisagree() && (!report.newSeeds.empty() || !report.generators.empty())) {
        Config fixed = config;
        fixed.fixSeeds = true;
        auto again = runAll(fixed);
        addFixedSeeds(config, report, judgeRuns(fixed, again));
    }
    findCauses(config, report);
    return report;
}

}  // namespace rsfr
