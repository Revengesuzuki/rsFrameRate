// SPDX-License-Identifier: GPL-3.0-or-later
#include "compare.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <limits>
#include <map>
#include <set>

#include "text.h"

namespace rsfr {
namespace {

struct Span {
    double low = 0, high = 0;
    double size() const { return high - low; }
};

Span spanOf(const Series& s) {
    const auto [a, b] = std::minmax_element(
        s.begin(), s.end(), [](const Sample& x, const Sample& y) { return x.v < y.v; });
    return {a->v, b->v};
}

// Removes the jumps of a wrapped angle.
Series unwrap(Series s, double period) {
    for (std::size_t i = 1; i < s.size(); ++i)
        s[i].v = s[i - 1].v + std::remainder(s[i].v - s[i - 1].v, period);
    return s;
}

// The lowest and the highest value of a series between two moments. There may be as many samples between them as
// there are at all, so they are put together in a tree.
//
// The slower of two runs can miss the last moment before a jump, a stop or a
// turn, or the first one after it: the event falls between its frames. So the
// value may go on for `extra` seconds there, at the speed it had.
class Stretches {
public:
    explicit Stretches(const Series& series, double extra = 0) : s(series), n(series.size()), tree(2 * n) {
        for (std::size_t i = 0; i < n; ++i) tree[n + i] = around(i, extra);
        for (std::size_t i = n; --i > 0;) tree[i] = both(tree[2 * i], tree[2 * i + 1]);
    }
    Span between(double from, double to) const {
        const double a = valueAt(s, from), b = valueAt(s, to);
        Span r{std::min(a, b), std::max(a, b)};
        const auto first = std::partition_point(s.begin(), s.end(), [&](const Sample& x) { return x.t < from; });
        const auto last = std::partition_point(first, s.end(), [&](const Sample& x) { return x.t <= to; });
        auto low = n + static_cast<std::size_t>(first - s.begin()), high = n + static_cast<std::size_t>(last - s.begin());
        for (; low < high; low /= 2, high /= 2) {
            if (low % 2 == 1) r = both(r, tree[low++]);
            if (high % 2 == 1) r = both(r, tree[--high]);
        }
        return r;
    }

private:
    static Span both(const Span& a, const Span& b) { return {std::min(a.low, b.low), std::max(a.high, b.high)}; }

    // Sample i, and what a slower run may have missed next to it.
    Span around(std::size_t i, double extra) const {
        Span r{s[i].v, s[i].v};
        if (extra <= 0) return r;
        // Change per second up to a sample.
        const auto speed = [&](std::size_t k) { return (s[k].v - s[k - 1].v) / (s[k].t - s[k - 1].t); };
        // Two steps have to agree, otherwise the jump itself would count as speed.
        const auto steady = [](double a, double b) {
            return a * b <= 0 ? 0.0 : std::abs(a) < std::abs(b) ? a : b;
        };
        const auto breaks = [](double v, double next) { return std::abs(next - v) > std::abs(v) / 2; };
        const auto add = [&](double v) {
            r.low = std::min(r.low, v);
            r.high = std::max(r.high, v);
        };
        if (i >= 2) {
            const double v = steady(speed(i), speed(i - 1));
            if (i + 1 == n || breaks(v, speed(i + 1))) add(s[i].v + v * extra);
        }
        if (i + 2 < n) {
            const double v = steady(speed(i + 1), speed(i + 2));
            if (i == 0 || breaks(v, speed(i))) add(s[i].v - v * extra);
        }
        return r;
    }

