// Arpeggio phrases (phrase type 3) in the 12-TET and microtonal engines.
#include "Arpeggio.h"
#include "ComposerEngine.h"
#include "MicrotonalEngine.h"
#include <algorithm>
#include <atomic>
#include <climits>
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
void check(bool condition, const std::string& text) {
    if (!condition)
        throw std::runtime_error(text);
}
using composer::Clip;
double barLength(const Clip& c) {
    return c.numerator * 4.0 / c.denominator;
}
bool same(const Clip& a, const Clip& b) {
    if (a.count != b.count)
        return false;
    for (int i = 0; i < a.count; ++i) {
        const auto& x = a.notes[size_t(i)];
        const auto& y = b.notes[size_t(i)];
        if (x.start != y.start || x.duration != y.duration || x.pitch != y.pitch || x.cents != y.cents ||
            x.velocity != y.velocity || x.locked != y.locked)
            return false;
    }
    return true;
}
bool onGrid(const Clip& c) {
    for (int i = 0; i < c.count; ++i) {
        const double position = std::fmod(c.notes[size_t(i)].start, barLength(c)) / c.grid;
        if (std::abs(position - std::round(position)) > 1e-6)
            return false;
    }
    return true;
}
bool monophonic(const Clip& c) {
    for (int i = 0; i + 1 < c.count; ++i)
        if (c.notes[size_t(i)].start + c.notes[size_t(i)].duration > c.notes[size_t(i + 1)].start + 1e-9)
            return false;
    return true;
}
// Onset offsets and durations of every complete bar equal those of the first.
bool sameRhythmEveryBar(const Clip& c) {
    const double bar = barLength(c);
    std::vector<std::pair<double, double>> first;
    for (int i = 0; i < c.count && c.notes[size_t(i)].start < bar - 1e-9; ++i)
        first.emplace_back(c.notes[size_t(i)].start, c.notes[size_t(i)].duration);
    for (int b = 1; (b + 1) * bar <= c.length + 1e-9; ++b) {
        std::vector<std::pair<double, double>> other;
        for (int i = 0; i < c.count; ++i) {
            const auto& n = c.notes[size_t(i)];
            if (n.start >= b * bar - 1e-9 && n.start < (b + 1) * bar - 1e-9)
                other.emplace_back(n.start - b * bar, n.duration);
        }
        if (other.size() != first.size())
            return false;
        for (size_t k = 0; k < other.size(); ++k)
            if (std::abs(other[k].first - first[k].first) > 1e-9 || std::abs(other[k].second - first[k].second) > 1e-9)
                return false;
    }
    return true;
}
// The smallest number of grid steps after which the first bar repeats its onsets and pitches.
int barPeriod(const Clip& c) {
    const int steps = int(std::floor(barLength(c) / c.grid + 1e-9));
    std::vector<int> slots(size_t(steps), INT_MIN);
    for (int i = 0; i < c.count; ++i) {
        const auto& n = c.notes[size_t(i)];
        const int k = int(std::lround(n.start / c.grid));
        if (n.start < barLength(c) - 1e-9 && k < steps)
            slots[size_t(k)] = n.pitch * 1000 + n.cents;
    }
    for (int p = 1; p < steps; ++p) {
        bool repeats = true;
        for (int k = p; k < steps && repeats; ++k)
            repeats = slots[size_t(k)] == slots[size_t(k - p)];
        if (repeats)
            return p;
    }
    return steps;
}

