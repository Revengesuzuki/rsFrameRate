// SPDX-License-Identifier: GPL-3.0-or-later
#include "runner.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <deque>
#include <fstream>
#include <thread>

#include "godot_probe.h"
#include "json.h"
#include "child_process.h"
#include "temp_dir.h"
#include "text.h"

namespace fs = std::filesystem;

namespace rsfr {
namespace {

// What the probe may write in one run, in bytes. That is more than kMostBytes of values take as text.
constexpr std::uintmax_t kLargestOutput = std::uintmax_t{1} << 30;

// "build/game" is meant relative to the config file, "godot" is looked up in PATH.
std::string programPath(const std::string& name, const fs::path& dir) {
    if (name.find_first_of("/\\") == std::string::npos) return name;
    return (dir / fs::path(name)).lexically_normal().string();
}

// Remembers the end of the output for error messages.
class Tail {
public:
    void add(std::string_view line) {
        if (trim(line).empty()) return;
        lines.push_back(plain(line));
        if (lines.size() > 5) lines.pop_front();
    }
    std::string text() const {
        std::string out;
        for (const auto& l : lines) out += "\n      | " + l;
        return out;
    }

private:
    std::deque<std::string> lines;
};

std::string outcome(const ProcessResult& r, const std::string& program, const fs::path& dir, double timeout) {
    if (!r.started) {
        std::error_code ignored;
        const bool here = program.find_first_of("/\\") == std::string::npos && !program.empty() &&
                          (fs::is_regular_file(dir / program, ignored) || fs::is_regular_file(dir / (program + ".exe"), ignored));
        return "can't start " + plain(program, 5000) + ": " + r.error + (here ? "; write ./" + plain(program) + " for the one next to the scenario" : "");
    }
    if (r.timedOut) return "still running after " + word(timeout) + " s";
    if (!r.error.empty()) return r.error;
    if (r.exitCode != 0) return "the game ended with exit code " + std::to_string(r.exitCode);
    return {};
}

std::vector<std::pair<std::string, std::string>> userFolders(const fs::path& home) {
    const std::string user = home.string();
#if defined(_WIN32)
    return {{"APPDATA", user}, {"LOCALAPPDATA", user}};
#elif defined(__APPLE__)
    return {{"HOME", user}};
#else
    return {{"XDG_DATA_HOME", user}, {"XDG_CONFIG_HOME", user}, {"XDG_CACHE_HOME", user}};
#endif
}

void runCommand(const Config& c, Recording& run) {
    auto command = c.command;
    for (auto& w : command)
        for (std::size_t at; (at = w.find("{fps}")) != std::string::npos;)
            w.replace(at, 5, std::to_string(run.rate));
    command[0] = programPath(command[0], c.dir);

    Tail tail;
    std::string bad;
    const auto r = runProcess(command, c.dir, {}, c.timeout, [&](std::string_view line) {
        std::string error;
        if (bad.empty() && !readLine(line, run, error)) bad = error;
        if (rsfrPart(line).empty()) tail.add(line);
    });
    run.error = outcome(r, command[0], c.dir, c.timeout);
    run.hung = r.timedOut;
    if (!run.error.empty() || !bad.empty()) run.values.clear();  // nobody looks at them
    for (auto& [name, series] : run.values) series.shrink_to_fit();
    if (r.timedOut && !bad.empty()) run.error += ", and " + bad;
    if (!run.error.empty() && r.started) run.error += tail.text();
    if (!run.error.empty()) return;
    // A cut number still looks like a number, so the run can't be trusted.
    if (r.unfinished.starts_with("rsfr") || !rsfrPart(r.unfinished).empty())
        run.error = "the output stops in the middle of a line; flush it before the game quits";
    else if (!bad.empty()) run.error = "bad rsfr line: " + bad;
}

long long seedOf(const Config& c, const Recording& run) {
    if (run.repeat >= kStepped) return c.seed;
    if (run.repeat >= kMoreSeeds && run.repeat < kMoreDeals) return c.seed + 4 + run.repeat - kMoreSeeds;
    return c.seed + (run.repeat < kOtherSeeds || run.repeat >= kDealt ? 0 : 1 + run.repeat - kOtherSeeds);
}

// 0 when the random numbers are not dealt.
int dealOf(const Recording& run) {
    if (run.repeat >= kStepped) return run.repeat < kSteppedHeld ? 0 : kHeld - kDealt + 1;
    if (run.repeat >= kMoreDeals) return (run.repeat - kMoreDeals) % kDealWays + 1;
    return run.repeat < kDealt || run.repeat >= kMoreSeeds ? 0 : run.repeat - kDealt + 1;
}

// Makes other numbers for the same kind of deal: the seed of the scenario, and how often it was dealt before.
std::string extraOf(const Config& c, const Recording& run) {
    return std::to_string(c.seed) + " " + std::to_string(run.repeat >= kMoreDeals && run.repeat < kStepped ? (run.repeat - kMoreDeals) / kDealWays + 1 : 0);
}

std::string probeSettings(const Config& c, const Recording& run) {
    std::string s = "{\"fps\":" + std::to_string(run.rate) + ",\"seconds\":" + exact(c.seconds) +
                    ",\"live\":" + (run.live ? "true" : "false") + ",\"devices\":" + (!run.live && c.hasDevices() ? "true" : "false") +
                    ",\"window\":[" + std::to_string(c.width) + "," + std::to_string(c.height) + "]" +
                    ",\"seed\":" + std::to_string(seedOf(c, run)) + ",\"scene\":" + jsonString(c.scene) +
                    ",\"scan\":" + (c.scan ? "true" : "false") + ",\"delay\":" + (run.repeat == 1 ? "2000" : "0") + ",\"scenes\":[";
    for (std::size_t i = 0; i < run.sceneChanges.size(); ++i) s += (i ? "," : "") + exact(run.sceneChanges[i]);
    s += "],\"scales\":[";
    for (std::size_t i = 0; i < run.timeScales.size(); ++i)
        s += std::string(i ? "," : "") + "[" + exact(run.timeScales[i].at) + "," + exact(run.timeScales[i].scale) + "]";
    s += "],\"steps\":";
    if (run.repeat < kStepped) s += "null";
    else {
        s += std::string("{\"others\":") + (run.held.others ? "true" : "false") + ",\"start\":" + (run.held.start ? "true" : "false") + ",\"names\":[";
        for (const auto& name : run.held.scripts) s += (s.back() == '[' ? "" : ",") + jsonString(name);
        s += "]}";
    }
    s += ",\"deal\":" + std::to_string(dealOf(run)) + ",\"extra\":" + jsonString(extraOf(c, run)) +
         ",\"slowest\":" + std::to_string(c.rates.front()) + ",\"like\":" + std::to_string(run.like) + ",\"watch\":[";
    for (std::size_t i = 0; i < c.watch.size(); ++i)
        s += std::string(i ? "," : "") + "{\"name\":" + jsonString(c.watch[i].first) +
             ",\"path\":" + jsonString(c.watch[i].second) + "}";
    s += "],\"input\":[";
    for (std::size_t i = 0; i < c.input.size(); ++i) {
        const auto& e = c.input[i];
        constexpr const char* kinds[] = {"press", "release", "mouse", "key down", "key up", "key again", "button down", "button down twice", "button up", "mouse at"};
        s += std::string(i ? "," : "") + "{\"t\":" + exact(e.t) + ",\"kind\":\"" + kinds[e.kind] + "\"";
        if (!e.action.empty()) s += ",\"action\":" + jsonString(e.action);
        if (e.kind == InputEvent::KeyDown || e.kind == InputEvent::KeyUp || e.kind == InputEvent::KeyAgain) s += ",\"label\":" + jsonString(e.label.empty() ? e.action : e.label);
        if (e.kind == InputEvent::Mouse || e.kind == InputEvent::MouseAt)
            s += ",\"x\":" + exact(e.x) + ",\"y\":" + exact(e.y) + ",\"seconds\":" + exact(e.seconds) + ",\"at\":[" + exact(e.atX) + "," + exact(e.atY) + "]";
        s += "}";
    }
    return s + "]}";
}

void runGodot(const Config& c, const fs::path& temp, Recording& run) {
    const fs::path project = (c.dir / c.project).lexically_normal();
    const auto id = std::to_string(run.rate) + "-" + std::to_string(run.repeat) + "-" + std::to_string(run.like);
    const fs::path settings = temp / (id + ".json"), output = temp / (id + ".txt");
    const fs::path home = temp / (id + "-user");
    fs::create_directory(home);
    std::ofstream(settings, std::ios::binary) << probeSettings(c, run);
    run.timeScales.clear();
    run.sceneChanges.clear();  // from here on what this run does

    // An empty user:// for every run: old save games can't change the result,
    // and the run can't touch them.
    const auto env = userFolders(home);
    const std::string program = programPath(c.godot, c.dir);
    std::vector<std::string> command = {
        program, "--path", project.string(), "--fixed-fps", std::to_string(run.rate),
        "--script", (temp / "start.gd").string(), "--", settings.string(), output.string(),
        (temp / "probe.gd").string(), std::to_string(seedOf(c, run))};
    if (!run.window) command.insert(command.begin() + 1, "--headless");
    int places = std::max(0, dealOf(run) - (kDealtByPlace - kDealt));
    if (places == 0 && run.repeat >= kMoreDeals && run.repeat < kStepped) places = -1;
    if (c.fixSeeds || places != 0 || run.repeat >= kStepped || (!run.live && c.hasDevices())) {
        command.push_back((temp / "scripts.gd").string());
        command.push_back(c.fixSeeds ? "seeds" : "no seeds");
        command.push_back(std::to_string(places));
        command.push_back(extraOf(c, run));
    }

    Tail tail;
    const auto began = std::chrono::steady_clock::now();
    const auto r = runProcess(command, project, env, c.timeout,
                              [&](std::string_view line) { tail.add(line); });

    run.hung = r.timedOut;
    run.realSeconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - began).count();
    bool done = false;
    std::string error, broken;
    std::map<std::string, std::string> paths;  // the short names a scan uses
    std::error_code ignored;
    const auto written = fs::file_size(output, ignored);
    const bool large = !ignored && written > kLargestOutput;
    std::ifstream in(large ? fs::path() : output, std::ios::binary);
    for (std::string line; std::getline(in, line);) {
        if (run.live && in.eof()) break;  // after a crash the last line may be cut
        if (line == "done") done = true;
        else if (line == "notifier") run.notifier = true;
        else if (line == "paused") run.paused = true;
        else if (run.live && (line.starts_with("input ") || line.starts_with("window "))) {
            const auto from = line.find(' ') + 1, to = line.find(' ', from);
            if (to != std::string::npos)
                (line[0] == 'i' ? run.input : run.windows).emplace_back(static_cast<int>(toNumber(line.substr(from, to - from)).value_or(0)), line.substr(to + 1));
        }
        else if (line.starts_with("without ")) run.notRecorded.insert(line.substr(8));
        else if (line.starts_with("plays ")) run.scene = line.substr(6);
        else if (line.starts_with("took ")) run.realSeconds = toNumber(line.substr(5)).value_or(0);
        else if (line.starts_with("error ")) error = plain(line.substr(6));
        else if (line.starts_with("value ")) {
            const auto a = line.find('\t'), b = line.find('\t', a + 1);
            const std::string path = line.substr(b + 1);
            paths[line.substr(6, a - 6)] = path;
            run.scanned[path] = line.substr(a + 1, b - a - 1);
        }
        else if (line.starts_with("scene ")) run.sceneChanges.push_back(toNumber(line.substr(6)).value_or(0));
        else if (line.starts_with("missing ")) run.missing.insert(line.substr(8));
        else if (line.starts_with("scale ")) {
            const auto words = splitWords(line);
            auto number = [&](std::size_t i) { return i < words.size() ? toNumber(words[i]).value_or(0) : 0; };
            run.timeScales.push_back({number(1), number(2), number(3)});
        }
        else if (line.starts_with("reads ")) run.reads.insert(line.substr(6));
        else if (line.starts_with("loose ")) run.loose.insert(line.substr(6));
        else if (line.starts_with("step ")) {
            const auto tab = line.find('\t');
            if (tab != std::string::npos) run.drawnFrames[line.substr(5, tab - 5)].insert(static_cast<int>(toNumber(line.substr(tab + 1)).value_or(0)));
        }
        else if (line.starts_with("drawn ")) run.drawn = static_cast<long long>(toNumber(line.substr(6)).value_or(-1));
        else if (line.starts_with("seed ")) {
            const auto tab = line.find('\t');
            run.seeds[line.substr(5, tab - 5)] = line.substr(tab + 1);
        }
        else if (std::string bad; !readLine(line, run, bad)) {
            broken = bad;
            break;
        }
    }
    // With many runs of a long scan these files get large.
    in.close();
    fs::remove(output, ignored);
    removeAll(home);
    if (c.scan) {
        std::map<std::string, Series> named;
        for (auto& [name, series] : run.values) {
            const auto dot = name.find('.');
            named[paths[name.substr(0, dot)] + (dot == std::string::npos ? "" : name.substr(dot))] =
                std::move(series);
        }
        run.values = std::move(named);
    }
    if (!c.keep.empty()) std::erase_if(run.values, [&](const auto& v) { return !c.keep.contains(v.first); });
    for (auto& [name, series] : run.values) series.shrink_to_fit();
    if (large) return void(run.error = "too many values for one run");
    if (!error.empty()) return void(run.error = error);
    // A crash while Godot quits is the game's own matter, everything was written before that. After any
    // other one the file may be cut in the middle of a line.
    if (!done || r.timedOut) error = outcome(r, program, c.dir, c.timeout);
    if (error.empty() && !broken.empty()) return void(run.error = broken);
    if (error.empty() && !done) error = "the game quit before the scenario was over";
    if (!error.empty() && r.started) error += tail.text();
    // What somebody played before the game crashed is still worth something.
    (run.live && r.started && !run.frames.empty() ? run.cut : run.error) = error;
}

Recording planned(int rate, int repeat) {
    Recording r;
    r.rate = rate;
    r.repeat = repeat;
    return r;
}

void play(const Config& config, std::vector<Recording>& runs) {
    const Playing playing;  // until the folder is gone
    for (Recording& r : runs) r.room = std::min(kMostBytes, kMostBytesTogether / runs.size());
    const TempDir temp;
    if (config.engine == Config::Godot) {
        fs::path project = (config.dir / config.project).lexically_normal();
        if (!project.has_filename()) project = project.parent_path();
        if (!fs::exists(project / "project.godot"))
            throw std::runtime_error("no project.godot in " + project.string());
        // Without the import cache Godot can't load most scenes. Creating it writes
        // into the project, so that is left to the user.
        if (!fs::exists(project / ".godot"))
            throw std::runtime_error("the project was never imported; run: \"" + programPath(config.godot, config.dir) +
                                     "\" --headless --path \"" + project.string() + "\" --import");
        std::ofstream(temp.path / "start.gd", std::ios::binary) << kGodotStart;
        std::ofstream(temp.path / "probe.gd", std::ios::binary) << kGodotProbe;
        std::ofstream(temp.path / "scripts.gd", std::ios::binary) << kGodotScripts;
    }

    std::atomic<std::size_t> next{0};
    std::atomic<bool> hung{false};
    auto work = [&] {
        for (std::size_t i; !stopSignal() && (i = next++) < runs.size();) {
            if (hung) {
                // Each of them would take as long.
                runs[i].error = "not played, because another run did not end";
                continue;
            }
            try {
                if (config.engine == Config::Godot) runGodot(config, temp.path, runs[i]);
                else runCommand(config, runs[i]);
            } catch (const std::exception& e) {
                runs[i].error = plain(e.what(), 5000);
            }
            if (runs[i].hung) hung = true;
        }
    };
    std::vector<std::thread> workers;
    for (int i = 1; i < config.jobs; ++i) workers.emplace_back(work);
    work();
    for (auto& w : workers) w.join();
    if (stopSignal()) throw std::runtime_error("stopped");
}

}  // namespace

