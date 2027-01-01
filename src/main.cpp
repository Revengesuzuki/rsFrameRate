// SPDX-License-Identifier: GPL-3.0-or-later
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "child_process.h"
#include "config.h"
#include "judge.h"
#include "project.h"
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
    "       rsframerate project [--godot FILE] [--seconds N] [--scenes PATTERN]... [--jobs N] [--json FILE] FOLDER\n"
    "       rsframerate record [--godot FILE] [--scene FILE] [--seconds N] [--save FILE] [--jobs N] [--json FILE]\n"
    "                          [--no-window] FOLDER\n"
    "       rsframerate --version\n"
    "\n"
    "Runs each scenario at several frame rates and compares the values it reports.\n"
    "Exit code: 0 all the same, 1 something differs, 2 something was not checked.\n"
    "\n"
    "scan plays a Godot scenario and prints [watch] lines for the values that moved.\n"
    "Its exit code is 0 whatever it finds, or 2 when the scenario could not run.\n"
    "\n"
    "project plays every scene of a Godot project without a scenario, in a copy, and\n"
    "names the scripts that depend on the frame rate.\n"
    "Exit code: 0 none found, 1 at least one, 2 no scene could be judged.\n"
    "\n"
    "record opens a copy of a Godot game in a window. You play, close it, and get a scenario\n"
    "with what you pressed there. It is compared at 60 and 240 FPS, with the same exit codes.\n"
    "--no-window is for tests: only what the game sends to itself is recorded.\n";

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

bool refused(const std::string& jsonFile) {
    if (jsonFile.empty() || mayReplace(jsonFile)) return false;
    std::fprintf(stderr, "%s is not a report of rsframerate, so --json does not replace it\n", shown(jsonFile).c_str());
    return true;
}

bool writeJson(const std::string& file, const std::string& json) {
    if (file.empty()) return true;
    if (refused(file)) return false;  // it may be new since the beginning
    std::ofstream out(file, std::ios::binary);
    out << "[" << json << "]\n";
    if (out.flush()) return true;
    std::fprintf(stderr, "can't write %s\n", rsfr::plain(file, kLongPath).c_str());
    return false;
}

int wrongOption(const std::string& text) {
    std::fprintf(stderr, "%s\n\n%s", rsfr::plain(text).c_str(), kUsage);
    return 2;
}

int runProject(int argc, char** argv) {
    rsfr::ProjectOptions options;
    std::string jsonFile;
    for (int i = 2; i < argc; ++i) {
        const std::string a = argv[i];
        if (!a.starts_with("-")) {
            if (!options.folder.empty() || a.empty()) return wrongOption("project takes one folder");
            options.folder = a;
            continue;
        }
        if (a != "--godot" && a != "--seconds" && a != "--scenes" && a != "--jobs" && a != "--json") return wrongOption("unknown option " + a);
        if (i + 1 >= argc) return wrongOption(a + " needs a value");
        const std::string value = argv[++i];
        const auto number = rsfr::toNumber(value);
        if (a == "--godot") options.godot = value;
        else if (a == "--scenes") options.scenes.push_back(value);
        else if (a == "--json") jsonFile = value;
        else if (a == "--jobs") {
            if (!number || *number < 1 || *number > 64 || *number != static_cast<int>(*number)) return wrongOption("--jobs takes a whole number from 1 to 64");
            options.jobs = static_cast<int>(*number);
        } else {
            if (!number || *number < 1 || *number > 1000 || *number != static_cast<int>(*number)) return wrongOption("--seconds takes a whole number from 1 to 1000");
            options.seconds = *number;
        }
    }
    if (options.folder.empty()) return wrongOption("project needs a folder");
    if (refused(jsonFile)) return 2;
    const std::string folder = options.folder.string();
    try {
        const auto report = rsfr::checkProject(options, [](const std::string& line) {
            std::fprintf(stderr, "    %s\n", rsfr::plain(line, kLongPath).c_str());
        });
        std::printf("%s: every scene for %g s at %d and %d FPS\n%s", shown(folder).c_str(), report.seconds, report.rates.front(), report.rates.back(),
                    rsfr::projectText(report).c_str());
        return writeJson(jsonFile, rsfr::projectJson(report, folder)) ? report.exitCode() : 2;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "%s: %s\n", shown(folder).c_str(), rsfr::plain(e.what(), kLongPath).c_str());
        return 2;
    }
}