void testRoundTrip() {
    // render(infer(render(p))) == render(p) for random and mutated patterns, across chord changes.
    arp::Space space;
    space.length = 16;
    space.bar = 4;
    space.grid = 0.25;
    const std::vector<int> major{0, 2, 4, 5, 7, 9, 11};
    for (int key = 48; key <= 84; ++key)
        if (std::find(major.begin(), major.end(), key % 12) != major.end())
            space.scale.push_back(key);
    const std::vector<std::vector<int>> chords{{0, 4, 7}, {9, 0, 4}, {5, 9, 0}, {7, 11, 2, 5}};
    for (int bar = 0; bar < 4; ++bar) {
        std::vector<int> ladder;
        for (int key = 48; key <= 84; ++key)
            if (std::find(chords[size_t(bar)].begin(), chords[size_t(bar)].end(), key % 12) != chords[size_t(bar)].end())
                ladder.push_back(key);
        space.add(bar * 4.0, ladder, 66);
    }
    check(space.ladders.size() == 4 && space.steps() == 16, "arpeggio space segments");
    arp::Targets targets;
    targets.rests = 0.15;
    targets.onsets = 0.7;
    targets.ladder = 0.8;
    std::mt19937 rng(11);
    const auto velocity = [](double, int step) { return step ? 90 : 100; };
    for (int trial = 0; trial < 400; ++trial) {
        auto pattern = arp::randomPattern(rng, targets, space.steps());
        for (int m = trial % 5; m > 0; --m)
            arp::mutate(pattern, rng, 0.8f, targets, space.steps());
        Clip first;
        first.length = 16;
        first.grid = 0.25;
        arp::render(pattern, space, first, velocity);
        check(first.count > 0 && onGrid(first) && monophonic(first) && sameRhythmEveryBar(first),
              "rendered arpeggio has no notes, leaves the grid or overlaps");
        const auto read = arp::infer(first, space);
        check(read.period >= 1 && read.period <= pattern.period, "inferred period is longer than the pattern");
        Clip second = first;
        arp::render(read, space, second, velocity);
        check(same(first, second), "an arpeggio does not read back as the pattern that rendered it");
        const auto shape = arp::analyse(read, space);
        check(shape.notes >= 1 && shape.coverage >= 0 && shape.coverage <= 1, "arpeggio shape");
    }
    // Every step of a chord moves to the tone at the same position in the next chord.
    arp::Pattern up;
    up.period = 3;
    up.tone = {0, 1, 2};
    Clip clip;
    clip.length = 16;
    clip.grid = 0.25;
    arp::render(up, space, clip, velocity);
    check(clip.count == 64 && clip.notes[0].pitch == 67 && clip.notes[1].pitch == 72 && clip.notes[2].pitch == 76 &&
              clip.notes[3].pitch == 67 && clip.notes[16].pitch == 64 && clip.notes[17].pitch == 69,
          "arpeggio does not restart at the bar line or follow the chord");
}

