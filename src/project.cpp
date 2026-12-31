// SPDX-License-Identifier: GPL-3.0-or-later
#include "project.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <fstream>
#include <map>
#include <optional>
#include <set>
#include <sstream>
#include <stdexcept>
#include <thread>

#include "child_process.h"
#include "config.h"
#include "json.h"
#include "judge.h"
#include "report.h"
#include "runner.h"
#include "scan.h"
#include "temp_dir.h"
#include "text.h"

namespace fs = std::filesystem;

namespace rsfr {
namespace {

constexpr const char* kRates = "60 240";
constexpr double kTimeout = 60, kImportTimeout = 1800;
constexpr std::size_t kMostValues = 8;  // of one scene in the second look
constexpr int kMostTries = 2;           // scenes for the same property of a script
constexpr std::size_t kMostFiles = 1000000;

// Files and folders of a project, with what its links lead to.
class Copy {
public:
    Copy(const fs::path& from, const fs::path& to) : temp(fs::canonical(to.parent_path())) {
        list(from, to, {fs::canonical(from)});
        const auto space = fs::space(to.parent_path());
        if (size > space.available - space.available / 10)
            throw std::runtime_error("the copy of the project needs " + megabytes(size) + " MB, and there are " + megabytes(space.available) + " MB in " +
                                     to.parent_path().string());
        for (const auto& [source, target] : files) {
            if (stopSignal()) throw std::runtime_error("stopped");
            fs::copy_file(source, target);
            // Godot compares the times to see what it has to import again.
            std::error_code ignored;
            fs::permissions(target, fs::perms::owner_read | fs::perms::owner_write, fs::perm_options::add, ignored);
            fs::last_write_time(target, fs::last_write_time(source), ignored);
        }
    }

private:
    static std::string megabytes(std::uintmax_t bytes) { return std::to_string(bytes / 1000000 + 1); }

    // `inside` holds the real places of the folders around this one, because a link may lead back into one of them.
    void list(const fs::path& from, const fs::path& to, const std::vector<fs::path>& inside) {
        fs::create_directory(to);
        count();
        for (const auto& entry : fs::directory_iterator(from)) {
            if (stopSignal()) throw std::runtime_error("stopped");
            const auto name = entry.path().filename();
            if (name == ".git" || name == ".hg" || name == ".svn") continue;
            std::error_code gone;  // a link to nothing
            const auto kind = fs::status(entry.path(), gone).type();
            if (kind == fs::file_type::directory) {
                const auto place = fs::canonical(entry.path());
                if (place == temp || std::find(inside.begin(), inside.end(), place) != inside.end()) continue;
                auto deeper = inside;
                deeper.push_back(place);
                list(entry.path(), to / name, deeper);
            } else if (kind == fs::file_type::regular) {
                size += fs::file_size(entry.path());
                files.emplace_back(entry.path(), to / name);
                count();
            }
        }
    }

    // Links between folders can lead around in very many ways.
    void count() {
        if (++entries > kMostFiles) throw std::runtime_error("the project has more than " + std::to_string(kMostFiles) + " files and folders, with what its links lead to");
    }

    const fs::path temp;  // may lie in the project
    std::size_t entries = 0;
    std::vector<std::pair<fs::path, fs::path>> files;
    std::uintmax_t size = 0;
};

// All scenes, in order. Those of addons are only counted.
std::vector<std::string> scenesOf(const fs::path& project, std::size_t& addons) {
    std::vector<std::string> out;
    for (fs::recursive_directory_iterator it(project), end; it != end; ++it) {
        const auto& path = it->path();
        if (it->is_directory()) {
            if (path.filename().string().starts_with('.') || fs::exists(path / ".gdignore")) it.disable_recursion_pending();
        } else if (path.extension() == ".tscn" || path.extension() == ".scn") {
            const auto name = path.lexically_relative(project).generic_string();
            if (name.starts_with("addons/")) ++addons;
            else out.push_back("res://" + name);
        }
    }
    std::sort(out.begin(), out.end());
    return out;
}

// Those stop the game or leave the scene, and then nothing else can be seen.
bool leaves(std::string action) {
    for (char& c : action) c = c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
    for (const char* word : {"pause", "menu", "quit", "exit", "escape", "restart", "reset", "reload", "fullscreen"})
        if (action.find(word) != std::string::npos) return true;
    return false;
}

struct Plan {
    std::string run, input;  // what the scenario begins and ends with

