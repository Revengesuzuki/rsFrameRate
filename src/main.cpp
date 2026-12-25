// SPDX-License-Identifier: GPL-3.0-or-later
#include <cstdio>
#include <fstream>
#include <string>
#include <vector>

#include "config.h"
#include "report.h"
#include "runner.h"
#include "scan.h"

namespace {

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
        std::fprintf(stderr, "%s: %s\n", file.c_str(), e.what());
        return 2;
    }
}

}  // namespace

int main(int argc, char** argv) {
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
            std::fprintf(stderr, "unknown option %s\n\n%s", a.c_str(), kUsage);
            return 2;
        } else files.push_back(a);
    }
    if (files.empty()) {
        std::fputs(kUsage, stderr);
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
            std::printf("%s:%s FPS, two runs each, compared with %d FPS\n", file.c_str(),
                        rates.c_str(), config.reference);
            std::fflush(stdout);
            auto runs = rsfr::runAll(config);
            report = rsfr::compareRuns(config, runs);
            if (config.engine == rsfr::Config::Godot && report.count(rsfr::Finding::Different) > 0) {
                for (auto& r : rsfr::runOtherSeeds(config)) runs.push_back(std::move(r));
                report = rsfr::compareRuns(config, runs);
            }
        } catch (const std::exception& e) {
            report.problems.push_back(file + ": " + e.what());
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
            std::fprintf(stderr, "can't write %s\n", jsonFile.c_str());
            unchecked = true;
        }
    }
    return different ? 1 : unchecked ? 2 : 0;
}
