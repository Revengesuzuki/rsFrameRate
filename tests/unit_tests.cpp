// SPDX-License-Identifier: GPL-3.0-or-later
#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <functional>
#include <string>

#include "check.h"
#include "compare.h"
#include "config.h"
#include "json.h"
#include "project.h"
#include "recording.h"
#include "report.h"
#include "temp_dir.h"
#include "text.h"

using namespace rsfr;

namespace {

std::string configError(const std::string& text) {
    try {
        parseConfig(text, ".");
    } catch (const ConfigError& e) {
        return e.what();
    }
    return {};
}

bool has(const std::string& text, const std::string& part) {
    return text.find(part) != std::string::npos;
}

// Steps a made-up game: `f` gets the time, the step and the previous value.
using Rule = std::function<double(double t, double dt, double before)>;

std::vector<Recording> play(const Config& c, const Rule& f, double seconds = 2, double start = 0) {
    std::vector<Recording> runs;
    for (const int rate : c.rates)
        for (int k = 0; k < 2; ++k) {
            Recording r;
            r.rate = rate;
            r.repeat = k;
            double v = start;
            for (int n = 1; n <= seconds * rate; ++n) {
                const double t = double(n) / rate;
                v = f(t, 1.0 / rate, v);
                r.frames.push_back({t, double(n)});
                r.values["v"].push_back({t, v});
            }
            runs.push_back(r);
        }
    return runs;
}

Config basic(const std::string& more = "") {
    return parseConfig("[run]\ncommand = game {fps}\n" + more, ".");
}

void testLines() {
    Recording r;
    std::string e;
    CHECK(readLine("loading textures", r, e));
    CHECK(r.values.empty());
    CHECK(readLine("rsfr t=0.5 frame=30 health=95 alive=true x=-1.5e-3", r, e));
    CHECK(r.values["health"].at(0).v == 95);
    CHECK(r.values["alive"].at(0).v == 1);
    CHECK(r.values["x"].at(0).v == -1.5e-3);
    CHECK(r.frames.at(0).v == 30);
    CHECK(readLine("rsfr t=0.5 health=90", r, e));  // same moment, the later line counts
    CHECK(r.values["health"].size() == 1 && r.values["health"][0].v == 90);

    CHECK(!readLine("rsfr health=95", r, e) && has(e, "no t="));

    // An engine's log in front of it, here Unreal's.
    Recording u;
    CHECK(readLine("[2026.12.25-19.05.22:407][250]LogTemp: rsfr t=0.5 frame=30 x=1.25", u, e));
    CHECK(readLine("[2026.12.25-19.05.22:424][251]rsfr t=0.6 frame=36 x=1.5\r", u, e));
    CHECK(u.values["x"].size() == 2 && u.values["x"].back().v == 1.5 && u.frames.back().v == 36);
    // Not a finite number: only that value is lost.
    CHECK(readLine("LogTemp: rsfr t=0.7 x=nan y=-inf z=1e999 w=-nan(ind) v=1", u, e));
    CHECK(u.values["x"].size() == 2 && u.notFinite.at("x") == 0.7 && u.notFinite.size() == 4 && u.values["v"].size() == 1);
    CHECK(!readLine("rsfr t=nan x=1", u, e) && has(e, "not a finite number"));
    CHECK(!readLine("rsfr t=0.7 x=info", u, e) && has(e, "'info' is not a number"));
    // Lines that only mention it.
    CHECK(readLine("LogPlugin: loading rsfr version 1", u, e) && readLine("say rsfr", u, e));
    CHECK(readLine("LogTemp: notrsfr t=0.8 x=9", u, e) && u.values["x"].size() == 2);
    CHECK(!readLine("rsfr t=1 health=1,5", r, e));
    CHECK(!readLine("rsfr t=1 health", r, e));
    CHECK(!readLine("rsfr t=0.4 health=1", r, e) && has(e, "backwards"));
}

void testRateProof() {
    std::string why;
    Recording r;
    r.rate = 144;
    CHECK(!ranAtRate(r, why) && has(why, "frame="));
    for (int n = 0; n <= 120; ++n) r.frames.push_back({n / 60.0, double(n)});
    CHECK(!ranAtRate(r, why) && has(why, "ran at 60.0"));
    r.rate = 60;
    CHECK(ranAtRate(r, why));
    // Printing now and then is fine.
    Recording sparse;
    sparse.rate = 60;
    sparse.frames = {{0.5, 30}, {1, 60}, {1.5, 90}};
    CHECK(ranAtRate(sparse, why));
}

void testConfig() {
    const auto c = basic("rates = 240 30 60 60\n[allow]\nhealth = 0 0 frames\npos = 2%\nyaw = 1% radians\n");
    CHECK((c.rates == std::vector<int>{30, 60, 240}));
    CHECK(c.reference == 60);
    CHECK(c.allowanceFor("health").frames == 0 && c.allowanceFor("health").percent == 0);
    CHECK(c.allowanceFor("pos.x").percent == 2 && c.allowanceFor("pos.x").frames == 2);
    CHECK(std::abs(c.allowanceFor("yaw").period - 6.283185307) < 1e-6);
    CHECK(c.allowanceFor("other").percent == 1);
    CHECK(c.allowanceFor("pos.left.x").percent == 2);
    CHECK((splitCommand("a \"b c\" d\\e \"\"") == std::vector<std::string>{"a", "b c", "d\\e", ""}));

    CHECK(has(configError("[run]\ncommand = game\n"), "{fps}"));
    CHECK(has(configError("[run]\ncommand = game {fps}\nspeed = 3\n"), "line 3: unknown setting"));
    CHECK(has(configError("[run]\ncommand = g {fps}\nrates = 60\n"), "two different rates"));
    CHECK(has(configError("[run]\ncommand = g {fps}\nreference = 75\n"), "not in the list"));
    CHECK(has(configError("[run]\ncommand = g {fps}\ncommand = h {fps}\n"), "set twice"));
    CHECK(has(configError("[allow]\nx = -1\n"), "negative"));
    CHECK(has(configError("[run]\ncommand = g {fps}\n[watch]\na = P:x\n"), "engine = godot"));
    for (const std::string line : {"seconds = 3", "scene = res://a.tscn", "seed = 2", "project = game", "godot = g"})
        CHECK(has(configError("[run]\n" + line + "\ncommand = g {fps}\n"), "only works with engine = godot"));
    CHECK(has(configError("[run]\nengine = godot\nseconds = 1\ncommand = g {fps}\n"), "engine = command"));
    CHECK(configError("\xEF\xBB\xBF[run]\ncommand = g {fps}\n").empty());  // as Windows editors save it

    CHECK(has(configError("[run]\nseconds = 1" + [] {
        std::string s;
        for (int i = 0; i < 200000; ++i) s += "/1";
        return s;
    }() + "\n"), "line 2: expected one / in a fraction"));
    CHECK(has(configError("[run]\nseconds = 1e300/1e-300\n"), "is not a number"));
    CHECK(has(configError("[run]\ntimeout = 1e12\n"), "at most 1000000"));
    CHECK(has(configError("[run]\nengine = godot\nseconds = 5000\n"), "more than 1000000 frames at 240 FPS"));

    const std::string godot = "[run]\nengine = godot\nseconds = 1\n[input]\n";
    CHECK(configError(godot + "1/6 = press jump\n1/6 = mouse 100 0 over 1/2\n").empty());
    CHECK(has(configError(godot + "0.55 = press jump\n"), "the nearest is 3/6"));
    CHECK(has(configError(godot + "0.5 = jump\n"), "expected 'press ACTION'"));
    // An event that never happens would leave a scenario that tests nothing.
    CHECK(has(configError(godot + "1 = press jump\n"), "line 5: the scenario is over by then"));
    CHECK(configError(godot + "5/6 = mouse 100 0 over 1\n").empty());
}

void testVerdicts() {
    const auto c = basic();
    auto one = [&](const Rule& f, double start = 0) { return compareRuns(c, play(c, f, 2, start)); };

    const auto right = one([](double, double dt, double v) { return v + 5 * dt; });
    CHECK(right.exitCode() == 0 && right.findings.at(0).verdict == Finding::Same);

    const auto perFrame = one([](double, double, double v) { return v + 0.1; });
    CHECK(perFrame.exitCode() == 1);
    CHECK(perFrame.findings.at(0).growth == Growth::WithRate);
    CHECK(has(asText(perFrame), "8.00 times as much at 240 FPS as at 30"));

    // delta applied to something that is already per frame, like mouse travel
    const auto twice = one([](double, double dt, double v) { return v + 100 * dt * dt; });
    CHECK(twice.findings.at(0).growth == Growth::AgainstRate);
    CHECK(has(asText(twice), "delta time where it doesn't belong") && !has(asText(twice), "one-time"));

    // Smoothing by a fixed factor depends on the rate but not in proportion.
    const auto lerp = one([](double, double, double v) { return v + (1 - v) * 0.1; });
    CHECK(lerp.exitCode() == 1);

    // A value that never moves proves nothing.
    const auto still = one([](double, double, double v) { return v; }, 100);
    CHECK(still.findings.at(0).verdict == Finding::Still && still.exitCode() == 2);

    // The right frame differs by rounding, the value is the same.
    const auto step = one([](double t, double, double) { return t >= 1.01 ? 1.0 : 0.0; });
    CHECK(step.exitCode() == 0);
    const auto late = one([](double t, double dt, double) { return t >= 1 + 10 * dt ? 1.0 : 0.0; });
    CHECK(late.exitCode() == 1);
}

void testMissedPeaks() {
    const auto c = basic();
    // Physics at 120 steps a second: slow rates never see the last value
    // before the landing.
    auto fall = play(c, [](double t, double, double) {
        const double steps = std::floor(t * 120 + 1e-6);
        return steps <= 121 ? steps : 0.0;
    });
    CHECK(compareRuns(c, fall).exitCode() == 0);

    // The run ends while the value is moving, one step apart.
    auto lift = play(c, [](double t, double dt, double) { return t + (dt < 0.005 ? 0.03 : 0); });
    CHECK(compareRuns(c, lift).exitCode() == 0);

    // A counter goes up in the last frame, and at slow rates it would one frame later. Nobody
    // sees that any more. The same thing earlier, by more than two frames, is a finding.
    auto counts = [&](double late) {
        return compareRuns(basic(), play(basic(), [&](double t, double dt, double) {
            return std::floor((t - (dt > 0.01 ? late * dt : 0)) / 0.2 + 1e-6);
        })).exitCode();
    };
    CHECK(counts(1) == 0 && counts(2.5) == 1);

    // A peak that is really higher is still found.
    auto jump = play(c, [](double t, double dt, double) { return t < 1 ? t * (1 + dt * 6) : 0; });
    CHECK(compareRuns(c, jump).exitCode() == 1);
    CHECK(compareRuns(c, jump).findings.at(0).growth == Growth::Shrinks);

    // Smoothing by a fixed factor does not count as a coarse calculation.
    const auto lerp = compareRuns(c, play(c, [](double, double, double v) { return v + (1 - v) * 0.1; }));
    CHECK(lerp.findings.at(0).growth == Growth::WithRate && lerp.findings.at(0).inFrames);

    // Rounding errors of x = 50 reach a y that hardly moves.
    auto far = play(c, [](double t, double, double) { return 50 + t; });
    for (auto& r : far) {
        auto& x = r.values["p.x"] = r.values["v"];
        r.values.erase("v");
        for (const auto& s : x)
            r.values["p.y"].push_back({s.t, s.t * 1e-4 + (r.rate == 30 ? 1e-5 : 0)});
    }
    CHECK(compareRuns(c, far).exitCode() == 0);
}

// One value at every rate, given as a function of time and rate.
Finding only(const std::function<double(double t, int rate)>& f, double seconds = 3) {
    const auto c = basic();
    const auto r = compareRuns(c, play(c, [&](double t, double dt, double) {
        return f(t, static_cast<int>(std::lround(1 / dt)));
    }, seconds));
    CHECK(r.findings.size() == 1 && r.exitCode() == 1);
    return r.findings.at(0);
}

// What a node shows that walks in 60 physics steps a second.
double steps(double t) { return std::floor(t * 60 + 1e-6); }

void testOneLateEvent() {
    // The level restarts at 1 s while a key is held until 1.5 s. One rate loses a step.
    for (const int late : {30, 144, 240})
        for (const int lost : {-1, 1})
            for (const double again : {9.0, 2.0}) {  // the key is pressed once more, or not
                const auto f = only([&](double t, int rate) {
                    if (steps(t) <= 60) return steps(t);
                    return steps(std::min(t, 1.5)) - 60 - (rate == late ? lost : 0) +
                           steps(std::max(t, again)) - steps(again);
                });
                CHECK(f.verdict == Finding::Different && f.growth == Growth::Late);
                CHECK(std::abs(f.offset + lost) < 0.3 && std::abs(f.delay - 1.0 / 60) < 0.01);
                CHECK(f.from > 0.85 && f.from < 1.6);
                Report report;
                report.findings = {f};
                CHECK(has(asJson(report, "x"), "\"delay\":" + exact(f.delay)));
            }

    // The player had stopped before the restart, and the key goes up shortly after it. The
    // speed near the restart can't be measured then, only the one from before.
    for (const int late : {30, 144, 240}) {
        const auto f = only([&](double t, int rate) {
            if (t <= 2) return 5 * steps(std::min(t, 1.0));
            return 5 * std::max(0.0, steps(std::min(t, 2.05)) - 120 - (rate == late));
        });
        CHECK(f.verdict == Finding::Different && f.growth == Growth::Late && std::abs(f.from - 2) < 0.1);
    }

    // A number that is set once, a bit lower at 30 FPS. It jumps and has no speed.
    const auto spawned = only([](double t, int rate) { return t < 1 ? 0.0 : rate == 30 ? 470.0 : 477.0; });
    CHECK(spawned.growth == Growth::Once);

    // A lift goes up by 2 in every drawn frame until it is there. At 240 FPS that is over after
    // 0.19 s, too soon to see that its speed follows the rate.
    const auto lift = [](double step, double perSecond) {
        return compareRuns(basic(), play(basic(), [=](double t, double dt, double) {
            const double frames = std::max(0.0, std::round((t - 0.5) / dt));
            return std::min(90.0, frames * (step + perSecond * dt));
        }, 3));
    };
    const auto ride = lift(2, 0);
    CHECK(ride.findings.at(0).growth == Growth::WithRate && has(asText(ride), "does the same at every rate for 45 drawn frames"));
    CHECK(std::abs(ride.findings.at(0).from - 0.5) < 0.02 && ride.findings.at(0).to < 0.72);
    CHECK(lift(1, 60).findings.at(0).growth != Growth::Late);
    CHECK(lift(0, 120).exitCode() == 0);

    // A door closes by a fixed factor per frame, and at 1.5 s it opens again at every rate.
    const auto door = compareRuns(basic(), play(basic(), [](double t, double, double v) {
        return t < 0.5 ? v : v + ((t < 1.5 ? 100 : 0) - v) * 0.05;
    }, 3));
    CHECK(door.findings.at(0).inFrames && door.findings.at(0).frames >= 30);

    // The allowance is smaller than what the value does in one physics step.
    const auto strict = basic("[allow]\nv = 1 0 frames\n");
    const auto tight = compareRuns(strict, play(strict, [](double t, double, double) { return 3 * steps(t); }));
    CHECK(tight.exitCode() == 1 && tight.findings.at(0).growth == Growth::WithinFrame);
    CHECK(has(asJson(tight, "x"), "\"growth\":\"within a frame\""));
    CHECK(has(asText(tight), "With 1 frame allowed nothing would be different"));
    // Behind that, 30 FPS loses four steps at 1 s.
    const auto dropped = compareRuns(strict, play(strict, [](double t, double dt, double) {
        return 3 * (steps(t) - (dt > 0.02 && steps(t) > 60 ? 4 : 0));
    }));
    CHECK(has(asText(dropped), "it is 12 lower at 30 FPS") && dropped.findings.at(0).rate != 30 && dropped.findings.at(0).earlier.empty());
    const auto off = compareRuns(strict, play(strict, [](double t, double dt, double) { return (dt > 0.02 ? 3.3 : 3) * steps(t); }));
    CHECK(off.findings.at(0).growth != Growth::WithinFrame);

    // A right part next to a fixed step per frame, also when both are counted in whole numbers.
    const auto part = compareRuns(basic(), play(basic(), [](double, double dt, double v) { return v + 3 * dt + 0.05; }));
    CHECK(part.findings.at(0).growth == Growth::WithRate && has(asText(part), "Part of it follows the frame rate"));
    const auto coins = compareRuns(basic(), play(basic(), [](double t, double dt, double) {
        return std::floor(t / 0.1 + 1e-6) + std::floor(t / dt / 10 + 1e-6);
    }));
    CHECK(coins.findings.at(0).growth == Growth::WithRate);

    // A cooldown of 0.1 s that is only looked at in drawn frames, and one that is just shorter
    // at some rates. No wait explains the second one.
    auto shots = [](double wait30, double wait60, double wait144, double wait240) {
        return compareRuns(basic(), play(basic(), [=](double t, double dt, double) {
            return std::floor(t / (dt > 0.03 ? wait30 : dt > 0.01 ? wait60 : dt > 0.005 ? wait144 : wait240) + 1e-6);
        })).findings.at(0);
    };
    CHECK(shots(4 / 30.0, 7 / 60.0, 15 / 144.0, 25 / 240.0).growth == Growth::Waits);
    // 0.3 s are a whole number of frames at all rates but one.
    CHECK(shots(0.3, 0.3, 44 / 144.0, 0.3).growth == Growth::Waits);
    CHECK(shots(4 / 30.0, 7 / 60.0, 15 / 144.0, 19 / 240.0).growth != Growth::Waits);
    CHECK(shots(0.1, 7 / 60.0, 8 / 60.0, 9 / 60.0).growth != Growth::Waits);

    // Something waits for 30 drawn frames and then moves on at the right speed.
    const auto waits = compareRuns(basic(), play(basic(), [](double t, double dt, double) {
        return std::max(0.0, t - 0.5 - 30 * dt);
    }, 3));
    CHECK(waits.findings.at(0).growth == Growth::Shrinks);

    // A walk from tile to tile, where each tile begins in the frame after the last one ended.
    const auto tiles = compareRuns(basic(), play(basic(), [](double t, double dt, double) {
        const double tile = 0.25 + dt, n = std::floor(t / tile);
        return n + std::min(1.0, (t - n * tile) / 0.25);
    }));
    CHECK(tiles.findings.at(0).growth == Growth::Shrinks && has(asText(tiles), "an action that waits"));

    // A player who has to speed up again. At 30 FPS a step is lost, above 60 half a step
    // is won, and all four rates together look almost like a coarse calculation.
    const auto slow = only([](double t, int rate) {
        double x = 0, v = 0;
        for (int n = 1; n <= steps(t); ++n) {
            const double share = n != 61 ? 1 : rate == 30 ? 0 : rate == 60 ? 1 : 1.5;
            if (n == 61) x = v = 0;
            v += std::clamp((n <= 100 ? 200 : 0) - v, -10.0, 10.0) * share;
            x += v / 60 * share;
        }
        return x;
    });
    CHECK(slow.growth == Growth::Late && std::abs(slow.from - 1) < 0.2 && slow.delay < 0.02);

    // An animation ends a frame later, and that decides whether the enemy hits.
    const auto hit = only([](double t, int rate) { return t < 1 || rate == 30 ? 100.0 : 90.0; });
    CHECK(hit.growth == Growth::Once && hit.offset == 10 && std::abs(hit.from - 1) < 0.05);

    // A jump lasts 26 ms longer at 240 FPS. That is more than one frame of either rate,
    // so no single frame explains it.
    const auto longer = only([](double t, int rate) {
        const double lands = rate == 240 ? 1.526 : 1.5;
        return t < 1 ? 0 : 500 * (std::min(t, lands) - 1);
    });
    CHECK(longer.growth == Growth::Once);

    // A jump is too high at 240 FPS, and the player lands somewhere else because of it.
    // The hint for x has to lead to y, where the mistake is.
    auto landing = play(basic(), [](double t, double dt, double) {
        return std::max(0.0, (t - 1) * (2 - t)) * (dt < 0.005 ? 80 : 40);
    }, 3);
    for (auto& r : landing) {
        r.values["p.y"] = r.values["v"];
        r.values.erase("v");
        for (const auto& s : r.values["p.y"])
            r.values["p.x"].push_back({s.t, r.rate == 240 && s.t > 2 ? 9.6 : 10.0 * std::min(s.t, 1.0)});
    }
    const auto l = compareRuns(basic(), landing);
    CHECK(l.exitCode() == 1 && l.findings.at(1).name == "p.x" && l.findings.at(1).growth == Growth::Once);
    CHECK(l.findings.at(1).earlier == "p.y" && l.findings.at(0).earlier.empty());
    CHECK(has(asText(l), "p.y was different before that") && has(asJson(l, "x"), "\"earlier\":\"p.y\""));

    for (auto& r : landing)
        for (auto& s : r.values["p.x"])
            if (s.t > 2) s.v = 10 + 12 * std::min(s.t - 2, 0.5) - (r.rate == 240 ? 0.2 : 0);
    const auto walk = compareRuns(basic(), landing);
    CHECK(walk.findings.at(1).growth == Growth::Late && walk.findings.at(1).earlier == "p.y");

    // A ball between two walls loses a little time at each of them. The way back turns the
    // distance around, so at the second wall it changes by more than what is left of it.
    const auto ball = [](double t, double lost) {
        double way = 150, x = 0;
        for (double left = t;;) {
            const double wall = (100 - x * (way > 0 ? 1 : -1)) / 150;
            if (left <= wall) return x + way * left;
            left = std::max(0.0, left - wall - lost);
            x = way > 0 ? 100 : -100;
            way = -way;
        }
    };
    for (const int early : {30, 144, 240})
        for (const int way : {-1, 1}) {
            const double lost = way * (early == 30 ? 0.05 : 0.03);  // one alone is allowed
            const auto f = only([&](double t, int rate) { return ball(steps(t) / 60, 0.06 + (rate == early ? lost : 0)); });
            CHECK(f.growth == Growth::Several && f.eventRate == early && std::abs(std::abs(f.delay) - std::abs(lost)) < 0.006);
            CHECK(f.moments.size() >= 2 && f.moments.size() <= 3 && (f.delay > 0) == (way > 0));
            CHECK(std::all_of(f.moments.begin(), f.moments.end(), [&](double m) { return std::abs(std::remainder(m - 0.7, 1.4)) < 0.3; }));
        }
    // The same ball with a wrong speed loses its time everywhere, not at the walls.
    for (const double speed : {0.9, 0.95, 1.05, 1.1}) {
        const auto f = only([&](double t, int rate) { return ball(steps(t) / 60 * (rate == 240 ? speed : 1), 0.06); });
        CHECK(f.growth != Growth::Several);
    }
    // A walk with a stop in it: one stop is not several.
    const auto stops = [&](int most, int rate, double lost) {
        return only([=](double t, int at) {
            double x = 0, left = t;
            for (int k = 0; k < 4; ++k) {
                const double way = std::min(left, 0.6);
                x += 200 * way;
                left = std::max(0.0, left - way - (k < most ? 0.1 + (at == rate ? lost : 0) : 0));
            }
            return x + 200 * left;
        });
    };
    CHECK(stops(1, 240, 0.09).growth != Growth::Several);
    const auto three = stops(3, 240, 0.03);
    CHECK(three.growth == Growth::Several && three.moments.size() == 3 && three.delay > 0);
    Report several;
    several.findings = {three};
    CHECK(has(asJson(several, "x"), "\"growth\":\"several events\"") && has(asText(several), "ms behind at about 0.7, "));

    // Mistakes that also end in a constant distance, but don't come from one event.
    const auto c = basic();
    const auto dash = compareRuns(c, play(c, [](double t, double dt, double v) {
        return v + 200 * dt + (t >= 1 && t - dt < 1 - 1e-9 ? 3000 * dt : 0);
    }));
    CHECK(dash.exitCode() == 1 && dash.findings.at(0).growth == Growth::OnceTimesDelta);
    const auto slower = only([](double t, int rate) { return std::min(t, 1.5) * (rate == 30 ? 194 : 200); });
    CHECK(slower.growth == Growth::Unclear);
    const auto drift = only([](double t, int rate) { return t * (rate == 240 ? 190 : 200); });
    CHECK(drift.growth == Growth::Unclear);
    const auto twice = only([](double t, int rate) { return rate == 30 ? 0.0 : std::floor(t); });
    CHECK(twice.growth == Growth::Unclear);
    // A pause counted in frames: one rate differs once, the others again and again.
    const auto pause = only([](double t, int rate) { return std::floor(std::lround(t * rate) / 60); });
    CHECK(pause.growth == Growth::Unclear);
    const auto burst = compareRuns(c, play(c, [](double t, double, double v) { return v + (t > 0.5 && t < 1); }));
    CHECK(burst.exitCode() == 1 && burst.findings.at(0).growth == Growth::WithRate);
    // Coarse braking: the difference builds up while the speed goes down.
    const auto brake = compareRuns(c, play(c, [](double t, double dt, double v) {
        return v + std::max(0.0, 400 - 500 * t) * dt;
    }));
    CHECK(brake.exitCode() == 1 && brake.findings.at(0).growth == Growth::Shrinks);
}

void testUnreliableRuns() {
    const auto c = basic();
    int calls = 0;
    auto noisy = play(c, [&](double, double dt, double v) { return v + (++calls % 7) * dt; });
    for (auto& r : noisy)
        if (r.repeat == 1)
            for (auto& s : r.values["v"]) s.v *= 1.5;
    const auto n = compareRuns(c, noisy);
    CHECK(n.exitCode() == 2 && has(n.findings.at(0).reason, "already disagree"));

    const Rule fine = [](double, double dt, double v) { return v + dt; };
    auto missing = play(c, fine);
    missing[4].values.clear();
    missing[5].values.clear();
    CHECK(has(compareRuns(c, missing).findings.at(0).reason, "never reported at 144 FPS"));

    auto crashed = play(c, fine);
    crashed[7].error = "killed";
    CHECK(compareRuns(c, crashed).exitCode() == 2);
    CHECK(compareRuns(c, crashed).findings.empty());

    // One component is unreliable, so the other one proves nothing.
    auto half = play(c, fine);
    for (auto& r : half)
        for (const auto& s : r.values["v"]) {
            r.values["p.x"].push_back({s.t, r.repeat == 1 ? 2 * s.v : s.v});
            r.values["p.y"].push_back({s.t, s.v * r.rate});
        }
    const auto h = compareRuns(c, half);
    CHECK(h.exitCode() == 2 && h.count(Finding::NotChecked) == 2 && h.count(Finding::Same) == 1);

    // The value disappears early at one rate only.
    auto gone = play(c, fine);
    for (auto& r : gone)
        if (r.rate == 240) r.values["v"].resize(240);
    const auto g = compareRuns(c, gone);
    CHECK(g.exitCode() == 1 && g.findings.at(0).at.ended);

    // It disappears at every rate, so the rest of the run was not compared.
    auto freed = play(c, fine);
    for (auto& r : freed) r.values["v"].resize(r.rate / 2);
    const auto d = compareRuns(c, freed);
    CHECK(d.exitCode() == 0 && has(asText(d), "SAME         v (last seen at 0.5 s)\n"));
    CHECK(has(asJson(d, "x"), "\"lastSeen\":0.5"));
    CHECK(!has(asText(compareRuns(c, play(c, fine))), "last seen"));

    // The game pauses itself in its first frame. One, two or no physics steps ran before.
    const auto paused = compareRuns(c, play(c, [](double, double dt, double) { return std::floor(dt * 60 + 1e-6); }));
    CHECK(paused.exitCode() == 2 && has(paused.findings.at(0).reason, "stands still after the first two frames"));
    const auto starts = compareRuns(c, play(c, [](double t, double dt, double) { return std::floor(dt * 60 + 1e-6) + (t > 1); }));
    CHECK(starts.exitCode() == 1);

    // A shot that appears later at another place at every rate has nothing to do with that.
    auto shot = play(c, [](double, double dt, double) { return 100 + 900 * dt; });
    for (auto& r : shot) std::erase_if(r.values["v"], [](const Sample& s) { return s.t < 1; });
    CHECK(compareRuns(c, shot).exitCode() == 1);

    // That says nothing against the other parts of a vector.
    auto lands = play(c, [](double, double dt, double) { return std::floor(dt * 60 + 1e-6); });
    for (auto& r : lands) {
        r.values["p.y"] = r.values["v"];
        for (const auto& s : r.values["v"]) r.values["p.x"].push_back({s.t, s.t * r.rate});
    }
    CHECK(compareRuns(c, lands).exitCode() == 1 && compareRuns(c, lands).findings.at(0).name == "p.x");

    // One run is shorter: one finding for the run, none for its values.
    auto shorter = play(c, fine);
    for (auto& r : shorter)
        if (r.rate == 30) {
            r.frames.resize(40);
            r.values["v"].resize(40);
        }
    const auto s = compareRuns(c, shorter);
    CHECK(s.exitCode() == 1 && s.count(Finding::Different) == 1 && s.count(Finding::Same) == 1);
    CHECK(has(asText(s), "game seconds"));

    // A value that becomes infinite doesn't take the others with it.
    auto endless = play(c, fine);
    for (auto& r : endless) {
        r.values["w"] = r.values["v"];
        if (r.rate != 240) continue;
        r.values["w"].resize(100);
        r.notFinite["w"] = 0.5;
    }
    const auto w = compareRuns(c, endless);
    CHECK(w.exitCode() == 2 && w.count(Finding::Same) == 1 && has(asText(w), "NOT CHECKED  w: not a finite number at 240 FPS from 0.5 s on"));
    // The distance between two very large numbers has to be a number too.
    Recording large;
    std::string error;
    CHECK(readLine("rsfr t=0 frame=0 x=1.6e308 y=1e100", large, error) && large.notFinite.contains("x") && large.values.contains("y"));
    for (auto& r : endless) r.values.erase("w"), r.notFinite["w"] = 0;
    CHECK(compareRuns(c, endless).count(Finding::NotChecked) == 1);

    const auto typo = basic("[allow]\nhelth = 1\n");
    CHECK(compareRuns(typo, play(typo, fine)).exitCode() == 2);
}

// Runs at the reference rate with other random seeds, as they follow a difference.
void addSeeds(const Config& c, std::vector<Recording>& runs, const std::function<double(int, double)>& f) {
    for (int k = 0; k < 3; ++k) {
        Recording r;
        r.rate = c.reference;
        r.repeat = kOtherSeeds + k;
        for (int n = 1; n <= 2 * r.rate; ++n) {
            const double t = double(n) / r.rate;
            r.frames.push_back({t, double(n)});
            r.values["v"].push_back({t, f(k, t)});
        }
        runs.push_back(r);
    }
}

void testRandomNumbers() {
    const auto c = basic();
    // An enemy with a random speed. At 30 FPS it gets another number.
    const auto enemy = play(c, [](double t, double dt, double) { return t * (dt > 0.02 ? 130 : 110); });
    CHECK(compareRuns(c, enemy).exitCode() == 1);

    auto random = enemy;
    addSeeds(c, random, [](int k, double t) { return t * (105 + 10 * k); });
    const auto r = compareRuns(c, random);
    CHECK(r.exitCode() == 2 && has(r.findings.at(0).reason, "depends on random numbers"));

    // Seeds change nothing, too little, or only later on: the rate is to blame.
    auto fixed = enemy;
    addSeeds(c, fixed, [](int, double t) { return t * 110; });
    CHECK(compareRuns(c, fixed).exitCode() == 1);
    auto little = enemy;
    addSeeds(c, little, [](int k, double t) { return t * (110 + 2 * k); });
    CHECK(compareRuns(c, little).exitCode() == 1);
    auto later = enemy;
    addSeeds(c, later, [](int k, double t) { return t * 110 + (t > 1 ? 50 * k : 0); });
    CHECK(compareRuns(c, later).exitCode() == 1);

    // When every step has the same numbers at every rate, nothing is left of it.
    const auto deal = [&](std::vector<Recording> runs, int number, double slow, double speed) {
        for (auto& run : play(c, [=](double t, double dt, double) { return t * (dt > 0.02 ? slow : speed); }))
            if (run.repeat == 0) {
                run.repeat = kDealt + number;
                runs.push_back(run);
            }
        return runs;
    };
    const auto dealt = compareRuns(c, deal(random, 0, 90, 90));
    CHECK(dealt.exitCode() == 0 && dealt.findings.at(0).dealt);
    CHECK(has(asText(dealt), "SAME         v (random numbers dealt again)") && has(asText(dealt), "Another rate only changes which"));
    CHECK(has(asJson(dealt, "x"), "\"randomNumbers\":\"dealt again\""));
    // The three other seeds may all miss it. The deals prove it without them.
    CHECK(compareRuns(c, deal(enemy, 0, 90, 90)).exitCode() == 0);
    // Something is left in one of two deals, nothing moves, or a run is missing.
    CHECK(compareRuns(c, deal(deal(random, 0, 90, 90), 1, 80, 90)).exitCode() == 2);
    CHECK(compareRuns(c, deal(deal(enemy, 0, 90, 90), 1, 80, 90)).exitCode() == 1);
    CHECK(compareRuns(c, deal(random, 0, 0, 0)).exitCode() == 2);
    auto broken = deal(random, 0, 90, 90);
    broken.pop_back();
    CHECK(compareRuns(c, broken).exitCode() == 2);
    // The deals explain one part of a position and not the other one.
    auto vector = deal(random, 0, 90, 90);
    for (auto& run : vector) {
        run.values["p.x"] = run.values["v"];
        for (const auto& s : run.values["v"]) run.values["p.y"].push_back({s.t, s.t * (run.rate == 30 ? 1.3 : 1.1)});
        run.values.erase("v");
    }
    const auto half = compareRuns(c, vector);
    CHECK(half.exitCode() == 2 && half.count(Finding::Same) == 1);
    CHECK(has(asText(half), "NOT CHECKED  p.y: different, but p.x depends on random numbers"));
    // With one number for each place in the scripts it is still different, in both runs of that kind.
    const auto held = deal(deal(random, 6, 40, 50), 7, 70, 90);
    const auto h = compareRuns(c, held);
    CHECK(h.exitCode() == 1 && h.findings.at(0).held && h.findings.at(0).rate == 30);
    CHECK(has(asText(h), "DIFFERENT    v (random numbers held still)") && has(asJson(h, "x"), "\"randomNumbers\":\"held still\""));
    CHECK(h.findings.at(0).atEnd.at(0) == 80 && h.findings.at(0).atEnd.at(3) == 100);  // the numbers are from those runs
    // Two deals can agree by luck. What differs with one number for each place differs without luck.
    CHECK(compareRuns(c, deal(deal(held, 0, 90, 90), 1, 70, 70)).exitCode() == 1);
    // When only one of the two differs, that is enough to doubt the deals.
    CHECK(compareRuns(c, deal(deal(deal(deal(enemy, 6, 40, 50), 7, 90, 90), 0, 90, 90), 1, 70, 70)).exitCode() == 2);
    CHECK(compareRuns(c, deal(deal(deal(deal(enemy, 6, 50, 50), 7, 90, 90), 0, 90, 90), 1, 70, 70)).exitCode() == 0);
    // More deals of the same way look for numbers that make a difference. They only have the reference rate and
    // one that was different. One of another way says nothing.
    const auto again = [&](std::vector<Recording> runs, int number, double slow, double speed) {
        for (auto& run : deal({}, 0, slow, speed)) {
            if (run.rate != 30 && run.rate != 60) continue;
            run.repeat = kMoreDeals + number;
            runs.push_back(run);
        }
        return runs;
    };
    const auto twice = deal(deal(enemy, 0, 90, 90), 1, 70, 70);
    CHECK(compareRuns(c, again(twice, 0, 60, 60)).exitCode() == 0);
    const auto lucky = compareRuns(c, again(again(twice, 0, 60, 60), kDealWays, 50, 60));
    CHECK(lucky.exitCode() == 2 && has(lucky.findings.at(0).reason, "with some of them on the frame rate too"));
    CHECK(compareRuns(c, again(twice, 2, 50, 60)).exitCode() == 0);
    auto without = again(twice, 0, 60, 60);
    without.back().error = "crashed";
    CHECK(compareRuns(c, without).exitCode() == 0);
    // Not in one of them, one is missing or broken, the other rates are the ones that differ, the scene
    // changed at another moment, or a script got numbers from somewhere else.
    CHECK(compareRuns(c, deal(deal(random, 6, 40, 50), 7, 90, 90)).exitCode() == 2);
    CHECK(compareRuns(c, deal(random, 6, 40, 50)).exitCode() == 2);
    auto spoiled = held;
    spoiled.back().error = "crashed";
    CHECK(compareRuns(c, spoiled).exitCode() == 2);
    spoiled = held;
    for (auto& run : spoiled)
        if (run.repeat == kDealt + 6)
            for (auto& s : run.values["v"]) s.v = s.t * (run.rate == 240 ? 40 : 50);
    CHECK(compareRuns(c, spoiled).exitCode() == 2);
    spoiled = held;
    spoiled.back().sceneChanges = {0.5};
    CHECK(compareRuns(c, spoiled).exitCode() == 2);
    spoiled = held;
    spoiled.back().loose = {"res://a.gd"};
    CHECK(compareRuns(c, spoiled).exitCode() == 2);
    // The other part of the same position may be the one that depends on the numbers.
    auto both = held;
    for (auto& run : both) {
        for (const auto& s : run.values["v"]) run.values["p.x"].push_back({s.t, run.repeat >= kDealt ? 1 : s.v});
        run.values["p.y"] = run.values["v"];
        if (run.repeat < kDealt)
            for (auto& s : run.values["p.y"]) s.v = s.t * (run.rate == 30 ? 130 : 110);
        run.values.erase("v");
    }
    const auto side = compareRuns(c, both);
    CHECK(side.count(Finding::Different) == 1 && has(asText(side), "DIFFERENT    p.y (random numbers held still)"));
    // A chance in every drawn frame. The seeds explain it or not, but in eight runs the slowest and the
    // fastest rate never come near each other.
    const auto chance = [&](std::vector<Recording> runs, double slow, double fast, int count = 7) {
        for (int k = 0; k < count; ++k)
            for (const int rate : {30, 240}) {
                Recording more = *std::find_if(runs.begin(), runs.end(), [&](const Recording& x) { return x.rate == rate; });
                more.repeat = kMoreSeeds + k;
                for (auto& s : more.values["v"]) s.v = s.t * ((rate == 30 ? slow : fast) + k);
                runs.push_back(more);
            }
        return runs;
    };
    // The first run counts too, with 260 and 220 at the end.
    const auto apart = compareRuns(c, chance(random, 130, 100));
    CHECK(apart.exitCode() == 1 && apart.findings.at(0).spread && apart.findings.at(0).spread->runs == 8);
    CHECK(has(asText(apart), "8 runs with other random numbers") && has(asText(apart), "between 260 and 272 at 30 FPS"));
    CHECK(has(asJson(apart, "x"), "\"spread\":{\"runs\":8,\"rates\":[30,240],\"ended\":[[260,272],[200,220]]}"));
    CHECK(compareRuns(c, chance(random, 130, 128)).exitCode() == 2);
    CHECK(compareRuns(c, chance(random, 130, 123.5)).exitCode() == 2);  // 1 between them, and 2.2 is allowed
    CHECK(compareRuns(c, chance(random, 130, 100, 6)).exitCode() == 2);  // seven are too few
    // The seeds change it a little, so it stays a finding until more is known.
    CHECK(compareRuns(c, chance(little, 130, 128)).exitCode() == 1);
    CHECK(compareRuns(c, deal(deal(little, 6, 50, 50), 7, 90, 90)).exitCode() == 1);
    const auto still = deal(deal(little, 6, 50, 50), 7, 90, 90);
    CHECK(compareRuns(c, chance(still, 130, 128)).exitCode() == 2);
    CHECK(compareRuns(c, chance(still, 130, 100)).exitCode() == 1);
    CHECK(compareRuns(c, chance(deal(deal(little, 6, 40, 50), 7, 70, 90), 130, 128)).exitCode() == 1);
    CHECK(compareRuns(c, chance(deal(deal(fixed, 6, 50, 50), 7, 90, 90), 130, 128)).exitCode() == 1);
    // Something is switched on once, so all runs end alike. When it always comes later at the slowest rate, the rate matters.
    const auto once = [&](int count, double slowEarliest, double slowStep, double fastEarliest, double fastStep) {
        const auto moment = [=](int rate, int k) {
            return rate == 240 ? fastEarliest + fastStep * k : slowEarliest + slowStep * k;
        };
        auto runs = play(c, [](double, double, double) { return 0; });
        addSeeds(c, runs, [](int, double) { return 0; });
        runs = chance(runs, 0, 0, count);
        for (auto& run : runs) {
            const bool other = run.repeat >= kOtherSeeds && run.repeat < kMoreSeeds;
            const int k = run.repeat < kMoreSeeds ? 0 : run.repeat - kMoreSeeds + 1;
            for (auto& s : run.values["v"]) s.v = s.t > (other ? 0.05 : moment(run.rate, k)) ? 1 : 0;
        }
        return runs;
    };
    const auto sooner = compareRuns(c, once(7, 1.0, 0.1, 0.1, 0.02));
    CHECK(sooner.exitCode() == 1 && sooner.findings.at(0).onset && sooner.findings.at(0).onset->runs == 8 && !sooner.findings.at(0).spread);
    CHECK(has(asText(sooner), "8 runs with other random numbers it first changed after 1.43333 s at 30 FPS and\n    after 0.183333 s at 240 FPS"));
    CHECK(has(asJson(sooner, "x"), "\"firstChange\":{\"runs\":8,\"rates\":[30,240],\"middle\":[1.4333333333333333,0.18333333333333332]}"));
    CHECK(has(asText(compareRuns(c, once(7, 1.6, 0.2, 0.1, 0.02))), "not at all at 30 FPS"));
    CHECK(compareRuns(c, once(6, 1.0, 0.1, 0.1, 0.02)).exitCode() == 2);      // seven are too few
    CHECK(compareRuns(c, once(7, 0.1, 0.02, 1.0, 0.1)).exitCode() == 2);      // a chance does not come later
    CHECK(compareRuns(c, once(7, 0.166, 0.1, 0.1, 0.1)).exitCode() == 2);     // two frames at 30 FPS
    // Eight runs that only look like it ask for eight more, and those have to show it.
    const auto unclear = once(7, 0.5, 0.2, 0.3, 0.1);
    CHECK(compareRuns(c, unclear).exitCode() == 2 && runsMissing("v", c, unclear) == 8);
    CHECK(runsMissing("v", c, once(7, 0.2, 0.1, 0.2, 0.1)) == 0 && runsMissing("v", c, once(15, 0.5, 0.2, 0.3, 0.1)) == 0);
    CHECK(compareRuns(c, once(15, 0.5, 0.2, 0.3, 0.05)).exitCode() == 1);
    CHECK(compareRuns(c, once(15, 0.2, 0.1, 0.1, 0.1)).exitCode() == 2);
    // How many numbers the game took is only told when it is more at higher rates.
    auto drawn = random;
    for (auto& run : drawn) run.drawn = 10 + run.rate;
    CHECK(has(asText(compareRuns(c, drawn)), "The game took 40 global random numbers at 30 FPS and 250 at 240 FPS"));
    CHECK(has(asJson(compareRuns(c, drawn), "x"), "\"drawnNumbers\":[40,70,154,250]"));
    for (auto& run : drawn) run.drawn = 40;
    CHECK(!has(asText(compareRuns(c, drawn)), "The game took"));
    for (auto& run : drawn) run.drawn = run.rate == 30 ? -1 : 10 + run.rate;
    CHECK(!has(asText(compareRuns(c, drawn)), "The game took"));

    // Two runs disagree, and the generators in them had other seeds.
    auto reseeded = play(c, [](double, double dt, double v) { return v + dt; });
    for (auto& run : reseeded)
        run.seeds = {{"", run.repeat ? "[1, 2]" : "[3, 4]"}, {"A:rng", std::to_string(run.repeat)}, {"B:rng", "7"}};
    CHECK(disagreementNote(compareRuns(c, reseeded)).empty());  // nothing disagrees, so there is nothing to explain
    for (auto& run : reseeded)
        for (auto& s : run.values["v"]) s.v *= 1 + run.repeat;
    const auto n = compareRuns(c, reseeded);
    CHECK((n.newSeeds == std::vector<std::string>{"", "A:rng"}));
    CHECK(has(asText(n), "most likely with randomize()") && has(asText(n), "A:rng starts from a new seed"));
    CHECK(!has(asText(n), "B:rng") && has(asJson(n, "x"), "\"newSeeds\":[\"global\",\"A:rng\"]"));

    // The same ones after the tool fixed the seeds.
    auto fixedSeeds = n;
    fixedSeeds.findings.at(0).verdict = Finding::Same;
    fixedSeeds.findings.at(0).runsDisagree = false;
    fixedSeeds.findings.at(0).seedsFixed = true;
    CHECK(has(asText(fixedSeeds), "SAME         v (seeds fixed)") && has(asText(fixedSeeds), "So the tool gave them the same seeds"));
    CHECK(has(asJson(fixedSeeds, "x"), "\"seedsFixed\":true") && !has(asText(n), "So the tool"));

    // A value that only turns up with another seed is not a finding.
    auto extra = play(c, [](double, double dt, double v) { return v + dt; });
    addSeeds(c, extra, [](int, double t) { return t; });
    extra.back().values["w"] = extra.back().values["v"];
    CHECK(compareRuns(c, extra).exitCode() == 0 && compareRuns(c, extra).findings.size() == 1);
}

// A player walks from 0.5 to 1.5 s, and the level starts again on the way. At 30 FPS the new
// one begins one physics step later.
void testSceneChanges() {
    const auto c = basic();
    const double early = 49.0 / 60, late = 50.0 / 60;
    auto walk = [](double restart, double speed = 200) {
        return [=](double t, double, double) {
            const double end = std::clamp(t, 0.5, 1.5);
            return t <= restart ? 200 * (end - 0.5) : speed * std::max(0.0, end - restart);
        };
    };
    auto game = [&](const Rule& slow, const Rule& others) {
        auto runs = play(c, [&](double t, double dt, double v) { return (dt > 0.02 ? slow : others)(t, dt, v); });
        for (auto& r : runs) r.sceneChanges = {r.rate == 30 ? late : early};
        return runs;
    };
    auto withMoved = [&](std::vector<Recording> runs, const Rule& f, double at) {
        Recording r = play(c, f)[2];
        r.repeat = kMovedChanges;
        r.like = 30;
        r.sceneChanges = {at};
        runs.push_back(r);
        return runs;
    };
    const auto runs = game(walk(late), walk(early));
    CHECK(runs[2].rate == c.reference && (movedChanges(c, runs) == std::vector<int>{30}));
    CHECK(compareRuns(c, runs).exitCode() == 1);  // without the other run nobody knows
    const auto same = compareRuns(c, withMoved(runs, walk(late), early));
    CHECK(same.exitCode() == 0 && (same.findings.at(0).moved == std::vector<int>{30}));
    CHECK(has(asText(same), "SAME         v (scene change moved)") &&
          has(asText(same), "At 30 FPS the scene changed at 0.833333 s, at 60 FPS at 0.816667 s"));
    CHECK(has(asJson(same, "x"), "\"sceneChanges\":[{\"rate\":30,") && has(asJson(same, "x"), "\"sceneChangeMoved\":[30]"));

    // The player is also slower at 30 FPS after the restart.
    CHECK(compareRuns(c, withMoved(game(walk(late, 180), walk(early)), walk(late), early)).exitCode() == 1);
    // At 144 FPS something else is wrong.
    auto other = withMoved(runs, walk(late), early);
    for (auto& r : other)
        if (r.rate == 144)
            for (auto& s : r.values["v"]) s.v *= 1.1;
    const auto both = compareRuns(c, other);
    CHECK(both.exitCode() == 1 && both.findings.at(0).rate == 144 && both.findings.at(0).moved.empty());
    CHECK(both.sceneChanges.empty());
    // A restart that comes much later is a finding, even if the rest follows from it.
    auto much = game(walk(1.2), walk(early));
    for (auto& r : much) if (r.rate == 30) r.sceneChanges = {1.2};
    CHECK(compareRuns(c, withMoved(much, walk(1.2), early)).exitCode() == 1);
    // One step less, and at 30 FPS the player just misses the trap that ends the second try.
    auto trap = [&](double restart, bool second) {
        return [=](double t, double dt, double v) { return second && t > 1.6 ? 0.0 : walk(restart)(t, dt, v); };
    };
    auto missed = game(trap(late, false), trap(early, true));
    for (auto& r : missed) if (r.rate != 30) r.sceneChanges.push_back(1.6);
    CHECK((movedChanges(c, missed) == std::vector<int>{30}));
    CHECK(compareRuns(c, withMoved(missed, trap(late, false), early)).exitCode() == 0);
    auto caught = withMoved(missed, trap(late, false), early);
    caught.back().sceneChanges.push_back(1.6);  // it is caught there too, so that isn't the reason
    CHECK(compareRuns(c, caught).exitCode() == 1);

    // At 144 FPS the restart comes a step earlier. That can only be moved in the faster run.
    auto fast = play(c, [&](double t, double dt, double v) { return walk(dt > 0.01 ? late : early)(t, dt, v); });
    for (auto& r : fast) r.sceneChanges = {r.rate <= 60 ? late : early};
    CHECK((movedChanges(c, fast) == std::vector<int>{144, 240}) && compareRuns(c, fast).exitCode() == 1);
    for (const std::size_t i : {4u, 6u}) {
        Recording r = play(c, walk(late))[i];
        r.repeat = kMovedChanges;
        r.like = 60;
        r.sceneChanges = {early};
        fast.push_back(r);
    }
    CHECK(compareRuns(c, fast).exitCode() == 0);

    // Something that happens in the last moment of a scene is only seen at fast rates.
    auto last = play(c, [&](double t, double, double) { return t + (t >= 0.99 && t < 1 ? 5.0 : 0.0); });
    CHECK(compareRuns(c, last).exitCode() == 1);
    for (auto& r : last) r.sceneChanges = {1};
    CHECK(compareRuns(c, last).findings.at(0).verdict == Finding::Same);
    auto flash = play(c, [&](double t, double, double) { return t >= 0.99 && t < 1 ? 5.0 : 0.0; });
    for (auto& r : flash) r.sceneChanges = {1};
    CHECK(compareRuns(c, flash).findings.at(0).verdict == Finding::Same);  // it did move
    auto before = play(c, [&](double t, double dt, double) { return t >= 0.5 && t < 1 ? (dt < 0.01 ? 5.0 : 1.0) : 0.0; });
    for (auto& r : before) r.sceneChanges = {1};
    CHECK(compareRuns(c, before).exitCode() == 1);

    // The scene changes at one rate only.
    auto once = withMoved(runs, walk(late), early);
    for (auto& r : once) if (r.rate == 30) r.sceneChanges.clear();
    CHECK(movedChanges(c, once).empty() && compareRuns(c, once).exitCode() == 1);
}

void testAngles() {
    const double pi = std::acos(-1.0);
    const Rule spin = [&](double t, double dt, double) {
        // Wraps at a slightly different moment at each rate.
        return std::remainder(4 * t + 0.001 * dt, 2 * pi);
    };
    CHECK(compareRuns(basic("[allow]\nv = 1% 0 frames\n"), play(basic(), spin)).exitCode() != 0);
    const auto c = basic("[allow]\nv = 1% radians\n");
    CHECK(compareRuns(c, play(c, spin)).exitCode() == 0);
    const auto wrong = play(c, [&](double, double, double v) { return std::remainder(v + 0.02, 2 * pi); });
    CHECK(compareRuns(c, wrong).exitCode() == 1);
}

void testFarthest() {
    Series ref, run;
    for (int i = 0; i <= 60; ++i) {
        ref.push_back({i / 60.0, i / 60.0});
        run.push_back({i / 60.0, i / 60.0 + (i == 20 ? 0.5 : i == 40 ? -2 : 0)});
    }
    Allowance allow;
    const auto near = [](double a, double b) { return std::abs(a - b) < 1e-9; };
    CHECK(near(firstDeparture(run, 60, ref, 60, allow)->t, 20 / 60.0));
    const auto far = firstDeparture(run, 60, ref, 60, allow, 0, {}, true);
    CHECK(far && near(far->t, 40 / 60.0) && far->value < far->nearest && !far->ended);
    CHECK(!firstDeparture(ref, 60, ref, 60, allow, 0, {}, true));
}

void testScripts() {
    const auto c = basic();
    auto r = compareRuns(c, play(c, [](double, double, double v) { return v + 1; }));
    CHECK(!has(asText(r), "cript") && !has(asJson(r, "x"), "\"search\""));
    Finding& f = r.findings.at(0);
    f.search = Finding::Found;
    f.scripts = {{"res://a\nb.gd", {3, 4, 5, 6, 7}}};
    CHECK(has(asText(r), "Look at this script:\n      res://a?b.gd, lines 3, 4, 5, 6 and more\n    When only it does"));
    CHECK(has(asJson(r, "x"), "\"search\":\"found\",\"scripts\":[{\"file\":\"res://a\\u000ab.gd\",\"lines\":[3,4,5,6,7]}]"));
    f.scripts = {{"res://a.gd", {3}}, {"res://b.gd", {8, 9}}};
    CHECK(has(asText(r), "it takes all of them:\n      res://a.gd, line 3\n      res://b.gd, lines 8, 9\n    When only they do"));
    f.search = Finding::Either;
    CHECK(has(asText(r), "one of them may call the other") && has(asJson(r, "x"), "\"search\":\"either\""));
    f.scripts.clear();
    f.search = Finding::NotInScripts;
    CHECK(has(asText(r), "No script is named, because it stays") && has(asJson(r, "x"), "\"search\":\"not in scripts\",\"scripts\":[]"));
    f.search = Finding::NoScript;
    CHECK(has(asText(r), "nothing shows which one it is"));
    f.search = Finding::GaveUp;
    CHECK(has(asText(r), "ended without an answer") && r.exitCode() == 1);

    const std::string godot = "[run]\nengine = godot\nseconds = 1\n[watch]\na = A:b\n";
    CHECK(parseConfig(godot, ".").findScript);
    CHECK(!parseConfig("[run]\nfind_script = no\nengine = godot\nseconds = 1\n[watch]\na = A:b\n", ".").findScript);
    CHECK(has(configError("[run]\nfind_script = maybe\nengine = godot\nseconds = 1\n"), "must be 'yes' or 'no'"));
    CHECK(has(configError("[run]\ncommand = game {fps}\nfind_script = no\n"), "only works with engine = godot"));
}

void testJson() {
    CHECK(jsonString("a\"b\\\n") == "\"a\\\"b\\\\\\u000a\"");
    const auto c = basic();
    const auto r = compareRuns(c, play(c, [](double, double, double v) { return v + 1; }));
    const auto j = asJson(r, "x");
    CHECK(has(j, "\"verdict\":\"different\"") && has(j, "\"growth\":\"with rate\""));
    CHECK(has(j, "\"value\":" + exact(r.findings.at(0).at.value) + ",\"nearest\":" + exact(r.findings.at(0).at.nearest)));

    // The output of a game can hold anything. JSON has to be UTF-8.
    CHECK(jsonString("\xC5\x9F\xF0\x9F\x8E\xAE") == "\"\xC5\x9F\xF0\x9F\x8E\xAE\"");
    CHECK(jsonString("a\xC5") == "\"a\xEF\xBF\xBD\"");
    CHECK(jsonString("\xFE\xC5z") == "\"\xEF\xBF\xBD\xEF\xBF\xBDz\"");
    CHECK(jsonString("\xC0\xAF\xED\xA0\x80").find('\xC0') == std::string::npos);
}

}  // namespace