void testConventional() {
    using namespace composer;
    std::atomic<bool> cancelled{false};
    Settings s;
    s.phraseType = 3;
    s.scale = 0; // C major
    s.bars = 4;
    s.division = 16;
    s.progression = 2; // I - VI - IV - V
    s.tension = 0;
    s.seed = 3;
    const std::vector<std::vector<int>> chords{{0, 4, 7}, {9, 0, 4}, {5, 9, 0}, {7, 11, 2}};
    const auto bank = generate(s, nullptr, cancelled);
    check(bank.size() == size_t(slotCount), "arpeggio bank size");
    check(same(bank.front(), generate(s, nullptr, cancelled).front()), "arpeggio search is not deterministic");
    int tones = 0, notes = 0;
    for (size_t slot = 0; slot < bank.size(); ++slot) {
        const auto& clip = bank[slot];
        check(clip.count > 0 && onGrid(clip) && monophonic(clip), "arpeggio leaves the grid or overlaps");
        check(sameRhythmEveryBar(clip), "arpeggio rhythm does not restart at every bar");
        check(barPeriod(clip) <= arp::maxPeriod && barPeriod(clip) < 16, "arpeggio does not repeat within the bar");
        int own = 0;
        for (int i = 0; i < clip.count; ++i) {
            const auto& n = clip.notes[size_t(i)];
            check(n.pitch >= s.low && n.pitch <= s.high && n.cents == 0, "arpeggio note outside the register");
            const auto& chord = chords[size_t(int(n.start / 4.0) % 4)];
            own += std::find(chord.begin(), chord.end(), n.pitch % 12) != chord.end();
        }
        if (slot == 0)
            check(own >= clip.count * 0.95, "best arpeggio leaves the chord");
        tones += own;
        notes += clip.count;
    }
    check(tones >= notes * 0.85, "arpeggios leave the chords");
    check(barPeriod(bank.front()) <= 8, "best arpeggio is not a short pattern");

    const auto terms = fitnessBreakdown(bank.front(), s);
    double sum = 0;
    bool steps = false, coverage = false;
    for (const auto& term : terms) {
        sum += term.value;
        steps |= std::string(term.name) == "Arpeggio steps";
        coverage |= std::string(term.name) == "Chord coverage";
    }
    check(steps && coverage && std::abs(sum - fitnessScore(bank.front(), s)) < 1e-9,
          "arpeggio score breakdown does not add up");

    // A bar of 7/8 has fourteen sixteenths; the pattern still starts again at every bar line.
    auto odd = s;
    odd.numerator = 7;
    odd.denominator = 8;
    odd.progression = 0;
    for (const auto& clip : generate(odd, nullptr, cancelled))
        check(clip.count > 0 && onGrid(clip) && sameRhythmEveryBar(clip) && std::abs(clip.length - 14) < 1e-9,
              "7/8 arpeggio");

    // Rest-heavy and held settings still give a playing pattern.
    auto sparse = s;
    sparse.space = 0.8f;
    sparse.density = 0.0f;
    for (const auto& clip : generate(sparse, nullptr, cancelled))
        check(clip.count > 0 && sameRhythmEveryBar(clip) && monophonic(clip), "sparse arpeggio");

    // Rhythm only: one pitch, the pattern's rhythm.
    auto rhythm = s;
    rhythm.mode = 1;
    for (const auto& clip : generate(rhythm, nullptr, cancelled))
        for (int i = 0; i < clip.count; ++i)
            check(clip.notes[size_t(i)].pitch == clip.notes[0].pitch, "rhythm-only arpeggio has pitches");

    // Microtones: Rast gives the third and seventh their half-flat forms, the same in every bar.
    auto rast = s;
    rast.microEnabled = true;
    rast.tuning = 2;
    rast.scale = 0;
    rast.progression = 1;
    int micro = 0;
    for (const auto& clip : generate(rast, nullptr, cancelled)) {
        std::array<int, 12> forms;
        forms.fill(1);
        for (int i = 0; i < clip.count; ++i) {
            const auto& n = clip.notes[size_t(i)];
            if (!n.cents)
                continue;
            ++micro;
            check((n.pitch % 12 == 4 || n.pitch % 12 == 11) && n.cents == -50, "Rast arpeggio inflects a wrong degree");
            check(forms[size_t(n.pitch % 12)] == 1 || forms[size_t(n.pitch % 12)] == n.cents,
                  "a pitch class changes its microtonal form");
            forms[size_t(n.pitch % 12)] = n.cents;
        }
        for (int i = 0; i < clip.count; ++i) {
            const auto& n = clip.notes[size_t(i)];
            check(n.cents != 0 || forms[size_t(n.pitch % 12)] == 1, "a pitch class mixes plain and microtonal forms");
        }
    }
    check(micro > 0, "Rast arpeggios never use the tuning");

    // Evolving a melody into an arpeggio keeps its meter and length; Keep rhythm keeps its onsets.
    auto melodySettings = s;
    melodySettings.phraseType = 2;
    melodySettings.numerator = 3;
    melodySettings.bars = 2;
    const auto melody = generate(melodySettings, nullptr, cancelled).front();
    s.mutation = 0.5f;
    for (const auto& clip : generate(s, &melody, cancelled))
        check(clip.length == melody.length && clip.numerator == 3 && sameRhythmEveryBar(clip) && monophonic(clip),
              "arpeggio evolved from a melody");
    auto keep = s;
    keep.lockRhythm = true;
    for (const auto& clip : generate(keep, &melody, cancelled)) {
        check(clip.count == melody.count, "Keep rhythm changed the number of notes");
        for (int i = 0; i < clip.count; ++i)
            check(clip.notes[size_t(i)].start == melody.notes[size_t(i)].start &&
                      clip.notes[size_t(i)].duration == melody.notes[size_t(i)].duration,
                  "Keep rhythm changed the arpeggio's timing");
    }
    // A locked note survives every candidate exactly.
    auto parent = bank.front();
    auto& pinned = parent.notes[5];
    pinned.pitch = 61;
    pinned.locked = true;
    const auto fixed = pinned;
    for (const auto& clip : generate(s, &parent, cancelled)) {
        bool found = false;
        for (int i = 0; i < clip.count; ++i) {
            const auto& n = clip.notes[size_t(i)];
            found |= n.locked && n.start == fixed.start && n.pitch == fixed.pitch && n.duration == fixed.duration;
        }
        check(found && monophonic(clip), "a locked note did not survive the arpeggio search");
    }
}

