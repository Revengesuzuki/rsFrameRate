// SPDX-License-Identifier: GPL-3.0-or-later
#include "cause.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <optional>

#include "recording.h"
#include "runner.h"

namespace rsfr {
namespace {

// Each run costs as much as one of the first eight. A reason in more scripts than this is no help either.
constexpr int kMostRuns = 40, kRunsForLines = 20;  // for a whole scenario
constexpr std::size_t kMostScripts = 3;

// Plays with some scripts held, and remembers what came out.
class Search {
public:
    Search(const Config& c, bool numbers, int& runs) : config(c), sameNumbers(numbers), count(runs) {}

    // Nothing when a run failed or there were too many.
    const Recording* at(int rate, const Held& held) {
        const auto key = std::pair(rate, held);
        if (const auto old = done.find(key); old != done.end()) return usable(old->second);
        if (failed || count >= most) return nullptr;
        ++count;
        Recording run = runHeld(config, {key}, sameNumbers).front();
        // The next ones would take as long.
        failed = failed || run.hung;
        // All of them stay in memory until the search is over, so only what is asked for does.
        std::size_t size = 0;
        run.frames = {};
        for (const auto& [name, series] : run.values) size += series.size() * sizeof(Sample);
        if (size > kMostBytesTogether / (kMostRuns + kRunsForLines)) {
            run.values.clear();
            failed = true;
        }
        return usable(done.emplace(key, std::move(run)).first->second);
    }

    void allowLines() { most = kMostRuns + kRunsForLines; }

    const Config& config;

private:
    static const Recording* usable(const Recording& r) { return r.error.empty() && r.loose.empty() ? &r : nullptr; }
    std::map<std::pair<int, Held>, Recording> done;
    const bool sameNumbers;
    int& count;
    int most = kMostRuns;
    bool failed = false;
};

class Question {
public:
    Question(Search& s, std::string n) : search(s), value(std::move(n)), allow(s.config.allowanceFor(value)) {
        // What a held script changes comes up to one frame of the slowest rate later.
        allow.frames = std::max(allow.frames, 1.5);
    }

    // Looks for a rate that differs from the slowest one when no script is held.
    bool findRate() {
        for (auto rate = search.config.rates.rbegin(); *rate != search.config.rates.front(); ++rate) {
            fast = *rate;
            whole = 0;
            if (const auto d = departure({}); d && *d) {
                // When it is gone for a part of the time there is no distance to compare with.
                whole = (*d)->ended ? 0 : beyond(**d);
                return true;
            }
        }
        return false;
    }

    // Is there a difference to the slowest rate when these scripts are held? Nothing when that can't be told. A tenth of
    // the whole one is as good as none, because rounding to other frames leaves a little.
    std::optional<bool> differs(const Held& held) {
        const auto d = departure(held);
        if (!d) return std::nullopt;
        return d->has_value() && ((*d)->ended || beyond(**d) > whole / 10);
    }

    // For something that takes the difference away: does it stay when all others are held, and not this?
    std::optional<bool> isNeeded(const std::set<std::string>& names) {
        for (const auto& name : names) {
            const auto others = differs({{name}, true, false});
            if (!others || !*others) return others;
        }
        return true;
    }

    static inline const Held all{{}, true};

private:
    static double beyond(const Departure& d) { return std::abs(d.value - d.nearest) - d.allowed; }

    std::optional<std::optional<Departure>> departure(const Held& held) {
        const int slow = search.config.rates.front();
        const Recording *a = search.at(slow, all), *b = search.at(fast, held);
        if (!a || !b) return std::nullopt;
        const auto want = a->values.find(value), have = b->values.find(value);
        if (want == a->values.end() || have == b->values.end()) return std::nullopt;
        return firstDeparture(have->second, fast, want->second, slow, allow, 0, a->timeScales, true);
    }