    // With `start` it presses the button that has the focus first, for a menu in front of a paused level.
    std::string text(const std::string& scene, const std::string& watch, bool start = false) const {
        return run + "scene = " + scene + "\n" + (watch.empty() ? "" : "\n[watch]\n" + watch) +
               (start ? (input.empty() ? "\n[input]\n" : input) + "1/6 = press ui_accept\n1/4 = release ui_accept\n" : input);
    }
};

// What is printed is what was played, so every setting goes through the text of a scenario.
std::optional<Config> configOf(const std::string& text, const fs::path& project, int jobs) {
    try {
        Config config = parseConfig(text, project);
        config.jobs = jobs;
        config.timeout = kTimeout;
        return config;
    } catch (const ConfigError&) {
        return std::nullopt;
    }
}

// Presses one action after the other, and each one lets go when the next one comes.
Plan planOf(const ProjectOptions& o, const std::string& godot, const fs::path& project, ProjectReport& report) {
    Plan plan;
    plan.run = "[run]\nengine = godot\n" + (godot == "godot" ? "" : "godot = " + godot + "\n") + "rates = " + kRates + "\nseconds = " + word(o.seconds) + "\n";
    if (!configOf(plan.text("res://a.tscn", ""), project, 1)) parseConfig(plan.text("res://a.tscn", ""), project);  // says why
    std::ostringstream text;
    text << std::ifstream(project / "project.godot", std::ios::binary).rdbuf();
    std::vector<std::string> actions;
    for (const auto& action : actionsOf(text.str())) {
        const auto config = configOf(plan.text("res://a.tscn", "\n[input]\n0 = press " + action + "\n"), project, 1);
        const bool readable = config && config->input.size() == 1 && config->input[0].action == action;
        (!readable || leaves(action) ? report.notPressed : actions).push_back(action);
    }
    // In thirds of a second, or in sixths when there are many.
    int parts = 3;
    if (static_cast<double>(actions.size()) + 1 >= o.seconds * parts) parts = 6;
    std::string lines;
    for (std::size_t i = 0; i < actions.size(); ++i) {
        if (static_cast<double>(i) + 2 >= o.seconds * parts) {  // the last one has to let go before the end
            report.notPressed.push_back(actions[i]);
            continue;
        }
        const auto at = [&](std::size_t n) { return std::to_string(n) + "/" + std::to_string(parts); };
        lines += at(i + 1) + " = press " + actions[i] + "\n" + at(i + 2) + " = release " + actions[i] + "\n";
        report.pressed.push_back(actions[i]);
    }
    if (!lines.empty()) plan.input = "\n[input]\n" + lines;
    parseConfig(plan.text("res://a.tscn", ""), project);
    return plan;
}

class Clock {
public:
    // "about 3 min left", from the time that `done` of `all` took.
    std::string left(std::size_t done, std::size_t all) const {
        const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - began).count();
        const double rest = seconds / static_cast<double>(done) * static_cast<double>(all - done);
        if (done == all) return "";
        return rest < 90 ? ", about " + std::to_string(static_cast<int>(rest) + 1) + " s left" : ", about " + std::to_string(static_cast<int>(rest / 60 + 0.5)) + " min left";
    }

private:
    std::chrono::steady_clock::time_point began = std::chrono::steady_clock::now();
};

std::string firstLine(const std::string& s) { return s.substr(0, s.find('\n')); }

// A problem of a run without the rate in front, because it is mostly the same at all of them.
std::string reasonOf(const std::string& problem) {
    const auto colon = problem.find(" FPS: ");
    return firstLine(colon == std::string::npos ? problem : problem.substr(colon + 6));
}

constexpr const char* kNothing = "it has no script values and nothing with a body";
constexpr const char* kPaused = "nothing moved, because the game was paused";

struct Seen {
    std::vector<Moved> different;
};

// Plays a scene and records everything. Only two runs at each rate, so what differs is not a finding yet.
Seen look(Config config, SceneResult& result) {
    config.scan = true;
    result.reason.clear();
    auto runs = runAll(config);
    auto groups = scannedGroups(runs, config);
    Report report = compareRuns(config, runs);
    Sorted sorted = sortValues(report, groups);
    if (report.problems.empty() && report.runsDisagree()) {
        // Mostly the game picks new random numbers in every run.
        config.fixSeeds = true;
        auto again = runAll(config);
        const auto fixedGroups = scannedGroups(again, config);
        const Report fixed = compareRuns(config, again);
        Sorted other = sortValues(fixed, fixedGroups);
        if (fixed.problems.empty() && other.moved.size() > sorted.moved.size()) sorted = std::move(other);
    }
    Seen seen;
    if (!report.problems.empty()) {
        const bool empty = std::all_of(runs.begin(), runs.end(), [](const Recording& r) { return r.error.empty() && r.values.empty(); });
        result.reason = empty ? kNothing : reasonOf(report.problems.front());
        return seen;
    }
    result.moved = sorted.moved.size();
    if (sorted.moved.empty())
        result.reason = sorted.found == 0        ? kNothing
                        : sorted.unreliable == 0 ? (std::any_of(runs.begin(), runs.end(), [](const Recording& r) { return r.paused; }) ? kPaused : "nothing moved")
                                                 : "what moved is different in every run, or not there at both rates";
    for (auto& m : sorted.moved)
        if (m.finding.verdict == Finding::Different) seen.different.push_back(std::move(m));
    result.different = seen.different.size();
    return seen;
}

bool named(const Finding& f) { return f.search == Finding::Found || f.search == Finding::Either; }

template <class T>
void addOnce(std::vector<T>& list, const T& item) {
    if (std::find(list.begin(), list.end(), item) == list.end()) list.push_back(item);
}

}  // namespace