// A value that only one of two runs has.
void testSometimes() {
    const auto c = basic();
    auto runs = play(c, [](double t, double, double) { return t; });
    for (auto& r : runs) r.values["enemy"] = r.values["v"];
    runs[5].values.erase("enemy");
    const auto r = compareRuns(c, runs);
    CHECK(r.exitCode() == 2 && r.runsDisagree() && r.count(Finding::Same) == 1);
    CHECK(has(asText(r), "NOT CHECKED  enemy: only one of two runs at 144 FPS reported it"));
}

// Slow motion begins and ends with a drawn frame. In these runs the figure walks into something
// at 0.5 s.
// An enemy that comes and goes: at 30 FPS the value begins when it is over at the other rates.
void testNoCommonTime() {
    const auto c = basic();
    for (const double from : {1.0, 1.2}) {
        auto runs = play(c, [](double t, double dt, double) { return t * (dt > 0.02 ? 300 : 100); });
        for (auto& run : runs)
            std::erase_if(run.values["v"], [&](const Sample& s) { return run.rate == 30 ? s.t < from - 1e-6 : s.t > 1 + 1e-6; });
        CHECK(compareRuns(c, runs).findings.size() == 1);  // and it comes to an end
    }
}

// Something that is picked up right where it appears is gone after the first drawn frame at 30 FPS,
// and nobody reports it. Another one with the same name comes later.
void testPickedUpAtOnce() {
    const auto c = basic();
    const auto pickup = [&](double gone, bool atTheEnd) {
        auto runs = play(c, [](double t, double, double) { return 100 * t; });
        for (auto& run : runs)
            std::erase_if(run.values["v"], [&](const Sample& s) {
                const double t = atTheEnd ? 2 - s.t : s.t;
                return t < 0.9 && (run.rate == 30 || t > gone);
            });
        return compareRuns(c, runs);
    };
    CHECK(pickup(0.02, false).exitCode() == 0);
    CHECK(pickup(0.02, true).exitCode() == 0);
    CHECK(pickup(0.2, false).exitCode() == 1);
    CHECK(pickup(0.2, true).exitCode() == 1);
}

