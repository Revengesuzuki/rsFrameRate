// SPDX-License-Identifier: GPL-3.0-or-later
#include <cmath>
#include <functional>
#include <string>

#include "check.h"
#include "compare.h"
#include "config.h"
#include "json.h"
#include "recording.h"
#include "report.h"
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
    CHECK(!readLine("LogTemp: rsfr t=0.7 x=nan", u, e) && has(e, "not a finite number"));
    // Lines that only mention it.
    CHECK(readLine("LogPlugin: loading rsfr version 1", u, e) && readLine("say rsfr", u, e));
    CHECK(readLine("LogTemp: notrsfr t=0.8 x=9", u, e) && u.values["x"].size() == 2);
    CHECK(!readLine("rsfr t=1 health=nan", r, e) && has(e, "not a finite number"));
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
    CHECK((splitCommand("a \"b c\" d\\e \"\"") == std::vector<std::string>{"a", "b c", "d\\e", ""}));

    CHECK(has(configError("[run]\ncommand = game\n"), "{fps}"));
    CHECK(has(configError("[run]\ncommand = game {fps}\nspeed = 3\n"), "line 3: unknown setting"));
    CHECK(has(configError("[run]\ncommand = g {fps}\nrates = 60\n"), "two different rates"));
    CHECK(has(configError("[run]\ncommand = g {fps}\nreference = 75\n"), "not in the list"));
    CHECK(has(configError("[run]\ncommand = g {fps}\ncommand = h {fps}\n"), "set twice"));
    CHECK(has(configError("[allow]\nx = -1\n"), "negative"));
    CHECK(has(configError("[run]\ncommand = g {fps}\n[watch]\na = P:x\n"), "engine = godot"));

    const std::string godot = "[run]\nengine = godot\nseconds = 1\n[input]\n";
    CHECK(configError(godot + "1/6 = press jump\n1/6 = mouse 100 0 over 1/2\n").empty());
    CHECK(has(configError(godot + "0.55 = press jump\n"), "the nearest is 3/6"));
    CHECK(has(configError(godot + "0.5 = jump\n"), "expected 'press ACTION'"));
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

    // A peak that is really higher is still found.
    auto jump = play(c, [](double t, double dt, double) { return t < 1 ? t * (1 + dt * 6) : 0; });
    CHECK(compareRuns(c, jump).exitCode() == 1);
    CHECK(compareRuns(c, jump).findings.at(0).growth == Growth::Shrinks);

    // Smoothing by a fixed factor does not count as a coarse calculation.
    const auto lerp = compareRuns(c, play(c, [](double, double, double v) { return v + (1 - v) * 0.1; }));
    CHECK(lerp.findings.at(0).growth == Growth::Unclear);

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

    // A value that only turns up with another seed is not a finding.
    auto extra = play(c, [](double, double dt, double v) { return v + dt; });
    addSeeds(c, extra, [](int, double t) { return t; });
    extra.back().values["w"] = extra.back().values["v"];
    CHECK(compareRuns(c, extra).exitCode() == 0 && compareRuns(c, extra).findings.size() == 1);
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

void testJson() {
    CHECK(jsonString("a\"b\\\n") == "\"a\\\"b\\\\\\u000a\"");
    const auto c = basic();
    const auto r = compareRuns(c, play(c, [](double, double, double v) { return v + 1; }));
    const auto j = asJson(r, "x");
    CHECK(has(j, "\"verdict\":\"different\"") && has(j, "\"growth\":\"with rate\""));
}

}  // namespace

int main() {
    testLines();
    testRateProof();
    testConfig();
    testVerdicts();
    testMissedPeaks();
    testUnreliableRuns();
    testRandomNumbers();
    testAngles();
    testJson();
    if (failures == 0) std::puts("ok");
    return failures == 0 ? 0 : 1;
}