bool matches(std::string_view pattern, std::string_view text) {
    // The places in the pattern that the text so far may have led to. Something in front is always allowed.
    std::vector<bool> at(pattern.size() + 1, false);
    const auto skip = [&] {
        at[0] = true;
        for (std::size_t i = 0; i < pattern.size(); ++i)
            if (at[i] && pattern[i] == '*') at[i + 1] = true;
    };
    skip();
    for (const char c : text) {
        if (at.back()) return true;
        std::vector<bool> next(pattern.size() + 1, false);
        for (std::size_t i = 0; i < pattern.size(); ++i) {
            if (!at[i]) continue;
            if (pattern[i] == '*') next[i] = true;
            else if (pattern[i] == '?' || pattern[i] == c) next[i + 1] = true;
        }
        at = std::move(next);
        skip();
    }
    return at.back();
}

std::vector<std::string> actionsOf(std::string_view project) {
    std::vector<std::string> out;
    bool inside = false;
    std::istringstream in{std::string(project)};
    for (std::string raw; std::getline(in, raw);) {
        const std::string line{trim(raw)};
        if (line.starts_with('[') && line.ends_with(']')) inside = line == "[input]";
        const auto end = line.find("={");
        if (!inside || end == std::string::npos || end == 0) continue;
        std::string name = line.substr(0, end);
        if (name.size() > 2 && name.starts_with('"') && name.ends_with('"')) name = name.substr(1, name.size() - 2);
        if (!name.starts_with("ui_")) addOnce(out, name);
    }
    return out;
}

int ProjectReport::exitCode() const {
    if (!findings.empty()) return 1;
    return std::any_of(scenes.begin(), scenes.end(), [](const SceneResult& s) { return s.reason.empty(); }) ? 0 : 2;
}