void testTimeScales() {
    auto c = basic();
    c.allow["*"] = parseAllowance("0.1% 0.25 frames");  // so that one physics step is too much
    const double early = 31.0 / 60, late = 32.0 / 60;
    auto slowed = [](double from, double to) {
        return [=](double t, double, double) {  // it turns around half way
            return std::abs(200 * (t - 0.95 * std::max(0.0, std::min(t, to) - from)) - 100);
        };
    };
    auto game = [&](double length, double scale) {
        auto runs = play(c, [&](double t, double dt, double v) {
            const double from = dt > 0.02 ? late : early;
            return slowed(from, from + length)(t, dt, v);
        });
        for (auto& r : runs) {
            const double from = r.rate == 30 ? late : early;
            r.timeScales = {{from, from, scale}, {from + length, from + length, 1}};
        }
        return runs;
    };
    auto withMoved = [&](std::vector<Recording> runs, double length, double scale, double from) {
        Recording r = play(c, slowed(late, late + length))[2];
        r.repeat = kMovedChanges;
        r.like = 30;
        r.timeScales = {{from, from, scale}, {from + length, from + length, 1}};
        runs.push_back(r);
        return runs;
    };
    const auto runs = game(0.3, 0.05);
    CHECK((movedChanges(c, runs) == std::vector<int>{30}));
    CHECK(compareRuns(c, runs).exitCode() == 1);
    const auto same = compareRuns(c, withMoved(runs, 0.3, 0.05, early));
    CHECK(same.exitCode() == 0 && (same.findings.at(0).moved == std::vector<int>{30}));
    CHECK(has(asText(same), "SAME         v (time scale change moved)") &&
          has(asText(same), "At 30 FPS the time scale changed at 0.533333 s, at 60 FPS at 0.516667 s"));
    CHECK(has(asJson(same, "x"), "\"timeScaleChanges\":[{\"rate\":30,") && has(asJson(same, "x"), "\"timeScaleMoved\":[30]"));
    CHECK(!has(asJson(same, "x"), "sceneChangeMoved"));

    // The game asked for it at quite another moment, for another one, or only once.
    CHECK(compareRuns(c, withMoved(runs, 0.3, 0.05, early - 0.05)).exitCode() == 1);
    CHECK(compareRuns(c, withMoved(runs, 0.3, 0.1, early)).exitCode() == 1);
    auto once = withMoved(runs, 0.3, 0.05, early);
    once.back().timeScales.pop_back();
    CHECK(compareRuns(c, once).exitCode() == 1);
    // As many drawn frames at both rates.
    auto counted = withMoved(runs, 0.3, 0.05, early);
    for (auto& r : counted)
        if (r.rate == 60) r.timeScales[1].t = r.timeScales[0].t + 9.0 / 60;
    CHECK(compareRuns(c, counted).exitCode() == 1);
    c = basic();
    // A shot leaves half a frame of the slowest rate late, which is allowed. In slow motion it
    // takes much longer to make up for that, but the distance is the same.
    auto shot = [&](double lag) {
        auto shots = play(c, [&](double t, double dt, double v) {
            const double own = dt > 0.02 ? lag : 0.0, s = t - 0.95 * std::clamp(t - early, 0.0, 0.3);
            return std::abs(std::max(0.0, s - 0.3 - own) - 0.15) + 0 * v;  // there and back
        });
        for (auto& r : shots) r.timeScales = {{early, early, 0.05}, {early + 0.3, early + 0.3, 1}};
        return shots;
    };
    CHECK(compareRuns(c, shot(1.0 / 60)).exitCode() == 0);
    CHECK(compareRuns(c, shot(0.1)).exitCode() == 1);
    // Two runs at one rate, and the real clock ends the slow motion later in the first one.
    auto clocked = runs;
    for (auto& r : clocked)
        if (r.repeat == 0) r.timeScales[1].t += 0.2;
    CHECK(!compareRuns(c, clocked).clockedScale);  // no value depends on it
    for (auto& r : clocked)
        if (r.repeat == 0)
            for (auto& s : r.values["v"]) s.v += s.t > 1 ? 50 : 0;
    const auto clock = compareRuns(c, clocked);
    CHECK(clock.exitCode() == 2 && clock.clockedScale && clock.clockedScale->rate == 30);
    CHECK(has(asText(clock), "slow motion began at 0.533333 s. In the first one it\n    ended at 1.03333 s, in the second one it ended at 0.833333 s"));
    CHECK(has(asJson(clock, "x"), "\"clockedScale\":{\"rate\":30,") && has(asJson(same, "x"), "\"clockedScale\":null"));
    for (auto& r : clocked)
        if (r.repeat == 0) r.timeScales.pop_back();
    CHECK(has(asText(compareRuns(c, clocked)), "did not end, in the second one it ended at 0.833333 s"));
    // When it already begins at another moment, the clock is not the likely reason.
    for (auto& r : clocked)
        if (r.repeat == 0) r.timeScales[0].t += 0.1;
    CHECK(!compareRuns(c, clocked).clockedScale);

    // A tween asks for another scale in every frame. Those can't be moved.
    auto tween = runs;
    for (auto& r : tween) r.timeScales[1].scale = 1.0 / r.rate;
    CHECK(movedChanges(c, tween).empty());
}