int runRecord(int argc, char** argv) {
    rsfr::RecordOptions options;
    std::string jsonFile, saveFile;
    for (int i = 2; i < argc; ++i) {
        const std::string a = argv[i];
        if (!a.starts_with("-")) {
            if (!options.folder.empty() || a.empty()) return wrongOption("record takes one folder");
            options.folder = a;
            continue;
        }
        if (a == "--no-window") {
            options.window = false;
            continue;
        }
        if (a != "--godot" && a != "--seconds" && a != "--scene" && a != "--save" && a != "--jobs" && a != "--json") return wrongOption("unknown option " + a);
        if (i + 1 >= argc) return wrongOption(a + " needs a value");
        const std::string value = argv[++i];
        const auto number = rsfr::toNumber(value);
        if (a == "--godot") options.godot = value;
        else if (a == "--scene") options.scene = value;
        else if (a == "--save") saveFile = value;
        else if (a == "--json") jsonFile = value;
        else if (!number || *number < 1 || *number > (a == "--jobs" ? 64 : 600) || *number != static_cast<int>(*number))
            return wrongOption(a + " takes a whole number from 1 to " + (a == "--jobs" ? "64" : "600"));
        else if (a == "--jobs") options.jobs = static_cast<int>(*number);
        else options.seconds = *number;
    }
    if (options.folder.empty()) return wrongOption("record needs a folder");
    if (const auto place = [](const std::string& file) { return std::filesystem::absolute(file).lexically_normal(); };
        !saveFile.empty() && !jsonFile.empty() && place(saveFile) == place(jsonFile))
        return wrongOption("--save and --json need two files");
    if (refused(jsonFile)) return 2;
    std::error_code ignored;
    if (!saveFile.empty() && std::filesystem::exists(std::filesystem::symlink_status(saveFile, ignored))) {
        std::fprintf(stderr, "%s is already there, and --save replaces no file\n", shown(saveFile).c_str());
        return 2;
    }
    const std::string folder = options.folder.string();
    try {
        const auto report = rsfr::recordProject(options, [](const std::string& line) {
            std::fprintf(stderr, "    %s\n", rsfr::plain(line, kLongPath).c_str());
        });
        bool saved = false;
        if (!saveFile.empty()) {
            // Somebody may have made the file in the meantime.
            if (std::FILE* out = std::fopen(saveFile.c_str(), "wbx")) {
                saved = std::fputs(report.scenario.c_str(), out) >= 0;
                saved = std::fclose(out) == 0 && saved;
            }
            if (!saved) std::fprintf(stderr, "can't write %s, so the scenario is here\n", shown(saveFile).c_str());
        }
        if (!saved) std::printf("%s\n", report.scenario.c_str());
        std::printf("%s", rsfr::recordText(report).c_str());
        if (saved) std::printf("The scenario is in %s. Keep it in the project folder, and rsframerate plays it again.\n", shown(saveFile).c_str());
        const bool wrote = writeJson(jsonFile, rsfr::recordJson(report, folder));
        return wrote && (saved || saveFile.empty()) ? report.project.exitCode() : 2;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "%s: %s\n", shown(folder).c_str(), rsfr::plain(e.what(), kLongPath).c_str());
        return 2;
    }
}

}  // namespace

int main(int argc, char** argv) {
    rsfr::openStandardStreams();
    rsfr::stopGamesOnSignals();
    const std::string word = argc > 1 ? argv[1] : "";
    std::error_code ignored;
    // A scenario may have such a name, too.
    if ((word == "scan" || word == "project" || word == "record") && (argc > 2 || !std::filesystem::exists(word, ignored))) {
        if (argc > 2 && (std::string(argv[2]) == "--help" || std::string(argv[2]) == "-h")) {
            std::fputs(kUsage, stdout);
            return 0;
        }
        if (word == "project") return runProject(argc, argv);
        if (word == "record") return runRecord(argc, argv);
        if (argc == 3) return runScan(argv[2]);
        return wrongOption("scan takes one scenario");
    }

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
        if (a == "--json" && i + 1 >= argc) return wrongOption("--json needs a value");
        if (a == "--json") jsonFile = argv[++i];
        else if (a.starts_with("-")) return wrongOption("unknown option " + a);
        else files.push_back(a);
    }
    if (files.empty()) {
        std::fputs(kUsage, stderr);
        return 2;
    }
    if (refused(jsonFile)) return 2;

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
    if (!writeJson(jsonFile, json)) unchecked = true;
    return different ? 1 : unchecked ? 2 : 0;
}