ProjectReport checkProject(const ProjectOptions& options, const std::function<void(const std::string&)>& tell) {
    const Playing playing;  // until the copy is gone
    ProjectReport report;
    report.seconds = options.seconds;
    const fs::path original = fs::absolute(options.folder).lexically_normal();
    if (!fs::exists(original / "project.godot")) throw std::runtime_error("no project.godot in " + original.string());
    std::string godot = options.godot;
    if (godot.find_first_of("/\\") != std::string::npos) godot = fs::absolute(fs::path(godot)).lexically_normal().string();
    int jobs = options.jobs;
    if (jobs == 0) jobs = std::clamp(static_cast<int>(std::thread::hardware_concurrency()) / 2, 1, 4);

    const TempDir temp;
    const fs::path project = temp.path / "p";  // short, because Windows has a limit for paths
    tell("copying the project");
    const Copy copy(original, project);
    const auto all = scenesOf(project, report.addonScenes);
    const Plan plan = planOf(options, godot, project, report);
    report.rates = configOf(plan.text("res://a.tscn", ""), project, jobs)->rates;
    for (const auto& scene : all)
        if (options.scenes.empty() || std::any_of(options.scenes.begin(), options.scenes.end(), [&](const auto& pattern) { return matches(pattern, scene); }))
            report.scenes.push_back({scene, "", false, 0, 0});
    if (report.scenes.empty())
        throw std::runtime_error(all.empty() ? "no scene in " + original.string() : "no scene of the project fits --scenes " + options.scenes.front());
    tell("importing the copy");
    importProject(godot, project, kImportTimeout);

    std::vector<Seen> seen;
    const Clock began;
    for (std::size_t i = 0; i < report.scenes.size(); ++i) {
        SceneResult& s = report.scenes[i];
        const auto config = configOf(plan.text(s.scene, ""), project, jobs);
        if (config && config->scene == s.scene) {
            seen.push_back(look(*config, s));
            if (s.reason == kPaused) {
                SceneResult other = s;
                Seen after = look(*configOf(plan.text(s.scene, "", true), project, jobs), other);
                if (other.reason.empty()) {
                    s = other;
                    s.started = true;
                    seen.back() = std::move(after);
                }
            }
        } else {
            seen.emplace_back();
            s.reason = "a scenario can't hold its name";
        }
        tell("scene " + std::to_string(i + 1) + " of " + std::to_string(report.scenes.size()) + ": " + s.scene + ": " +
             (s.reason.empty() ? std::to_string(s.moved) + " values, " + std::to_string(s.different) + " different" : s.reason) +
             began.left(i + 1, report.scenes.size()));
    }

    // Now a scenario with [watch] for what differs, one for each scene. A property of a script that got an answer in one scene
    // is not asked about in the next one.
    std::map<std::string, int> tries;  // for each group
    std::set<std::string> answered, settled;
    const auto isOpen = [&](const Moved& m) { return !answered.contains(m.group) && tries[m.group] < kMostTries; };
    // The scenes with few of them first, because less happens there at once.
    std::vector<std::size_t> order;
    for (std::size_t i = 0; i < seen.size(); ++i)
        if (!seen[i].different.empty()) order.push_back(i);
    std::stable_sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) { return seen[a].different.size() < seen[b].different.size(); });

    std::vector<std::pair<ProjectValue, Finding>> values;
    const Clock second;
    for (std::size_t k = 0; k < order.size(); ++k) {
        const std::string& scene = report.scenes[order[k]].scene;
        std::set<std::string> names;
        std::map<std::string, std::string> groups;  // of the names
        std::map<std::string, const Moved*> chosen;
        std::string watch;
        std::set<std::string> taken;
        for (const Moved& m : seen[order[k]].different) {
            if (chosen.size() >= kMostValues) break;
            if (!isOpen(m) || !taken.insert(m.group).second) continue;
            const std::string name = shortName(m.path, names);
            std::string lines = name + " = " + m.path + "\n";
            const auto config = configOf(plan.text(scene, lines), project, 1);
            if (!config || config->watch.size() != 1 || config->watch[0] != std::pair(name, m.path)) continue;
            chosen[name] = &m;
            groups[name] = m.group;
            watch += lines;
        }
        if (chosen.empty()) continue;
        std::string angles;
        for (const auto& [name, m] : chosen)
            if (m->path.ends_with(":rotation")) angles += name + " = 1% radians\n";
        if (!angles.empty()) watch += "\n[allow]\n" + angles;
        const auto whole = configOf(plan.text(scene, watch, report.scenes[order[k]].started), project, jobs);
        if (!whole) continue;
        const Config& config = *whole;
        auto runs = runAll(config);
        const Report judged = judge(config, runs);
        // Two frames of the slow rate are allowed as always. What fits into two frames of 30 FPS is a single thing that came a
        // little later, and a scenario with the usual rates would allow it too.
        Config wide = config;
        for (const auto& [name, group] : groups) {
            Allowance a = config.allowanceFor(name);
            a.frames *= config.rates.front() / 30.0;
            wide.allow[name] = a;
        }
        const Report loose = compareRuns(wide, runs);
        int found = 0;
        for (const Moved& m : sortValues(judged, groups).moved) {
            ++tries[m.group];
            settled.insert(m.group);
            if (m.finding.verdict != Finding::Different) continue;
            ++found;
            if (named(m.finding)) answered.insert(m.group);
            ProjectValue v{scene, chosen[m.path]->path, m.group, m.path, judged};
            v.report.findings = {m.finding};
            v.slight = std::any_of(loose.findings.begin(), loose.findings.end(), [&](const Finding& f) {
                return f.name == m.finding.name && (f.verdict == Finding::Same || f.verdict == Finding::Still);
            });
            values.emplace_back(std::move(v), m.finding);
        }
        for (const auto& [name, m] : chosen)
            if (!settled.contains(m->group)) ++tries[m->group];
        tell("a closer look at scene " + std::to_string(k + 1) + " of " + std::to_string(order.size()) + ": " + scene + ": " + std::to_string(found) +
             " different" + second.left(k + 1, order.size()));
    }

    // One finding for each set of scripts, however many values and scenes show it.
    for (auto& [value, f] : values) {
        // One event a little earlier or later, or something that only begins in another order, is mostly harmless.
        const bool clear = named(f) && rank(f) < 2 && f.growth != Growth::Once && !f.onlyStart && !value.slight;
        auto& list = clear ? report.findings : report.others;
        const auto same = [&](const ProjectFinding& p) {
            if (!clear) return p.values.front().group == value.group;
            return p.scripts.size() == f.scripts.size() &&
                   std::equal(p.scripts.begin(), p.scripts.end(), f.scripts.begin(), [](const Script& a, const Script& b) { return a.file == b.file && a.lines == b.lines; });
        };
        auto at = std::find_if(list.begin(), list.end(), same);
        if (at == list.end()) {
            list.push_back({f.search, f.scripts, {}, {}, ""});
            at = std::prev(list.end());
        }
        at->values.push_back(std::move(value));
    }
    // What else is different in a script with a finding mostly follows from that one.
    std::erase_if(report.others, [&](const ProjectFinding& p) {
        const std::string group = p.values.front().group, file = group.substr(0, group.rfind(':'));
        const bool follows = std::any_of(report.findings.begin(), report.findings.end(), [&](const ProjectFinding& f) {
            return std::any_of(f.scripts.begin(), f.scripts.end(), [&](const Script& s) { return s.file == file; });
        });
        report.follow += follows;
        return follows;
    });
    for (auto* list : {&report.findings, &report.others})
        for (ProjectFinding& p : *list) {
            std::stable_sort(p.values.begin(), p.values.end(),
                             [](const ProjectValue& a, const ProjectValue& b) { return rank(a.report.findings[0]) < rank(b.report.findings[0]); });
            std::string watch, angles;
            for (const ProjectValue& v : p.values) {
                addOnce(p.scenes, v.scene);
                if (v.scene != p.values.front().scene) continue;
                watch += v.name + " = " + v.path + "\n";
                if (v.path.ends_with(":rotation")) angles += v.name + " = 1% radians\n";
            }
            for (std::size_t i = 0; i < seen.size(); ++i)
                if (std::any_of(seen[i].different.begin(), seen[i].different.end(), [&](const Moved& m) {
                        return std::any_of(p.values.begin(), p.values.end(), [&](const ProjectValue& v) { return v.group == m.group; });
                    }))
                    addOnce(p.scenes, report.scenes[i].scene);
            const auto& first = *std::find_if(report.scenes.begin(), report.scenes.end(), [&](const SceneResult& s) { return s.scene == p.values.front().scene; });
            p.scenario = plan.text(first.scene, watch + (angles.empty() ? "" : "\n[allow]\n" + angles), first.started);
        }
    std::set<std::string> left;
    for (const Seen& s : seen)
        for (const Moved& m : s.different)
            if (!settled.contains(m.group)) left.insert(m.group);
    report.notLooked = left.size();
    // What shows in the most scenes comes first.
    std::stable_sort(report.findings.begin(), report.findings.end(), [](const ProjectFinding& a, const ProjectFinding& b) { return a.scenes.size() > b.scenes.size(); });
    return report;
}

