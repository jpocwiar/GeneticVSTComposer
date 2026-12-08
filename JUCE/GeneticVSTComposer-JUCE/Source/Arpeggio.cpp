#include "Arpeggio.h"
#include <algorithm>
#include <climits>
#include <cmath>

namespace arp {
using composer::Clip;
using composer::maxNotes;
namespace {
float unit(std::mt19937& rng) {
    return std::generate_canonical<float, 24>(rng);
}
int integer(std::mt19937& rng, int low, int high) {
    return std::uniform_int_distribution<int>(low, std::max(low, high))(rng);
}
int periodLimit(int stepsPerBar) {
    return std::clamp(stepsPerBar, 1, maxPeriod);
}
// A pattern always sounds: when every step is a rest or a tie, the first becomes a note.
void normalise(Pattern& p, int stepsPerBar) {
    p.period = std::clamp(p.period, 1, std::max(1, std::min(maxPeriod, stepsPerBar)));
    for (int j = 0; j < maxPeriod; ++j) {
        p.tone[size_t(j)] = int8_t(std::clamp(int(p.tone[size_t(j)]), -maxTone, maxTone));
        p.neighbour[size_t(j)] = int8_t(std::clamp(int(p.neighbour[size_t(j)]), -1, 1));
        if (p.kind[size_t(j)] < note || p.kind[size_t(j)] > rest)
            p.kind[size_t(j)] = note;
    }
    for (int j = 0; j < p.period; ++j)
        if (p.kind[size_t(j)] == note)
            return;
    p.kind[0] = note;
}
double tieShare(const Targets& t) {
    return std::max(0.0, 1.0 - t.onsets - t.rests);
}
struct Slot {
    int8_t kind = rest, tone = 0, neighbour = 0;
    bool operator==(const Slot& other) const {
        return kind == other.kind &&
               (kind != note || (tone == other.tone && neighbour == other.neighbour));
    }
};
Slot decode(int pitch, const Space& space, int segment) {
    const auto& ladder = space.ladders[size_t(segment)];
    const int home = space.homes[size_t(segment)], size = int(ladder.size());
    const auto relative = [&](int index) { return int8_t(std::clamp(index - home, -maxTone, maxTone)); };
    const int index = int(std::lower_bound(ladder.begin(), ladder.end(), pitch) - ladder.begin());
    if (index < size && ladder[size_t(index)] == pitch)
        return {note, relative(index), 0};
    // The rendering of a neighbour note reads back as that neighbour, above before below.
    if (index > 0 && space.pitch(segment, index - 1 - home, 1) == pitch)
        return {note, relative(index - 1), 1};
    if (index < size && space.pitch(segment, index - home, -1) == pitch)
        return {note, relative(index), -1};
    const int nearest = index >= size ? size - 1
                        : index == 0  ? 0
                        : pitch - ladder[size_t(index - 1)] <= ladder[size_t(index)] - pitch ? index - 1
                                                                                             : index;
    return {note, relative(nearest), int8_t(pitch > ladder[size_t(nearest)] ? 1 : -1)};
}
} // namespace

int Space::steps() const {
    return grid > 0 ? std::max(1, int(std::floor(bar / grid + 1e-9))) : 1;
}
int Space::segment(double beat) const {
    const auto after = std::upper_bound(starts.begin(), starts.end(), beat + 1e-9);
    return std::max(0, int(after - starts.begin()) - 1);
}
int Space::pitch(int index, int tone, int neighbour) const {
    if (ladders.empty())
        return 0;
    index = std::clamp(index, 0, int(ladders.size()) - 1);
    const auto& ladder = ladders[size_t(index)];
    int value = ladder[size_t(std::clamp(homes[size_t(index)] + tone, 0, int(ladder.size()) - 1))];
    if (neighbour != 0 && !scale.empty()) {
        auto at = std::lower_bound(scale.begin(), scale.end(), value);
        if (neighbour > 0) {
            if (at != scale.end() && *at == value)
                ++at;
            if (at != scale.end())
                value = *at;
        } else if (at != scale.begin())
            value = *(at - 1);
    }
    return value;
}
void Space::add(double beat, std::vector<int> ladder, int centre) {
    if (ladder.empty()) {
        int nearest = scale.empty() ? centre : scale.front();
        for (int candidate : scale)
            if (std::abs(candidate - centre) < std::abs(nearest - centre))
                nearest = candidate;
        ladder.push_back(nearest);
    }
    if (!ladders.empty() && ladders.back() == ladder)
        return;
    int home = 0;
    for (int i = 1; i < int(ladder.size()); ++i)
        if (std::abs(ladder[size_t(i)] - centre) < std::abs(ladder[size_t(home)] - centre))
            home = i;
    starts.push_back(beat);
    ladders.push_back(std::move(ladder));
    homes.push_back(home);
}

Pattern randomPattern(std::mt19937& rng, const Targets& t, int stepsPerBar) {
    Pattern p;
    const int limit = periodLimit(stepsPerBar);
    if (limit < 2) {
        p.period = 1;
        return p;
    }
    int period = std::clamp(int(std::lround(t.period + (unit(rng) - 0.5f) * 4.0f)), 2, limit);
    // Regular patterns divide the bar, so every bar line meets the same step.
    if (stepsPerBar % period && unit(rng) < t.regularity * 0.6)
        for (int distance = 1; distance < limit; ++distance) {
            if (period - distance >= 2 && stepsPerBar % (period - distance) == 0) {
                period -= distance;
                break;
            }
            if (period + distance <= limit && stepsPerBar % (period + distance) == 0) {
                period += distance;
                break;
            }
        }
    p.period = period;
    // Up, down, up and down, down and up, a pedal on the home tone, broken thirds, a free walk.
    const int shape = integer(rng, 0, 6);
    const int stride = unit(rng) < std::clamp((t.leap - 1.0) * 0.5, 0.0, 0.6) ? 2 : 1;
    std::array<int, maxPeriod> v{};
    const int half = std::max(1, period / 2);
    for (int i = 0; i < period; ++i) {
        const int arch = i <= half ? i : period - i;
        switch (shape) {
        case 0:
            v[size_t(i)] = i * stride;
            break;
        case 1:
            v[size_t(i)] = -i * stride;
            break;
        case 2:
            v[size_t(i)] = arch * stride;
            break;
        case 3:
            v[size_t(i)] = -arch * stride;
            break;
        case 4:
            v[size_t(i)] = i % 2 ? (i + 1) / 2 * stride : 0;
            break;
        case 5:
            v[size_t(i)] = i / 2 + (i % 2 ? 2 : 0);
            break;
        default:
            v[size_t(i)] = i ? v[size_t(i - 1)] + (unit(rng) < 0.5f ? -1 : 1) * (unit(rng) < 0.25f ? 2 : 1) : 0;
            break;
        }
    }
    const auto [lowest, highest] = std::minmax_element(v.begin(), v.begin() + period);
    const int shift = -(*lowest + *highest) / 2 + integer(rng, -1, 1);
    const double ties = tieShare(t);
    for (int i = 0; i < period; ++i) {
        p.tone[size_t(i)] = int8_t(std::clamp(v[size_t(i)] + shift, -maxTone, maxTone));
        const double u = unit(rng);
        p.kind[size_t(i)] = i == 0 ? note : u < t.rests ? rest : u < t.rests + ties ? tie : note;
        if (p.kind[size_t(i)] == note && i > 0 && unit(rng) < (1.0 - t.ladder) * 0.8)
            p.neighbour[size_t(i)] = unit(rng) < 0.5f ? -1 : 1;
    }
    normalise(p, stepsPerBar);
    return p;
}

void mutate(Pattern& p, std::mt19937& rng, float amount, const Targets& t, int stepsPerBar) {
    if (!(amount > 0))
        return;
    normalise(p, stepsPerBar);
    const int limit = periodLimit(stepsPerBar);
    int operations = 1;
    while (operations < 4 && unit(rng) < amount * 0.6f)
        ++operations;
    // Retone, swap, rotate, reverse, mirror, move, lengthen, shorten, rhythm, neighbour, new.
    constexpr float weights[]{4, 2, 1.5f, 1, 1, 1.5f, 1, 1, 1.5f, 1, 0.5f};
    constexpr int choices = int(sizeof(weights) / sizeof(weights[0]));
    float total = 0;
    for (float weight : weights)
        total += weight;
    for (int operation = 0; operation < operations; ++operation) {
        float pick = unit(rng) * total;
        int choice = 0;
        while (choice + 1 < choices && (pick -= weights[choice]) > 0)
            ++choice;
        const int n = p.period;
        const int j = integer(rng, 0, n - 1);
        switch (choice) {
        case 0:
            p.tone[size_t(j)] = int8_t(p.tone[size_t(j)] + (unit(rng) < 0.5f ? -1 : 1) * (unit(rng) < 0.25f ? 2 : 1));
            break;
        case 1: {
            const int k = integer(rng, 0, n - 1);
            std::swap(p.kind[size_t(j)], p.kind[size_t(k)]);
            std::swap(p.tone[size_t(j)], p.tone[size_t(k)]);
            std::swap(p.neighbour[size_t(j)], p.neighbour[size_t(k)]);
            break;
        }
        case 2:
            std::rotate(p.kind.begin(), p.kind.begin() + 1, p.kind.begin() + n);
            std::rotate(p.tone.begin(), p.tone.begin() + 1, p.tone.begin() + n);
            std::rotate(p.neighbour.begin(), p.neighbour.begin() + 1, p.neighbour.begin() + n);
            break;
        case 3:
            std::reverse(p.kind.begin(), p.kind.begin() + n);
            std::reverse(p.tone.begin(), p.tone.begin() + n);
            std::reverse(p.neighbour.begin(), p.neighbour.begin() + n);
            break;
        case 4:
            for (int i = 0; i < n; ++i) {
                p.tone[size_t(i)] = int8_t(-p.tone[size_t(i)]);
                p.neighbour[size_t(i)] = int8_t(-p.neighbour[size_t(i)]);
            }
            break;
        case 5: {
            const int move = unit(rng) < 0.5f ? -1 : 1;
            for (int i = 0; i < n; ++i)
                p.tone[size_t(i)] = int8_t(p.tone[size_t(i)] + move);
            break;
        }
        case 6:
            // The new step continues the direction of the last two.
            if (n < limit) {
                const int last = p.tone[size_t(n - 1)];
                p.tone[size_t(n)] = int8_t(n >= 2 ? 2 * last - p.tone[size_t(n - 2)] : last + 1);
                p.kind[size_t(n)] = note;
                p.neighbour[size_t(n)] = 0;
                p.period = n + 1;
            }
            break;
        case 7:
            if (n > 2)
                p.period = n - 1;
            break;
        case 8:
            if (p.kind[size_t(j)] == note) {
                const double ties = tieShare(t), share = ties + t.rests;
                p.kind[size_t(j)] = unit(rng) < (share > 0 ? ties / share : 0.5) ? tie : rest;
            } else
                p.kind[size_t(j)] = note;
            break;
        case 9:
            if (p.kind[size_t(j)] == note)
                p.neighbour[size_t(j)] = p.neighbour[size_t(j)] ? 0 : int8_t(unit(rng) < 0.5f ? -1 : 1);
            break;
        default:
            p = randomPattern(rng, t, stepsPerBar);
            break;
        }
        normalise(p, stepsPerBar);
    }
}

Pattern cross(const Pattern& a, const Pattern& b, std::mt19937& rng) {
    Pattern child = a;
    child.period = std::clamp(unit(rng) < 0.5f ? a.period : b.period, 1, maxPeriod);
    if (child.period < 2)
        return child;
    const int cut = integer(rng, 1, child.period - 1);
    for (int j = 0; j < child.period; ++j) {
        const auto& source = j < cut ? a : b;
        const int i = j % std::clamp(source.period, 1, maxPeriod);
        child.kind[size_t(j)] = source.kind[size_t(i)];
        child.tone[size_t(j)] = source.tone[size_t(i)];
        child.neighbour[size_t(j)] = source.neighbour[size_t(i)];
    }
    normalise(child, maxPeriod);
    return child;
}

void fit(Pattern& p, const Space& space) {
    if (space.ladders.empty())
        return;
    int lowest = -maxTone, highest = maxTone;
    for (size_t i = 0; i < space.ladders.size(); ++i) {
        lowest = std::max(lowest, -space.homes[i]);
        highest = std::min(highest, int(space.ladders[i].size()) - 1 - space.homes[i]);
    }
    if (lowest > highest)
        lowest = highest = 0;
    const int period = std::clamp(p.period, 1, maxPeriod);
    // A tie holds the note before it. On the first step the bar has just begun, so it would hold
    // nothing there and the previous step elsewhere; it becomes a rest, as does a tie after a rest.
    for (int j = 0; j < period; ++j)
        if (p.kind[size_t(j)] == tie && (j == 0 || p.kind[size_t(j - 1)] == rest))
            p.kind[size_t(j)] = rest;
    for (int j = 0; j < period; ++j) {
        auto& tone = p.tone[size_t(j)];
        auto& neighbour = p.neighbour[size_t(j)];
        tone = int8_t(std::clamp(int(tone), lowest, highest));
        const int segment = space.segment(j * space.grid);
        const auto read = decode(space.pitch(segment, tone, neighbour), space, segment);
        if (read.tone >= lowest && read.tone <= highest) {
            tone = read.tone;
            neighbour = read.neighbour;
        } else
            neighbour = 0;
    }
    // The shortest cycle that sounds the same bar, so the accent on its first step falls where
    // infer() finds the cycle.
    const auto step = [&](int j) {
        return Slot{p.kind[size_t(j)], p.tone[size_t(j)], p.neighbour[size_t(j)]};
    };
    const int steps = std::max(period, space.steps());
    for (int cycle = 1; cycle < period; ++cycle) {
        bool repeats = true;
        for (int k = cycle; k < steps && repeats; ++k)
            repeats = step(k % period) == step((k - cycle) % period);
        if (repeats) {
            p.period = cycle;
            break;
        }
    }
}

void render(const Pattern& input, const Space& space, Clip& clip, const std::function<int(double, int)>& velocity,
            const Clip* rhythm) {
    clip.count = 0;
    if (space.ladders.empty())
        return;
    Pattern p = input;
    fit(p, space);
    const int period = std::clamp(p.period, 1, maxPeriod);
    if (rhythm) {
        for (int i = 0; i < std::clamp(rhythm->count, 0, maxNotes); ++i) {
            auto n = rhythm->notes[size_t(i)];
            if (!n.locked) {
                const double barStart = std::floor(n.start / space.bar + 1e-9) * space.bar;
                const int k = std::max(0, int(std::floor((n.start - barStart) / space.grid + 1e-6)));
                n.pitch = space.pitch(space.segment(n.start), p.tone[size_t(k % period)],
                                      p.neighbour[size_t(k % period)]);
                n.cents = 0;
            }
            clip.notes[size_t(clip.count++)] = n;
        }
        return;
    }
    int open = -1;
    space.forEachStep([&](double time, int k) {
        if (k == 0)
            open = -1;
        const int j = k % period;
        const double barEnd = (std::floor(time / space.bar + 1e-9) + 1) * space.bar;
        const double end = std::min({time + space.grid, barEnd, space.length});
        if (p.kind[size_t(j)] == note) {
            if (clip.count >= maxNotes)
                return;
            clip.notes[size_t(clip.count)] = {time,
                                              end - time,
                                              space.pitch(space.segment(time), p.tone[size_t(j)], p.neighbour[size_t(j)]),
                                              std::clamp(velocity(time, j), 1, 127),
                                              false,
                                              0};
            open = clip.count++;
        } else if (p.kind[size_t(j)] == tie && open >= 0 &&
                   std::abs(clip.notes[size_t(open)].start + clip.notes[size_t(open)].duration - time) < 1e-6)
            clip.notes[size_t(open)].duration = end - clip.notes[size_t(open)].start;
        else
            open = -1;
    });
}

Pattern infer(const Clip& clip, const Space& space) {
    Pattern p;
    p.period = 1;
    if (space.ladders.empty() || clip.count <= 0)
        return p;
    const double end = std::min(space.bar, space.length);
    std::array<int, maxNotes> first{};
    int count = 0;
    for (int i = 0; i < std::min(clip.count, maxNotes); ++i)
        if (clip.notes[size_t(i)].start < end - 1e-9)
            first[size_t(count++)] = i;
    constexpr int window = 64;
    std::array<Slot, window> slots{};
    int used = 0;
    for (int k = 0; k < std::min(space.steps(), window); ++k) {
        const double time = k * space.grid;
        if (time >= end - 1e-9)
            break;
        Slot slot;
        int onset = -1;
        bool covered = false;
        for (int i = 0; i < count; ++i) {
            const auto& n = clip.notes[size_t(first[size_t(i)])];
            if (std::abs(n.start - time) < 1e-6) {
                if (onset < 0 || n.pitch < clip.notes[size_t(onset)].pitch)
                    onset = first[size_t(i)];
            } else if (n.start < time && n.start + n.duration > time + 1e-6)
                covered = true;
        }
        if (onset >= 0)
            slot = decode(clip.notes[size_t(onset)].pitch, space, space.segment(time));
        else if (covered)
            slot.kind = tie;
        slots[size_t(used++)] = slot;
    }
    if (!used)
        return p;
    int period = std::min(used, maxPeriod);
    for (int candidate = 1; candidate <= std::min(used, maxPeriod); ++candidate) {
        bool repeats = true;
        for (int k = candidate; k < used && repeats; ++k)
            repeats = slots[size_t(k)] == slots[size_t(k - candidate)];
        if (repeats) {
            period = candidate;
            break;
        }
    }
    p.period = period;
    for (int j = 0; j < period; ++j) {
        p.kind[size_t(j)] = slots[size_t(j)].kind;
        p.tone[size_t(j)] = slots[size_t(j)].tone;
        p.neighbour[size_t(j)] = slots[size_t(j)].neighbour;
    }
    normalise(p, maxPeriod);
    return p;
}

Shape analyse(const Pattern& p, const Space& space) {
    Shape s;
    s.period = std::clamp(p.period, 1, maxPeriod);
    s.steps = space.steps();
    s.downbeat = p.kind[0] == note;
    if (space.ladders.empty())
        return s;
    const auto position = [&](int segment, int j) {
        return std::clamp(space.homes[size_t(segment)] + p.tone[size_t(j)], 0,
                          int(space.ladders[size_t(segment)].size()) - 1);
    };
    std::array<double, maxPeriod> heights{};
    int lowest = INT_MAX, highest = INT_MIN;
    for (int j = 0; j < s.period; ++j) {
        if (p.kind[size_t(j)] == rest)
            ++s.rests;
        if (p.kind[size_t(j)] != note)
            continue;
        const int at = position(0, j);
        heights[size_t(s.notes++)] = at + 0.5 * p.neighbour[size_t(j)];
        s.neighbours += p.neighbour[size_t(j)] != 0;
        lowest = std::min(lowest, at);
        highest = std::max(highest, at);
    }
    const int m = s.notes;
    s.span = m ? highest - lowest : 0;
    // A broken chord plays all of its tones: the mean share of each chord's pitch classes.
    const int octave = std::max(1, space.octave);
    double covered = 0;
    for (int segment = 0; segment < int(space.ladders.size()); ++segment) {
        std::vector<int> classes, played;
        for (int pitch : space.ladders[size_t(segment)])
            if (std::find(classes.begin(), classes.end(), pitch % octave) == classes.end())
                classes.push_back(pitch % octave);
        for (int j = 0; j < s.period; ++j) {
            if (p.kind[size_t(j)] != note || p.neighbour[size_t(j)] != 0)
                continue;
            const int pc = space.ladders[size_t(segment)][size_t(position(segment, j))] % octave;
            if (std::find(played.begin(), played.end(), pc) == played.end())
                played.push_back(pc);
        }
        covered += double(played.size()) / std::max<size_t>(1, classes.size());
    }
    s.coverage = covered / space.ladders.size();
    if (m == 1)
        s.repeats = 1;
    if (m < 2)
        return s;
    double leaps = 0;
    for (int i = 0; i + 1 < m; ++i)
        leaps += std::abs(heights[size_t(i + 1)] - heights[size_t(i)]);
    s.leap = leaps / (m - 1);
    // Directions around the cycle, including the return to its first note.
    std::array<int, maxPeriod> signs{};
    int directed = 0;
    for (int i = 0; i < m; ++i) {
        const double step = heights[size_t((i + 1) % m)] - heights[size_t(i)];
        if (std::abs(step) < 1e-9)
            ++s.repeats;
        else
            signs[size_t(directed++)] = step > 0 ? 1 : -1;
    }
    for (int i = 0; directed >= 2 && i < directed; ++i)
        s.turns += signs[size_t(i)] != signs[size_t((i + 1) % directed)];
    return s;
}

void score(const Shape& s, const Targets& t, bool rhythmOnly,
           const std::function<void(const char*, double)>& add) {
    const double period = s.period, notes = std::max(1, s.notes);
    add("Arpeggio steps", -2.5 * std::abs(s.notes / period - t.onsets) - 2.0 * std::abs(s.rests / period - t.rests));
    add("Pattern length",
        -0.25 * std::abs(period - t.period) + (s.steps % s.period == 0 ? 0.4 * t.regularity : 0.0));
    add("Downbeat", s.downbeat ? 0.3 : -0.6 * (1.0 - t.syncopation));
    if (rhythmOnly)
        return;
    add("Arpeggio contour", -0.35 * std::max(0.0, s.turns - t.turns));
    add("Leap size", -0.7 * std::abs(s.leap - t.leap));
    add("Arpeggio span", -0.35 * std::abs(s.span - t.span));
    add("Repeated pitches", -1.5 * s.repeats / notes);
    add("Chord tones", -3.0 * std::abs(1.0 - s.neighbours / notes - t.ladder));
    add("Chord coverage", -2.5 * (1.0 - s.coverage));
}

void keepLocked(Clip& clip, const Clip& parent) {
    std::array<int, maxNotes> locked{};
    int count = 0;
    for (int i = 0; i < std::clamp(parent.count, 0, maxNotes); ++i)
        if (parent.notes[size_t(i)].locked)
            locked[size_t(count++)] = i;
    if (!count)
        return;
    const auto rendered = clip;
    clip.count = 0;
    for (int i = 0; i < count; ++i)
        clip.notes[size_t(clip.count++)] = parent.notes[size_t(locked[size_t(i)])];
    for (int i = 0; i < rendered.count && clip.count < maxNotes; ++i) {
        auto n = rendered.notes[size_t(i)];
        bool inside = false;
        for (int j = 0; j < count && !inside; ++j) {
            const auto& fixed = parent.notes[size_t(locked[size_t(j)])];
            if (n.start >= fixed.start - 1e-8 && n.start < fixed.start + fixed.duration - 1e-8)
                inside = true;
            else if (fixed.start > n.start)
                n.duration = std::min(n.duration, fixed.start - n.start);
        }
        if (!inside && n.duration > 1e-8)
            clip.notes[size_t(clip.count++)] = n;
    }
    std::stable_sort(clip.notes.begin(), clip.notes.begin() + clip.count,
                     [](const composer::Note& a, const composer::Note& b) { return a.start < b.start; });
}
} // namespace arp
