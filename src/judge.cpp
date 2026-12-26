// SPDX-License-Identifier: GPL-3.0-or-later
#include "judge.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <string>

#include "runner.h"

namespace fs = std::filesystem;

namespace rsfr {
namespace {

// Places in the project's scripts that make a generator. One in a local or static
// variable can't be found while the game runs. A file that sets a seed is left out.
std::vector<std::string> generatorLines(const fs::path& project) {
    std::vector<std::string> out;
    std::error_code ignored;
    fs::recursive_directory_iterator it(project, fs::directory_options::skip_permission_denied, ignored), end;
    for (; it != end; it.increment(ignored)) {
        const fs::path& path = it->path();
        if (path.filename().string().starts_with('.')) {
            it.disable_recursion_pending();
            continue;
        }
        if (path.extension() != ".gd" || !it->is_regular_file(ignored)) continue;
        std::vector<int> lines;
        bool seeded = false;
        int number = 0;
        std::ifstream in(path, std::ios::binary);
        for (std::string line; !seeded && std::getline(in, line);) {
            ++number;
            line.resize(std::min(line.find('#'), line.size()));
            std::erase_if(line, [](char c) { return c == ' ' || c == '\t'; });
            seeded = line.find(".seed=") != std::string::npos;
            if (line.find("RandomNumberGenerator.new()") != std::string::npos) lines.push_back(number);
        }
        if (seeded) continue;
        const std::string name = "res://" + path.lexically_relative(project).generic_string();
        for (const int n : lines) out.push_back(name + ":" + std::to_string(n));
    }
    std::sort(out.begin(), out.end());
    return out;
}

}  // namespace

Report judge(const Config& config, std::vector<Recording>& runs) {
    Report report = compareRuns(config, runs);
    if (config.engine != Config::Godot) return report;
    if (report.count(Finding::Different) > 0) {
        for (auto& r : runOtherSeeds(config)) runs.push_back(std::move(r));
        report = compareRuns(config, runs);
    }
    if (report.runsDisagree() && report.newSeeds.empty())
        report.generators = generatorLines((config.dir / config.project).lexically_normal());
    return report;
}

}  // namespace rsfr
