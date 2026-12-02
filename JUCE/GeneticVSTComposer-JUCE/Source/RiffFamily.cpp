#include "RiffFamily.h"
#include <algorithm>
#include <cmath>
#include <vector>

namespace composer {
const char* riffKeyName(int key) {
    static constexpr const char* names[]{"Theme",    "Ending", "Sparse",  "Regroup", "Drive", "Call",
                                         "Ostinato", "Answer", "Falling", "Intro",   "Lift",  "Close"};
    return key >= 0 && key < slotCount ? names[key] : "";
}

RiffGesture findRiffGesture(const Clip& c, const Settings& s, double cellLength) {
    RiffGesture best;
    const double beat = 4.0 / c.denominator;
    for (int i = 0; i + 2 < c.count; ++i) {
        const auto& a = c.notes[i];
        const auto& b = c.notes[i + 1];
        const auto& landing = c.notes[i + 2];
        if (landing.start >= cellLength - 1.e-8)
            break;
        const double first = b.start - a.start, second = landing.start - b.start;
        if (first <= 0 || second <= 0 || first + second > 4 * beat)
            continue;
        // Spacing, a short attack leading into a longer note, or silence within the figure
        // can each identify it, including when all three notes have the same pitch.
        const double spacing = std::abs(first - second) / std::max(first, second);
        const double held = std::clamp((landing.duration - b.duration) / beat, 0., 1.);
        const double breath = std::max(std::clamp((first - a.duration) / first, 0., 1.),
                                       std::clamp((second - b.duration) / second, 0., 1.));
        const double accent = metricWeight(landing.start, s) >= 2 ? 1. : (i == 0 ? .5 : 0.);
        const double firstStep = b.pitch - a.pitch + (b.cents - a.cents) / 100.;
        const double secondStep = landing.pitch - b.pitch + (landing.cents - b.cents) / 100.;
        const double turn = firstStep * secondStep <= 0
                                ? std::min(1., std::max(std::abs(firstStep), std::abs(secondStep)) / 5.)
                                : 0.;
        const double strength = .26 * spacing + .22 * held + .22 * breath + .18 * accent + .12 * turn;
        if (best.first < 0 || strength > best.strength)
            best = {i, strength};
    }
    return best;
}
namespace {
constexpr double onsetTolerance = .00001;
// Include returns of the gesture at the same place in subsequent cells, also over a new chord.
std::vector<int> gestureStarts(const Clip& theme, RiffGesture gesture, double cell) {
    std::vector<int> starts;
    if (gesture.first < 0 || cell <= 0)
        return starts;
    const auto* model = &theme.notes[gesture.first];
    for (int i = gesture.first; i + 2 < theme.count; ++i) {
        const auto* n = &theme.notes[i];
        const double offset = n[0].start - model[0].start;
        if (std::abs(std::remainder(offset, cell)) < onsetTolerance &&
            std::abs(n[1].start - model[1].start - offset) < onsetTolerance &&
            std::abs(n[2].start - model[2].start - offset) < onsetTolerance)
            starts.push_back(i);
    }
    return starts;
}

double gestureIdentity(const Clip& c, const Note* model) {
    const auto end = c.notes.begin() + c.count;
    auto it = std::lower_bound(c.notes.begin(), end, model[0].start - onsetTolerance,
                               [](const Note& n, double t) { return n.start < t; });
    double match = 0;
    for (int i = 0; i < 2; ++i) {
        if (it == end || std::abs(it->start - model[i].start) > onsetTolerance)
            break;
        const auto& n = *it++;
        if (it == end || std::abs(it->start - model[i + 1].start) > onsetTolerance)
            break;
        const double span = it->start - n.start;
        if (span <= 0)
            break;
        const int step = 100 * (it->pitch - n.pitch) + it->cents - n.cents;
        const int original =
            100 * (model[i + 1].pitch - model[i].pitch) + model[i + 1].cents - model[i].cents;
        const double interval = std::max(0., 1. - std::abs(step - original) / 500.);
        const double gate = std::max(
            0., 1. - std::abs(std::min(span, n.duration) - std::min(span, model[i].duration)) / span);
        match += .5 * (.6 * interval + .4 * gate);
    }
    return match;
}
void useMeter(Settings& s, const Clip& c) {
    s.numerator = c.numerator;
    s.denominator = c.denominator;
    s.groupCount = c.groupCount;
    s.groupUnit = c.groupUnit;
    s.groups = c.groups;
}
double lastGroupStart(const Clip& c) {
    const double bar = c.numerator * 4.0 / c.denominator;
    double tail = c.groupCount
                      ? c.groups[c.groupCount - 1] * 4.0 / c.groupUnit
                      : (c.numerator == 5 ? 2.0 : std::max(1, c.numerator / 2)) * 4.0 / c.denominator;
    return std::max(0.0, c.length - std::min(bar, tail));
}
void anchor(Clip& c) {
    if (!c.count || c.notes[0].locked)
        return;
    auto& n = c.notes[0];
    n.duration += n.start;
    n.start = 0;
    n.velocity = std::max(104, n.velocity);
}
void regroup(Clip& c) {
    if (c.numerator < 3)
        return;
    const int previous =
        c.groupCount > 1 && c.groupUnit == c.denominator ? c.groups[0] : (c.numerator + 1) / 2;
    int first = c.numerator - previous;
    if (first == previous)
        first = std::max(1, first - 1);
    const int second = c.numerator - first;
    c.groups = {};
    c.groups[0] = first;
    c.groups[1] = second;
    c.groupCount = 2;
    c.groupUnit = c.denominator;
}
Clip rolePattern(const Clip& theme, const Clip& call, RiffKey key, Settings& s,
                 const std::vector<int>& starts) {
    Clip c = theme;
    std::array<bool, maxNotes> gesture{};
    for (const int i : starts)
        gesture[i] = gesture[i + 1] = gesture[i + 2] = true;
    const bool keepTime = s.lockRhythm || s.mode == 2;
    const bool locked = std::any_of(theme.notes.begin(), theme.notes.begin() + theme.count,
                                    [](const Note& n) { return n.locked; });
    if (key == RiffKey::Regroup && c.numerator >= 3) {
        const double bar = c.numerator * 4. / c.denominator;
        const double before =
            c.groupCount > 1 ? c.groups[0] * 4. / c.groupUnit : ((c.numerator + 1) / 2) * 4. / c.denominator;
        regroup(c);
        const double after = c.groups[0] * 4. / c.groupUnit;
        if (!keepTime && !locked && before > 0 && before < bar) {
            auto warp = [&](double time) {
                const double start = std::floor(time / bar) * bar, beat = time - start;
                const double offset = beat <= before
                                          ? beat * after / before
                                          : after + (beat - before) * (bar - after) / (bar - before);
                return std::min(c.length, start + offset);
            };
            for (int i = 0; i < c.count; ++i) {
                auto& n = c.notes[i];
                const double end = warp(n.start + n.duration);
                n.start = warp(n.start);
                n.duration = std::max(.001, end - n.start);
            }
        }
    }
    useMeter(s, c);
    if (key == RiffKey::Ending)
        return c;
    if (key == RiffKey::Answer && call.count > 1 && !keepTime) {
        // Quote the tail of the call, leaving space for the answer to take its own direction.
        const int first = std::max(0, call.count - 3);
        const double origin = call.notes[first].start;
        const double tail = std::min(c.length, call.notes[call.count - 1].start - origin +
                                                   call.notes[call.count - 1].duration);
        const bool protectedPrefix = std::any_of(c.notes.begin(), c.notes.begin() + c.count,
                                                 [&](const Note& n) { return n.locked && n.start < tail; });
        const auto suffixCount = std::count_if(theme.notes.begin(), theme.notes.begin() + theme.count,
                                               [&](const Note& n) { return n.start >= tail; });
        if (!protectedPrefix && tail < c.length && suffixCount + call.count - first <= maxNotes) {
            c.count = 0;
            for (int i = first; i < call.count; ++i) {
                auto n = call.notes[i];
                n.start -= origin;
                n.locked = false;
                n.pitch = snapPitch(theme.notes[0].pitch + n.pitch - call.notes[first].pitch, s.root, s.scale,
                                    s.low, s.high);
                n.cents = 0;
                c.notes[c.count++] = n;
            }
            for (int i = 0; i < theme.count && c.count < maxNotes; ++i)
                if (theme.notes[i].start >= tail)
                    c.notes[c.count++] = theme.notes[i];
        }
    }
    if (key == RiffKey::Motif && !keepTime && !locked) {
        // A short asymmetrical arpeggio repeats with precisely the same internal spacing.
        c.count = 0;
        const double unit = std::min(c.grid * 2., c.length / 4.);
        for (double start = 0; start < c.length && c.count < maxNotes; start += 4 * unit) {
            for (int j = 0; j < 3 && c.count < maxNotes; ++j) {
                const double beat = start + j * unit;
                if (beat >= c.length)
                    break;
                const int root = riffChordRoot(beat, s) % 12;
                const int desired = theme.notes[0].pitch + (root - theme.notes[0].pitch % 12) +
                                    (j == 1   ? 7
                                     : j == 2 ? 3
                                              : 0);
                c.notes[c.count++] = {beat, std::min(c.length - beat, unit * (j == 2 ? 1.8 : .85)),
                                      snapPitch(desired, s.root, s.scale, s.low, s.high), j ? 83 : 103,
                                      false};
            }
        }
    }
    if (key == RiffKey::Drive && !keepTime) {
        c.count = 0;
        for (int i = 0; i < theme.count; ++i) {
            auto n = theme.notes[i];
            c.notes[c.count++] = n;
            if (gesture[i] || n.locked)
                continue;
            if (i + 1 < theme.count && metricWeight(theme.notes[i + 1].start, s) >= 2 &&
                std::abs(theme.notes[i + 1].start - n.start - n.duration) < c.grid * .5) {
                c.notes[c.count - 1].duration -= std::min(c.grid, n.duration * .3);
            } else if (n.start >= lastGroupStart(theme) && n.duration >= 2 * c.grid &&
                       c.count + theme.count - i < maxNotes) {
                const double split = n.duration - c.grid;
                c.notes[c.count - 1].duration = split;
                n.start += split;
                n.duration = c.grid;
                c.notes[c.count++] = n;
            }
        }
    }
    int count = 0;
    std::array<bool, maxNotes> keepDuration{};
    const bool thin = key == RiffKey::Sparse || key == RiffKey::Intro;
    for (int i = 0; i < c.count; ++i) {
        auto n = c.notes[i];
        const int weight = metricWeight(n.start, s);
        if (i && !gesture[i] && !n.locked && !keepTime &&
            ((key == RiffKey::Sparse && weight < 3 && (weight < 2 || i % 2) &&
              (i % 2 || n.duration <= c.grid)) ||
             (key == RiffKey::Intro && i % 2 && weight < 3)))
            continue;
        if (!n.locked) {
            if (key == RiffKey::Regroup || key == RiffKey::Drive)
                n.velocity = weight >= 2 ? (weight == 3 ? 114 : 106) : 74;
            if (key == RiffKey::Motif && (keepTime || locked)) {
                n.pitch = theme.notes[i % std::min(3, theme.count)].pitch;
                n.cents = 0;
            }
            if (key == RiffKey::Falling || key == RiffKey::Lift) {
                const int move = int(std::round(7 * n.start / c.length)) * (key == RiffKey::Lift ? 1 : -1);
                n.pitch = snapPitch(n.pitch + move, s.root, s.scale, s.low, s.high);
                n.cents = 0;
            }
        }
        if (thin)
            keepDuration[count] = gesture[i];
        c.notes[count++] = n;
    }
    c.count = count;
    for (int i = 0; i < count; ++i) {
        auto& n = c.notes[i];
        if (n.locked)
            continue;
        const double room = (i + 1 < count ? c.notes[i + 1].start : c.length) - n.start;
        if (!keepTime && !keepDuration[i] && !(i + 1 < count && keepDuration[i + 1]) && room > 0 &&
            (key == RiffKey::Answer || key == RiffKey::Sparse || key == RiffKey::Intro))
            n.duration =
                key == RiffKey::Answer ? std::min(room, n.duration) : std::min(room, n.duration * 1.6);
    }
    if (!keepTime)
        anchor(c);
    return c;
}

double bassDuration(const Clip& riff, int index, double start, double end, const Settings& s) {
    const double span = end - start, beat = 4. / riff.denominator;
    const double audibleRest = std::clamp(riff.grid, beat * .2, beat * .5);
    const double minHold = std::min(span, beat * .5);
    double soundingUntil = start;
    // Follow connected melody notes until its first clear breath. A harmony change in a
    // melody rest still gets a bass attack long enough to establish the new root.
    for (int j = index; j < riff.count && riff.notes[j].start < end; ++j) {
        const auto& n = riff.notes[j];
        if (n.start - soundingUntil >= audibleRest - 1.e-8)
            return std::clamp(soundingUntil - start, minHold, span);
        soundingUntil = std::max(soundingUntil, n.start + n.duration);
    }
    if (end - soundingUntil >= audibleRest - 1.e-8)
        return std::clamp(soundingUntil - start, minHold, span);
    // Give the next accented entry (including the loop downbeat) space. A melody held
    // across that boundary can carry the bass legato instead.
    if (span >= beat && soundingUntil <= end + 1.e-8 && (end == riff.length || metricWeight(end, s) >= 2))
        return span - std::min(beat * .5, span * .25);
    return span;
}
} // namespace

// Evaluate identity against the particular pattern, and function against the whole phrase.
double riffRoleScore(const Clip& c, const RiffObjective& o, const Settings& s) {
    if (!c.count)
        return -100;
    const auto& last = c.notes[c.count - 1];
    const double distance = std::abs(last.pitch - c.notes[0].pitch);
    double identity = 0;
    const int shared = std::min(c.count, o.pattern.count);
    for (int i = 0; i < shared; ++i) {
        const auto& model = o.pattern.notes[i];
        identity += std::max(0., 1. - std::abs(model.pitch - c.notes[i].pitch) / 7.) *
                    (std::abs(model.start - c.notes[i].start) < .01 ? 1. : .25);
    }
    identity /= std::max(c.count, o.pattern.count);
    double score = 3.0 * identity;
    if (!o.gestureStarts.empty()) {
        double returns = 0;
        for (int i : o.gestureStarts)
            returns += gestureIdentity(c, &o.theme.notes[i]);
        score = 1.25 * identity + 1.75 * returns / o.gestureStarts.size();
    }
    const int root = riffChordRoot(last.start, s) % 12;
    switch (o.key) {
    case RiffKey::Answer:
    case RiffKey::Close:
        score +=
            (last.pitch % 12 == root ? 2. : 0.) + std::clamp((c.notes[0].pitch - last.pitch) / 7., -1., 1.);
        break;
    case RiffKey::Call:
        score +=
            (last.pitch % 12 != root ? 1.5 : 0.) + std::clamp((last.pitch - c.notes[0].pitch) / 7., -1., 1.);
        break;
    case RiffKey::Ending:
        score += std::min(2., std::abs(last.pitch - o.theme.notes[o.theme.count - 1].pitch) / 2.);
        score -= std::max(0., distance - 7.) * .18;
        break;
    case RiffKey::Regroup:
    case RiffKey::Drive:
        for (int i = 0; i < c.count; ++i) {
            const auto& n = c.notes[i];
            const int weight = metricWeight(n.start, s);
            const int accent = weight >= 2 ? (weight == 3 ? 114 : 106) : 74;
            score += 2. * std::max(0., 1. - std::abs(n.velocity - accent) / 40.) / c.count;
        }
        break;
    case RiffKey::Lift:
    case RiffKey::Falling:
        score +=
            std::clamp((last.pitch - c.notes[0].pitch) * (o.key == RiffKey::Lift ? 1. : -1.) / 5., -2., 2.);
        break;
    case RiffKey::Motif:
        for (int i = 3; i < c.count; ++i)
            if (c.notes[i].pitch == c.notes[i - 3].pitch)
                score += 3. / c.count;
        break;
    default:
        break;
    }
    return score;
}

Clip searchRiffPart(const Clip& theme, const Clip& call, RiffKey key, Settings s,
                    const std::atomic<bool>& stop, const Clip* previous) {
    if (!theme.count || stop.load())
        return {};
    useMeter(s, theme);
    const double cell = std::min(theme.length, theme.numerator * 4. / theme.denominator * s.riffCellBars);
    const bool carryGesture = key == RiffKey::Sparse || key == RiffKey::Drive || key == RiffKey::Intro;
    const auto gesture = carryGesture ? findRiffGesture(theme, s, cell) : RiffGesture{};
    auto starts = gestureStarts(theme, gesture, cell);
    auto pattern = rolePattern(theme, call, key, s, starts);
    if (previous && std::any_of(previous->notes.begin(), previous->notes.begin() + previous->count,
                                [](const Note& n) { return n.locked; })) {
        // Reserve the musician's edits before admitting generated notes into the monophonic line.
        auto merged = pattern;
        merged.count = 0;
        for (int i = 0; i < previous->count; ++i)
            if (previous->notes[i].locked)
                merged.notes[merged.count++] = previous->notes[i];
        const int fixed = merged.count;
        for (int i = 0; i < pattern.count && merged.count < maxNotes; ++i) {
            const auto& n = pattern.notes[i];
            const bool occupied =
                std::any_of(merged.notes.begin(), merged.notes.begin() + fixed, [&](const Note& lock) {
                    return n.start < lock.start + lock.duration && lock.start < n.start + n.duration;
                });
            if (!occupied)
                merged.notes[merged.count++] = n;
        }
        std::stable_sort(merged.notes.begin(), merged.notes.begin() + merged.count,
                         [](const Note& a, const Note& b) { return a.start < b.start; });
        pattern = merged;
    }
    const RiffObjective objective{key, theme, pattern, std::move(starts)};
    s.riffObjective = &objective;
    s.creative.reset();
    s.phraseType = 0;
    // Search pitch/velocity on a role-specific rhythm. The ending alone may also evolve its rhythm.
    const bool ending = key == RiffKey::Ending;
    s.regionOnly = true;
    s.regionStart = ending ? lastGroupStart(theme) : 0.;
    s.regionEnd = theme.length;
    s.lockRhythm = s.lockRhythm || !ending;
    const auto budget = searchBudget(s);
    s.population = std::clamp(budget.population / 4, 16, 48);
    s.generations = std::clamp(budget.generations / 5, 3, 32);
    s.mutation = std::clamp(s.mutation, .2f, .7f);
    auto parent = pattern;
    // Pin the identifying attacks for this search only.
    const int protect = key == RiffKey::Answer ? std::min(3, std::max(1, parent.count - 1)) : 1;
    for (int i = 0; i < protect; ++i)
        parent.notes[i].locked = true;
    auto results = generate(s, &parent, stop);
    if (results.empty())
        return {};
    auto best = results.front();
    for (int i = 0; i < best.count; ++i)
        for (int j = 0; j < protect; ++j)
            if (best.notes[i].start == parent.notes[j].start && best.notes[i].pitch == parent.notes[j].pitch)
                best.notes[i].locked = pattern.notes[j].locked;
    // The ending keeps the source seed so Humanize also leaves the protected prefix intact.
    if (!ending)
        best.seed = s.seed;
    best.riffKey = static_cast<int>(key);
    best.family = -1;
    best.favourite = false;
    return best;
}

Clip riffBass(const Clip& riff, Settings s, bool roots) {
    Clip bass;
    if (!riff.count)
        return bass;
    useMeter(s, riff);
    bass.length = riff.length;
    bass.grid = riff.grid;
    bass.numerator = riff.numerator;
    bass.denominator = riff.denominator;
    bass.riffKey = riff.riffKey;
    bass.seed = riff.seed;
    bass.groups = riff.groups;
    bass.groupCount = riff.groupCount;
    bass.groupUnit = riff.groupUnit;
    const double unit = 4.0 / riff.denominator, bar = unit * riff.numerator;
    std::vector<double> attacks{0};
    // Articulate harmonic changes even when the melody sustains through one.
    if (s.harmony.count && s.harmony.length > 0)
        for (double loop = 0; loop < riff.length; loop += s.harmony.length)
            for (int i = 0; i < s.harmony.count; ++i) {
                const double t = loop + s.harmony.chords[i].start;
                if (t < riff.length)
                    attacks.push_back(t);
            }
    for (double t = bar; t < riff.length; t += bar)
        attacks.push_back(t);
    if (roots && riff.riffKey < 0 && s.groupCount == 0)
        defaultGrouping(riff.numerator, riff.denominator, s.groups, s.groupCount, s.groupUnit);
    if (roots && s.groupCount > 1)
        for (double t = 0; t < riff.length; t += bar) {
            double group = t;
            for (int i = 0; i < s.groupCount - 1; ++i) {
                group += s.groups[i] * 4. / s.groupUnit;
                if (group < riff.length && group < t + bar)
                    attacks.push_back(group);
            }
        }
    if (!roots) {
        double prior = 0;
        for (int i = 1; i < riff.count; ++i) {
            const auto& n = riff.notes[i];
            if (n.start - prior >= unit && (metricWeight(n.start, s) >= 2 || n.duration >= unit)) {
                attacks.push_back(n.start);
                prior = n.start;
            }
        }
    }
    std::sort(attacks.begin(), attacks.end());
    attacks.erase(std::unique(attacks.begin(), attacks.end()), attacks.end());
    int index = 0, previous = 42;
    for (size_t i = 0; i < attacks.size() && bass.count < maxNotes; ++i) {
        const double t = attacks[i], end = i + 1 < attacks.size() ? attacks[i + 1] : riff.length;
        while (index + 1 < riff.count && riff.notes[index + 1].start <= t)
            ++index;
        const int root = riffChordRoot(t, s);
        int pitch = root;
        if (!roots && t > 0 && std::abs(riff.notes[index].start - t) < .001 &&
            root == riffChordRoot(std::max(0., t - .001), s)) {
            // Score possible bass pitches against the simultaneous riff note and the preceding bass.
            double best = -1e9;
            for (int p = 32; p <= 52; ++p) {
                const int pc = (p - root + 24) % 12, interval = (riff.notes[index].pitch - p + 132) % 12;
                if (pc != 0 && pc != 7 && p % 12 != riff.notes[index].pitch % 12)
                    continue;
                const double score =
                    (interval == 0 || interval == 3 || interval == 4 || interval == 7 ? 2. : 0.) +
                    (pc == 0 ? .85 : 0.) + (interval == 0 ? .7 : 0.) - .13 * std::abs(p - previous) -
                    .1 * std::abs(p - 42);
                if (score > best) {
                    best = score;
                    pitch = p;
                }
            }
        }
        const double duration = roots ? end - t : bassDuration(riff, index, t, end, s);
        bass.notes[bass.count++] = {t, duration, pitch, i == 0 ? 103 : 88, false};
        previous = pitch;
    }
    return bass;
}
} // namespace composer