// Moments that are far apart, or so late that a frame more makes no difference, would keep the comparison busy forever.
void testLongTimes() {
    const Config c = basic();
    const auto late = [](double t, double, double) { return t + (t > 1 ? 1.0 / 3 : 0); };
    const auto text = [&](const std::vector<Recording>& runs) { return asText(compareRuns(c, runs)); };
    auto gap = play(c, late);
    for (auto& r : gap)
        for (Series* s : {&r.frames, &r.values["v"]})
            for (Sample& x : *s)
                if (x.t > 1.5) {
                    x.t += 1e6;
                    if (s == &r.frames) x.v += 1e6 * r.rate;
                }
    CHECK(has(text(gap), "NOT CHECKED  30 FPS: more than 1000000 frames"));
    auto early = play(c, late);
    for (auto& r : early) r.values["v"].insert(r.values["v"].begin(), {-1e6, 0});
    CHECK(has(text(early), "NOT CHECKED  30 FPS: more than 1000000 frames"));
    Recording r;
    std::string e;
    CHECK(!readLine("rsfr t=1e15 frame=1 x=1", r, e) && has(e, "t is too large"));
    CHECK(readLine("rsfr t=1798700000 frame=1 x=1", r, e));  // seconds since 1970
}

// The first of two values with one name would be lost without a word.
void testNamesTwice() {
    for (const std::string line : {"p.x=1 p.y=2 p.x=3", "p.x=inf p.x=3", "p.x=3 p.x=inf", "t=2 p.x=1", "frame=2 p.x=1"}) {
        Recording r;
        std::string e;
        CHECK(!readLine("rsfr t=1 frame=1 " + line, r, e) && has(e, " is there twice"));
    }
}

