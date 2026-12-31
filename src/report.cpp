// SPDX-License-Identifier: GPL-3.0-or-later
#include "report.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "json.h"
#include "text.h"

namespace rsfr {
namespace {

std::string pad(const std::string& s, std::size_t width) {
    return s.size() >= width ? s : std::string(width - s.size(), ' ') + s;
}

std::string row(const std::string& label, const std::vector<std::string>& cells) {
    std::string out = "    " + label + std::string(label.size() < 14 ? 14 - label.size() : 1, ' ');
    for (const auto& c : cells) out += ' ' + pad(c, 11);
    return out + "\n";
}

std::vector<std::string> words(const std::vector<double>& v) {
    std::vector<std::string> out;
    for (const double x : v) out.push_back(word(x));
    return out;
}

std::string times(double v, int digits = 2) {
    char buf[32];
    std::snprintf(buf, sizeof buf, "%.*f", digits, v);
    return buf;
}

std::string lastSeen(const Finding& f) {
    return f.lastSeen > 0 ? " (last seen at " + word(f.lastSeen) + " s)" : "";
}

// How the tool dealt with the random numbers of a value.
std::string randomNote(const Finding& f) {
    const std::string numbers = f.dealt ? "random numbers dealt again" : f.held ? "random numbers held still" : "";
    if (!f.seedsFixed) return numbers.empty() ? "" : " (" + numbers + ")";
    return " (seeds fixed" + (numbers.empty() ? "" : ", " + numbers) + ")";
}

std::string linesOf(const Script& s) {
    std::string out = s.lines.size() > 1 ? "lines " : "line ";
    for (std::size_t i = 0; i < s.lines.size() && i < 4; ++i) out += (i ? ", " : "") + std::to_string(s.lines[i]);
    return out + (s.lines.size() > 4 ? " and more" : "");
}

void addScripts(std::string& out, const Report& r, const Finding& f) {
    if (f.search == Finding::NotLooked) return;
    const std::string slow = std::to_string(r.rates.front()) + " FPS";
    const bool several = f.scripts.size() > 1;
    if (f.search == Finding::Found)
        out += several ? "    Look at these scripts, it takes all of them:\n" : "    Look at this script:\n";
    if (f.search == Finding::Either) out += "    Look at these scripts, one of them may call the other:\n";
    for (const Script& s : f.scripts) out += "      " + plain(s.file) + ", " + linesOf(s) + "\n";
    if (f.search == Finding::Found)
        out += "    When only " + std::string(several ? "they do" : "it does") + " that part as often as at " + slow +
               ", the difference is gone. When only the others do, it stays.\n";
    else if (f.search == Finding::Either)
        out += "    When only one of them does that part as often as at " + slow + ", the difference is gone.\n";
    if (f.onlyStart) out += "    That is enough in the first frames, so something begins in another order there.\n";
    if (f.search == Finding::NotInScripts)
        out += "    No script is named, because it stays when all scripts do their part in drawn frames as often as\n    at " + slow +
               ". It may come from a Timer or an animation, or from something that is noticed a frame later.\n";
    else if (f.search == Finding::NoScript)
        out += "    It goes away when all scripts do their part in drawn frames as often as at " + slow +
               ",\n    but nothing shows which one it is.\n";
    else if (f.search == Finding::GaveUp)
        out += "    The search for the script ended without an answer.\n";
}

void addDifferent(std::string& out, const Report& r, const Finding& f) {
    out += "DIFFERENT    " + plain(f.name) + randomNote(f) + "\n";
    std::vector<std::string> rates;
    for (const int rate : r.rates) rates.push_back(std::to_string(rate) + " FPS");
    out += row("", rates);
    if (f.atFirst.empty()) return void(out += row("game seconds", words(f.atEnd)));
    out += row("at " + word(f.at.t) + " s", words(f.atFirst));
    out += row("at the end", words(f.atEnd));
    if (f.at.ended) {
        out += "    " + std::to_string(f.rate) + " FPS and " + std::to_string(r.reference) +
               " FPS don't report it over the same stretch of time.\n";
    } else {
        out += "    First at " + std::to_string(f.rate) + " FPS: " + word(f.at.value) + ". The closest " +
               std::to_string(r.reference) + " FPS gets around that moment is " + word(f.at.nearest) +
               ", and " + word(f.at.allowed) + " is allowed.\n";
    }
    if (f.spread) {
        const Spread& s = *f.spread;
        const auto range = [](double low, double high) { return low == high ? "at " + word(low) : "between " + word(low) + " and " + word(high); };
        out += "    In " + std::to_string(s.runs) + " runs with other random numbers it ended " + range(s.low[0], s.high[0]) + " at " +
               std::to_string(r.rates.front()) + " FPS and\n    " + range(s.low[1], s.high[1]) + " at " + std::to_string(r.rates.back()) +
               " FPS.\n    So the rate matters whatever the numbers are. A chance that is taken in every drawn\n    frame looks like that, however long a frame is.\n";
    }
    if (f.onset) {
        const auto when = [](const std::optional<double>& t) { return t ? "after " + word(*t) + " s" : std::string("not at all"); };
        out += "    In " + std::to_string(f.onset->runs) + " runs with other random numbers it first changed " + when(f.onset->middle[0]) + " at " +
               std::to_string(r.rates.front()) + " FPS and\n    " + when(f.onset->middle[1]) + " at " + std::to_string(r.rates.back()) +
               " FPS, in the middle one of them.\n    A chance that is taken in every drawn frame looks like that: it comes true sooner when there are\n    more frames.\n";
    }
    if (f.growth == Growth::Waits) {
        out += row("s for a step", words(f.changes));
        out += "    It changes in equal steps, and the time between two of them is up to one frame too\n"
               "    long. That is what a cooldown or a timer looks like that only starts again in the\n"
               "    next frame. Carry the rest over, or count in _physics_process.\n";
    } else if (f.growth == Growth::WithinFrame) {
        out += "    With 1 frame allowed nothing would be different. Between two physics steps or two\n"
               "    drawn frames the value goes further than what is allowed, so a right game is\n"
               "    different too. Allow at least 1 frame.\n";
    } else if (f.growth == Growth::Several) {
        std::string when;
        for (std::size_t i = 0; i < f.moments.size() && i < 3; ++i) when += (i ? ", " : "") + times(f.moments[i], 1);
        out += "    At " + std::to_string(f.eventRate) + " FPS it gets " + times(std::abs(f.delay) * 1000, 0) + " ms " +
               (f.delay > 0 ? "behind" : "ahead") + " at about " + when + (f.moments.size() > 3 ? " s and so on" : " s") +
               ",\n    and in between it moves as it should. That is what a hit, a turn or the end of a wait\n"
               "    looks like that is only noticed in the next frame.\n";
    } else if (f.growth == Growth::Shrinks) {
        out += "    The difference shrinks with the length of a frame. That is what delta time in\n"
               "    a simple step-by-step calculation looks like, or an action that waits for the\n"
               "    next frame again and again. So does a part that is multiplied by delta time\n"
               "    once too often. If it is small enough for your game, allow it under [allow].\n";
    } else if (f.growth == Growth::Late || f.growth == Growth::Once || f.growth == Growth::OnceTimesDelta) {
        out += "    From about " + times(f.from, 1) + " s on it is " + word(std::abs(f.offset)) +
               (f.offset > 0 ? " higher" : " lower") + " at " + std::to_string(f.eventRate) + " FPS, and that stays so.\n";
        if (f.growth == Growth::Late)
            out += "    The value moves that far in about " + times(f.delay * 1000, 0) + " ms. One event a frame early or\n"
                   "    late leaves that behind, such as a restart or the end of an animation.\n";
        else if (f.growth == Growth::OnceTimesDelta)
            out += "    That is what a one-time change multiplied by delta time looks like.\n";
        else
            out += "    So one thing went another way there, for example a hit or a collision.\n";
        if (!f.earlier.empty())
            out += "    Here " + plain(f.earlier) + " was different before that, and this may only follow from it.\n";
    } else if (f.inFrames) {
        out += "    From about " + times(f.from) + " s on it does the same at every rate for " + std::to_string(f.frames) +
               " drawn frames, however\n    long a frame is. That is what a fixed step or a fixed factor per frame looks like,\n"
               "    without delta time.\n";
    } else if (f.growth != Growth::Unclear) {
        const bool with = f.growth == Growth::WithRate;
        const double ratio = f.changes.back() / f.changes.front();
        out += "    From " + word(f.from) + " to " + word(f.to) + " s it changes " +
               times(with ? ratio : 1 / ratio) + " times as much at " +
               std::to_string(with ? r.rates.back() : r.rates.front()) + " FPS as at " +
               std::to_string(with ? r.rates.front() : r.rates.back()) + ".\n";
        out += f.partly ? "    Part of it follows the frame rate. That is what a fixed step per frame looks like,\n"
                          "    without delta time.\n"
               : with ? "    That is what a fixed step per frame looks like, without delta time.\n"
                      : "    That is what delta time where it doesn't belong looks like: applied twice, on\n"
                      "    mouse travel, or the delta time of a frame in a physics step.\n";
    }
}

const char* verdictName(Finding::Verdict v) {
    switch (v) {
        case Finding::Same: return "same";
        case Finding::Still: return "still";
        case Finding::Different: return "different";
        case Finding::NotChecked: break;
    }
    return "not checked";
}

// The rates in `rates` at which one of `changes` came at another moment.
std::vector<int> ratesOf(const std::vector<int>& rates, const std::vector<MovedChange>& changes) {
    std::vector<int> out;
    for (const int rate : rates)
        if (std::any_of(changes.begin(), changes.end(), [&](const MovedChange& c) { return c.rate == rate; }))
            out.push_back(rate);
    return out;
}

std::string movedNote(const Report& r, const Finding& f) {
    const bool scene = !ratesOf(f.moved, r.sceneChanges).empty(), scale = !ratesOf(f.moved, r.timeScales).empty();
    if (f.dealt) return randomNote(f);
    const std::string seeds = f.seedsFixed ? "seeds fixed" : "";
    const std::string moved = scene && scale ? "scene and time scale changes moved" : scene ? "scene change moved" : scale ? "time scale change moved" : "";
    if (seeds.empty() && moved.empty()) return "";
    return " (" + seeds + (seeds.empty() || moved.empty() ? "" : ", ") + moved + ")";
}

void addChanges(std::string& out, const char* what, const Report& r, const std::vector<MovedChange>& changes) {
    for (const auto& c : changes)
        out += "    At " + std::to_string(c.rate) + " FPS the " + what + " changed at " + word(c.at) + " s, at " +
               std::to_string(r.reference) + " FPS at " + word(c.reference) + " s.\n";
}

std::string changeList(const std::vector<MovedChange>& changes) {
    std::string out = "[";
    for (std::size_t i = 0; i < changes.size(); ++i)
        out += std::string(i ? "," : "") + "{\"rate\":" + std::to_string(changes[i].rate) + ",\"time\":" +
               exact(changes[i].at) + ",\"reference\":" + exact(changes[i].reference) + "}";
    return out + "]";
}

std::string rateList(const std::vector<int>& rates) {
    std::string out = "[";
    for (std::size_t i = 0; i < rates.size(); ++i) out += (i ? "," : "") + std::to_string(rates[i]);
    return out + "]";
}

std::string list(const std::vector<double>& v) {
    std::string out = "[";
    for (std::size_t i = 0; i < v.size(); ++i) out += (i ? "," : "") + exact(v[i]);
    return out + "]";
}

}  // namespace

std::vector<std::string> disagreementNote(const Report& r) {
    std::vector<std::string> out;
    constexpr std::size_t kMost = 3;
    const bool fixed = std::any_of(r.findings.begin(), r.findings.end(), [](const Finding& f) { return f.seedsFixed; });
    if (!r.runsDisagree() && !fixed) return out;
    const char* again = "So the tool gave them the same seeds in every run and compared again.";
    if (r.clockedScale) {
        const auto& s = *r.clockedScale;
        const auto end = [](double t) { return t > 0 ? "ended at " + word(t) + " s" : std::string("did not end"); };
        out.push_back("In two runs at " + std::to_string(s.rate) + " FPS slow motion began at " + word(s.began) + " s. In the first one it");
        out.push_back(end(s.ended[0]) + ", in the second one it " + end(s.ended[1]) + ".");
        out.push_back("So the game may look at the real clock to end it, for example with");
        out.push_back("Time.get_ticks_msec(). A timer that ignores the time scale can be compared:");
        out.push_back("create_timer(0.1, true, false, true)");
    }
    if (r.newSeeds.empty()) {
        const auto add = [&](const std::vector<std::string>& lines) {
            for (std::size_t i = 0; i < lines.size() && i < kMost; ++i) out.push_back(plain(lines[i]));
            if (lines.size() > kMost) out.push_back("and " + std::to_string(lines.size() - kMost) + " more");
        };
        if (r.clockSeeds.empty() && r.generators.empty()) return out;
        out.push_back("Random numbers may be the reason why two runs disagree.");
        if (!r.clockSeeds.empty()) {
            out.push_back("The game takes a seed from the clock:");
            add(r.clockSeeds);
        }
        if (!r.generators.empty()) {
            out.push_back("A RandomNumberGenerator starts from a new seed in every run, unless the game sets one:");
            add(r.generators);
        }
        if (fixed) out.push_back(again);
        return out;
    }
    out.push_back("Random numbers are the likely reason why two runs disagree:");
    for (std::size_t i = 0; i < r.newSeeds.size() && i < kMost; ++i)
        out.push_back(r.newSeeds[i].empty() ? "The game picks a new seed in every run, most likely with randomize()."
                                            : plain(r.newSeeds[i]) + " starts from a new seed in every run.");
    if (r.newSeeds.size() > kMost) out.push_back("and " + std::to_string(r.newSeeds.size() - kMost) + " more");
    out.push_back(fixed ? again : "With a fixed seed the runs can be compared.");
    return out;
}

std::string describe(const Report& r, const Finding& f) {
    std::string out;
    addDifferent(out, r, f);
    return out;
}

const char* searchName(const Finding& f) {
    static constexpr const char* kNames[] = {"", "not in scripts", "unclear", "gave up", "either", "found"};
    return kNames[f.search];
}

std::string asText(const Report& r) {
    std::string out;
    for (const auto& p : r.problems) out += "NOT CHECKED  " + p + "\n";
    for (const auto& f : r.findings) {
        switch (f.verdict) {
            case Finding::Different:
                addDifferent(out, r, f);
                addScripts(out, r, f);
                break;
            case Finding::NotChecked: out += "NOT CHECKED  " + plain(f.name) + (f.seedsFixed ? " (seeds fixed)" : "") + ": " + plain(f.reason, 1000) + "\n"; break;
            case Finding::Same: out += "SAME         " + plain(f.name) + lastSeen(f) + movedNote(r, f) + "\n"; break;
            case Finding::Still: out += "NEVER MOVED  " + plain(f.name) + lastSeen(f) + movedNote(r, f) + "\n"; break;
        }
    }
    addChanges(out, "scene", r, r.sceneChanges);
    if (!r.sceneChanges.empty())
        out += "    A new scene waits for the end of a drawn frame. When it comes at the same moment,\n"
               "    the marked values are the same.\n";
    addChanges(out, "time scale", r, r.timeScales);
    if (!r.timeScales.empty())
        out += "    Godot takes Engine.time_scale when a drawn frame begins. When it changes at the same\n"
               "    moment, the marked values are the same.\n";
    if (std::any_of(r.findings.begin(), r.findings.end(), [](const Finding& f) { return f.dealt; }))
        out += "    Another rate only changes which random numbers a marked value gets. With the\n"
               "    same ones at every rate, the marked values are the same.\n";
    if (std::any_of(r.findings.begin(), r.findings.end(), [](const Finding& f) { return f.held; }))
        out += "    With another seed a marked value changes too. But it still depends on the frame rate when\n"
               "    every line that draws a random number gives the same one again and again. The numbers\n"
               "    above are from such a run.\n";
    for (const auto& name : r.reads)
        out += "    Reading " + plain(name) + " takes random numbers, because its getter draws them. That shifts the\n"
               "    ones of the game, so leave it out of [watch].\n";
    if (!r.drawn.empty())
        out += "    The game took " + std::to_string(r.drawn.front()) + " global random numbers at " + std::to_string(r.rates.front()) +
               " FPS and " + std::to_string(r.drawn.back()) + " at " + std::to_string(r.rates.back()) +
               " FPS.\n    So some are drawn in every drawn frame, for example for a camera shake, and that shifts\n"
               "    the ones that come after them. With a RandomNumberGenerator of its own that part\n"
               "    leaves the others alone.\n";
    for (const auto& line : disagreementNote(r)) out += "    " + line + "\n";
    if (!r.findings.empty()) {
        out += "\n" + std::to_string(r.count(Finding::Different)) + " different, " +
               std::to_string(r.count(Finding::NotChecked)) + " not checked, " +
               std::to_string(r.count(Finding::Same)) + " same, " +
               std::to_string(r.count(Finding::Still)) + " never moved, over " + word(r.seconds) +
               " s of game time\n";
    }
    if (r.exitCode() == 2 && r.problems.empty() && r.count(Finding::NotChecked) == 0)
        out += "No value moved, so this scenario proves nothing.\n";
    return out;
}

std::string asJson(const Report& r, const std::string& scenario) {
    std::string out = "{\"tool\":\"rsframerate\",\"version\":" + jsonString(RSFR_VERSION) +
                      ",\"scenario\":" + jsonString(scenario) + ",\"exitCode\":" +
                      std::to_string(r.exitCode()) + ",\"reference\":" + std::to_string(r.reference) +
                      ",\"rates\":[";
    for (std::size_t i = 0; i < r.rates.size(); ++i)
        out += (i ? "," : "") + std::to_string(r.rates[i]);
    out += "],\"seconds\":" + exact(r.seconds) + ",\"problems\":[";
    for (std::size_t i = 0; i < r.problems.size(); ++i) out += (i ? "," : "") + jsonString(r.problems[i]);
    out += "],\"newSeeds\":[";
    for (std::size_t i = 0; i < r.newSeeds.size(); ++i)
        out += (i ? "," : "") + jsonString(r.newSeeds[i].empty() ? "global" : r.newSeeds[i]);
    out += "],\"sceneChanges\":" + changeList(r.sceneChanges) + ",\"timeScaleChanges\":" + changeList(r.timeScales) +
           ",\"readsRandomNumbers\":[" + [&] {
               std::string s;
               for (const auto& name : r.reads) s += (s.empty() ? "" : ",") + jsonString(name);
               return s;
           }() + "],\"drawnNumbers\":[" + [&] {
               std::string s;
               for (const long long n : r.drawn) s += (s.empty() ? "" : ",") + std::to_string(n);
               return s;
           }() + "],\"clockedScale\":" +
           (r.clockedScale ? "{\"rate\":" + std::to_string(r.clockedScale->rate) + ",\"began\":" + exact(r.clockedScale->began) +
                                 ",\"ended\":[" + exact(r.clockedScale->ended[0]) + "," + exact(r.clockedScale->ended[1]) + "]}"
                           : "null") +
           ",\"clockSeeds\":[";
    for (std::size_t i = 0; i < r.clockSeeds.size(); ++i) out += (i ? "," : "") + jsonString(r.clockSeeds[i]);
    out += "],\"generators\":[";
    for (std::size_t i = 0; i < r.generators.size(); ++i) out += (i ? "," : "") + jsonString(r.generators[i]);
    out += "],\"values\":[";
    for (std::size_t i = 0; i < r.findings.size(); ++i) {
        const auto& f = r.findings[i];
        out += std::string(i ? "," : "") + "\n{\"name\":" + jsonString(f.name) + ",\"verdict\":\"" +
               verdictName(f.verdict) + "\"";
        if (!f.reason.empty()) out += ",\"reason\":" + jsonString(f.reason);
        if (const auto rates = ratesOf(f.moved, r.sceneChanges); !rates.empty())
            out += ",\"sceneChangeMoved\":" + rateList(rates);
        if (const auto rates = ratesOf(f.moved, r.timeScales); !rates.empty())
            out += ",\"timeScaleMoved\":" + rateList(rates);
        if (f.random) out += std::string(",\"randomNumbers\":") + (f.dealt ? "\"dealt again\"" : "\"seed\"");
        if (f.spread) {
            const Spread& s = *f.spread;
            out += ",\"spread\":{\"runs\":" + std::to_string(s.runs) + ",\"rates\":[" + std::to_string(r.rates.front()) + "," +
                   std::to_string(r.rates.back()) + "],\"ended\":[[" + exact(s.low[0]) + "," + exact(s.high[0]) + "],[" +
                   exact(s.low[1]) + "," + exact(s.high[1]) + "]]}";
        }
        if (f.onset) {
            const auto when = [](const std::optional<double>& t) { return t ? exact(*t) : std::string("null"); };
            out += ",\"firstChange\":{\"runs\":" + std::to_string(f.onset->runs) + ",\"rates\":[" + std::to_string(r.rates.front()) + "," +
                   std::to_string(r.rates.back()) + "],\"middle\":[" + when(f.onset->middle[0]) + "," + when(f.onset->middle[1]) + "]}";
        }
        if (f.held) out += ",\"randomNumbers\":\"held still\"";
        if (f.seedsFixed) out += ",\"seedsFixed\":true";
        if (f.lastSeen > 0) out += ",\"lastSeen\":" + exact(f.lastSeen);
        if (f.verdict == Finding::Different) {
            out += ",\"time\":" + exact(f.at.t) + ",\"rate\":" + std::to_string(f.rate) +
                   ",\"value\":" + exact(f.at.value) + ",\"nearest\":" + exact(f.at.nearest) +
                   ",\"allowed\":" + exact(f.at.allowed) + ",\"stoppedReporting\":" +
                   (f.at.ended ? "true" : "false") + ",\"atTime\":" + list(f.atFirst) +
                   ",\"atEnd\":" + list(f.atEnd);
            if (f.search != Finding::NotLooked) {
                out += std::string(",\"search\":\"") + searchName(f) + "\"";
                out += ",\"scripts\":[";
                for (std::size_t k = 0; k < f.scripts.size(); ++k) {
                    out += (k ? "," : "") + ("{\"file\":" + jsonString(f.scripts[k].file)) + ",\"lines\":[";
                    for (std::size_t n = 0; n < f.scripts[k].lines.size(); ++n) out += (n ? "," : "") + std::to_string(f.scripts[k].lines[n]);
                    out += "]}";
                }
                out += "]";
            }
            if (f.growth == Growth::Waits) out += ",\"growth\":\"waits for frames\",\"changes\":" + list(f.changes);
            else if (f.growth == Growth::Shrinks) out += ",\"growth\":\"shrinks with frame time\"";
            else if (f.growth == Growth::Several)
                out += ",\"growth\":\"several events\",\"eventRate\":" + std::to_string(f.eventRate) + ",\"behind\":" + exact(f.delay) +
                       ",\"moments\":" + list(f.moments);
            else if (f.growth == Growth::WithinFrame) out += ",\"growth\":\"within a frame\"";
            else if (f.growth == Growth::Late || f.growth == Growth::Once || f.growth == Growth::OnceTimesDelta)
                out += std::string(",\"growth\":") +
                       (f.growth == Growth::Late   ? "\"one late event\""
                        : f.growth == Growth::Once ? "\"one-time change\""
                                                   : "\"one-time change with delta\"") +
                       ",\"eventRate\":" + std::to_string(f.eventRate) + ",\"from\":" + exact(f.from) + ",\"offset\":" + exact(f.offset) +
                       (f.growth == Growth::Late ? ",\"delay\":" + exact(f.delay) : "") +
                       (f.earlier.empty() ? "" : ",\"earlier\":" + jsonString(f.earlier));
            else if (f.growth != Growth::Unclear)
                out += std::string(",\"growth\":") +
                       (f.growth == Growth::WithRate ? "\"with rate\"" : "\"against rate\"") +
                       ",\"from\":" + exact(f.from) + ",\"to\":" + exact(f.to) +
                       ",\"changes\":" + list(f.changes);
        }
        out += "}";
    }
    return out + "]}";
}

}  // namespace rsfr