    Search& search;
    std::string value;
    Allowance allow;
    int fast = search.config.rates.back();
    double whole = 0;  // how far it is beyond the allowed when no script is held
};

using Names = std::set<std::string>;

// Looks for a small set of `names` that takes the difference away, and adds one after the other. Each is the last one of
// the shortest list that is enough, together with those that were found before. Empty when it gets too large.
std::optional<Names> smallest(Question& q, std::vector<std::string> names) {
    Names found;
    while (found.size() < kMostScripts && !names.empty()) {
        std::size_t few = 0, enough = names.size();  // the first `few` are not enough
        while (enough - few > 1) {
            const std::size_t middle = (few + enough) / 2;
            auto some = found;
            some.insert(names.begin(), names.begin() + static_cast<std::ptrdiff_t>(middle));
            const auto left = q.differs({some, false});
            if (!left) return std::nullopt;
            (*left ? few : enough) = middle;
        }
        found.insert(names[enough - 1]);
        names.resize(enough - 1);
        const auto left = q.differs({found, false});
        if (!left) return std::nullopt;
        if (!*left) return found;
    }
    return Names{};
}

struct Answer {
    Finding::Search search = Finding::GaveUp;
    Names names;
};

Answer look(Question& q, std::vector<std::string> scripts, const std::vector<Names>& known) {
    for (const Names& k : known)
        if (!q.differs({k, false}).value_or(true) && q.isNeeded(k).value_or(false)) return {Finding::Found, k};
    Names either;
    while (either.size() <= kMostScripts) {
        const auto found = smallest(q, scripts);
        if (!found) return {};
        if (found->empty()) break;
        if (either.empty()) {
            const auto needed = q.isNeeded(*found);
            if (!needed) return {};
            if (*needed) return {Finding::Found, *found};
        }
        // One script is enough, but it isn't the only one. A script that calls another one looks like that.
        if (found->size() > 1) break;
        either.insert(*found->begin());
        std::erase(scripts, *found->begin());
        const auto more = q.differs({either, true});
        if (!more) return {};
        if (*more) return {Finding::Either, either};
    }
    return {Finding::NoScript, {}};
}

// Not all lines have to matter in a script that has several.
void narrowLines(Question& q, std::vector<Script>& scripts) {
    std::vector<std::string> places;
    const auto place = [](const Script& s, int line) { return s.file + "\t" + std::to_string(line); };
    for (const Script& s : scripts)
        for (const int line : s.lines) places.push_back(place(s, line));
    if (places.size() == scripts.size()) return;
    const auto few = smallest(q, places);
    if (!few || few->empty() || !q.isNeeded(*few).value_or(false)) return;
    for (Script& s : scripts) {
        auto lines = s.lines;
        std::erase_if(lines, [&](int line) { return !few->contains(place(s, line)); });
        if (!lines.empty()) s.lines = lines;
    }
}

void findIn(const Config& all, Report& report, bool fixedSeeds, int& runs) {
    Config config = all;
    config.fixSeeds = fixedSeeds;
    std::vector<Finding*> open;
    for (Finding& f : report.findings)
        // Those come from many runs with other random numbers, so a single one shows nothing.
        if (f.verdict == Finding::Different && f.seedsFixed == fixedSeeds && !f.spread && !f.onset) {
            open.push_back(&f);
            f.search = Finding::GaveUp;  // until there is an answer
            config.keep.insert(f.name);
        }
    if (open.empty()) return;
    std::optional<Search> search;
    std::vector<Names> known;
    for (const bool sameNumbers : {false, true}) {
        search.emplace(config, sameNumbers, runs);
        const Recording* slow = search->at(config.rates.front(), Question::all);
        if (!slow || (!sameNumbers && slow->drawn != 0)) continue;
        break;
    }
    const Recording* held = search->at(config.rates.back(), Question::all);
    if (!held) return;
    std::map<std::string, std::set<int>> used = search->at(config.rates.front(), Question::all) ? search->at(config.rates.front(), Question::all)->drawnFrames : held->drawnFrames;
    for (const auto& [file, lines] : held->drawnFrames) used[file].insert(lines.begin(), lines.end());
    std::vector<std::string> scripts;
    for (const auto& [file, lines] : used) scripts.push_back(file);

    for (Finding* f : open) {
        Question q(*search, f->name);
        if (!q.findRate()) continue;
        const auto after = q.differs(Question::all);
        if (!after) continue;
        if (*after) {
            f->search = Finding::NotInScripts;
            continue;
        }
        const Answer answer = look(q, scripts, known);
        f->search = answer.search;
        if (answer.search == Finding::Found && std::find(known.begin(), known.end(), answer.names) == known.end()) known.push_back(answer.names);
        for (const auto& file : answer.names) f->scripts.push_back({file, {used[file].begin(), used[file].end()}});
    }
    // Only now, because a name is worth more than a line when there are too many runs.
    search->allowLines();
    for (Finding* f : open)
        if (f->search == Finding::Found || f->search == Finding::Either) {
            Question q(*search, f->name);
            if (!q.findRate()) continue;
            if (f->search == Finding::Found) narrowLines(q, f->scripts);
            // A fast rate draws some frames before the first physics step, so something may begin in another order.
            Names names;
            for (const Script& s : f->scripts) names.insert(s.file);
            f->onlyStart = !q.differs({names, false, true}).value_or(true);
        }
}

}  // namespace

void findCauses(const Config& config, Report& report) {
    // A scan does not show the scripts, and it may have hundreds of values.
    if (config.engine != Config::Godot || !config.findScript || config.scan) return;
    int runs = 0;
    findIn(config, report, false, runs);
    findIn(config, report, true, runs);
}

}  // namespace rsfr