// A game or the name of a file can hold a line break or the codes that change the colours of a terminal. GitHub takes a
// line that starts with ::error:: for a command.
void testStrangeText() {
    Report r;
    r.rates = {30, 60};
    r.reference = 60;
    Finding f;
    f.name = "a\x1b[31mb\n::error::c";
    f.reason = "d\r::error::e";
    f.runsDisagree = true;
    r.findings.push_back(f);
    r.generators = {"res://f\n::error::g.gd:1"};
    f.verdict = Finding::Different;
    f.growth = Growth::Once;
    f.earlier = "::error::h";
    f.atFirst = f.atEnd = {1, 2};
    r.findings.push_back(f);
    const std::string text = asText(r);
    CHECK(text.find('\x1b') == std::string::npos && text.find('\r') == std::string::npos);
    for (auto at = text.find("::error::"); at != std::string::npos; at = text.find("::error::", at + 1))
        CHECK(!trim(text.substr(text.rfind('\n', at) + 1)).starts_with("::"));
    CHECK(has(text, "ab?::error::c") && has(text, "res://f?::error::g.gd:1"));

    Recording run;
    std::string e;
    CHECK(!readLine("rsfr t=1 frame=1 x=" + std::string(5000, 'y') + "\x1b[2J", run, e) && e.size() < 500 && e.find('\x1b') == std::string::npos);
    CHECK(configError("[run]\n" + std::string(5000, 'y')).size() < 500);
    CHECK(configError("[run]\n\x1b[2J = 1").find('\x1b') == std::string::npos);
}

