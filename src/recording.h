// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <map>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "config.h"

namespace rsfr {

struct Sample {
    double t = 0;
    double v = 0;
};
using Series = std::vector<Sample>;

// A change of Engine.time_scale.
struct TimeScale {
    double at = 0;    // the last physics step before it was over then
    double t = 0;     // the first drawn frame with it began then
    double scale = 1;
};

constexpr int kMovedChanges = 2;
constexpr int kOtherSeeds = 3;
constexpr int kDealt = 100;
constexpr int kDealtByPlace = kDealt + 4;
constexpr int kHeld = kDealt + 6;
constexpr int kMoreSeeds = 200;
constexpr int kMoreDeals = 300;
constexpr int kDealWays = 6;  // two deals for each of three ways
constexpr int kStepped = 1000;
constexpr int kSteppedHeld = 2000;

// Scripts that do what belongs to a drawn frame only as often as the slowest rate draws one.
struct Held {
    std::set<std::string> scripts;  // a path, and maybe a tab and a line
    bool others = false;            // all but those
    bool start = false;             // only in the first two frames of the slowest rate
    auto operator<=>(const Held&) const = default;
};

// Everything one run of the game printed.
struct Recording {
    int rate = 0;
    // 0 and 1, or kMovedChanges, or from kOtherSeeds on a run with another random seed, or from
    // kDealt on one in which every step has random numbers of its own, the same at every rate.
    // The first two of those go by the time, the next two by the order of what draws them. From
    // kDealtByPlace on each place in the scripts has numbers of its own, for each object. In the
    // two from kHeld on it gives the same number again and again. From kMoreSeeds on the runs have
    // other seeds, like those from kOtherSeeds on, but at the slowest and the fastest rate. From
    // kMoreDeals on they are deals like the first kDealWays, again and again with other numbers, but a place
    // that draws in every drawn frame has numbers of its own in all of them. From kStepped on some scripts
    // are held, see `held`, and from kSteppedHeld on every place gives the same random number again and again, too.
    int repeat = 0;
    int like = 0;    // for kMovedChanges: the slower rate whose scene and time scale changes this run takes over
    std::map<std::string, Series> values;
    std::map<std::string, double> notFinite;  // values that became infinite or no number, and when
    Series frames;      // the frame counter, used to prove the rate
    std::map<std::string, std::string> scanned;  // node path:property, and its group
    std::map<std::string, std::string> seeds;  // random generators, and what they started with
    std::set<std::string> reads;  // values that take random numbers when they are read
    std::set<std::string> loose;  // from kHeld on: scripts that still got random numbers from somewhere else
    Held held;  // from kStepped on
    std::map<std::string, std::set<int>> drawnFrames;  // from kStepped on: scripts that did something in drawn frames, and the lines
    int lines = 0;  // with values
    std::size_t room = kMostBytes;  // for values, in bytes
    long long drawn = -1;  // how many global random numbers were used, if that is known
    std::vector<double> sceneChanges;  // when another scene or the same one again began
    std::vector<TimeScale> timeScales;  // what the game asked for
    std::set<std::string> missing;  // watched nodes that never came
    bool paused = false;  // in a scan: the game was paused at the end
    bool live = false;    // somebody plays it
    bool window = false;
    std::vector<std::pair<int, std::string>> input;  // of a live run: the frame, and what comes behind the = in [input]
    std::vector<std::pair<int, std::string>> windows;  // from which frame on the window had that size
    std::set<std::string> notRecorded;  // what else was used
    bool notifier = false;  // the game asks what is on the screen
    std::string cut;  // why it ended too soon, and the rest can be used
    std::string scene;  // the one that was played
    double realSeconds = 0;  // how long it took
    std::string error;  // set when the run can't be used
    bool hung = false;  // the reason is that it did not end

    double lastTime() const { return frames.empty() ? 0 : frames.back().t; }
};

// The part of an output line that is meant for this program, or nothing. A line may
// start with "rsfr ", or an engine's log may have put a date or a category in front:
// "[2026.12.25-19.05.22:407][250]LogTemp: rsfr t=0.5 frame=30 x=1.25".
std::string_view rsfrPart(std::string_view line);

// Reads one output line and skips the game's own ones. Returns false when an rsfr
// line is malformed.
bool readLine(std::string_view line, Recording& into, std::string& error);

// Does the frame counter advance at the rate we asked for?
bool ranAtRate(const Recording& run, std::string& why);

// Did the game ask for the same time scales, one by one? A tween asks for other ones at every
// rate. One run may go on longer than the other.
bool sameScales(const Recording& a, const Recording& b);

// Linear interpolation, clamped at both ends. The series must not be empty.
double valueAt(const Series& s, double t);

}  // namespace rsfr
