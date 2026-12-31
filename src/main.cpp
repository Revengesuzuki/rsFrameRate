// SPDX-License-Identifier: GPL-3.0-or-later
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "child_process.h"
#include "config.h"
#include "judge.h"
#include "report.h"
#include "runner.h"
#include "scan.h"
#include "text.h"

namespace {

constexpr std::size_t kLongPath = 10000;

// GitHub takes a line that begins with :: for a command.
std::string shown(const std::string& file) { return (file.starts_with("::") ? "./" : "") + rsfr::plain(file, kLongPath); }

constexpr const char* kUsage =
    "usage: rsframerate [--json FILE] SCENARIO...\n"
    "       rsframerate scan SCENARIO\n"
    "       rsframerate --version\n"
    "\n"
    "Runs each scenario at several frame rates and compares the values it reports.\n"
    "Exit code: 0 all the same, 1 something differs, 2 something was not checked.\n"
    "\n"
    "scan plays a Godot scenario and prints [watch] lines for the values that moved.\n"
    "Its exit code is 0 whatever it finds, or 2 when the scenario could not run.\n";

int runScan(const std::string& file) {
    try {
        std::fputs(rsfr::scan(rsfr::loadConfig(file)).c_str(), stdout);
        return 0;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "%s: %s\n", shown(file).c_str(), rsfr::plain(e.what(), kLongPath).c_str());
        return 2;
    }
}

// `rsframerate --json a.rsfr b.rsfr` would replace a scenario with the report. Only a file that this program wrote
// is replaced, and one without anything in it.
bool mayReplace(const std::string& file) {
    std::error_code ignored;
    if (!std::filesystem::is_regular_file(file, ignored)) return true;
    std::ifstream in(file, std::ios::binary);
    const std::string mine = "[{\"tool\":\"rsframerate\"";
    std::string start(mine.size(), ' ');
    in.read(start.data(), static_cast<std::streamsize>(start.size()));
    return in.gcount() == 0 ? in.eof() : start == mine;
}

}  // namespace

int main(int argc, char** argv) {
    rsfr::openStandardStreams();
    rsfr::stopGamesOnSignals();
    if (argc == 3 && std::string(argv[1]) == "scan") return runScan(argv[2]);

    std::vector<std::string> files;
    std::string jsonFile;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--version") {
            std::puts("rsframerate " RSFR_VERSION);
            return 0;
        }
        if (a == "--help" || a == "-h") {
            std::fputs(kUsage, stdout);
            return 0;
        }
        if (a == "--json" && i + 1 < argc) jsonFile = argv[++i];
        else if (a.starts_with("-")) {
            std::fprintf(stderr, "unknown option %s\n\n%s", rsfr::plain(a).c_str(), kUsage);
            return 2;
        } else files.push_back(a);
    }
    if (files.empty()) {
        std::fputs(kUsage, stderr);
        return 2;
    }
    if (!jsonFile.empty() && !mayReplace(jsonFile)) {
        std::fprintf(stderr, "%s is not a report of rsframerate, so --json does not replace it\n", shown(jsonFile).c_str());
        return 2;
    }

    bool different = false, unchecked = false;
    std::string json;
    for (const auto& file : files) {
        rsfr::Report report;
        std::string rates;
        try {
            const auto config = rsfr::loadConfig(file);
            for (const int r : config.rates) rates += " " + std::to_string(r);
            std::printf("%s:%s FPS, two runs each, compared with %d FPS\n", shown(file).c_str(),
                        rates.c_str(), config.reference);
            std::fflush(stdout);
            auto runs = rsfr::runAll(config);
            report = rsfr::judge(config, runs);
        } catch (const std::exception& e) {
            report.problems.push_back(rsfr::plain(file, kLongPath) + ": " + rsfr::plain(e.what(), kLongPath));
        }
        std::printf("%s\n", rsfr::asText(report).c_str());
        std::fflush(stdout);
        different = different || report.exitCode() == 1;
        unchecked = unchecked || report.exitCode() == 2;
        json += (json.empty() ? "" : ",\n") + rsfr::asJson(report, file);
    }
    if (!jsonFile.empty()) {
        std::ofstream out(jsonFile, std::ios::binary);
        out << "[" << json << "]\n";
        if (!out.flush()) {
            std::fprintf(stderr, "can't write %s\n", rsfr::plain(jsonFile, kLongPath).c_str());
            unchecked = true;
        }
    }
    return different ? 1 : unchecked ? 2 : 0;
}
