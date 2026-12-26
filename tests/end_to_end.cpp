// SPDX-License-Identifier: GPL-3.0-or-later
//
// Runs the real program on the example game. Started again by itself with
// --fake, it plays a game that misbehaves.
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>

#include "check.h"
#include "child_process.h"

namespace fs = std::filesystem;

namespace {

int fake(const std::string& how, int fps) {
    if (how == "crash") {
        std::puts("assertion failed: player != null");
        return 9;
    }
    if (how == "hang") std::this_thread::sleep_for(std::chrono::seconds(60));
    if (how == "cut") {
        std::printf("rsfr t=0.5 frame=%d v=1\nrsfr t=1 frame=%d v=-74.5", fps / 2, fps);
        return 0;
    }
    if (how == "cut-log") {
        std::printf("[1]LogTemp: rsfr t=0.5 frame=%d v=1\n[2]LogTemp: rsfr t=1 frame=%d v=-7", fps / 2, fps);
        return 0;
    }
    if (how == "log") {
        for (int n = 1; n <= fps; ++n)
            std::printf("[2026.12.25-19.05.22:407][%3d]LogTemp: rsfr t=%.6f frame=%d v=%d\n", n % 1000,
                        double(n) / fps, n, n);
        return 0;
    }
    const int real = how == "ignores-rate" ? 60 : fps;
    for (int n = 1; n <= real; ++n) std::printf("rsfr t=%.6f frame=%d v=%d\n", double(n) / real, n, n / real);
    return 0;
}

struct Outcome {
    int code = -1;
    std::string text;
};

std::string tool, self, turret;
fs::path dir;

Outcome run(const std::string& scenario, const std::string& extra = "") {
    std::ofstream(dir / "test.rsfr") << "[run]\n" << scenario << "\n";
    std::vector<std::string> command{tool, "test.rsfr"};
    if (!extra.empty()) command = {tool, "--json", extra, "test.rsfr"};
    Outcome o;
    const auto r = rsfr::runProcess(command, dir, {}, 60, [&](std::string_view l) {
        o.text += std::string(l) + "\n";
    });
    o.code = r.exitCode;
    return o;
}

bool has(const Outcome& o, const std::string& part) {
    if (o.text.find(part) != std::string::npos) return true;
    std::printf("missing '%s' in:\n%s\n", part.c_str(), o.text.c_str());
    return false;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc == 4 && std::string(argv[1]) == "--fake") return fake(argv[2], std::atoi(argv[3]));
    if (argc < 3) return 2;
    tool = fs::absolute(argv[1]).string();
    turret = "\"" + fs::absolute(argv[2]).string() + "\"";
    self = "\"" + fs::absolute(argv[0]).string() + "\"";
    dir = fs::temp_directory_path() / "rsframerate end to end";
    fs::create_directories(dir);

    // A name that few Windows code pages can write.
    const fs::path name = fs::path(argv[2]).filename(), folder = "\u015feker \u00f6l\u00e7\u00fcm";
    fs::create_directories(dir / folder);
    fs::copy_file(argv[2], dir / folder / name, fs::copy_options::overwrite_existing);
    auto o = run("command = \"" + (folder / name).string() + "\" {fps}");
    CHECK(o.code == 0 && has(o, "4 same"));

    o = run("command = " + turret + " {fps}");
    CHECK(o.code == 0 && has(o, "0 different, 0 not checked, 4 same"));

    o = run("jobs = 4\ncommand = " + turret + " {fps} --buggy", "out.json");
    CHECK(o.code == 1 && has(o, "DIFFERENT    heading") && has(o, "DIFFERENT    health"));
    CHECK(has(o, "SAME         shots") && fs::file_size(dir / "out.json") > 100);

    o = run("command = " + self + " --fake crash {fps}");
    CHECK(o.code == 2 && has(o, "exit code 9") && has(o, "player != null"));

    o = run("timeout = 0.5\ncommand = " + self + " --fake hang {fps}");
    CHECK(o.code == 2 && has(o, "still running after 0.5 s"));

    o = run("command = " + self + " --fake ignores-rate {fps}");
    CHECK(o.code == 2 && has(o, "asked for 144 FPS but the game ran at 60.0"));

    o = run("command = " + self + " --fake cut {fps}");
    CHECK(o.code == 2 && has(o, "stops in the middle of a line"));

    o = run("command = " + self + " --fake cut-log {fps}");
    CHECK(o.code == 2 && has(o, "stops in the middle of a line"));

    // The lines come out of an engine's log. v counts frames, so it has to differ.
    o = run("command = " + self + " --fake log {fps}");
    CHECK(o.code == 1 && has(o, "DIFFERENT    v") && has(o, "0 not checked"));

    o = run("command = no-such-game-here {fps}");
    CHECK(o.code == 2 && has(o, "can't start no-such-game-here"));

    fs::remove_all(dir);
    if (failures == 0) std::puts("ok");
    return failures == 0 ? 0 : 1;
}