void importProject(const std::string& godot, const fs::path& project, double timeout) {
    const Playing playing;
    const TempDir home;
    auto env = userFolders(home.path);
    // The editor may start other programs, such as Java, and they leave files in the temporary folder.
    for (const char* name : {"TMPDIR", "TEMP", "TMP"}) env.emplace_back(name, home.path.string());
    Tail tail;
    const auto r = runProcess({godot, "--headless", "--path", project.string(), "--import"}, project, env, timeout,
                              [&](std::string_view line) { tail.add(line); });
    if (stopSignal()) throw std::runtime_error("stopped");
    // What a plugin of the editor does at the end is no reason to give up.
    std::error_code ignored;
    if (r.started && !r.timedOut && fs::exists(project / ".godot", ignored)) return;
    std::string error = outcome(r, godot, project, timeout);
    if (r.started) error += tail.text();
    throw std::runtime_error("the import of the project did not work: " + (error.empty() ? "nothing was imported" : error));
}

std::vector<Recording> runAll(const Config& config) {
    std::vector<Recording> runs;
    for (const int rate : config.rates)
        for (int k = 0; k < 2; ++k) runs.push_back(planned(rate, k));
    play(config, runs);
    // Some runs may not have a node because of random numbers. No run at all means that the
    // path is wrong.
    for (const auto& [name, path] : config.watch)
        if (std::all_of(runs.begin(), runs.end(), [&](const Recording& r) { return r.missing.contains(name); }))
            for (Recording& r : runs)
                if (r.error.empty()) r.error = plain(name) + ": no node at '" + plain(path) + "'";
    return runs;
}