namespace {

std::string joined(const std::vector<std::string>& list, std::size_t most) {
    std::string out;
    for (std::size_t i = 0; i < list.size() && i < most; ++i) out += (i ? ", " : "") + plain(list[i]);
    return out + (list.size() > most ? " and " + std::to_string(list.size() - most) + " more" : "");
}

std::string number(std::size_t n, const std::string& what) { return std::to_string(n) + " " + what + (n == 1 ? "" : "s"); }

std::string scriptList(const std::vector<Script>& scripts) {
    std::string out;
    for (const Script& s : scripts) {
        out += (out.empty() ? "" : " and ") + plain(s.file) + (s.lines.size() == 1 ? ", line " : ", lines ");
        for (std::size_t i = 0; i < s.lines.size() && i < 4; ++i) out += (i ? ", " : "") + std::to_string(s.lines[i]);
        if (s.lines.size() > 4) out += " and more";
    }
    return out;
}

std::string strings(const std::vector<std::string>& list) {
    std::string out = "[";
    for (std::size_t i = 0; i < list.size(); ++i) out += (i ? "," : "") + jsonString(list[i]);
    return out + "]";
}

std::string findingJson(const ProjectFinding& p) {
    std::string out = std::string("{\"search\":\"") + searchName(p.values.front().report.findings[0]) + "\",\"scripts\":[";
    for (std::size_t i = 0; i < p.scripts.size(); ++i) {
        out += (i ? "," : "") + ("{\"file\":" + jsonString(p.scripts[i].file)) + ",\"lines\":[";
        for (std::size_t n = 0; n < p.scripts[i].lines.size(); ++n) out += (n ? "," : "") + std::to_string(p.scripts[i].lines[n]);
        out += "]}";
    }
    out += "],\"scenes\":" + strings(p.scenes) + ",\"values\":[";
    for (std::size_t i = 0; i < p.values.size(); ++i) {
        const ProjectValue& v = p.values[i];
        out += (i ? "," : "") + ("\n{\"scene\":" + jsonString(v.scene)) + ",\"path\":" + jsonString(v.path) + ",\"name\":" + jsonString(v.name) +
               ",\"script\":" + jsonString(v.group) + ",\"report\":" + asJson(v.report, v.scene) + "}";
    }
    return out + "],\"scenario\":" + jsonString(p.scenario) + "}";
}

}  // namespace

