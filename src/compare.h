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
// `magnitude` is the size of the numbers the value was calculated with.
std::optional<Departure> firstDeparture(const Series& run, int runRate, const Series& ref,
                                        int refRate, const Allowance& allow,
                                        double magnitude = 0);

enum class Growth {
    Unclear,
    WithRate,     // change per second is proportional to the frame rate
    AgainstRate,  // inversely proportional
    Shrinks,      // the difference is proportional to the frame time
    // The distance to the reference changes in one place and then stays:
    Late,            // by no more than one frame earlier or later explains
    Once,            // by more than that
    OnceTimesDelta,  // the same, in proportion to the frame time
};

struct Finding {
    enum Verdict { Same, Still, Different, NotChecked };

    std::string name;
    Verdict verdict = NotChecked;
    std::string reason;  // for NotChecked
    bool runsDisagree = false;  // two runs at one rate, that is
    double lastSeen = 0;  // when no run reported it after this moment, otherwise 0

    // For Different: the earliest departure over all rates.
    int rate = 0;
    Departure at;
    bool onlyAtStart = false;     // it stands still after the first two frames
    std::vector<double> atFirst;  // one per rate, at the moment of the departure
    std::vector<double> atEnd;

    Growth growth = Growth::Unclear;
    double from = 0, to = 0;      // the stretch the growth was measured on
    std::vector<double> changes;  // one per rate over that stretch

    // For Late and Once at `rate`: `from` is the moment, `offset` the distance after it.
    double offset = 0;
    double delay = 0;  // for Late: the time in which the value moves that far
    std::string earlier;  // for both: the first value that was different before it
};

struct Report {
    std::vector<int> rates;
    int reference = 0;
    double seconds = 0;  // game time covered by the reference run
    std::vector<Finding> findings;
    std::vector<std::string> newSeeds;  // random generators with another seed in every run, "" is the global one
    std::vector<std::string> generators;  // without such a proof, lines of the project that make one
    std::vector<std::string> problems;  // reasons why nothing could be compared

    int count(Finding::Verdict v) const;
    bool runsDisagree() const;  // two runs at one rate, for any value
    // 0 all the same, 1 something differs, 2 something could not be checked
    int exitCode() const;
};

// `runs` holds two repeats per rate, and may hold runs with other random seeds at the
// reference rate.
Report compareRuns(const Config& config, const std::vector<Recording>& runs);

}  // namespace rsfr