// Every line has other names. A million of them would not fit into the memory.
void testManyNames() {
    Recording r;
    std::string e;
    bool fine = true;
    for (int n = 1; fine && n <= 300; ++n) {
        std::string line = "rsfr t=" + std::to_string(n) + " frame=" + std::to_string(n);
        for (int i = 0; i < 100; ++i) line += " " + std::string(10000, 'x') + std::to_string(n * 100 + i) + (i % 2 ? "=1" : "=nan");
        fine = readLine(line, r, e);
    }
    CHECK(!fine && has(e, "too many values"));
}

// Many lines within one frame, and many parts of vectors that can't be compared, took hours.
void testCrowdedMoment() {
    const auto start = std::chrono::steady_clock::now();
    const Config c = basic("rates = 30 60\n");
    auto runs = play(c, [](double t, double, double) { return t; });
    for (auto& r : runs) {
        Series s;
        for (int i = 0; i < 200000; ++i) s.push_back({1e-3 + i * 1e-8, double(i % 7)});
        for (const Sample& x : r.values["v"]) s.push_back({x.t + 1e-2, x.v});
        r.values["v"] = s;
        for (int i = 0; i < 20000; ++i) {
            r.values["p" + std::to_string(i) + ".x"] = {{0.5, 0}, {1, r.rate == 30 ? 5.0 : 0.0}, {1.5, 1}};
            r.notFinite["p" + std::to_string(i) + ".y"] = 1;
        }
    }
    const Report report = compareRuns(c, runs);
    CHECK(report.count(Finding::Same) == 1 && report.count(Finding::NotChecked) == 40000);
    CHECK(std::chrono::steady_clock::now() - start < std::chrono::seconds(20));
}

