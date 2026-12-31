// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <optional>
#include <string>
#include <vector>

#include "config.h"
#include "recording.h"

namespace rsfr {

// Where one series leaves the range that another one allows.
struct Departure {
    double t = 0;
    double value = 0;
    double nearest = 0;  // closest reference value inside the timing slack
    double allowed = 0;
    bool ended = false;  // the value stopped being reported
};

// Checks every sample of `run` against `ref`. Both must not be empty.
// `magnitude` is the size of the numbers the value was calculated with. `scales` are the
// changes of the time scale in `ref`: in slow motion the allowed frames last longer. With `farthest` it is
// not the first departure but the one that goes farthest beyond what is allowed.
std::optional<Departure> firstDeparture(const Series& run, int runRate, const Series& ref,
                                        int refRate, const Allowance& allow,
                                        double magnitude = 0,
                                        const std::vector<TimeScale>& scales = {}, bool farthest = false);

// Where a value ended in several runs with other random numbers, at the slowest and at the fastest rate.
struct Spread {
    int runs = 0;  // at each of the two
    double low[2] = {0, 0}, high[2] = {0, 0};
};
constexpr int kSpreadRuns = 8;

// When a value first left the one it began with, in the same runs. For something that is switched on once.
struct Onset {
    int runs = 0;  // at each of the two rates, kSpreadRuns or twice as many
    std::optional<double> middle[2];  // nothing when most runs never got there
};

// How many more of them it takes to know that for `name`. 0 when there are enough.
int runsMissing(const std::string& name, const Config& config, const std::vector<Recording>& runs);

enum class Growth {
    Unclear,
    WithRate,     // change per second is proportional to the frame rate
    AgainstRate,  // inversely proportional
    Shrinks,      // the difference is proportional to the frame time
    Waits,        // it changes in equal steps, and the time between them is rounded up to whole frames
    Several,      // the run falls behind the reference, or gets ahead, by a little at several moments
    WithinFrame,  // only because less than one frame is allowed
    // The distance to the reference changes in one place and then stays:
    Late,            // by no more than one frame earlier or later explains
    Once,            // by more than that
    OnceTimesDelta,  // the same, in proportion to the frame time
};

// A script that does something in drawn frames, and the lines where it does.
struct Script {
    std::string file;
    std::vector<int> lines;
};

struct Finding {
    enum Verdict { Same, Still, Different, NotChecked };

    std::string name;
    Verdict verdict = NotChecked;
    std::string reason;  // for NotChecked
    bool runsDisagree = false;  // two runs at one rate, that is
    std::vector<int> moved;  // for Same: rates that only agree when the scene or the time scale changes at the same moment
    bool random = false;  // for NotChecked: another seed explains the difference
    bool seedsFixed = false;  // the game takes a new seed in every run, so it was judged in runs without that
    bool dealt = false;   // for Same: only when every step has the same random numbers at every rate
    int deal = 0;         // then: the first of the two deals that show it
    int doubtful = 0;     // and the rate that was different before
    bool held = false;    // for Different: also when every place in the scripts gives the same number every time
    bool open = false;    // more runs with other random numbers may show that the rate matters, or that it doesn't
    std::optional<Spread> spread;  // for Different: when the two ends of it don't touch
    std::optional<Onset> onset;    // for Different: when it nearly always comes earlier at the fastest rate
    double lastSeen = 0;  // when no run reported it after this moment, otherwise 0

    // For Different: the earliest departure over all rates.
    int rate = 0;
    Departure at;
    std::vector<int> differing;  // all rates with one
    bool onlyAtStart = false;     // it stands still after the first two frames
    std::vector<double> atFirst;  // one per rate, at the moment of the departure
    std::vector<double> atEnd;

    Growth growth = Growth::Unclear;
    double from = 0, to = 0;      // the stretch the growth was measured on
    std::vector<double> changes;  // one per rate over that stretch. For Waits the time between two steps
    bool partly = false;          // for WithRate: a part of the change is the same at every rate
    bool inFrames = false;        // for WithRate: the same at every rate when it is counted in frames
    int frames = 0;               // for how many

    // For Late and Once at `eventRate`: `from` is the moment, `offset` the distance after it.
    int eventRate = 0;  // not `rate` when that one is only different within a frame
    double offset = 0;
    double delay = 0;  // for Late: the time in which the value moves that far. For Several: how far behind each time
    std::vector<double> moments;  // for Several
    std::string earlier;  // for both: the first value that was different before it

    // For Different in Godot: the smallest set of scripts that takes the difference away when they do what they
    // do in drawn frames at the same moments at every rate. See cause.h.
    std::vector<Script> scripts;
    enum Search {
        NotLooked,
        NotInScripts,  // it stays when all of them do that
        NoScript,      // it goes away, but nothing shows which ones matter
        GaveUp,
        Either,        // each of `scripts` is enough on its own
        Found,
    } search = NotLooked;
    bool onlyStart = false;  // it is enough when `scripts` do that in the first two frames of the slowest rate
};

// A change of the scene or of the time scale that came at another moment than at the
// reference rate.
struct MovedChange {
    int rate = 0;
    double at = 0, reference = 0;
};

// Slow motion that began at the same moment in two runs at one rate, and ended at different
// ones. The second run takes more real time, so that is what the real clock does.
struct ClockedScale {
    int rate = 0;
    double began = 0;
    double ended[2] = {0, 0};  // 0 when it went on until the run was over
};

struct Report {
    std::vector<int> rates;
    int reference = 0;
    double seconds = 0;  // game time covered by the reference run
    std::vector<Finding> findings;
    std::vector<MovedChange> sceneChanges;  // the first one at each rate, if a finding depends on it
    std::vector<MovedChange> timeScales;    // the same for Engine.time_scale
    std::vector<std::string> reads;  // values that take random numbers when they are read, if that matters
    std::vector<long long> drawn;  // random numbers used at each rate, if it is more at higher ones and that matters
    std::optional<ClockedScale> clockedScale;  // only when two runs disagree
    std::vector<std::string> newSeeds;  // random generators with another seed in every run, "" is the global one
    std::vector<std::string> clockSeeds;  // without such a proof, lines of the project that take a seed from the clock
    std::vector<std::string> generators;  // the same for lines that make one
    std::vector<std::string> problems;  // reasons why nothing could be compared

    int count(Finding::Verdict v) const;
    bool runsDisagree() const;  // two runs at one rate, for any value
    // 0 all the same, 1 something differs, 2 something could not be checked
    int exitCode() const;
};

// Rates at which a change of the scene or of the time scale comes at another moment than at
// the reference rate.
std::vector<int> movedChanges(const Config& config, const std::vector<Recording>& runs);

// `runs` holds two repeats per rate, and may hold runs with other random seeds and runs with
// moved changes of the scene or of the time scale.
Report compareRuns(const Config& config, const std::vector<Recording>& runs);

// Puts the worst findings first and names the one that came before a single event.
void sortFindings(const Config& config, Report& report);

}  // namespace rsfr