Recording runLive(const Config& config, bool window) {
    std::vector<Recording> runs{planned(config.reference, 0)};
    runs[0].live = true;
    runs[0].window = window;
    play(config, runs);
    return std::move(runs[0]);
}

Recording runOnce(const Config& config) {
    std::vector<Recording> runs{planned(config.reference, 0)};
    play(config, runs);
    return std::move(runs[0]);
}

std::vector<Recording> runMovedChanges(const Config& config, const std::vector<Recording>& runs,
                                      const std::vector<int>& rates) {
    std::vector<Recording> moved;
    for (const int rate : rates) {
        moved.push_back(planned(std::max(rate, config.reference), kMovedChanges));
        moved.back().like = std::min(rate, config.reference);
        const auto run = [&](int at) {
            return *std::find_if(runs.begin(), runs.end(), [&](const Recording& r) { return r.repeat == 0 && r.rate == at; });
        };
        const Recording slow = run(moved.back().like);
        moved.back().sceneChanges = slow.sceneChanges;
        if (sameScales(slow, run(moved.back().rate))) moved.back().timeScales = slow.timeScales;
    }
    play(config, moved);
    return moved;
}

std::vector<Recording> runOtherSeeds(const Config& config) {
    std::vector<Recording> runs;
    for (int k = 0; k < 3; ++k) runs.push_back(planned(config.reference, kOtherSeeds + k));
    play(config, runs);
    return runs;
}