void testProject() {
    CHECK(matches("*", "") && matches("", "a") && matches("lev", "res://levels/a.tscn") && matches("a?c", "xabcx"));
    CHECK(matches("levels/*boss", "res://levels/3/boss.tscn") && !matches("levels/*boss", "res://boss/levels/a.tscn"));
    CHECK(!matches("b", "") && !matches("a?", "ba") && matches("a**b", "ab") && matches("aab", "aaab"));

    const auto actions = actionsOf("[application]\nno={\n}\n[input]\n\njump={\n\"deadzone\": 0.5,\n\"events\": [Object(X,\"a\":{})]\n}\r\n"
                                   "\"two words\"={\n}\nui_left={\n}\njump={\n}\n[layers]\nother={\n}\n");
    CHECK((actions == std::vector<std::string>{"jump", "two words"}));

    ProjectReport r;
    r.rates = {60, 240};
    r.seconds = 3;
    CHECK(r.exitCode() == 2);
    r.scenes = {{"res://a\nb.tscn", "nothing\n::error::moved", false, 0, 0}, {"res://b.tscn", "", false, 2, 1}};
    CHECK(r.exitCode() == 0 && projectText(r).find("2 scenes, 1 judged\n") == 0);
    CHECK(projectText(r).find("\nb.tscn") == std::string::npos && projectText(r).find("\n::error") == std::string::npos);
    Finding f;
    f.name = "health";
    f.verdict = Finding::Different;
    f.search = Finding::Found;
    f.scripts = {{"res://a.gd", {4, 9}}};
    f.rate = 240;
    f.atFirst = f.atEnd = {1, 4};
    ProjectValue v{"res://b.tscn", "Player:health", "res://a.gd:health", "health", {}};
    v.report.rates = r.rates;
    v.report.reference = 60;
    v.report.findings = {f};
    r.findings = {{Finding::Found, f.scripts, {v}, {"res://b.tscn"}, "[run]\n"}};
    CHECK(r.exitCode() == 1 && projectText(r).find("\nres://a.gd, lines 4, 9\nin res://b.tscn\nDIFFERENT    health\n") != std::string::npos);
    const std::string json = projectJson(r, "my \"game\"");
    CHECK(json.starts_with("{\"tool\":\"rsframerate\"") && json.find("\"project\":\"my \\\"game\\\"\"") != std::string::npos);
    CHECK(json.find("{\"file\":\"res://a.gd\",\"lines\":[4,9]}") != std::string::npos);
}