void testMicrotonal() {
    using namespace microtonal;
    std::atomic<bool> cancelled{false};
    // 31-EDO without a palette: the tonic chord is the degrees nearest 5/4 and 3/2.
    Settings s;
    s.tuning = pitch::edo(31);
    s.bars = 2;
    s.division = 16;
    s.phraseType = 3;
    s.seed = 5;
    check(valid(s), "arpeggio settings rejected");
    std::vector<microtonal::Clip> alternatives;
    const auto clip = generate(s, nullptr, cancelled, {}, &alternatives);
    check(valid(clip) && clip.count > 0 && same(clip, generate(s, nullptr, cancelled)),
          "31-EDO arpeggio is invalid or not deterministic");
    check(!alternatives.empty(), "arpeggio alternatives");
    for (const auto& c : alternatives) {
        check(valid(c) && onGrid(c) && monophonic(c) && sameRhythmEveryBar(c), "31-EDO arpeggio shape");
        int tones = 0;
        for (int i = 0; i < c.count; ++i) {
            const int d = c.notes[size_t(i)].pitch % 31;
            tones += d == 0 || d == 10 || d == 18;
        }
        check(tones >= c.count * 0.85, "31-EDO arpeggio leaves the tonic chord");
    }
    const auto score = evaluate(clip, s);
    double sum = 0;
    bool pattern = false;
    for (const auto& term : scoreTerms(score, s, false)) {
        sum += term.points;
        pattern |= std::string(term.name) == "Arpeggio pattern";
    }
    check(pattern && std::abs(sum - score.total) < 1e-9, "microtonal arpeggio terms do not add up");

    // 19-EDO with a seven-degree scale from fifths: every other scale degree.
    Settings nineteen = s;
    nineteen.tuning = pitch::edo(19);
    nineteen.grammar = PitchGrammar::scaleTonic;
    std::string error;
    check(setGeneratedPalette(nineteen, 7, error), "19-EDO palette");
    const std::vector<int> triad{nineteen.palette[0], nineteen.palette[2], nineteen.palette[4]};
    const auto scaleArpeggio = generate(nineteen, nullptr, cancelled);
    int tones = 0;
    for (int i = 0; i < scaleArpeggio.count; ++i)
        tones += std::find(triad.begin(), triad.end(), scaleArpeggio.notes[size_t(i)].pitch % 19) != triad.end();
    check(valid(scaleArpeggio) && tones >= scaleArpeggio.count * 0.85, "19-EDO arpeggio leaves the scale's triad");

    // Over chords, notes come from the sounding chord.
    nineteen.population = 32;
    nineteen.generations = 20;
    const auto chords = generateChords(nineteen, {}, cancelled);
    check(chords.count > 0, "19-EDO chords");
    const auto overChords = generate(nineteen, nullptr, cancelled, {}, nullptr, &chords);
    int sounding = 0;
    for (int i = 0; i < overChords.count; ++i) {
        const auto& n = overChords.notes[size_t(i)];
        const double time = std::fmod(n.start, chords.length);
        double latest = -1;
        for (int j = 0; j < chords.count; ++j)
            if (chords.notes[size_t(j)].start <= time + 1e-8)
                latest = std::max(latest, chords.notes[size_t(j)].start);
        bool member = false;
        for (int j = 0; j < chords.count; ++j) {
            const auto& tone = chords.notes[size_t(j)];
            member |= tone.start == latest && time < tone.start + tone.duration && tone.pitch % 19 == n.pitch % 19;
        }
        sounding += member;
    }
    check(valid(overChords) && sounding >= overChords.count * 0.8, "arpeggio ignores the sounding chord");

    // A tuning from ratios.
    Settings ratios = s;
    check(pitch::parseRatios("1/1 9/8 5/4 4/3 3/2 5/3 15/8", ratios.tuning, error), "ratio tuning");
    const auto just = generate(ratios, nullptr, cancelled);
    tones = 0;
    for (int i = 0; i < just.count; ++i) {
        const int d = just.notes[size_t(i)].pitch % 7;
        tones += d == 0 || d == 2 || d == 4;
    }
    check(valid(just) && tones >= just.count * 0.85, "just-intonation arpeggio leaves the tonic triad");

    // Melody on rhythm keeps the parent's onsets.
    Settings onRhythm = s;
    onRhythm.mode = 2;
    const auto fromRhythm = generate(onRhythm, &clip, cancelled);
    check(valid(fromRhythm) && fromRhythm.count == clip.count, "melody on rhythm changed the arpeggio rhythm");
    for (int i = 0; i < clip.count; ++i)
        check(fromRhythm.notes[size_t(i)].start == clip.notes[size_t(i)].start, "melody on rhythm moved an onset");
}
} // namespace

int main() {
    try {
        testRoundTrip();
        testConventional();
        testMicrotonal();
    } catch (const std::exception& error) {
        std::cerr << "FAILED: " << error.what() << "\n";
        return 1;
    }
    std::cout << "Arpeggio tests passed\n";
    return 0;
}