    const Series& s;
    std::size_t n;
    std::vector<Span> tree;  // the samples are the second half, and each entry before them holds two others
};

// The moment `slack` seconds before or after `t`. In slow motion everything takes longer, and
// so does a distance that is allowed at full speed. There it counts in the time of the game.
double momentAround(double t, double slack, bool after, const std::vector<TimeScale>& scales) {
    // The first change that comes later, or the first one that is not earlier.
    auto next = static_cast<std::size_t>(
        std::partition_point(scales.begin(), scales.end(), [&](const TimeScale& c) { return after ? c.t <= t : c.t < t; }) -
        scales.begin());
    for (double at = t, left = slack;;) {
        const double speed = next == 0 ? 1.0 : std::clamp(scales[next - 1].scale, 0.0, 1.0);
        const bool last = after ? next == scales.size() : next == 0;
        const double end = last ? 1e300 : scales[after ? next : next - 1].t;
        const double game = last ? 1e300 * speed : std::abs(end - at) * speed;
        if (left <= game && speed > 0) return after ? at + left / speed : at - left / speed;
        if (last) return after ? 1e300 : -1e300;
        left -= game;
        at = end;
        after ? ++next : --next;
    }
}

constexpr double kSameMoment = 1e-6;
constexpr const char* kRunLength = "(length of the run)";

// Slope of log|change| against log(rate), when the points lie on a line.
std::optional<double> powerOf(const std::vector<int>& rates, const std::vector<double>& change) {
    const double n = static_cast<double>(rates.size());
    double mx = 0, my = 0;
    std::vector<double> x, y;
    for (std::size_t i = 0; i < rates.size(); ++i) {
        if (change[i] * change[0] <= 0) return std::nullopt;
        x.push_back(std::log(rates[i]));
        y.push_back(std::log(std::abs(change[i])));
        mx += x.back() / n;
        my += y.back() / n;
    }
    double xy = 0, xx = 0;
    for (std::size_t i = 0; i < x.size(); ++i) {
        xy += (x[i] - mx) * (y[i] - my);
        xx += (x[i] - mx) * (x[i] - mx);
    }
    const double slope = xy / xx;
    for (std::size_t i = 0; i < x.size(); ++i)
        if (std::abs(y[i] - my - slope * (x[i] - mx)) > 0.1) return std::nullopt;
    return slope;
}

// Do the values lie on a line over `x`? `tolerance` is a share of the distance between the
// lowest and the highest value.
bool onLine(const std::vector<double>& x, const std::vector<double>& v, double tolerance) {
    const auto n = static_cast<double>(v.size());
    double mx = 0, my = 0, xy = 0, xx = 0;
    for (std::size_t i = 0; i < v.size(); ++i) {
        mx += x[i] / n;
        my += v[i] / n;
    }
    for (std::size_t i = 0; i < v.size(); ++i) {
        xy += (x[i] - mx) * (v[i] - my);
        xx += (x[i] - mx) * (x[i] - mx);
    }
    const auto [low, high] = std::minmax_element(v.begin(), v.end());
    const double spread = *high - *low;
    if (spread <= 0) return false;
    for (std::size_t i = 0; i < v.size(); ++i)
        if (std::abs(v[i] - my - xy / xx * (x[i] - mx)) > tolerance * spread) return false;
    return true;
}

// On a line over the frame time the values meet somewhere as the rate goes up. A step that
// is right but coarse behaves like that.
bool shrinksWithFrameTime(const std::vector<int>& rates, const std::vector<double>& v, double tolerance) {
    std::vector<double> frame;
    for (const int rate : rates) frame.push_back(1.0 / rate);
    return onLine(frame, v, tolerance);
}

// A value that goes up or down in equal steps: the mean time between two of them.
std::optional<double> timeBetweenSteps(const Series& s) {
    double first = 0, last = 0, size = 0;
    int steps = 0;
    for (std::size_t i = 1; i < s.size(); ++i) {
        const double change = s[i].v - s[i - 1].v;
        if (change == 0) continue;
        if (steps == 0) first = s[i].t, size = change;
        else if (std::abs(change - size) > 1e-6 * std::abs(size)) return std::nullopt;
        last = s[i].t;
        ++steps;
    }
    if (steps < 4) return std::nullopt;
    return (last - first) / (steps - 1);
}

// A cooldown or a timer that only counts in the next frame takes up to one frame longer than
// it should, every time. One and the same wait has to explain the steps at every rate.
bool findWaits(Finding& f, const std::vector<int>& rates, const std::vector<Series>& runs) {
    std::vector<double> apart;
    double shortest = 1e300, longest = 0, atLeast = 0;
    for (std::size_t i = 0; i < runs.size(); ++i) {
        const auto t = timeBetweenSteps(runs[i]);
        if (!t || *t < 1.5 / rates[i]) return false;  // in every frame, so it only moves
        apart.push_back(*t);
        shortest = std::min(shortest, *t);
        longest = std::max(longest, *t);
        atLeast = std::max(atLeast, *t - 1.0 / rates[i]);
    }
    if (atLeast > shortest + kSameMoment || longest < shortest * 1.01) return false;
    f.growth = Growth::Waits;
    f.changes = apart;
    return true;
}

// Where a value goes from 0 to `size` in one step, comparing it before and after a short
// time or a gap. Nothing if less than 70% of the way is made there.
std::optional<double> placeOfChange(const Series& s, double apart, double size) {
    Series change;
    for (std::size_t i = 0, k = 0; i < s.size(); ++i) {
        const double before = s[i].t - apart + kSameMoment;
        while (k < i && s[k + 1].t <= before) ++k;
        if (s[k].t <= before) change.push_back({s[i].t, (s[i].v - s[k].v) / size});
    }
    const double most = change.empty() ? 0 : spanOf(change).high;
    if (most < 0.7) return std::nullopt;
    const auto top = [&](const Sample& x) { return x.v > most - 0.05; };
    return (std::find_if(change.begin(), change.end(), top)->t +
            std::find_if(change.rbegin(), change.rend(), top)->t) / 2;
}

// Does the distance to the reference change in one place and then stay? A restart or an
// animation that ends one frame later leaves that behind. A small error in speed ends the
// same way when the value stops, but there the distance builds up bit by bit.
void findOneEvent(Finding& f, const Config& config, const std::vector<Series>& runs, std::size_t ref) {
    constexpr double kNear = 0.1;  // seconds
    const Allowance& allow = config.allowanceFor(f.name);
    const Series& base = runs[ref];
    Growth growth = Growth::Unclear;
    for (std::size_t i = 0; i < runs.size(); ++i) {
        const int rate = config.rates[i];
        const double frame = 1.0 / std::min(rate, config.reference);
        const auto d = i == ref ? std::nullopt : firstDeparture(runs[i], rate, base, config.reference, allow);
        if (!d) continue;
        const double slack = allow.frames * frame, settled = d->t + slack;
        if (d->ended || settled + 2 * kNear > base.back().t) return;

        // In the middle, because the two runs also jump or turn at slightly different moments.
        const auto apart = [&](double from) {
            std::vector<double> v;
            for (int k = 0; k <= 12; ++k) {
                const double t = from + kNear * k / 12;
                v.push_back(valueAt(runs[i], t) - valueAt(base, t));
            }
            std::nth_element(v.begin(), v.begin() + 6, v.end());
            return v[6];
        };
        const double offset = apart(settled);
        if (std::abs(offset) <= d->allowed) return;
        Series moved;
        for (const Sample& s : runs[i])
            if (s.t >= d->t) moved.push_back({s.t, s.v - offset});
        const auto again = firstDeparture(moved, rate, base, config.reference,
                                          {std::abs(offset) / 3, 0, allow.frames, allow.period});
        if (again && !again->ended) return;

        // The speed of the reference, when two halves of the stretch agree on it.
        const auto speed = [&](double from) {
            const double a = valueAt(base, from), b = valueAt(base, from + kNear / 2), c = valueAt(base, from + kNear);
            const double first = (b - a) / (kNear / 2), second = (c - b) / (kNear / 2);
            const double low = std::min(std::abs(first), std::abs(second)), high = std::max(std::abs(first), std::abs(second));
            return first * second > 0 && low > high / 2 ? (first + second) / 2 : 0.0;
        };

        // Either the distance changes in one place, or the run gets ahead or behind there by
        // a fixed time. A player who has to speed up again after a restart shows the second.
        Series distance, lead;
        std::vector<double> speeds;
        for (double t = std::max(base.front().t, runs[i].front().t); t <= d->t; t += frame / 4) {
            distance.push_back({t, apart(t)});
            if (speed(t) != 0) speeds.push_back(std::abs(speed(t)));
        }
        if (distance.empty()) return;
        // Not the highest speed, that one may be the jump back to the start.
        std::sort(speeds.begin(), speeds.end());
        const double usual = speeds.empty() ? 0 : speeds[speeds.size() * 3 / 4];
        double full = 0;
        for (const Sample& s : distance) {
            const double v = speed(s.t);
            if (s.t + kNear > d->t || std::abs(v) <= usual / 5 || std::abs(v) >= usual * 2) continue;
            lead.push_back({s.t, s.v / v});
            if (s.t > d->t - 0.5) full = std::max(full, std::abs(v));
        }
        // When the value slows down the distance stays, so the lead counts at full speed.
        while (!lead.empty() && std::abs(speed(lead.back().t)) < 0.95 * full) lead.pop_back();

        auto moment = placeOfChange(distance, kNear, offset);
        double delay = 0;
        if (moment) {
            const double before = std::abs(speed(*moment - 1.5 * kNear)), after = std::abs(speed(*moment + kNear / 2));
            // It stood still, and may move only for a moment now. Then its usual speed counts,
            // if it had one: a single jump is not a speed.
            const bool walked = static_cast<double>(speeds.size()) * frame / 4 > 2 * kNear;
            const double around = std::max({before, after, before == 0 && walked ? usual : 0});
            if (std::abs(offset) <= slack * around) delay = std::abs(offset) / around;
        }
        const bool jumps = moment && delay == 0;
        if (!jumps && !lead.empty()) {
            const Sample end = lead.back();
            lead.insert(lead.begin(), {lead.front().t - kNear, 0});  // it stood still before
            const double explained = end.v * speed(end.t) / offset;  // 1 when the lead leaves this distance
            const bool fits = explained > 0.5 && std::abs(end.v) <= slack;
            if (const auto m = fits ? placeOfChange(lead, kNear, end.v) : std::nullopt) {
                moment = m;
                delay = std::abs(offset / speed(end.t));  // the offset has no jitter any more
            }
        }
        if (!moment) return;
        // The run may have lost some time before that, too little for a finding. A ball that
        // loses a little at each wall gets here at the second one, because the way back turns
        // the distance around. A lead that was there from the start is only the sampling.
        std::vector<double> before;
        for (const Sample& s : distance)
            if (const double v = speed(s.t); s.t < *moment - kNear && std::abs(v) > 0.8 * usual && std::abs(v) < 1.25 * usual)
                before.push_back(s.v / v);
        if (before.size() >= 8) {
            double low = 1e300, high = -1e300;
            for (int k = 0; k < 4; ++k) {  // the middle of each quarter, because the samples jump
                const auto from = before.begin() + static_cast<std::ptrdiff_t>(before.size() * k / 4);
                const auto to = before.begin() + static_cast<std::ptrdiff_t>(before.size() * (k + 1) / 4);
                std::nth_element(from, from + (to - from) / 2, to);
                low = std::min(low, from[(to - from) / 2]);
                high = std::max(high, from[(to - from) / 2]);
            }
            // Steps of the physics and of the frames make up to a quarter of a frame.
            if (high - low > 0.3 * std::abs(offset) / usual + frame / 4) return;
        }
        if (rate == f.rate) {
            f.from = *moment;
            f.eventRate = rate;
            f.offset = offset;
            f.delay = delay;
        }
        if (growth != Growth::Once) growth = jumps || delay > 1.25 * frame ? Growth::Once : Growth::Late;
    }
    f.growth = growth;
}

// Does the run lose a little time again and again, and none in between? A ball that waits for
// the next frame at each wall does. The time is the distance divided by the speed, where both
// runs move evenly. A small error in speed changes it all the time and not in jumps.
bool findSeveral(Finding& f, const Config& config, const std::vector<Series>& runs, std::size_t ref) {
    constexpr double kNear = 0.05;  // seconds
    const Series& base = runs[ref];
    const auto speed = [&](const Series& s, double from) -> double {
        const double a = valueAt(s, from), b = valueAt(s, from + kNear), c = valueAt(s, from + 2 * kNear);
        return std::abs((c - b) - (b - a)) < 0.35 * std::abs(c - a) / 2 ? (c - a) / (2 * kNear) : 0;
    };
    for (std::size_t i = 0; i < runs.size(); ++i) {
        const int rate = config.rates[i];
        const double frame = 1.0 / std::min(rate, config.reference);
        if (i == ref || !firstDeparture(runs[i], rate, base, config.reference, config.allowanceFor(f.name))) continue;
        std::vector<double> speeds;
        const double begin = std::max(base.front().t, runs[i].front().t), end = std::min(base.back().t, runs[i].back().t) - 2 * kNear;
        for (double t = begin; t <= end; t += frame / 2)
            if (const double v = std::abs(speed(base, t)); v > 0) speeds.push_back(v);
        if (speeds.size() < 20) return false;
        std::nth_element(speeds.begin(), speeds.begin() + static_cast<std::ptrdiff_t>(speeds.size() / 2), speeds.end());
        const double usual = speeds[speeds.size() / 2];

        // Stretches in which the run is behind by the same time.
        struct Stretch { double from, to, behind; std::size_t samples; };
        std::vector<Stretch> stretches;
        std::vector<double> all;
        double sum = 0;  // of `all`
        std::size_t samples = 0;
        const auto close = [&](double from, double to) {
            if (all.size() < 4) return;
            samples += all.size();
            const auto middle = all.begin() + static_cast<std::ptrdiff_t>(all.size() / 2);
            const auto [low, high] = std::minmax_element(all.begin(), all.end());
            const bool even = *high - *low <= 0.6 * frame;
            std::nth_element(all.begin(), middle, all.end());
            if (even) stretches.push_back({from, to, *middle, all.size()});
        };
        double from = 0, last = -1;
        for (double t = begin + kNear; t <= end; t += frame / 2) {
            const double v = speed(base, t);
            const bool fine = std::abs(v) > 0.8 * usual && std::abs(v) < 1.25 * usual && v * speed(base, t - kNear) > 0 &&
                              std::abs(speed(runs[i], t) - v) < 0.3 * std::abs(v);
            if (!fine) continue;
            double distance = 0;
            for (int k = 0; k <= 8; ++k) distance += (valueAt(base, t + kNear * k / 8) - valueAt(runs[i], t + kNear * k / 8)) / 9;
            const double behind = distance / v;
            const double middle = all.empty() ? behind : sum / static_cast<double>(all.size());
            if (last >= 0 && (t - last > frame + kSameMoment || std::abs(behind - middle) > 0.4 * frame)) {
                close(from, last);
                all.clear();
                sum = 0;
            }
            if (all.empty()) from = t;
            all.push_back(behind);
            sum += behind;
            last = t;
        }
        close(from, last);
        if (stretches.size() < 3) return false;
        std::size_t even = 0;
        for (const auto& s : stretches) even += s.samples;
        if (10 * even < 8 * samples) return false;

        std::vector<double> lost, moments;
        for (std::size_t k = 1; k < stretches.size(); ++k) {
            const double more = stretches[k].behind - stretches[k - 1].behind;
            if (std::abs(more) < 0.4 * frame) {
                if (std::abs(more) > 0.3 * frame) return false;  // neither the same nor another
                continue;
            }
            lost.push_back(more);
            moments.push_back((stretches[k - 1].to + kNear + stretches[k].from) / 2);
        }
        if (lost.size() < 2) return false;
        const auto [low, high] = std::minmax_element(lost.begin(), lost.end());
        if (*low * *high <= 0 || std::max(std::abs(*low), std::abs(*high)) > 4 * std::min(std::abs(*low), std::abs(*high))) return false;
        std::nth_element(lost.begin(), lost.begin() + static_cast<std::ptrdiff_t>(lost.size() / 2), lost.end());
        f.growth = Growth::Several;
        f.eventRate = rate;
        f.delay = lost[lost.size() / 2];
        f.moments = moments;
        return true;
    }
    return false;
}

// Something that moves by a fixed step in every drawn frame until it is there may be over too
// soon to see a proportion, and with a fixed factor there is none. Counted in frames from its start it is the same at every rate.
bool findFramesToGoal(Finding& f, const Config& config, const std::vector<Series>& runs, std::size_t ref) {
    constexpr std::size_t kLeast = 8;  // frames
    // Where the value begins to move, for the last time before the difference.
    const auto starts = [&](const Series& s) -> std::size_t {
        std::size_t i = 0;
        while (i + 1 < s.size() && s[i + 1].t < f.at.t + kSameMoment) ++i;
        while (i > 0 && s[i].v != s[i - 1].v) --i;
        while (i + 1 < s.size() && s[i + 1].v == s[i].v) ++i;
        return i;
    };
    std::vector<std::size_t> from;
    std::size_t frames = 1u << 30;
    for (const Series& s : runs) {
        const std::size_t i = starts(s);
        std::size_t k = i;
        while (k + 1 < s.size() && s[k + 1].v != s[k].v) ++k;
        from.push_back(i);
        frames = std::min(frames, k - i);
    }
    // They start in the same moment, give or take a frame of the slowest rate.
    for (std::size_t r = 0; r < runs.size(); ++r)
        if (std::abs(runs[r][from[r]].t - runs[ref][from[ref]].t) > 1.0 / config.rates.front() + kSameMoment) return false;
    // Later on something else may happen that comes at the same time and not in the same frame.
    const Series& base = runs[ref];
    const auto same = [&](std::size_t k) {
        const double way = base[from[ref] + k].v - base[from[ref]].v;
        for (std::size_t r = 0; r < runs.size(); ++r)
            if (std::abs(runs[r][from[r] + k].v - runs[r][from[r]].v - way) > 1e-3 * std::abs(way) + 1e-9) return false;
        return true;
    };
    std::size_t fit = 0;
    while (fit < frames && same(fit + 1)) ++fit;
    if (fit < kLeast || std::abs(base[from[ref] + fit].v - base[from[ref]].v) <= f.at.allowed) return false;
    frames = fit;
    f.frames = static_cast<int>(fit);
    f.growth = Growth::WithRate;
    f.inFrames = true;
    f.from = runs.back()[from.back()].t;
    f.to = runs.back()[from.back() + frames].t;
    for (std::size_t r = 0; r < runs.size(); ++r) {
        const double start = runs[r][from[r]].t;
        f.changes.push_back(valueAt(runs[r], start + f.to - f.from) - valueAt(runs[r], start));
    }
    return true;
}

// Looks for a stretch where the change per second follows the frame rate. Three
// steps in a row must agree, so a single coincidence is not enough.
void findGrowth(Finding& f, const Config& config, const std::vector<Series>& runs, std::size_t ref) {
    const auto& rates = config.rates;
    if (rates.size() < 3) {
        findOneEvent(f, config, runs, ref);
        if (f.growth == Growth::Unclear) findSeveral(f, config, runs, ref);
        return;
    }
    double begin = 0, end = 1e300;
    for (const auto& s : runs) {
        begin = std::max(begin, s.front().t);
        end = std::min(end, s.back().t);
    }
    if (end - begin < kSameMoment) return;  // an enemy that comes and goes at other moments
    const double step = std::max(2.0 / rates.front(), (end - begin) / 30);
    // `length` is that of one of the three stretches. A part that is the same at every rate
    // hides the proportion, but the changes are still on a line over the rate.
    const auto follows = [&](double length, bool partly) {
        Growth current = Growth::Unclear;
        int streak = 0;
        const std::vector<double> x(rates.begin(), rates.end());
        for (double t = begin; t + length <= end + kSameMoment; t += length) {
            std::vector<double> change;
            for (const auto& s : runs) change.push_back(valueAt(s, t + length) - valueAt(s, t));
            Growth g = Growth::Unclear;
            if (partly) {
                // Less than that comes from frames that end a little before or after `t`.
                const double all = change.back() - change.front();
                const bool enough = std::abs(all) > std::max(f.at.allowed / 2, 0.2 * std::abs(change.front()));
                if (enough && onLine(x, change, 0.1)) g = Growth::WithRate;
            } else if (const auto p = powerOf(rates, change)) {
                if (std::abs(*p - 1) < 0.15) g = Growth::WithRate;
                if (std::abs(*p + 1) < 0.15) g = Growth::AgainstRate;
            }
            streak = g != Growth::Unclear && g == current ? streak + 1 : 1;
            current = g;
            if (g == Growth::Unclear || streak < 3) continue;
            f.growth = g;
            f.partly = partly;
            f.from = t - 2 * length;
            f.to = t + length;
            for (const auto& s : runs) f.changes.push_back(valueAt(s, f.to) - valueAt(s, f.from));
            return true;
        }
        return false;
    };
    // The order matters: a plain proportion says more than a line.
    if (follows(step, false) || findWaits(f, rates, runs) || findFramesToGoal(f, config, runs, ref)) return;
    // A counter needs more time than a tenth of a second to show how fast it is.
    if (follows(step, true) || follows((end - begin) / 4, true)) return;

    findOneEvent(f, config, runs, ref);

    // Whole physics steps, one lost here and one won there, come close to a line. Braking
    // in coarse steps and a jump multiplied by delta time lie on it.
    const double tolerance = f.growth == Growth::Unclear ? 0.1 : 0.03;
    // Smoothing by a fixed factor fits for a moment too, so most of the run has to.
    int apart = 0, fits = 0;
    // After a wait for a number of frames all runs go on at the same speed, so that the
    // distances are on a line and stay as they are.
    double settled = end;
    std::vector<double> atEnd;
    for (const auto& s : runs) atEnd.push_back(valueAt(s, end) - valueAt(runs[ref], end));
    if (f.growth == Growth::Unclear && shrinksWithFrameTime(rates, atEnd, 0.03)) {
        const auto [low, high] = std::minmax_element(atEnd.begin(), atEnd.end());
        const auto same = [&](double t) {
            for (std::size_t i = 0; i < runs.size(); ++i)
                if (std::abs(valueAt(runs[i], t) - valueAt(runs[ref], t) - atEnd[i]) > 0.05 * (*high - *low)) return false;
            return true;
        };
        while (settled - step >= begin && same(settled - step)) settled -= step;
        const bool moves = std::abs(valueAt(runs[ref], end) - valueAt(runs[ref], settled)) > *high - *low;
        if (moves && end - settled >= (end - f.at.t) / 4) return void(f.growth = Growth::Shrinks);
    }
    for (double t = f.at.t; t <= end + kSameMoment; t += step) {
        std::vector<double> v;
        for (const auto& s : runs) v.push_back(valueAt(s, t));
        const auto [low, high] = std::minmax_element(v.begin(), v.end());
        if (*high - *low <= f.at.allowed) continue;
        ++apart;
        fits += shrinksWithFrameTime(rates, v, tolerance);
    }
    if (apart < 3 || fits < 0.8 * apart) {
        if (f.growth == Growth::Unclear) findSeveral(f, config, runs, ref);
        return;
    }
    if (f.growth == Growth::Once) f.growth = Growth::OnceTimesDelta;
    else f.growth = Growth::Shrinks;
}

void measureGrowth(Finding& f, const Config& config, const std::vector<Series>& runs, std::size_t ref) {
    findGrowth(f, config, runs, ref);
    Allowance allow = config.allowanceFor(f.name);
    if (f.growth != Growth::Unclear || allow.frames >= 1) return;
    // Is it only different because less than one frame is allowed, and the value goes further
    // than the allowance in that time?
    const double frame = 1.0 / std::min(f.rate, config.reference);
    const bool fast = std::any_of(runs[ref].begin(), runs[ref].end(), [&](const Sample& s) {
        return std::abs(valueAt(runs[ref], s.t + frame) - s.v) > f.at.allowed;
    });
    if (!fast) return;
    // The first difference is only that then, and may hide a later one with another reason.
    allow.frames = 1;
    Finding later;
    later.name = f.name;
    for (std::size_t i = 0; i < runs.size(); ++i)
        if (const auto d = firstDeparture(runs[i], config.rates[i], runs[ref], config.reference, allow);
            d && (later.rate == 0 || d->t < later.at.t)) {
            later.rate = config.rates[i];
            later.at = *d;
        }
    if (later.rate == 0) return void(f.growth = Growth::WithinFrame);
    Config wider = config;
    wider.allow[f.name] = allow;
    findGrowth(later, wider, runs, ref);
    if (later.growth != Growth::Late && later.growth != Growth::Once) return;
    f.growth = later.growth;
    f.from = later.from;
    f.offset = later.offset;
    f.delay = later.delay;
    f.eventRate = later.rate;
}

const Recording* find(const std::vector<Recording>& runs, int rate, int repeat) {
    for (const auto& r : runs)
        if (r.rate == rate && r.repeat == repeat) return &r;
    return nullptr;
}

// Every value stops when the run stops, so that is reported once.
std::optional<Finding> checkLength(const Config& config, const std::vector<Recording>& runs) {
    const double ref = find(runs, config.reference, 0)->lastTime();
    const double slack = config.allowanceFor(kRunLength).frames + 1;
    for (const int rate : config.rates) {
        const double a = find(runs, rate, 0)->lastTime(), b = find(runs, rate, 1)->lastTime();
        Finding f;
        f.name = kRunLength;
        if (std::abs(a - b) > slack / rate + kSameMoment) {
            f.reason = "two runs at " + std::to_string(rate) + " FPS ended at " + word(a) + " and " + word(b) + " s";
            f.runsDisagree = true;
            return f;
        }
        const double allowed = slack / std::min(rate, config.reference);
        if (std::abs(a - ref) <= allowed + kSameMoment) continue;
        f.verdict = Finding::Different;
        f.rate = rate;
        f.at = {std::min(a, ref), a, ref, allowed, true};
        for (const int r : config.rates) f.atEnd.push_back(find(runs, r, 0)->lastTime());
        return f;
    }
    return std::nullopt;
}

std::size_t indexOf(const std::vector<int>& rates, int rate) {
    return static_cast<std::size_t>(std::find(rates.begin(), rates.end(), rate) - rates.begin());
}

// "player" for "player.x", empty for a value that is not part of a vector.
std::string vectorOf(const std::string& name) {
    for (const char* part : {".x", ".y", ".z"})
        if (name.ends_with(part)) return name.substr(0, name.size() - 2);
    return {};
}

// The largest number in a vector. Its rounding errors reach every component.
double magnitudeOf(const std::string& name, const Recording& run) {
    double largest = 0;
    const std::string vector = vectorOf(name);
    if (vector.empty()) return 0;
    for (const char* part : {".x", ".y", ".z"})
        if (const auto it = run.values.find(vector + part); it != run.values.end())
            for (const Sample& s : it->second) largest = std::max(largest, std::abs(s.v));
    return largest;
}

// How far `run` gets from everything `ref` does within the allowed frames.
double farthest(const Series& run, int runRate, const Series& ref, int refRate, const Allowance& allow) {
    const double slack = allow.frames / std::min(runRate, refRate);
    double most = 0;
    const Stretches around(ref);
    for (const Sample& s : run) {
        if (s.t < ref.front().t || s.t > ref.back().t) continue;
        const Span r = around.between(s.t - slack, s.t + slack);
        double off = s.v - std::clamp(s.v, r.low, r.high);
        if (allow.period > 0) off = std::remainder(off, allow.period);
        most = std::max(most, std::abs(off));
    }
    return most;
}

// Does another random seed change the value as early and about as much as another
// frame rate does? Then the rate may only have changed the order in which the game
// draws its random numbers. Half is enough, because three seeds rarely show the
// whole range.
bool explainedBySeeds(const Finding& f, const Config& config, const std::vector<Recording>& runs,
                      const std::vector<Series>& byRate, const Series& ref, double magnitude) {
    const Allowance& allow = config.allowanceFor(f.name);
    const auto& scales = find(runs, config.reference, 0)->timeScales;
    double rates = 0, seeds = 0, first = 1e300;
    for (std::size_t i = 0; i < byRate.size(); ++i)
        rates = std::max(rates, farthest(byRate[i], config.rates[i], ref, config.reference, allow));
    for (const Recording& r : runs) {
        if (r.repeat < kOtherSeeds || r.repeat >= kDealt || !r.error.empty()) continue;
        const auto it = r.values.find(f.name);
        if (it == r.values.end()) continue;
        const Series s = allow.period > 0 ? unwrap(it->second, allow.period) : it->second;
        if (const auto d = firstDeparture(s, r.rate, ref, config.reference, allow, magnitude, scales))
            first = std::min(first, d->t);
        seeds = std::max(seeds, farthest(s, r.rate, ref, config.reference, allow));
    }
    const double slack = allow.frames / std::min(f.rate, config.reference);
    return first <= f.at.t + slack && seeds >= rates / 2;
}

// Another rate only changed the order of the random numbers when nothing is left of the
// difference as soon as every step has the same ones at every rate. A chance that is taken in
// every drawn frame stays different. The value has to move, or it proves nothing.
bool agreesWhenDealt(const std::string& name, const Config& config, const std::vector<Recording>& runs, double until, int repeat,
                     const std::vector<int>& rates) {
    const Allowance& allow = config.allowanceFor(name);
    std::vector<Series> series;
    for (const int rate : rates) {
        const Recording* run = find(runs, rate, repeat);
        if (!run || !run->error.empty() || !run->values.contains(name)) return false;
        Series s = run->values.at(name);
        while (!s.empty() && s.back().t > until + kSameMoment) s.pop_back();
        if (s.empty()) return false;
        series.push_back(allow.period > 0 ? unwrap(std::move(s), allow.period) : std::move(s));
    }
    const Recording& reference = *find(runs, config.reference, repeat);
    const std::size_t ref = indexOf(rates, config.reference);
    if (spanOf(series[ref]).size() == 0) return false;
    for (std::size_t i = 0; i < series.size(); ++i)
        if (i != ref && firstDeparture(series[i], rates[i], series[ref], config.reference, allow,
                                       magnitudeOf(name, reference), reference.timeScales))
            return false;
    return true;
}

// There are three ways to deal, and two deals of each. Both deals of one way have to agree. This is
// the first one of them.
std::optional<int> explainedByOrder(const std::string& name, const Config& config, const std::vector<Recording>& runs, double until) {
    for (int first = 0; first < kDealWays; first += 2)
        if (agreesWhenDealt(name, config, runs, until, kDealt + first, config.rates) &&
            (!find(runs, config.reference, kDealt + first + 1) || agreesWhenDealt(name, config, runs, until, kDealt + first + 1, config.rates)))
            return first;
    return std::nullopt;
}

// Two deals may agree by luck, when the frame rate only matters with some numbers. So there are more of
// them, at the reference rate and at `rate`.
bool differsInMoreDeals(const std::string& name, const Config& config, const std::vector<Recording>& runs, double until, int deal, int rate) {
    return std::any_of(runs.begin(), runs.end(), [&](const Recording& r) {
        if (r.rate != rate || r.repeat < kMoreDeals || (r.repeat - kMoreDeals) % kDealWays != deal || !r.error.empty()) return false;
        const Recording* reference = find(runs, config.reference, r.repeat);
        if (!reference || !reference->error.empty()) return false;
        const auto moves = [&](const Recording& x) { return x.values.contains(name) && spanOf(x.values.at(name)).size() > 0; };
        if (!moves(r) && !moves(*reference)) return false;
        return !agreesWhenDealt(name, config, runs, until, r.repeat, {rate, config.reference});
    });
}

// The scene changes that two runs have in common, one by one.
bool sameUntil(const std::vector<double>& a, const std::vector<double>& b, double slack) {
    return std::equal(a.begin(), a.begin() + static_cast<std::ptrdiff_t>(std::min(a.size(), b.size())), b.begin(),
                      [&](double x, double y) { return std::abs(x - y) <= slack; });
}

// What happens just before a scene ends may come a frame later in the reference run, and
// there the scene is gone by then.
void dropLastMoments(Series& s, const std::vector<double>& sceneEnds, double slack) {
    Series kept;
    std::copy_if(s.begin(), s.end(), std::back_inserter(kept), [&](const Sample& x) {
        return std::none_of(sceneEnds.begin(), sceneEnds.end(), [&](double end) {
            return x.t > end - slack - kSameMoment && x.t < end - kSameMoment;
        });
    });
    if (!kept.empty()) s = std::move(kept);
}

// Did the time scale change at another moment? Only for changes that both runs have, if they
// are the same ones.
bool scaleMoved(const Recording& a, const Recording& b) {
    if (!sameScales(a, b)) return false;
    if (a.timeScales.size() != b.timeScales.size()) return true;
    return !std::equal(a.timeScales.begin(), a.timeScales.end(), b.timeScales.begin(),
                       [](const TimeScale& x, const TimeScale& y) { return std::abs(x.at - y.at) <= kSameMoment; });
}

// How many physics steps fit in before a game stops itself in its first frame says
// nothing about the game.
bool settledAtOnce(const std::vector<Series>& byRate, const Config& config) {
    const double start = 2.0 / config.rates.front() + kSameMoment;
    return std::all_of(byRate.begin(), byRate.end(), [&](const Series& s) {
        const auto from = std::find_if(s.begin(), s.end(), [&](const Sample& x) { return x.t > start; });
        return s.front().t <= start && from != s.end() && std::all_of(from, s.end(), [&](const Sample& x) { return x.v == from->v; });
    });
}

enum class WhenHeld { Unknown, Same, Mixed, Different };

// Is it still different when every place in the scripts gives the same number every time? Then it is
// not about random numbers. That has to be so in two such games, and at one of `rates`, the ones that
// are different anyway. No run moves changes of the scene and of the time scale here, so they have
// to come at the same moments.
// Then `f` is what those runs show.
WhenHeld judgeHeld(Finding& f, const Config& config, const std::vector<Recording>& runs, std::vector<int> rates) {
    const Allowance& allow = config.allowanceFor(f.name);
    const std::size_t ref = indexOf(config.rates, config.reference);
    Finding found;
    found.name = f.name;
    found.lastSeen = f.lastSeen;
    std::vector<Series> first;
    bool any = false;
    for (const int repeat : {kHeld, kHeld + 1}) {
        const Recording* reference = find(runs, config.reference, repeat);
        std::vector<Series> series;
        for (const int rate : config.rates) {
            const Recording* run = find(runs, rate, repeat);
            std::string why;
            if (!run || !run->error.empty() || !ranAtRate(*run, why) || !run->loose.empty() || !run->values.contains(f.name)) return WhenHeld::Unknown;
            const auto &here = run->sceneChanges, &there = reference->sceneChanges;
            if (here.size() != there.size() || !sameUntil(here, there, kSameMoment)) return WhenHeld::Unknown;
            if (!sameScales(*run, *reference) || scaleMoved(*run, *reference)) return WhenHeld::Unknown;
            const Series& s = run->values.at(f.name);
            series.push_back(allow.period > 0 ? unwrap(s, allow.period) : s);
        }
        for (const int rate : config.rates) {
            const auto d = firstDeparture(series[indexOf(config.rates, rate)], rate, series[ref], config.reference, allow,
                                          magnitudeOf(f.name, *reference), reference->timeScales);
            if (!d) std::erase(rates, rate);
            any = any || d;
            if (d && repeat == kHeld && (found.rate == 0 || d->t < found.at.t)) {
                found.rate = rate;
                found.at = *d;
            }
        }
        if (repeat == kHeld) first = std::move(series);
    }
    if (!any) return WhenHeld::Same;
    if (rates.empty() || settledAtOnce(first, config)) return WhenHeld::Mixed;
    found.verdict = Finding::Different;
    found.held = true;
    for (const Series& s : first) {
        found.atFirst.push_back(valueAt(s, found.at.t));
        found.atEnd.push_back(s.back().v);
    }
    measureGrowth(found, config, first, ref);
    f = std::move(found);
    return WhenHeld::Different;
}

// Where a value ended at the slowest and at the fastest rate, in the runs with a seed of their own. The
// deals don't count, because in some of them every frame in a stretch of time gets the same numbers.
Spread spreadOf(const std::string& name, const Config& config, const std::vector<Recording>& runs) {
    Spread out;
    int count[2] = {0, 0};
    for (const int side : {0, 1})
        for (const Recording& r : runs) {
            if (r.rate != (side ? config.rates.back() : config.rates.front()) || !r.error.empty()) continue;
            if (r.repeat != 0 && (r.repeat < kMoreSeeds || r.repeat >= kMoreSeeds + kSpreadRuns - 1)) continue;
            const auto it = r.values.find(name);
            if (it == r.values.end() || it->second.empty()) continue;
            const double v = it->second.back().v;
            out.low[side] = count[side] ? std::min(out.low[side], v) : v;
            out.high[side] = count[side] ? std::max(out.high[side], v) : v;
            ++count[side];
        }
    out.runs = std::min(count[0], count[1]);
    return out;
}

// When the same chance is taken in every drawn frame, no two runs are alike, but the fastest rate always
// gets more. If the rate didn't matter, eight runs would stand apart from eight others once in 6435 times.
bool standsApart(const Spread& s, const Allowance& allow, double range) {
    const double gap = std::max(s.low[0] - s.high[1], s.low[1] - s.high[0]);
    return allow.period <= 0 && s.runs >= kSpreadRuns && gap > std::max({allow.amount, allow.percent / 100 * range, 1e-6 * std::abs(s.high[0]), 1e-6 * std::abs(s.high[1]), 1e-9});
}

// How many pairs of a slow and a fast run there are in which the fast one was not clearly earlier, with the first
// `count` runs at each rate. Nothing when there are fewer of them.
std::optional<int> notEarlier(const std::string& name, const Config& config, const std::vector<Recording>& runs, int count, Onset* out = nullptr) {
    constexpr double kNever = std::numeric_limits<double>::infinity();
    const double slack = config.allowanceFor(name).frames / config.rates.front();
    std::vector<double> moments[2];
    for (const int side : {0, 1}) {
        for (int k = 0; k < count; ++k) {
            const Recording* r = find(runs, side ? config.rates.back() : config.rates.front(), k == 0 ? 0 : kMoreSeeds + k - 1);
            // In slow motion the allowed frames take longer.
            if (!r || !r->error.empty() || !r->timeScales.empty()) return std::nullopt;
            const auto it = r->values.find(name);
            if (it == r->values.end() || it->second.empty()) return std::nullopt;
            const Series& s = it->second;
            const double v = s.front().v;
            const auto at = std::find_if(s.begin(), s.end(), [&](const Sample& x) { return std::abs(x.v - v) > std::max(1e-9, 1e-6 * std::abs(v)); });
            moments[side].push_back(at == s.end() ? kNever : at->t);
        }
        std::sort(moments[side].begin(), moments[side].end());
        if (out && moments[side][count / 2] < kNever) out->middle[side] = moments[side][count / 2];
    }
    if (out) out->runs = count;
    int pairs = 0;
    for (const double slow : moments[0])
        for (const double fast : moments[1]) pairs += !(fast < slow - slack);
    return pairs;
}

// If the rate didn't matter, there would be so few of these pairs at most once in 2000 times (Mann and Whitney's test).
std::optional<Onset> comesEarlier(const std::string& name, const Config& config, const std::vector<Recording>& runs) {
    for (const auto& [count, most] : {std::pair{kSpreadRuns, 2}, std::pair{2 * kSpreadRuns, 43}}) {
        Onset out;
        if (const auto pairs = notEarlier(name, config, runs, count, &out); pairs && *pairs <= most) return out;
    }
    return std::nullopt;
}

// Can other random numbers change the value at all?
bool changedBySeeds(const std::string& name, const Config& config, const std::vector<Recording>& runs, const Series& ref, double magnitude) {
    const Allowance& allow = config.allowanceFor(name);
    return std::any_of(runs.begin(), runs.end(), [&](const Recording& r) {
        if (r.repeat < kOtherSeeds || (r.repeat >= kHeld && r.repeat < kMoreSeeds) || r.rate != config.reference || !r.error.empty()) return false;
        const auto it = r.values.find(name);
        if (it == r.values.end()) return false;
        const Series s = allow.period > 0 ? unwrap(it->second, allow.period) : it->second;
        return firstDeparture(s, r.rate, ref, config.reference, allow, magnitude, find(runs, config.reference, 0)->timeScales).has_value();
    });
}

// Did the game ask for the time scales that it was given? Each frame rate finds out at the
// end of its own frame, so the moments may be one frame of each apart, and no more. Slow
// motion that lasts for a number of drawn frames is further off.
bool askedForScales(const Recording& moved, const Recording& slow, double until) {
    const double frames = 1.0 / moved.rate + 1.0 / slow.rate;
    const auto &a = moved.timeScales, &b = slow.timeScales;
    const std::size_t both = std::min(a.size(), b.size());
    for (std::size_t i = 0; i < both; ++i)
        if (std::abs(a[i].t - b[i].t) > frames + kSameMoment) return false;
    // One of them may be over before it asks for the last one.
    return sameScales(moved, slow) && (a.size() == b.size() || (a.size() > both ? a : b)[both].t > until - frames);
}

// Slow motion that ends sooner or later in the second run at the same rate, although it began
// at the same moment.
std::optional<ClockedScale> clockedScale(const Recording& a, const Recording& b) {
    const auto &x = a.timeScales, &y = b.timeScales;
    const double frame = 1.0 / a.rate, over = std::min(a.lastTime(), b.lastTime());
    const auto same = [&](std::size_t i) {
        return i < x.size() && i < y.size() && std::abs(x[i].t - y[i].t) < frame / 2 && std::abs(x[i].scale - y[i].scale) < 1e-9;
    };
    std::size_t i = 0;
    while (same(i)) ++i;
    if (i == 0 || x[i - 1].scale >= 1) return std::nullopt;
    const auto end = [&](const std::vector<TimeScale>& s) { return i < s.size() ? s[i].t : 0.0; };
    const double first = end(x), second = end(y);
    if (first == 0 && second == 0) return std::nullopt;
    if (std::abs((first > 0 ? first : over) - (second > 0 ? second : over)) < 1.5 * frame) return std::nullopt;
    return ClockedScale{a.rate, x[i - 1].t, {first, second}};
}

// Does a time scale last for the same number of drawn frames in both runs? Then the game
// counts frames, even if it is only one.
bool countsFrames(const Recording& a, const Recording& b) {
    const auto frames = [](const Recording& r, std::size_t i) { return std::lround((r.timeScales[i].t - r.timeScales[i - 1].t) * r.rate); };
    for (std::size_t i = 1; i < std::min(a.timeScales.size(), b.timeScales.size()); ++i)
        if (frames(a, i) == frames(b, i)) return true;
    return false;
}

// A game that calls reload_current_scene() gets the new scene when the drawn frame is over.
// At 30 FPS that can be a physics step later than at 60, and a player who holds a key ends up
// one step behind. That is the case when nothing is left of the difference as soon as the
// scenes of the faster run change at the moments of the slower one. A change that comes later
// than the allowed frames is not only waiting for a frame.
//
// Engine.time_scale is the same: Godot reads it when a drawn frame begins, and at 30 FPS one
// more physics step may run at the old speed.
bool explainedByMoves(const std::string& name, const Config& config, const std::vector<Recording>& runs,
                       int rate, const std::vector<Series> (&series)[2], std::size_t i, std::size_t ref,
                       double until, double magnitude) {
    const Allowance& allow = config.allowanceFor(name);
    const double slack = allow.frames / std::min(rate, config.reference) + kSameMoment;
    const int fast = std::max(rate, config.reference), slow = std::min(rate, config.reference);
    const auto moved = std::find_if(runs.begin(), runs.end(), [&](const Recording& r) {
        return r.repeat == kMovedChanges && r.rate == fast && r.like == slow && r.error.empty();
    });
    if (moved == runs.end()) return false;
    const Recording &slower = *find(runs, slow, 0), &faster = *find(runs, fast, 0);
    const auto& there = slower.sceneChanges;
    if (!sameUntil(there, faster.sceneChanges, slack)) return false;
    if (moved->sceneChanges.size() != there.size() || !sameUntil(there, moved->sceneChanges, slack)) return false;
    if (sameScales(slower, faster) && (countsFrames(slower, faster) || !askedForScales(*moved, slower, until)))
        return false;
    const auto it = moved->values.find(name);
    if (it == moved->values.end()) return false;
    Series again = it->second;
    while (!again.empty() && again.back().t > until + kSameMoment) again.pop_back();
    if (again.empty()) return false;
    if (allow.period > 0) again = unwrap(std::move(again), allow.period);
    if (rate == fast) dropLastMoments(again, there, slack);
    for (int k = 0; k < 2; ++k)
        if (rate == fast ? firstDeparture(again, rate, series[k][ref], config.reference, allow, magnitude, find(runs, config.reference, 0)->timeScales)
                         : firstDeparture(series[k][i], rate, again, config.reference, allow, magnitude, slower.timeScales))
            return false;
    return true;
}

Finding check(const std::string& name, const Config& config, const std::vector<Recording>& runs,
              double until) {
    Finding f;
    f.name = name;
    const Allowance& allow = config.allowanceFor(name);

    const double magnitude = magnitudeOf(name, *find(runs, config.reference, 0));
    const auto& scales = find(runs, config.reference, 0)->timeScales;

    for (const int rate : config.rates)
        for (const int k : {0, 1})
            if (const auto& broken = find(runs, rate, k)->notFinite; broken.contains(name)) {
                f.reason = "not a finite number at " + std::to_string(rate) + " FPS from " + word(broken.at(name)) + " s on";
                return f;
            }

    for (const int rate : config.rates)
        if (find(runs, rate, 0)->values.contains(name) != find(runs, rate, 1)->values.contains(name)) {
            f.reason = "only one of two runs at " + std::to_string(rate) + " FPS reported it";
            f.runsDisagree = true;
            return f;
        }

    // series[repeat][rate]
    std::vector<Series> series[2];
    for (const int rate : config.rates)
        for (int k = 0; k < 2; ++k) {
            const auto& values = find(runs, rate, k)->values;
            const auto it = values.find(name);
            if (it == values.end()) {
                f.reason = "never reported at " + std::to_string(rate) + " FPS";
                return f;
            }
            Series s = it->second;
            while (!s.empty() && s.back().t > until + kSameMoment) s.pop_back();
            if (s.empty()) {
                f.reason = "first reported after another run had already ended";
                return f;
            }
            series[k].push_back(allow.period > 0 ? unwrap(std::move(s), allow.period) : std::move(s));
        }

    // A node that is freed or moved away takes the rest of the comparison with it.
    double last = 0;
    for (const auto& s : series[0]) last = std::max(last, s.back().t);
    if (last < until - 3.0 / config.rates.front()) f.lastSeen = last;

    // Two runs at one rate must agree before two rates can be compared.
    for (std::size_t i = 0; i < config.rates.size(); ++i) {
        const int rate = config.rates[i];
        if (const auto d = firstDeparture(series[1][i], rate, series[0][i], rate, allow, magnitude, find(runs, rate, 0)->timeScales)) {
            f.reason = "two runs at " + std::to_string(rate) + " FPS already disagree at t=" +
                       word(d->t) + (d->ended ? "" : " (" + word(d->nearest) + " and " + word(d->value) + ")");
            f.runsDisagree = true;
            return f;
        }
    }

    const bool moved = std::any_of(series[0].begin(), series[0].end(), [](const Series& s) { return spanOf(s).size() > 0; });
    const std::size_t ref = indexOf(config.rates, config.reference);
    for (std::size_t i = 0; i < config.rates.size(); ++i) {
        if (i == ref) continue;
        const int rate = config.rates[i];
        for (auto& s : series)
            dropLastMoments(s[i], find(runs, config.reference, 0)->sceneChanges, allow.frames / std::min(rate, config.reference));
        const auto a = firstDeparture(series[0][i], rate, series[0][ref], config.reference, allow, magnitude, scales);
        const auto b = firstDeparture(series[1][i], rate, series[1][ref], config.reference, allow, magnitude, scales);
        if (a.has_value() != b.has_value()) {
            f.reason = "only one of two runs at " + std::to_string(rate) + " FPS is different";
            f.runsDisagree = true;
            return f;
        }
        if (a && explainedByMoves(name, config, runs, rate, series, i, ref, until, magnitude)) {
            f.moved.push_back(rate);
            continue;
        }
        if (a) f.differing.push_back(rate);
        if (a && (f.rate == 0 || a->t < f.at.t)) {
            f.rate = rate;
            f.at = *a;
        }
    }

    if (f.rate == 0) {
        f.verdict = moved ? Finding::Same : Finding::Still;
        return f;
    }
    f.moved.clear();
    if (const auto deal = explainedByOrder(name, config, runs, until)) {
        // Two deals may agree by luck, when both miss what the rate changes.
        Finding held = f;
        const WhenHeld whenHeld = judgeHeld(held, config, runs, f.differing);
        if (whenHeld == WhenHeld::Different) return held;
        // The fastest one, because it is the furthest from what the slow ones do.
        const int doubtful = f.differing.back();
        if (whenHeld == WhenHeld::Mixed || differsInMoreDeals(name, config, runs, until, *deal, doubtful)) {
            f.onset = comesEarlier(name, config, runs);
            Finding unknown;
            unknown.name = name;
            unknown.random = unknown.open = true;
            unknown.reason = "it depends on random numbers, and with some of them on the frame rate too";
            if (!f.onset) return unknown;
        }
        if (!f.onset) {
            Finding same;
            same.name = name;
            same.verdict = Finding::Same;
            same.random = same.dealt = true;
            same.deal = *deal;
            same.doubtful = doubtful;
            same.lastSeen = f.lastSeen;
            return same;
        }
    }
    const bool asMuch = explainedBySeeds(f, config, runs, series[0], series[0][ref], magnitude);
    if (!f.onset && (asMuch || changedBySeeds(name, config, runs, series[0][ref], magnitude))) {
        Finding held = f;
        const WhenHeld whenHeld = judgeHeld(held, config, runs, f.differing);
        if (asMuch && whenHeld == WhenHeld::Different) return held;
        const Spread spread = spreadOf(name, config, runs);
        if (whenHeld != WhenHeld::Different && standsApart(spread, allow, spanOf(series[0][ref]).size())) f.spread = spread;
        else if (whenHeld != WhenHeld::Different && (f.onset = comesEarlier(name, config, runs))) f.open = false;
        else if (asMuch || (whenHeld == WhenHeld::Same && spread.runs >= kSpreadRuns)) {
            Finding unknown;
            unknown.name = name;
            unknown.random = unknown.open = true;
            unknown.reason = asMuch ? "it depends on random numbers; another seed changes it as much as another frame rate"
                                    : "it depends on random numbers, and nothing shows that the frame rate matters too";
            return unknown;
        }
        f.open = !f.spread && !f.onset && whenHeld != WhenHeld::Different;
    }
    f.onlyAtStart = settledAtOnce(series[0], config);
    f.verdict = Finding::Different;
    for (const auto& s : series[0]) {
        f.atFirst.push_back(valueAt(s, f.at.t));
        f.atEnd.push_back(s.back().v);
    }
    // How two runs with different numbers move apart says nothing.
    if (!f.spread && !f.onset) measureGrowth(f, config, series[0], ref);
    return f;
}

}  // namespace

std::optional<Departure> firstDeparture(const Series& run, int runRate, const Series& ref,
                                        int refRate, const Allowance& allow, double magnitude,
                                        const std::vector<TimeScale>& scales, bool farthest) {
    const double frame = 1.0 / std::min(runRate, refRate);
    const double slack = allow.frames * frame;
    // Floating point noise is never a finding.
    const Span range = spanOf(ref);
    const double noise =
        1e-6 * std::max({1.0, magnitude, std::abs(range.low), std::abs(range.high)});
    const double allowed = std::max({allow.amount, allow.percent / 100 * range.size(), noise});

    // The reference may still get there within the slack, but after its last sample nobody
    // sees that. A value that is only there for a moment is compared to the end.
    const double length = ref.back().t - ref.front().t;
    const double until = ref.back().t - (length > 4 * slack ? slack : 0);

    const Stretches around(ref, std::min(slack, frame));
    std::optional<Departure> far;
    for (const Sample& s : run) {
        if (s.t < ref.front().t - kSameMoment || s.t > until + kSameMoment) continue;
        const double from = momentAround(s.t, slack, false, scales), to = momentAround(s.t, slack, true, scales);
        const Span r = around.between(from, to);
        double v = s.v;
        if (allow.period > 0) {
            const double middle = (r.low + r.high) / 2;
            v = middle + std::remainder(v - middle, allow.period);
        }
        const double nearest = std::clamp(v, r.low, r.high);
        if (std::abs(v - nearest) <= allowed) continue;
        if (!farthest) return Departure{s.t, s.v, nearest, allowed, false};
        if (!far || std::abs(v - nearest) > std::abs(far->value - far->nearest)) far = Departure{s.t, v, nearest, allowed, false};
    }

    // One frame more than the slack: the last frame of a run may or may not be printed.
    const double edge = slack + frame + kSameMoment;
    // Something that is there for no longer than the allowed frames and then gone for a while may
    // not be seen at all at a slow rate, for example a coin where the player stands.
    const auto first = [&](const Series& s) {
        for (std::size_t i = 0; i + 1 < s.size() && s[i].t - s.front().t < slack + kSameMoment; ++i)
            if (s[i + 1].t - s[i].t > edge) return s[i + 1].t;
        return s.front().t;
    };
    const auto last = [&](const Series& s) {
        for (std::size_t i = s.size() - 1; i > 0 && s.back().t - s[i].t < slack + kSameMoment; --i)
            if (s[i].t - s[i - 1].t > edge) return s[i - 1].t;
        return s.back().t;
    };
    const auto apart = [&](double a, double b, double without, double other) {
        return std::min({std::abs(a - b), std::abs(without - b), std::abs(a - other), std::abs(without - other)}) > edge;
    };
    if (apart(run.back().t, ref.back().t, last(run), last(ref))) {
        const double t = std::min(run.back().t, ref.back().t);
        return Departure{t, valueAt(run, t), valueAt(ref, t), allowed, true};
    }
    if (apart(run.front().t, ref.front().t, first(run), first(ref))) {
        const double t = std::max(run.front().t, ref.front().t);
        return Departure{t, valueAt(run, t), valueAt(ref, t), allowed, true};
    }
    return far;
}

int runsMissing(const std::string& name, const Config& config, const std::vector<Recording>& runs) {
    if (const int left = kSpreadRuns - spreadOf(name, config, runs).runs; left > 0) return left;
    // As few as this come up once in ten times. Then it is worth looking twice.
    const auto pairs = notEarlier(name, config, runs, kSpreadRuns);
    return pairs && *pairs <= 19 && !notEarlier(name, config, runs, 2 * kSpreadRuns) ? kSpreadRuns : 0;
}

int Report::count(Finding::Verdict v) const {
    return static_cast<int>(std::count_if(findings.begin(), findings.end(),
                                          [v](const Finding& f) { return f.verdict == v; }));
}

bool Report::runsDisagree() const {
    return std::any_of(findings.begin(), findings.end(), [](const Finding& f) { return f.runsDisagree; });
}

int Report::exitCode() const {
    if (count(Finding::Different) > 0) return 1;
    if (!problems.empty() || count(Finding::NotChecked) > 0 || count(Finding::Same) == 0) return 2;
    return 0;
}

std::vector<int> movedChanges(const Config& config, const std::vector<Recording>& runs) {
    std::vector<int> rates;
    const Recording* ref = find(runs, config.reference, 0);
    for (const int rate : config.rates) {
        const Recording* run = find(runs, rate, 0);
        if (ref && run && (!sameUntil(run->sceneChanges, ref->sceneChanges, kSameMoment) || scaleMoved(*run, *ref))) rates.push_back(rate);
    }
    return rates;
}

void sortFindings(const Config& config, Report& report) {
    std::stable_sort(report.findings.begin(), report.findings.end(),
                     [](const Finding& a, const Finding& b) {
                         auto key = [](const Finding& f) {
                             const int order = f.verdict == Finding::Different    ? 0
                                               : f.verdict == Finding::NotChecked ? 1
                                               : f.verdict == Finding::Same       ? 2
                                                                                  : 3;
                             return std::pair{order, order == 0 ? f.at.t : 0.0};
                         };
                         return key(a) < key(b);
                     });

    // A hit or a collision can follow from another value that was wrong before it. The
    // findings are in the order of time, so the first one is the best place to look.
    for (auto& f : report.findings)
        if (const Finding& first = report.findings.front();
            (f.growth == Growth::Once || f.growth == Growth::Late) && first.name != f.name && first.at.t < f.from - 2.0 / config.rates.front())
            f.earlier = first.name;
}

Report compareRuns(const Config& config, const std::vector<Recording>& runs) {
    Report report;
    report.rates = config.rates;
    report.reference = config.reference;

    for (const int rate : config.rates)
        for (int k = 0; k < 2; ++k) {
            const Recording* run = find(runs, rate, k);
            std::string why = run ? run->error : "missing";
            if (why.empty()) ranAtRate(*run, why);
            if (why.empty()) continue;
            report.problems.push_back(std::to_string(rate) + " FPS: " + why);
            break;
        }
    if (!report.problems.empty()) return report;
    report.seconds = find(runs, config.reference, 0)->lastTime();

    std::set<std::string> names;
    double until = report.seconds;
    for (const auto& run : runs) {
        if (run.repeat > 1) continue;
        for (const auto& [name, s] : run.values) names.insert(name);
        for (const auto& [name, t] : run.notFinite) names.insert(name);
        until = std::min(until, run.lastTime());
    }
    for (const auto& name : names) report.findings.push_back(check(name, config, runs, until));
    // When x can't be trusted, a difference in y says nothing either.
    std::map<std::string, std::vector<std::size_t>> vectors;
    for (std::size_t i = 0; i < report.findings.size(); ++i)
        if (const std::string vector = vectorOf(report.findings[i].name); !vector.empty()) vectors[vector].push_back(i);
    for (auto& f : report.findings) {
        const std::string vector = vectorOf(f.name);
        if (f.verdict != Finding::Different || f.held || vector.empty()) continue;
        for (const std::size_t i : vectors.at(vector))
            if (const Finding& other = report.findings[i]; other.verdict == Finding::NotChecked || other.random) {
                if (f.spread || f.onset || judgeHeld(f, config, runs, f.differing) == WhenHeld::Different) break;
                Finding unknown;
                unknown.name = f.name;
                unknown.open = other.random;
                unknown.reason = "different, but " + other.name + (other.random ? " depends on random numbers" : " could not be checked");
                f = std::move(unknown);
                break;
            }
    }
    for (auto& f : report.findings)
        if (f.onlyAtStart && f.verdict == Finding::Different) {
            Finding unknown;
            unknown.name = f.name;
            unknown.reason = "it stands still after the first two frames, so only the start of the game is different";
            f = std::move(unknown);
        }
    if (auto f = checkLength(config, runs)) report.findings.push_back(std::move(*f));

    // A setting for a value nobody reports is most likely a typo.
    for (const auto& [name, a] : config.allow) {
        if (name == "*") continue;
        const auto part = names.lower_bound(name + ".");
        if (!names.contains(name) && (part == names.end() || !part->starts_with(name + "."))) {
            Finding f;
            f.name = name;
            f.reason = "listed under [allow] but never reported";
            report.findings.push_back(f);
        }
    }
    for (const int rate : config.rates) {
        if (std::none_of(report.findings.begin(), report.findings.end(), [&](const Finding& f) {
                return std::find(f.moved.begin(), f.moved.end(), rate) != f.moved.end();
            }))
            continue;
        const Recording &run = *find(runs, rate, 0), &ref = *find(runs, config.reference, 0);
        const auto &there = run.sceneChanges, &here = ref.sceneChanges;
        for (std::size_t i = 0; i < std::min(here.size(), there.size()); ++i)
            if (std::abs(there[i] - here[i]) > kSameMoment) {
                report.sceneChanges.push_back({rate, there[i], here[i]});
                break;
            }
        if (!scaleMoved(run, ref)) continue;
        for (std::size_t i = 0; i < std::min(run.timeScales.size(), ref.timeScales.size()); ++i)
            if (std::abs(run.timeScales[i].at - ref.timeScales[i].at) > kSameMoment) {
                report.timeScales.push_back({rate, run.timeScales[i].at, ref.timeScales[i].at});
                break;
            }
    }
    std::set<std::string> changed;
    for (const int rate : config.rates) {
        const auto& other = find(runs, rate, 1)->seeds;
        for (const auto& [generator, seed] : find(runs, rate, 0)->seeds)
            if (const auto it = other.find(generator); it != other.end() && it->second != seed) changed.insert(generator);
    }
    report.newSeeds.assign(changed.begin(), changed.end());
    for (const int rate : config.rates)
        if (!report.clockedScale && report.runsDisagree())
            report.clockedScale = clockedScale(*find(runs, rate, 0), *find(runs, rate, 1));
    // More random numbers at a higher rate: some are drawn in every drawn frame.
    if (std::any_of(report.findings.begin(), report.findings.end(), [](const Finding& f) { return f.random || f.held; })) {
        for (const int rate : config.rates) report.drawn.push_back(find(runs, rate, 0)->drawn);
        const auto& d = report.drawn;
        const bool rises = std::adjacent_find(d.begin(), d.end(), [](long long a, long long b) { return a >= b; }) == d.end();
        const bool more = rises && d.front() >= 0 && 10 * (d.back() - d.front()) >= d.front() + 80;
        for (const Recording& r : runs)
            if (r.repeat >= kDealt && report.reads.empty()) report.reads.assign(r.reads.begin(), r.reads.end());
        // Then it is not the game that draws them.
        if (!more || !report.reads.empty()) report.drawn.clear();
    }
    if (names.empty()) report.problems.push_back("the game reported no values");

    sortFindings(config, report);
    return report;
}

}  // namespace rsfr
