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
namespace {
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
Clip rolePattern(const Clip& theme, const Clip& call, RiffKey key, Settings& s) {
    Clip c = theme;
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
            if (!n.locked && n.start >= lastGroupStart(theme) && n.duration >= 2 * c.grid &&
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
    for (int i = 0; i < c.count; ++i) {
        auto n = c.notes[i];
        const int weight = metricWeight(n.start, s);
        if (i && !n.locked && !s.lockRhythm && s.mode != 2 &&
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
        c.notes[count++] = n;
    }
    c.count = count;
    for (int i = 0; i < count; ++i) {
        auto& n = c.notes[i];
        if (n.locked)
            continue;
        const double room = (i + 1 < count ? c.notes[i + 1].start : c.length) - n.start;
        if (!keepTime && room > 0 &&
            (key == RiffKey::Answer || key == RiffKey::Sparse || key == RiffKey::Intro))
            n.duration =
                key == RiffKey::Answer ? std::min(room, n.duration) : std::min(room, n.duration * 1.6);
    }
    if (!keepTime)
        anchor(c);
    return c;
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
    double score = 3.0 * identity / std::max(c.count, o.pattern.count);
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
    auto pattern = rolePattern(theme, call, key, s);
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
            const bool occupied = std::any_of(merged.notes.begin(), merged.notes.begin() + fixed,
                                              [&](const Note& lock) {
                                                  return n.start < lock.start + lock.duration &&
                                                         lock.start < n.start + n.duration;
                                              });
            if (!occupied)
                merged.notes[merged.count++] = n;
        }
        std::stable_sort(merged.notes.begin(), merged.notes.begin() + merged.count,
                         [](const Note& a, const Note& b) { return a.start < b.start; });
        pattern = merged;
    }
    const RiffObjective objective{key, theme, pattern};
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
    if (riff.riffKey < 0 || !riff.count)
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
    if (roots && riff.groupCount > 1)
        for (double t = 0; t < riff.length; t += bar) {
            double group = t;
            for (int i = 0; i < riff.groupCount - 1; ++i) {
                group += riff.groups[i] * 4. / riff.groupUnit;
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
        bass.notes[bass.count++] = {t, end - t, pitch, i == 0 ? 103 : 88, false};
        previous = pitch;
    }
    return bass;
}
} // namespace composer
