// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <filesystem>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "compare.h"
#include "recording.h"

namespace rsfr {

struct ProjectOptions {
    std::filesystem::path folder;  // with project.godot
    std::string godot = "godot";
    std::vector<std::string> scenes;  // which ones, see matches(). Empty for all
    double seconds = 3;        // of game time for each scene
    int jobs = 0;              // 0: half of the processors, but no more than 4
};

struct RecordOptions {
    std::filesystem::path folder;  // with project.godot
    std::string godot = "godot";
    std::string scene;     // empty: the main scene
    double seconds = 60;   // of game time, and then the window closes
    int jobs = 0;
    bool window = true;    // false for tests, where the game has to make the input itself
};

struct SceneResult {
    std::string scene;
    std::string reason;  // why it could not be judged, or nothing
    bool started = false;  // it was paused until ui_accept was pressed
    std::size_t moved = 0, different = 0;  // values that could be compared, and those that differ in the first look
};

// A value that is different, in the scenario that shows it.
struct ProjectValue {
    std::string scene, path, group;
    std::string name;  // in the scenario
    Report report;     // holds only this finding
    bool slight = false;  // nothing is left of it when two frames of 30 FPS are allowed, or it is the time of a frame
};

// What one script, or a few together, do. Without a name it is a value that no script explains.
struct ProjectFinding {
    Finding::Search search = Finding::NotLooked;
    std::vector<Script> scripts;
    std::vector<ProjectValue> values;  // the clearest one first
    std::vector<std::string> scenes;
    std::string scenario;  // plays the first scene again with those of its values
};

struct ProjectReport {
    std::vector<int> rates;
    double seconds = 0;
    std::vector<SceneResult> scenes;
    std::vector<std::string> pressed, notPressed;  // actions
    std::size_t addonScenes = 0;                   // left out
    std::vector<ProjectFinding> findings;          // with a script
    std::vector<ProjectFinding> others;            // one for each value without one, or with a small difference
    std::size_t follow = 0;                        // values without one that belong to a script with a finding
    std::size_t notLooked = 0;                     // values that differ and got no answer in a closer look

    // 0 nothing found, 1 a finding, 2 no scene could be judged
    int exitCode() const;
};

// Plays all scenes of a Godot project without a scenario. Everything happens in a copy in the temporary folder.
// `tell` gets a line whenever something is done.
ProjectReport checkProject(const ProjectOptions& options, const std::function<void(const std::string&)>& tell);

std::string projectText(const ProjectReport& report);
std::string projectJson(const ProjectReport& report, const std::string& folder);

struct RecordReport {
    // A value that came out another way when the recording was played again at the same rate.
    struct Parted {
        std::string path;
        double t = 0, recorded = 0, replayed = 0;  // where it happened first
        bool atEnd = false;                        // they are not the same at the end either
    };
    int rate = 0;
    double seconds = 0, realSeconds = 0;
    std::size_t inputs = 0;
    std::set<std::string> notRecorded;
    std::size_t moved = 0;       // values that moved while somebody played
    std::vector<Parted> parted;  // the first one first
    std::size_t othersAtEnd = 0;  // of them, those that are not the same at the end
    bool notifier = false;      // the game asks what is on the screen, and in a replay nothing is
    std::string cut;            // why the game ended too soon
    std::string replayError;     // why it could not be played again
    std::string scenario;
    ProjectReport project;  // with the one scene

    bool samePlace() const { return replayError.empty() && othersAtEnd == 0; }
};

// Opens a copy of the game in a window, lets somebody play, and compares what they did at two frame rates.
RecordReport recordProject(const RecordOptions& options, const std::function<void(const std::string&)>& tell);

// The values that moved in `live`, and those that are more than 1% of their range away in `again`, which has the same steps.
std::vector<RecordReport::Parted> partedValues(const Recording& live, const Recording& again, std::size_t& moved);

std::string recordText(const RecordReport& report);
std::string recordJson(const RecordReport& report, const std::string& folder);

// Is `pattern` somewhere in `text`? `*` stands for any text and `?` for one character.
bool matches(std::string_view pattern, std::string_view text);

// The actions in the text of project.godot, without those of Godot itself.
std::vector<std::string> actionsOf(std::string_view project);

}  // namespace rsfr