std::string projectText(const ProjectReport& r) {
    std::string out;
    std::size_t judged = 0;
    std::map<std::string, std::vector<std::string>> reasons;
    for (const auto& s : r.scenes) {
        if (s.reason.empty()) ++judged;
        else reasons[s.reason].push_back(s.scene);
    }
    out += number(r.scenes.size(), "scene") + ", " + std::to_string(judged) + " judged\n";
    for (const auto& [reason, scenes] : reasons) {
        out += "    not judged, " + plain(reason, 1000) + ":\n";
        for (const auto& s : scenes) out += "        " + plain(s, 1000) + "\n";
    }
    if (r.addonScenes > 0) out += "    left out, because they belong to addons: " + number(r.addonScenes, "scene") + "\n";
    if (!r.pressed.empty()) out += "    pressed: " + joined(r.pressed, 20) + "\n";
    if (!r.notPressed.empty()) out += "    not pressed: " + joined(r.notPressed, 20) + "\n";

    for (const auto& p : r.findings) {
        const ProjectValue& v = p.values.front();
        out += "\n" + scriptList(p.scripts) + (p.search == Finding::Either ? " (each of them is enough)" : p.scripts.size() > 1 ? " (together)" : "") + "\n";
        out += "in " + joined(p.scenes, 5) + "\n";
        out += describe(v.report, v.report.findings[0]);
        if (p.values.size() > 1) {
            std::vector<std::string> more;
            for (std::size_t i = 1; i < p.values.size(); ++i) addOnce(more, p.values[i].path);
            out += "    Also different: " + joined(more, 8) + "\n";
        }
        out += "    To see it again, save this in the project folder and play it with rsframerate:\n\n" + p.scenario;
    }

    if (!r.others.empty()) {
        out += "\nAlso different, but only a little, only once, or without a script that explains it. Many of these are harmless:\n";
        for (std::size_t i = 0; i < r.others.size() && i < 20; ++i) {
            const auto& p = r.others[i];
            const Finding& f = p.values.front().report.findings[0];
            out += "    " + plain(p.values.front().path) + " in " + plain(p.scenes.front());
            if (f.atFirst.size() == r.rates.size())
                out += ": " + word(f.atFirst.front()) + " at " + std::to_string(r.rates.front()) + " FPS and " + word(f.atFirst.back()) + " at " +
                       std::to_string(r.rates.back()) + ", after " + word(f.at.t) + " s";
            out += "\n";
        }
        if (r.others.size() > 20) out += "    and " + std::to_string(r.others.size() - 20) + " more\n";
    }
    if (r.follow > 0) out += "\n" + number(r.follow, "more value") + " of the scripts with a finding differed too, most likely because of it.\n";
    if (r.notLooked > 0) out += "\n" + number(r.notLooked, "more value") + " differed in the first look, and there was no closer one or it gave no answer.\n";
    out += "\n" + (judged == 0             ? "No scene could be judged, so this proves nothing.\n"
                   : r.findings.empty() ? "No script was found that depends on the frame rate.\n"
                                        : number(r.findings.size(), "place") + " in the scripts where the frame rate matters.\n");
    return out;
}