void testDevices() {
    const std::string start = "[run]\nengine = godot\nseconds = 2\nrates = 60 240\nwindow = 1152 648\n[input]\n";
    const Config c = parseConfig(start + "1/60 = press key Kp Add\n1/60 = release key Q as A\n2/60 = press button wheel_up\n2/60 = mouse -3 2.5 at 100 200\n"
                                         "3/60 = press key\n3/60 = press button\n4/60 = repeat key Down\n4/60 = press button left twice\n", ".");
    CHECK(c.width == 1152 && c.height == 648 && c.hasDevices() && c.input.size() == 8);
    CHECK(c.input[6].kind == InputEvent::KeyAgain && c.input[6].action == "Down" && c.input[7].kind == InputEvent::ButtonDownTwice && c.input[7].action == "left");
    CHECK(c.input[0].kind == InputEvent::KeyDown && c.input[0].action == "Kp Add" && c.input[0].label.empty());
    CHECK(c.input[1].kind == InputEvent::KeyUp && c.input[1].action == "Q" && c.input[1].label == "A");
    CHECK(c.input[2].kind == InputEvent::ButtonDown && c.input[2].action == "wheel_up");
    CHECK(c.input[3].kind == InputEvent::MouseAt && c.input[3].x == -3 && c.input[3].y == 2.5 && c.input[3].atX == 100 && c.input[3].atY == 200);
    CHECK(c.input[4].kind == InputEvent::Press && c.input[4].action == "key");  // actions may be called like that
    CHECK(c.input[5].kind == InputEvent::Press && c.input[5].action == "button");
    CHECK(!parseConfig(start + "0 = press jump\n0 = mouse 1 1 over 1\n", ".").hasDevices());
    const auto wrong = [&](const std::string& text, const std::string& what) {
        try {
            parseConfig(text, ".");
        } catch (const ConfigError& e) {
            if (std::string(e.what()).find(what) != std::string::npos) return true;
            std::puts(e.what());
        }
        return false;
    };
    CHECK(wrong(start + "0 = press button wheel\n", "is no mouse button; there are left, right,"));
    CHECK(wrong(start + "0 = release button left twice\n", "expected") && wrong(start + "0 = press button left again\n", "expected"));
    CHECK(wrong(start + "0 = press key Q as\n", "after 'as'"));
    CHECK(wrong(start + "0 = mouse 1 2 at 3\n", "expected 'press ACTION'"));
    CHECK(wrong("[run]\nengine = godot\nseconds = 2\nwindow = 100\n", "a width and a height"));
    CHECK(wrong("[run]\nengine = godot\nseconds = 2\nwindow = 0 100\n", "from 1 to 16384"));
    CHECK(wrong("[run]\ncommand = a {fps}\nwindow = 1 1\n", "only works with engine = godot"));
}

void testParted() {
    const auto recording = [](const std::map<std::string, std::vector<double>>& values) {
        Recording r;
        r.rate = 60;
        for (const auto& [name, v] : values)
            for (std::size_t i = 0; i < v.size(); ++i) r.values[name].push_back({static_cast<double>(i + 1) / 60, v[i]});
        for (int i = 1; i <= 5; ++i) r.frames.push_back({i / 60.0, static_cast<double>(i)});
        return r;
    };
    const Recording live = recording({{"same", {0, 1, 2, 3, 4}}, {"still", {7, 7, 7, 7, 7}}, {"woke", {2, 2, 2, 2, 2}}, {"close", {0, 100, 200, 300, 400}}, {"moment", {0, 1, 2, 3, 4}}, {"away", {0, 1, 2, 3, 4}}, {"gone", {0, 1, 2, 3, 4}}});
    const Recording again = recording({{"same", {0, 1, 2, 3, 4}}, {"still", {8, 8, 8, 8, 8}}, {"woke", {2, 2, 2, 3, 4}}, {"close", {0, 101, 203, 300, 400}}, {"moment", {0, 1, 1, 3, 4}}, {"away", {0, 9, 2, 3, 5}}, {"gone", {0, 1, 2, 3}}});
    std::size_t moved = 0;
    const auto parted = partedValues(live, again, moved);
    CHECK(moved == 6 && parted.size() == 4);
    CHECK(parted[0].path == "away" && std::abs(parted[0].t - 2.0 / 60) < 1e-9 && parted[0].recorded == 1 && parted[0].replayed == 9 && parted[0].atEnd);
    CHECK(parted[1].path == "moment" && !parted[1].atEnd);
    CHECK(parted[2].path == "woke" && parted[2].atEnd);  // it stood still while somebody played
    CHECK(parted[3].path == "gone" && std::isnan(parted[3].replayed) && parted[3].atEnd);
}

// The shader cache of Godot has names like that.
void testLongNames() {
    std::filesystem::path folder;
    {
        const TempDir temp;
        folder = temp.path;
        const auto deep = longPath(folder / std::string(100, 'a') / std::string(100, 'b') / std::string(100, 'c'));
        std::filesystem::create_directories(deep);
        std::ofstream(deep / "x.cache") << "x";
        CHECK(std::filesystem::exists(deep / "x.cache"));
    }
    std::error_code ignored;
    CHECK(!folder.empty() && !std::filesystem::exists(folder, ignored));
}

int main() {
    testLongNames();
    testDevices();
    testParted();
    testStrangeText();
    testManyNames();
    testCrowdedMoment();
    testLines();
    testLongTimes();
    testNamesTwice();
    testRateProof();
    testConfig();
    testVerdicts();
    testMissedPeaks();
    testOneLateEvent();
    testUnreliableRuns();
    testRandomNumbers();
    testSceneChanges();
    testTimeScales();
    testNoCommonTime();
    testPickedUpAtOnce();
    testSometimes();
    testAngles();
    testJson();
    testScripts();
    testFarthest();
    testProject();
    if (failures == 0) std::puts("ok");
    return failures == 0 ? 0 : 1;
}