std::vector<Recording> runDealt(const Config& config, int deal) {
    std::vector<Recording> runs;
    for (const int rate : config.rates) runs.push_back(planned(rate, kDealt + deal));
    play(config, runs);
    return runs;
}

std::vector<Recording> runMoreDeals(const Config& config, int again, const std::set<std::pair<int, int>>& deals) {
    std::set<std::pair<int, int>> all;
    for (const auto& [deal, rate] : deals) all.insert({{deal, rate}, {deal, config.reference}});
    std::vector<Recording> runs;
    for (const auto& [deal, rate] : all) runs.push_back(planned(rate, kMoreDeals + again * kDealWays + deal));
    play(config, runs);
    return runs;
}

std::vector<Recording> runHeld(const Config& config, const std::vector<std::pair<int, Held>>& plays, bool sameNumbers) {
    std::vector<Recording> runs;
    for (const auto& [rate, held] : plays) {
        runs.push_back(planned(rate, (sameNumbers ? kSteppedHeld : kStepped) + static_cast<int>(runs.size())));
        runs.back().held = held;
    }
    play(config, runs);
    return runs;
}

std::vector<Recording> runMoreSeeds(const Config& config, int first, int count) {
    std::vector<Recording> runs;
    for (int k = first; k < first + count; ++k)
        for (const int rate : {config.rates.front(), config.rates.back()}) runs.push_back(planned(rate, kMoreSeeds + k));
    play(config, runs);
    return runs;
}

}  // namespace rsfr