std::string projectJson(const ProjectReport& r, const std::string& folder) {
    std::string out = "{\"tool\":\"rsframerate\",\"version\":" + jsonString(RSFR_VERSION) + ",\"project\":" + jsonString(folder) + ",\"exitCode\":" +
                      std::to_string(r.exitCode()) + ",\"rates\":[";
    for (std::size_t i = 0; i < r.rates.size(); ++i) out += (i ? "," : "") + std::to_string(r.rates[i]);
    out += "],\"seconds\":" + exact(r.seconds) + ",\"pressed\":" + strings(r.pressed) + ",\"notPressed\":" + strings(r.notPressed) + ",\"scenes\":[";
    for (std::size_t i = 0; i < r.scenes.size(); ++i) {
        const auto& s = r.scenes[i];
        out += (i ? "," : "") + ("\n{\"scene\":" + jsonString(s.scene)) + ",\"judged\":" + (s.reason.empty() ? "true" : "false") +
               (s.reason.empty() ? "" : ",\"reason\":" + jsonString(s.reason)) + ",\"values\":" + std::to_string(s.moved) + ",\"different\":" +
               std::to_string(s.different) + "}";
    }
    for (const auto& [name, list] : {std::pair("findings", &r.findings), std::pair("others", &r.others)}) {
        out += std::string("],\"") + name + "\":[";
        for (std::size_t i = 0; i < list->size(); ++i) out += (i ? "," : "") + ("\n" + findingJson((*list)[i]));
    }
    return out + "],\"ofTheSameScripts\":" + std::to_string(r.follow) + ",\"notLookedAt\":" + std::to_string(r.notLooked) + "}";
}

}  // namespace rsfr
