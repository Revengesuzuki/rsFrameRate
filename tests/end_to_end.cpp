// SPDX-License-Identifier: GPL-3.0-or-later
//
// Runs the real program on the example game. Started again by itself with
// --fake, it plays a game that misbehaves.
#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <signal.h>
#include <unistd.h>
#endif

#include "check.h"
#include "child_process.h"

namespace fs = std::filesystem;

namespace {

int fake(const std::string& how, int fps) {
#ifndef _WIN32
    if (how == "no-news") {  // some programs start others with this signal ignored
        signal(SIGCHLD, SIG_IGN);
        execl(std::getenv("RSFR_TOOL"), "rsframerate", "test.rsfr", nullptr);
    }
    if (how == "late-crash") {
        for (int n = 1; n <= fps; ++n) std::printf("rsfr t=%.6f frame=%d v=1\n", double(n) / fps, n);
        return 9;
    }
#endif
    if (how == "crash") {
        std::puts("assertion failed: player != null");
        return 9;
    }
#ifdef _WIN32
    if (how == "hang") std::ofstream("hangs.txt") << GetCurrentProcessId();
#else
    if (how == "hang") std::ofstream("hangs.txt") << getpid();
#endif
    if (how == "endless")  // one line that never ends
        for (const std::string part(1 << 16, 'x');;) std::fputs(part.c_str(), stdout);
    if (how == "flood")
        for (int n = 1;; ++n) std::printf("rsfr t=%.6f frame=%d v=%d\n", double(n) / fps, n, n);
    if (how == "long") {
        std::printf("%s\nrsfr t=1 frame=1\n", std::string(5 << 20, 'x').c_str());
        return 0;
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

Outcome run(const std::string& scenario, const std::string& extra = "", const std::vector<std::pair<std::string, std::string>>& env = {}) {
    std::ofstream(dir / "test.rsfr") << "[run]\n" << scenario << "\n";
    std::vector<std::string> command{tool, "test.rsfr"};
    if (!extra.empty()) command = {tool, "--json", extra, "test.rsfr"};
    Outcome o;
    const auto r = rsfr::runProcess(command, dir, env, 60, [&](std::string_view l) {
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

    // --json takes the place of an older report or of an empty file, but not of a scenario.
    CHECK(run("command = " + turret + " {fps}", "out.json").code == 0);
    std::ofstream(dir / "none.json").close();
    CHECK(run("command = " + turret + " {fps}", "none.json").code == 0 && fs::file_size(dir / "none.json") > 100);
    std::ofstream(dir / "other.rsfr") << "[run]\n# mine\n";
    o = run("command = " + turret + " {fps}", "other.rsfr");
    CHECK(o.code == 2 && has(o, "other.rsfr is not a report of rsframerate") && fs::file_size(dir / "other.rsfr") < 20);

    o = run("command = " + self + " --fake crash {fps}");
    CHECK(o.code == 2 && has(o, "exit code 9") && has(o, "player != null"));

    o = run("timeout = 0.5\ncommand = " + self + " --fake hang {fps}");
    CHECK(o.code == 2 && has(o, "still running after 0.5 s"));

    // When one run hangs, the others don't get to do the same.
    auto start = std::chrono::steady_clock::now();
    o = run("timeout = 2\ncommand = " + self + " --fake hang {fps}");
    CHECK(o.code == 2 && has(o, "30 FPS: still running after 2 s") && has(o, "60 FPS: not played, because another run did not end"));
    CHECK(std::chrono::steady_clock::now() - start < std::chrono::seconds(6));

    // A game that never stops printing must not fill the memory.
    o = run("timeout = 3\ncommand = " + self + " --fake endless {fps}");
    CHECK(o.code == 2 && has(o, "still running after 3 s"));
    o = run("timeout = 20\ncommand = " + self + " --fake flood {fps}");
    CHECK(o.code == 2 && has(o, "still running after 20 s, and more than 1000000 lines"));
    std::size_t longest = 0, count = 0;
    std::string last;
    rsfr::runProcess({fs::absolute(argv[0]).string(), "--fake", "long", "30"}, dir, {}, 60, [&](std::string_view l) {
        longest = std::max(longest, l.size());
        ++count;
        last = l;
    });
    CHECK(count == 2 && longest == rsfr::kLongestLine && last == "rsfr t=1 frame=1");

    const auto direct = [&](const std::string& file) {
        Outcome d;
        d.code = rsfr::runProcess({tool, file}, dir, {}, 60, [&](std::string_view l) { d.text += std::string(l) + "\n"; }).exitCode;
        return d;
    };
    fs::create_directories(dir / "folder");
    o = direct("folder");
    CHECK(o.code == 2 && has(o, "that is a folder"));
    o = direct("nothing.rsfr");
    CHECK(o.code == 2 && has(o, "can't open the file"));
    std::ofstream(dir / "large.rsfr") << "[run]\ncommand = " + turret + " {fps}\n#" << std::string(2 << 20, 'x');
    o = direct("large.rsfr");
    CHECK(o.code == 2 && has(o, "larger than 1 MB"));

#ifndef _WIN32
    // GitHub takes a line that starts with ::error:: for a command, whoever wrote it.
    for (const std::string& file : {std::string("::error::a.rsfr"), std::string("b\n::error::c\x1b[31m.rsfr")}) {
        for (const std::string& what : {"[run]\ncommand = " + turret + " {fps}\n", std::string("[run]\n::error::d")}) {
            std::ofstream(dir / file) << what;
            o = direct(file);
            Outcome scan;
            rsfr::runProcess({tool, "scan", file}, dir, {}, 60, [&](std::string_view l) { scan.text += std::string(l) + "\n"; });
            o.text += scan.text;
            CHECK(has(o, "::error::") && !o.text.starts_with("::") && o.text.find("\n::") == std::string::npos && o.text.find('\x1b') == std::string::npos);
        }
    }

    // The game has to end together with the tool, and nothing stays in the temporary folder. For Windows see below.
    std::vector<std::pair<std::string, std::string>> signals{{"TERM", "143"}};
#ifdef __linux__
    signals.push_back({"KILL", "137"});  // nobody is left who could remove the folder
#endif
    for (const auto& [sent, code] : signals) {
        std::ofstream(dir / "test.rsfr") << "[run]\njobs = 2\ncommand = " + self + " --fake hang {fps}\n";
        fs::remove(dir / "hangs.txt");
        o = Outcome{};
        rsfr::runProcess({"/bin/sh", "-c", "\"" + tool + "\" test.rsfr & sleep 1; kill -" + sent + " $!; wait $!; echo code $?; exec sleep 0.3"}, dir,
                         {{"TMPDIR", dir.string()}}, 20, [&](std::string_view l) { o.text += std::string(l) + "\n"; });
        CHECK(has(o, "code " + code));
        int game = 0;
        std::ifstream(dir / "hangs.txt") >> game;
        // Without a parent its entry may stay for a while.
        std::string state;
        std::getline(std::ifstream("/proc/" + std::to_string(game) + "/stat"), state);
        CHECK(game > 0 && (kill(game, 0) != 0 || state.find(") Z") != std::string::npos));
        if (game > 0) kill(game, SIGKILL);
        if (sent != "KILL")
            for (const auto& e : fs::directory_iterator(dir)) CHECK(!e.path().filename().string().starts_with("rsframerate-"));
    }
#endif

#ifdef _WIN32
    // The task manager ends the tool like this, and the game with it.
    std::ofstream(dir / "test.rsfr") << "[run]\ncommand = " + self + " --fake hang {fps}\n";
    fs::remove(dir / "hangs.txt");
    STARTUPINFOW startup{};
    startup.cb = sizeof startup;
    PROCESS_INFORMATION info{};
    std::wstring line = L"\"" + fs::path(tool).wstring() + L"\" test.rsfr";
    CHECK(CreateProcessW(nullptr, line.data(), nullptr, nullptr, FALSE, 0, nullptr, dir.c_str(), &startup, &info) != 0);
    DWORD game = 0;
    for (int i = 0; i < 100 && game == 0; ++i) {
        Sleep(100);
        std::ifstream(dir / "hangs.txt") >> game;
    }
    const HANDLE played = OpenProcess(SYNCHRONIZE, FALSE, game);
    CHECK(game > 0 && played != nullptr);
    TerminateProcess(info.hProcess, 1);
    CHECK(played != nullptr && WaitForSingleObject(played, 5000) == WAIT_OBJECT_0);
    for (const HANDLE h : {played, info.hProcess, info.hThread})
        if (h) CloseHandle(h);

    // Ctrl+C and Ctrl+Break end both too, and then nothing stays in the temporary folder. Only the second one can be
    // sent to a single program.
    fs::remove(dir / "hangs.txt");
    fs::remove_all(dir / "temp");
    fs::create_directories(dir / "temp");
    for (const wchar_t* variable : {L"TMP", L"TEMP"}) SetEnvironmentVariableW(variable, (dir / "temp").c_str());
    AllocConsole();  // does nothing when there is one
    line = L"\"" + fs::path(tool).wstring() + L"\" test.rsfr";
    CHECK(CreateProcessW(nullptr, line.data(), nullptr, nullptr, FALSE, CREATE_NEW_PROCESS_GROUP, nullptr, dir.c_str(), &startup, &info) != 0);
    game = 0;
    for (int i = 0; i < 100 && game == 0; ++i) {
        Sleep(100);
        std::ifstream(dir / "hangs.txt") >> game;
    }
    const HANDLE stopped = OpenProcess(SYNCHRONIZE, FALSE, game);
    CHECK(game > 0 && stopped != nullptr && !fs::is_empty(dir / "temp"));
    CHECK(GenerateConsoleCtrlEvent(CTRL_BREAK_EVENT, info.dwProcessId) != 0);
    CHECK(WaitForSingleObject(info.hProcess, 10000) == WAIT_OBJECT_0);
    CHECK(stopped != nullptr && WaitForSingleObject(stopped, 5000) == WAIT_OBJECT_0);
    DWORD ended = 0;
    GetExitCodeProcess(info.hProcess, &ended);
    CHECK(ended == 0xC000013A && fs::is_empty(dir / "temp"));
    for (const HANDLE h : {stopped, info.hProcess, info.hThread})
        if (h) CloseHandle(h);
#endif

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

    // A name without a folder is only looked up in the PATH. A file next to the scenario, where the tool
    // also starts here, needs ./ in front. That goes for a PATH with an empty or a relative folder too.
    const std::string other = "another-game" + name.extension().string(), between = name.extension().empty() ? ":" : ";";
    fs::copy_file(argv[2], dir / other, fs::copy_options::overwrite_existing);
    for (const std::string& path : {(dir / folder).string(), between + ".", std::string()}) {
        o = run("command = another-game {fps}", "", {{"PATH", path}});
        CHECK(o.code == 2 && has(o, "can't start another-game: it is not in the PATH; write ./another-game"));
    }
    o = run("command = ./another-game {fps}");
    CHECK(o.code == 0 && has(o, "4 same"));
    fs::copy_file(argv[2], dir / folder / other, fs::copy_options::overwrite_existing);
    for (const std::string& path : {(dir / folder).string(), between + "." + between + (dir / folder).string()}) {
        fs::remove(dir / other);
        std::ofstream(dir / other) << "not a program";
        fs::permissions(dir / other, fs::perms::owner_all);
        o = run("command = another-game {fps}", "", {{"PATH", path}});
        CHECK(o.code == 0 && has(o, "4 same"));
    }

#ifndef _WIN32
    // The exit code of the game counts, also when nobody asked for the news of its end.
    std::ofstream(dir / "test.rsfr") << "[run]\ncommand = " + self + " --fake late-crash {fps}\n";
    o = Outcome{};
    rsfr::runProcess({fs::absolute(argv[0]).string(), "--fake", "no-news", "30"}, dir, {{"RSFR_TOOL", tool}}, 60,
                     [&](std::string_view l) { o.text += std::string(l) + "\n"; });
    CHECK(has(o, "exit code 9"));

    // Started without any open stream, as some services do.
    std::ofstream(dir / "test.rsfr") << "[run]\ncommand = " + turret + " {fps}\n";
    const auto closed = rsfr::runProcess({"/bin/sh", "-c", "exec \"" + tool + "\" test.rsfr <&- >&- 2>&-"}, dir, {}, 60, [](std::string_view) {});
    CHECK(closed.exitCode == 0);
#endif

    fs::remove_all(dir);
    if (failures == 0) std::puts("ok");
    return failures == 0 ? 0 : 1;
}
