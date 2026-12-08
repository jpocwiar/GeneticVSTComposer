#include "MicrotonalEngine.h"
#include "Arpeggio.h"
#include "ComposerEngine.h"
#include "PitchTheory.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <memory>
#include <numeric>
#include <random>
#include <sstream>
#include <string_view>
#include <vector>

namespace microtonal {
namespace {
bool validMeter(int numerator, int denominator, const std::array<int, 16>& groups, int count, int unit) {
    if (numerator < 1 || numerator > 32 || denominator < 1 || denominator > 32 ||
        (denominator & (denominator - 1)) != 0 || count < 0 || count > 16 || unit < 1 || unit > 32 ||
        (unit & (unit - 1)) != 0)
        return false;
    if (count == 0)
        return true;
    int sum = 0;
    for (int i = 0; i < count; ++i) {
        if (groups[size_t(i)] < 1 || groups[size_t(i)] > 32)
            return false;
        sum += groups[size_t(i)];
    }
    return numerator * unit == sum * denominator;
}
composer::Settings rhythmSettings(const Settings& s) {
    composer::Settings r;
    r.numerator = s.numerator;
    r.denominator = s.denominator;
    r.groups = s.groups;
    r.groupCount = s.groupCount;
    r.groupUnit = s.groupUnit;
    r.bars = s.bars > 0 ? s.bars : 1;
    r.lengthOverride = phraseLength(s);
    r.division = s.division;
    r.phraseType = s.phraseType;
    r.mode = 1;
    r.lockRhythm = s.lockRhythm || s.mode == 2;
    r.density = float(s.density);
    r.diversity = float(s.diversity);
    r.dynamics = float(s.dynamics);
    r.syncopation = float(s.syncopation);
    r.space = float(s.space);
    r.arousal = float(s.arousal);
    r.weirdness = float(s.weirdness);
    r.mutation = float(s.mutation);
    r.crossover = float(s.crossover);
    r.seed = s.seed;
    r.root = 0;
    r.scale = 8;
    r.progression = 0;
    r.microEnabled = false;
    // Use the actual conventional rhythmic search as the template planner. Pitch evolution below
    // has its own objective and budget, with rhythm-planner evaluations reported separately.
    r.population = s.population;
    r.generations = s.generations;
    return r;
}
void copyMeter(Clip& c, const Settings& s) {
    c.numerator = s.numerator;
    c.denominator = s.denominator;
    c.grid = 4.0 / s.division;
    c.groups = s.groups;
    c.groupCount = s.groupCount;
    c.groupUnit = s.groupUnit;
}
} // namespace
double phraseLength(const Settings& s) {
    return s.bars > 0 ? s.bars * s.numerator * 4.0 / std::max(1, s.denominator) : s.beats;
}
int metricWeight(double beat, const Settings& s) {
    return composer::metricWeight(beat, rhythmSettings(s));
}
bool setGrouping(Settings& s, const std::string& text, std::string& error) {
    auto next = s;
    if (text.empty()) {
        next.groupCount = 0;
        next.groupUnit = s.denominator;
    } else {
        if (!composer::parseGrouping(text, next.groups, next.groupCount, error))
            return false;
        next.groupUnit = s.denominator;
    }
    if (!validMeter(next.numerator, next.denominator, next.groups, next.groupCount, next.groupUnit)) {
        error = "Grouping must fill exactly one bar.";
        return false;
    }
    s = next;
    error.clear();
    return true;
}
bool valid(const Settings& s) {
    auto unit = [](double v) { return std::isfinite(v) && v >= 0 && v <= 1; };
    if (s.grammar < PitchGrammar::ratioAffinity || s.grammar > PitchGrammar::scaleTonic)
        return false;
    if (s.tonic < 0 || s.tonic >= s.tuning.divisions)
        return false;
    if (s.paletteCount < 0 || s.paletteCount > s.tuning.divisions || s.paletteCount > pitch::maxDegrees)
        return false;
    for (int i = 0; i < s.paletteCount; ++i)
        if (s.palette[size_t(i)] < 0 || s.palette[size_t(i)] >= s.tuning.divisions ||
            (i == 0 ? s.palette[0] != 0 : s.palette[size_t(i)] <= s.palette[size_t(i - 1)]))
            return false;
    return valid(s.tuning) && std::isfinite(s.baseHz) && s.baseHz >= 20 && s.baseHz <= 1000 &&
           std::isfinite(s.beats) && s.beats >= 0.125 && s.beats <= 128 && s.bars >= 0 && s.bars <= 16 &&
           phraseLength(s) >= 0.125 && phraseLength(s) <= 128 &&
           validMeter(s.numerator, s.denominator, s.groups, s.groupCount, s.groupUnit) &&
           (s.division == 8 || s.division == 16 || s.division == 32) && s.phraseType >= 0 &&
           s.phraseType <= 3 && s.mode >= 0 && s.mode <= 2 && std::isfinite(s.tempo) && s.tempo >= 20 &&
           s.tempo <= 400 && s.octaves >= 1 && s.octaves <= 3 && s.population >= 8 && s.population <= 512 &&
           s.generations >= 1 && s.generations <= 2000 && unit(s.consonance) && unit(s.diversity) &&
           unit(s.motion) && unit(s.density) && unit(s.mutation) && unit(s.dynamics) && unit(s.syncopation) &&
           unit(s.space) && unit(s.arousal) && unit(s.weirdness) && unit(s.crossover) &&
           std::isfinite(s.swing) && s.swing >= 0 && s.swing <= 0.75 && std::isfinite(s.gate) &&
           s.gate >= 0.1 && s.gate <= 1 && unit(s.humanize);
}
bool setDegreePalette(Settings& s, const std::string& text, std::string& error) {
    auto next = s;
    next.paletteCount = 0;
    next.palette.fill(0);
    std::istringstream input(text);
    std::string token;
    // Note names (D11), e.g. "D E F# G A B C#": the degrees they name above the tonic, in any order.
    // The tonic must be among them. Numbers are degrees above the tonic, as before.
    std::vector<std::string> tokens;
    while (input >> token)
        tokens.push_back(token);
    const bool named = std::any_of(tokens.begin(), tokens.end(), [](const std::string& t) {
        return t.find_first_not_of("0123456789") != std::string::npos;
    });
    if (named) {
        const int n = s.tuning.divisions;
        std::vector<int> degrees;
        for (const auto& t : tokens) {
            int degree = -1;
            if (t.find_first_not_of("0123456789") == std::string::npos && t.size() <= 2)
                degree = std::stoi(t) < n ? std::stoi(t) : -1;
            else if (const auto found = pitch::degreeOfName(s.tuning, s.baseHz, t))
                degree = ((*found - s.tonic) % n + n) % n;
            if (degree < 0) {
                error = "Use note names of this tuning or degree numbers below the octave division.";
                return false;
            }
            degrees.push_back(degree);
        }
        std::sort(degrees.begin(), degrees.end());
        degrees.erase(std::unique(degrees.begin(), degrees.end()), degrees.end());
        if (degrees.front() != 0 || int(degrees.size()) > pitch::maxDegrees) {
            error = "Include the tonic among the note names.";
            return false;
        }
        for (const int d : degrees)
            next.palette[size_t(next.paletteCount++)] = d;
        s.palette = next.palette;
        s.paletteCount = next.paletteCount;
        error.clear();
        return true;
    }
    input.clear();
    input.str(text);
    while (input >> token) {
        if (token.empty() || token.size() > 2 || token.find_first_not_of("0123456789") != std::string::npos ||
            next.paletteCount >= pitch::maxDegrees) {
            error = "Use increasing degree numbers starting at 0, each smaller than the octave division.";
            return false;
        }
        const int degree = std::stoi(token);
        if (degree >= s.tuning.divisions || (next.paletteCount == 0 ? degree != 0
                       : degree <= next.palette[size_t(next.paletteCount - 1)])) {
            error = "Use increasing degree numbers starting at 0, each smaller than the octave division.";
            return false;
        }
        next.palette[size_t(next.paletteCount++)] = degree;
    }
    s.palette = next.palette;
    s.paletteCount = next.paletteCount;
    error.clear();
    return true;
}
std::string degreePaletteText(const Settings& s) {
    std::ostringstream out;
    for (int i = 0; i < s.paletteCount; ++i) {
        if (i) out << ' ';
        out << s.palette[size_t(i)];
    }
    return out.str();
}
bool setGeneratedPalette(Settings& s, int tones, std::string& error) {
    if (!valid(s.tuning) || s.tuning.rational || (tones != 5 && tones != 7)) {
        error = "Choose an EDO tuning and a five- or seven-degree palette.";
        return false;
    }
    const int n = s.tuning.divisions;
    const int fifth = int(std::lround(n * std::log2(1.5)));
    if (n / std::gcd(n, fifth) < tones) {
        error = "The nearest fifth repeats before the palette has enough distinct degrees.";
        return false;
    }
    // In 12-EDO these two generator ranges reproduce the major pentatonic and diatonic scales.
    const int first = tones == 7 ? -1 : 0;
    s.palette.fill(0);
    for (int i = 0; i < tones; ++i)
        s.palette[size_t(i)] = ((first + i) * fifth + n) % n;
    std::sort(s.palette.begin(), s.palette.begin() + tones);
    s.paletteCount = tones;
    error.clear();
    return true;
}
bool valid(const ChordSettings& s) {
    auto unit = [](double v) { return std::isfinite(v) && v >= 0 && v <= 1; };
    return s.bars >= 0 && s.bars <= 16 && s.rhythm >= 0 && s.rhythm <= 2 && s.rhythmShape >= 0 &&
           s.rhythmShape <= 2 && s.voices >= 2 && s.voices <= 6 && s.voicing >= 0 && s.voicing <= 2 &&
           unit(s.originality) && unit(s.colour) && unit(s.brightness);
}
bool valid(const Clip& c) {
    if (!valid(c.tuning) || !std::isfinite(c.baseHz) || c.baseHz < 20 || c.baseHz > 1000 ||
        !std::isfinite(c.length) || c.length < 0.125 || c.length > 128 || c.count < 0 ||
        c.count > maxEvents || !std::isfinite(c.grid) || c.grid < 0.001 || c.grid > 4 ||
        !validMeter(c.numerator, c.denominator, c.groups, c.groupCount, c.groupUnit))
        return false;
    double end = 0;
    std::array<double, 15> voiceEnds{};
    for (int i = 0; i < c.count; ++i) {
        const auto& n = c.notes[size_t(i)];
        if (!std::isfinite(n.start) || !std::isfinite(n.duration) || n.start < 0 ||
            (i > 0 && n.start < c.notes[size_t(i - 1)].start) || (!c.polyphonic && n.start < end - 1e-9) ||
            n.duration < 0.001 || n.start + n.duration > c.length + 1e-9 || n.pitch < 0 ||
            n.pitch > c.tuning.divisions * 3 || n.velocity < 1 || n.velocity > 127)
            return false;
        if (c.polyphonic) {
            const auto voice = std::find_if(voiceEnds.begin(), voiceEnds.end(),
                                            [&](double release) { return release <= n.start + 1e-9; });
            if (voice == voiceEnds.end())
                return false;
            *voice = n.start + n.duration;
        }
        end = n.start + n.duration;
    }
    return true;
}
double frequency(const Clip& c, int degree) { return pitch::frequency(c.tuning, c.baseHz, degree); }
namespace {
// The engine works on absolute degrees: the tonic-relative palette moves up by the tonic.
// With tonic 0 this is the settings unchanged, so results before stage 1 stay identical.
Settings absolute(const Settings& s) {
    if (s.tonic == 0 || s.paletteCount == 0)
        return s;
    Settings out = s;
    for (int i = 0; i < s.paletteCount; ++i)
        out.palette[size_t(i)] = (s.palette[size_t(i)] + s.tonic) % s.tuning.divisions;
    std::sort(out.palette.begin(), out.palette.begin() + s.paletteCount);
    return out;
}
int paletteDegree(const Settings& s, int degree) {
    if (s.paletteCount == 0)
        return degree;
    const int top = s.tuning.divisions * s.octaves;
    degree = std::clamp(degree, 0, top);
    const int octave = degree / s.tuning.divisions, local = degree % s.tuning.divisions;
    const int index = int(std::lower_bound(s.palette.begin(), s.palette.begin() + s.paletteCount, local) -
                          s.palette.begin());
    const int above = std::min(top, index == s.paletteCount ? (octave + 1) * s.tuning.divisions
                                                          : octave * s.tuning.divisions + s.palette[size_t(index)]);
    const int below = index == 0 ? std::max(0, (octave - 1) * s.tuning.divisions + s.palette[size_t(s.paletteCount - 1)])
                                : octave * s.tuning.divisions + s.palette[size_t(index - 1)];
    if (!s.tuning.rational)
        return degree - below <= above - degree ? below : above;
    const double target = cents(s.tuning, degree);
    return target - cents(s.tuning, below) <= cents(s.tuning, above) - target ? below : above;
}
// Each grammar reads the sounding tuning and the selected palette. Chord roots are hypotheses
// among the actual voices, so an inversion can retain its harmonic identity.
struct PitchVocabulary {
    const Settings& s;
    const int n, size;
    std::array<int, pitch::maxDegrees> rank{}, steps{};
    static constexpr int chordSlots = 6;
    using ToneFits = std::array<double, chordSlots>;
    std::vector<ToneFits> partialFits;
    std::array<std::array<int, chordSlots>, pitch::maxDegrees> closest{};

    explicit PitchVocabulary(const Settings& settings)
        : s(settings), n(s.tuning.divisions), size(s.paletteCount ? s.paletteCount : n) {
        rank.fill(-1);
        for (int i = 0; i < size; ++i) {
            steps[size_t(i)] = s.paletteCount ? s.palette[size_t(i)] : i;
            rank[size_t(steps[size_t(i)])] = i;
        }
        if (s.grammar != PitchGrammar::harmonicSeries)
            return;
        // Octave-reduced partials in order of admission: root, fifth, third, seventh,
        // ninth, eleventh. Width is a scoring tolerance; output pitches stay on their grid.
        constexpr ToneFits ratios{1., 1.5, 1.25, 1.75, 1.125, 1.375};
        ToneFits targets;
        std::transform(ratios.begin(), ratios.end(), targets.begin(),
                       [](double r) { return 1200.0 * std::log2(r); });
        std::array<double, pitch::maxDegrees> pitches{};
        for (int i = 0; i < n; ++i)
            pitches[size_t(i)] = cents(s.tuning, i);
        partialFits.resize(size_t(n * n));
        for (int root = 0; root < n; ++root) {
            ToneFits best;
            best.fill(-1);
            for (int d = 0; d < n; ++d) {
                auto& fits = partialFits[size_t(root * n + d)];
                for (int i = 0; i < chordSlots; ++i) {
                    const double error = std::remainder(pitches[size_t(d)] - pitches[size_t(root)] -
                                                        targets[size_t(i)], 1200.0) / 35.0;
                    fits[size_t(i)] = std::exp(-0.5 * error * error);
                    if (rank[size_t(d)] >= 0 && fits[size_t(i)] > best[size_t(i)]) {
                        closest[size_t(root)][size_t(i)] = d;
                        best[size_t(i)] = fits[size_t(i)];
                    }
                }
            }
        }
    }
    int chordDegree(int root, int slot) const {
        if (s.grammar == PitchGrammar::harmonicSeries)
            return closest[size_t(root)][size_t(slot)];
        // On even-cardinality scales, complete the first stack before using the other parity.
        slot %= size;
        const int offset = size % 2 == 0 && slot >= size / 2 ? 2 * slot + 1 : 2 * slot;
        return steps[size_t((std::max(0, rank[size_t(root)]) + offset) % size)];
    }
    std::pair<int, double> chordFit(const Clip& c, int begin, int end) const {
        const int slots = std::min(chordSlots, end - begin);
        std::pair<int, double> best{0, -1.};
        for (int i = begin; i < end; ++i) {
            const int root = c.notes[size_t(i)].pitch % n;
            if ((s.grammar == PitchGrammar::scaleSteps || s.grammar == PitchGrammar::scaleTonic) &&
                rank[size_t(root)] < 0)
                continue;
            double sum = 0;
            for (int slot = 0; slot < slots; ++slot) {
                double found = 0;
                const int expected = chordDegree(root, slot);
                for (int j = begin; j < end; ++j) {
                    const int d = c.notes[size_t(j)].pitch % n;
                    const double fit = s.grammar == PitchGrammar::harmonicSeries
                                           ? partialFits[size_t(root * n + d)][size_t(slot)]
                                           : double(d == expected);
                    found = std::max(found, fit);
                }
                sum += found;
            }
            if (sum / slots > best.second)
                best = {root, sum / slots};
        }
        return {best.first, std::max(0.0, best.second)};
    }
    double melodyFit(int degree, int next, int root) const {
        if (s.grammar == PitchGrammar::harmonicSeries) {
            const auto& tones = partialFits[size_t(root * n + degree % n)];
            return *std::max_element(tones.begin(), tones.end());
        }
        const int a = rank[size_t(degree % n)], b = rank[size_t(next % n)];
        if (a < 0 || b < 0)
            return 0;
        const int distance = std::abs((next / n - degree / n) * size + b - a);
        return 1.0 / (1.0 + std::abs(distance - 1));
    }
};
// Rule 3 (D13): shares of harmonicity. Without chords the chord-tone share goes to the others.
struct TonalWeights {
    double consonance, hierarchy, scaleMotion, chordTones;
};
constexpr TonalWeights tonalWeights(bool withChords) {
    return withChords ? TonalWeights{0.30, 0.25, 0.25, 0.20} : TonalWeights{0.35, 0.30, 0.35, 0.0};
}
constexpr double tonalClosureWeight = 15;
struct Objective {
    const Settings& s;
    const Clip* harmony = nullptr;
    composer::Settings rhythm;
    PitchVocabulary vocabulary;
    std::array<int, maxEvents> harmonicRoots{};
    std::array<double, pitch::maxDegrees * 3 + 1> heights{};
    std::array<double, pitch::maxDegrees * 3 + 1> affinity{};
    std::array<double, pitch::maxDegrees * pitch::maxDegrees> rationalIntervals{};
    // Rule 3: harmonic-entropy consonance of an interval of d steps (EDOs), and the stability of
    // each degree class as the consonance of its interval above the tonic.
    std::array<double, pitch::maxDegrees * 3 + 1> entropyFit{};
    std::array<double, pitch::maxDegrees> stability{};
    explicit Objective(const Settings& settings, const Clip* chords = nullptr)
        : s(settings), harmony(chords), rhythm(rhythmSettings(settings)), vocabulary(settings) {
        if (harmony && s.grammar == PitchGrammar::harmonicSeries)
            for (int begin = 0; begin < harmony->count;) {
                int end = begin + 1;
                while (end < harmony->count &&
                       harmony->notes[size_t(end)].start == harmony->notes[size_t(begin)].start)
                    ++end;
                harmonicRoots[size_t(end - 1)] = vocabulary.chordFit(*harmony, begin, end).first;
                begin = end;
            }
        for (int d = 0; d <= s.tuning.divisions * 3; ++d) {
            heights[size_t(d)] = cents(s.tuning, d);
            affinity[size_t(d)] = pitch::approximateRatio(heights[size_t(d)]).affinity;
        }
        if (s.tuning.rational)
            for (int a = 0; a < s.tuning.divisions; ++a)
                for (int b = 0; b < s.tuning.divisions; ++b)
                    rationalIntervals[size_t(a * pitch::maxDegrees + b)] =
                        pitch::approximateRatio(std::fmod(heights[size_t(b)] - heights[size_t(a)] + 1200.0, 1200.0))
                            .affinity;
        if (s.grammar == PitchGrammar::scaleTonic) {
            for (int d = 0; d <= s.tuning.divisions * 3; ++d)
                entropyFit[size_t(d)] = pitch::harmonicConsonance(heights[size_t(d)]);
            for (int d = 0; d < s.tuning.divisions; ++d)
                stability[size_t(d)] = pitch::harmonicConsonance(
                    std::fmod(heights[size_t(d)] - heights[size_t(s.tonic)] + 1200.0, 1200.0));
        }
    }
    double entropyAffinity(int a, int b) const {
        return s.tuning.rational ? pitch::harmonicConsonance(std::abs(heights[size_t(b)] - heights[size_t(a)]))
                                 : entropyFit[size_t(std::abs(b - a))];
    }
    double intervalAffinity(const Clip& c, int a, int b) const {
        return c.tuning.rational
                   ? rationalIntervals[size_t((std::min(a, b) % c.tuning.divisions) * pitch::maxDegrees +
                                              std::max(a, b) % c.tuning.divisions)]
                   : affinity[size_t(std::abs(b - a))];
    }
    struct ChordAtBeat {
        int begin = 0, end = 0, root = 0;
        double time = 0;
    };
    ChordAtBeat chordAt(double beat) const {
        ChordAtBeat chord;
        if (!harmony || harmony->count == 0)
            return chord;
        chord.time = std::fmod(beat, harmony->length);
        const auto& notes = harmony->notes;
        const auto after = std::upper_bound(notes.begin(), notes.begin() + harmony->count, chord.time + 1e-8,
                                            [](double t, const composer::Note& n) { return t < n.start; });
        chord.end = int(after - notes.begin());
        if (chord.end == 0)
            return chord;
        const double start = notes[size_t(chord.end - 1)].start;
        chord.begin = chord.end;
        while (chord.begin && std::abs(notes[size_t(chord.begin - 1)].start - start) < 1e-8) {
            const auto& tone = notes[size_t(--chord.begin)];
            if (chord.time < tone.start + tone.duration)
                chord.root = harmonicRoots[size_t(chord.end - 1)];
        }
        return chord;
    }
    Score score(const Clip& c) const {
        Score out;
        if (c.count == 0)
            return out;
        if (s.grammar == PitchGrammar::scaleTonic)
            return tonalScore(c);
        std::array<bool, pitch::maxDegrees> used{};
        int unique = 0, repeats = 0;
        double motion = 0, harmony = 0;
        for (int i = 0; i < c.count; ++i) {
            const int d = c.notes[size_t(i)].pitch;
            const int next = c.notes[size_t((i + 1) % c.count)].pitch;
            const double distance = std::abs(heights[size_t(next)] - heights[size_t(d)]);
            const double affinityScore = 0.75 * intervalAffinity(c, d, next) + 0.25 * affinity[size_t(d)];
            if (s.grammar == PitchGrammar::ratioAffinity)
                harmony += affinityScore;
            const auto chord = chordAt(c.notes[size_t(i)].start);
            double sounding = 0;
            int voices = 0;
            for (int j = chord.end; j > chord.begin;) {
                const auto& tone = this->harmony->notes[size_t(--j)];
                if (chord.time < tone.start + tone.duration) {
                    sounding += intervalAffinity(c, d, tone.pitch);
                    ++voices;
                }
            }
            if (voices > 0)
                harmony += sounding / voices;
            if (s.grammar != PitchGrammar::ratioAffinity)
                harmony += 0.2 * affinityScore + 0.8 * vocabulary.melodyFit(d, next, chord.root);
            motion += std::min(2.0, distance / 1200.0);
            repeats += d == next;
            if (!used[size_t(d % c.tuning.divisions)]) {
                used[size_t(d % c.tuning.divisions)] = true;
                ++unique;
            }
        }
        const int available = s.paletteCount > 0 ? s.paletteCount : c.tuning.divisions;
        const double targetVariety = std::min(2, available) +
                                    s.diversity * (std::min(available, c.count) - std::min(2, available));
        out.harmonicity = harmony / c.count;
        out.variety = std::exp(-std::abs(unique - targetVariety) / std::max(1.0, targetVariety));
        out.movement = std::exp(-4.0 * std::abs(motion / c.count - (0.04 + 0.65 * s.motion)));
        const int first = c.notes[0].pitch, last = c.notes[size_t(c.count - 1)].pitch;
        out.closure =
            0.5 * intervalAffinity(c, first, last) + 0.5 * (last % c.tuning.divisions == s.tonic ? 1.0 : 0.0);
        out.total = 60 * s.consonance * out.harmonicity + 30 * out.variety + 25 * out.movement +
                    10 * out.closure - 22.0 * repeats / c.count;
        double accents = 0;
        for (int i = 0; i < c.count; ++i) {
            const int weight = composer::metricWeight(c.notes[size_t(i)].start, rhythm);
            accents += weight > 0 ? 1.0 - s.syncopation * 0.7 : s.syncopation;
        }
        out.total += 8.0 * accents / c.count;
        return out;
    }
    // Rule 3 "Scale and tonic" (D13). Variety, movement, repeats and accents as in the older rules.
    Score tonalScore(const Clip& c) const {
        Score out;
        const int n = c.tuning.divisions;
        const bool withChords = harmony && harmony->count > 0;
        std::array<bool, pitch::maxDegrees> used{};
        int unique = 0, repeats = 0, strongOverChords = 0;
        double motion = 0, consonance = 0, steps = 0, stable = 0, stableWeight = 0, chordTones = 0;
        for (int i = 0; i < c.count; ++i) {
            const auto& note = c.notes[size_t(i)];
            const int d = note.pitch;
            const int next = c.notes[size_t((i + 1) % c.count)].pitch;
            const auto chord = chordAt(note.start);
            double sounding = 0;
            int voices = 0;
            bool chordTone = false;
            for (int j = chord.end; j > chord.begin;) {
                const auto& tone = harmony->notes[size_t(--j)];
                if (chord.time < tone.start + tone.duration) {
                    sounding += entropyAffinity(d, tone.pitch);
                    chordTone |= tone.pitch % n == d % n;
                    ++voices;
                }
            }
            const double melodic = entropyAffinity(d, next);
            consonance += voices > 0 ? 0.5 * melodic + 0.5 * sounding / voices : melodic;
            steps += vocabulary.melodyFit(d, next, chord.root);
            // Strong beats prefer stable degrees; weak beats count a quarter as much.
            const bool strong = composer::metricWeight(note.start, rhythm) > 0;
            const double weight = strong ? 1.0 : 0.25;
            stable += weight * stability[size_t(d % n)];
            stableWeight += weight;
            if (strong && voices > 0) {
                chordTones += chordTone ? 1.0 : 0.0;
                ++strongOverChords;
            }
            motion += std::min(2.0, std::abs(heights[size_t(next)] - heights[size_t(d)]) / 1200.0);
            repeats += d == next;
            if (!used[size_t(d % n)]) {
                used[size_t(d % n)] = true;
                ++unique;
            }
        }
        out.consonance = consonance / c.count;
        out.hierarchy = stable / stableWeight;
        out.scaleMotion = steps / c.count;
        out.chordTones = strongOverChords > 0 ? chordTones / strongOverChords : 0.0;
        const auto w = tonalWeights(withChords);
        out.harmonicity = w.consonance * out.consonance + w.hierarchy * out.hierarchy +
                          w.scaleMotion * out.scaleMotion + w.chordTones * out.chordTones;
        const int available = s.paletteCount > 0 ? s.paletteCount : n;
        const double targetVariety = std::min(2, available) +
                                    s.diversity * (std::min(available, c.count) - std::min(2, available));
        out.variety = std::exp(-std::abs(unique - targetVariety) / std::max(1.0, targetVariety));
        out.movement = std::exp(-4.0 * std::abs(motion / c.count - (0.04 + 0.65 * s.motion)));
        // Closure: the last note on the tonic, or partly on a stable degree.
        const int last = c.notes[size_t(c.count - 1)].pitch % n;
        out.closure = last == s.tonic ? 1.0 : 0.5 * stability[size_t(last)];
        out.total = 60 * s.consonance * out.harmonicity + 30 * out.variety + 25 * out.movement +
                    tonalClosureWeight * out.closure - 22.0 * repeats / c.count;
        double accents = 0;
        for (int i = 0; i < c.count; ++i) {
            const int weight = composer::metricWeight(c.notes[size_t(i)].start, rhythm);
            accents += weight > 0 ? 1.0 - s.syncopation * 0.7 : s.syncopation;
        }
        out.total += 8.0 * accents / c.count;
        return out;
    }
};
// Arpeggio phrases (phrase type 3, Arpeggio.h) in any tuning. Without chords the arpeggio plays the
// tonic chord. Scales of up to nine degrees stack every other degree; larger scales, and the
// complete pitch space of a large tuning, take the degrees nearest 5/4 and 3/2 (and 7/4 from 40%
// Weirdness) above the root. The harmonic-series rule takes its own partials.
// The melodic objective (scale steps, motion, variety, closure) describes melodies, and in a large
// tuning it prefers micro-steps and octaves; an arpeggio is scored by its pattern, the consonance
// of its successive intervals and of the sounding chord, and its accents.
struct Arpeggio {
    const Settings& s;
    const Objective& objective;
    arp::Space space;
    arp::Targets targets;
    Arpeggio(const Settings& settings, const Objective& o, double length, double grid)
        : s(settings), objective(o) {
        const auto& vocabulary = objective.vocabulary;
        const int n = vocabulary.n, top = n * s.octaves;
        space.length = length;
        space.bar = s.numerator * 4.0 / s.denominator;
        space.grid = grid;
        space.octave = n;
        for (int d = 0; d <= top; ++d)
            if (vocabulary.rank[size_t(d % n)] >= 0)
                space.scale.push_back(d);
        const auto tonic = chordTones(s.tonic % n);
        space.forEachStep([&](double time, int) {
            std::array<bool, pitch::maxDegrees> tones{};
            bool sounding = false;
            if (objective.harmony && objective.harmony->count > 0) {
                const auto chord = objective.chordAt(time);
                for (int j = chord.begin; j < chord.end; ++j) {
                    const auto& tone = objective.harmony->notes[size_t(j)];
                    if (chord.time < tone.start + tone.duration && tone.pitch >= 0) {
                        tones[size_t(tone.pitch % n)] = true;
                        sounding = true;
                    }
                }
            }
            if (!sounding)
                tones = tonic;
            std::vector<int> ladder;
            for (int d = 0; d <= top; ++d)
                if (tones[size_t(d % n)])
                    ladder.push_back(d);
            space.add(time, std::move(ladder), top / 2);
        });
        // As in 12-TET; low Consonance takes the place of Jazziness for scale neighbours.
        targets.rests = 0.6 * std::max(0.0, s.space - 0.1);
        targets.onsets = std::clamp(1.0 - targets.rests - 0.4 * std::max(0.0, 0.5 - s.density), 0.3, 1.0);
        targets.period = 3.0 + 5.0 * s.diversity;
        targets.turns = 2.0 + std::round(2.0 * s.diversity + 4.0 * s.weirdness);
        targets.leap = 1.0 + 0.6 * s.motion;
        targets.span = 2.0 + 2.0 * s.arousal + 3.0 * s.motion;
        targets.ladder = std::clamp(
            1.0 - 0.4 * std::max(0.0, s.weirdness - 0.2) - 0.4 * std::max(0.0, 0.6 - s.consonance), 0.4, 1.0);
        targets.regularity = 1.0 - s.weirdness;
        targets.syncopation = s.syncopation;
    }
    std::array<bool, pitch::maxDegrees> chordTones(int root) const {
        std::array<bool, pitch::maxDegrees> tones{};
        const auto& v = objective.vocabulary;
        const int voices = s.weirdness >= 0.4 ? 4 : 3;
        if (s.grammar == PitchGrammar::harmonicSeries || (v.size <= 9 && v.rank[size_t(root)] >= 0)) {
            for (int slot = 0; slot < std::min(voices, v.size); ++slot)
                tones[size_t(v.chordDegree(root, slot))] = true;
            return tones;
        }
        constexpr double just[]{0.0, 386.3137, 701.955, 968.8259};
        const double base = cents(s.tuning, root);
        for (int slot = 0; slot < voices; ++slot) {
            int best = -1;
            double error = 1e9;
            for (int i = 0; i < v.size; ++i) {
                const int d = v.steps[size_t(i)];
                const double distance = std::abs(std::remainder(cents(s.tuning, d) - base - just[slot], 1200.0));
                if (!tones[size_t(d)] && distance < error) {
                    error = distance;
                    best = d;
                }
            }
            if (best >= 0)
                tones[size_t(best)] = true;
        }
        return tones;
    }
    int velocity(double time, int step) const {
        return 80 + 6 * std::clamp(composer::metricWeight(time, objective.rhythm), 0, 3) + (step == 0 ? 6 : 0);
    }
    // The shared arpeggio terms, weighted to the scale of this engine's scores.
    double points(const composer::Clip& c) const {
        double total = 0;
        arp::score(arp::analyse(arp::infer(c, space), space), targets, s.mode == 1,
                   [&](const char*, double value) { total += value; });
        return 10.0 * total;
    }
    Score score(const Clip& c) const {
        Score out;
        if (c.count == 0)
            return out;
        const bool tonal = s.grammar == PitchGrammar::scaleTonic;
        const auto affinity = [&](int a, int b) {
            return tonal ? objective.entropyAffinity(a, b) : objective.intervalAffinity(c, a, b);
        };
        double consonance = 0, accents = 0;
        for (int i = 0; i < c.count; ++i) {
            const auto& note = c.notes[size_t(i)];
            const int d = note.pitch, next = c.notes[size_t((i + 1) % c.count)].pitch;
            // A repeated pitch is the most consonant interval but not part of a broken chord.
            const double melodic = d == next ? 0.0 : affinity(d, next);
            const auto chord = objective.chordAt(note.start);
            double sounding = 0;
            int voices = 0;
            for (int j = chord.end; j > chord.begin;) {
                const auto& tone = objective.harmony->notes[size_t(--j)];
                if (chord.time < tone.start + tone.duration) {
                    sounding += affinity(d, tone.pitch);
                    ++voices;
                }
            }
            consonance += voices > 0 ? 0.5 * melodic + 0.5 * sounding / voices : melodic;
            const int weight = composer::metricWeight(note.start, objective.rhythm);
            accents += weight > 0 ? 1.0 - s.syncopation * 0.7 : s.syncopation;
        }
        out.harmonicity = consonance / c.count;
        out.pattern = points(c);
        out.total = 30 * s.consonance * out.harmonicity + out.pattern + 8.0 * accents / c.count;
        return out;
    }
};
} // namespace
std::vector<ScoreTerm> scoreTerms(const Score& score, const Settings& s, bool withChords) {
    if (s.phraseType == 3) {
        const double harmonicity = 30 * s.consonance * score.harmonicity;
        return {{"Harmonicity", harmonicity},
                {"Arpeggio pattern", score.pattern},
                {"Accents", score.total - harmonicity - score.pattern}};
    }
    const double variety = 30 * score.variety, movement = 25 * score.movement;
    if (s.grammar != PitchGrammar::scaleTonic) {
        const double harmonicity = 60 * s.consonance * score.harmonicity, closure = 10 * score.closure;
        return {{"Harmonicity", harmonicity},
                {"Variety", variety},
                {"Movement", movement},
                {"Closure", closure},
                {"Repetition and accents", score.total - harmonicity - variety - movement - closure}};
    }
    const auto w = tonalWeights(withChords);
    const double k = 60 * s.consonance;
    std::vector<ScoreTerm> terms{{"Consonance", k * w.consonance * score.consonance},
                                 {"Hierarchy", k * w.hierarchy * score.hierarchy},
                                 {"Scale motion", k * w.scaleMotion * score.scaleMotion}};
    if (withChords)
        terms.push_back({"Chord tones", k * w.chordTones * score.chordTones});
    terms.push_back({"Closure", tonalClosureWeight * score.closure});
    terms.push_back({"Variety", variety});
    terms.push_back({"Movement", movement});
    double rest = score.total;
    for (const auto& term : terms)
        rest -= term.points;
    terms.push_back({"Repetition and accents", rest});
    return terms;
}
Score evaluate(const Clip& c, const Settings& s, const Clip* harmony) {
    if (c.count == 0 || !valid(c) || !valid(s) || !sameTuning(c.tuning, s.tuning))
        return {};
    if (harmony &&
        (!valid(*harmony) || !sameTuning(c.tuning, harmony->tuning) || c.baseHz != harmony->baseHz))
        return {};
    auto effective = absolute(s);
    effective.numerator = c.numerator;
    effective.denominator = c.denominator;
    effective.groups = c.groups;
    effective.groupCount = c.groupCount;
    effective.groupUnit = c.groupUnit;
    const Objective objective(effective, harmony);
    return effective.phraseType == 3 ? Arpeggio(effective, objective, c.length, c.grid).score(c)
                                     : objective.score(c);
}
Clip generate(const Settings& input, const Clip* parent, const std::atomic<bool>& cancelled,
              const std::function<void(const Stats&)>& progress, std::vector<Clip>* alternatives,
              const Clip* harmony) {
    if (!valid(input) || cancelled.load())
        return {};
    const Settings s = absolute(input);
    if (alternatives)
        alternatives->clear();
    if (harmony && (!valid(*harmony) || !harmony->polyphonic || !sameTuning(s.tuning, harmony->tuning) ||
                    s.baseHz != harmony->baseHz))
        return {};
    const bool useParent = parent && valid(*parent) && !parent->polyphonic && parent->count > 0 &&
                           sameTuning(parent->tuning, s.tuning) && parent->baseHz == s.baseHz;
    if (s.mode == 2 && !useParent)
        return {};
    Settings effective = s;
    if (useParent) {
        effective.bars = 0;
        effective.beats = parent->length;
        effective.numerator = parent->numerator;
        effective.denominator = parent->denominator;
        effective.division = int(std::lround(4.0 / parent->grid));
        effective.groups = parent->groups;
        effective.groupCount = parent->groupCount;
        effective.groupUnit = parent->groupUnit;
    }
    Objective objective(effective, harmony);
    std::mt19937 random(s.seed);
    auto integer = [&](int high) { return int(random() % uint32_t(high)); };
    auto unit = [&] { return double(random()) / 4294967296.0; };
    const int top = s.tuning.divisions * s.octaves;
    const bool arpeggio = s.phraseType == 3;
    std::unique_ptr<Arpeggio> arpeggiator;
    if (arpeggio)
        arpeggiator = std::make_unique<Arpeggio>(effective, objective, phraseLength(effective),
                                                 4.0 / effective.division);
    const Clip* arpeggioRhythm = arpeggio && useParent && (s.lockRhythm || s.mode == 2) ? parent : nullptr;
    auto renderArpeggio = [&](const arp::Pattern& pattern, Clip& c) {
        arp::render(pattern, arpeggiator->space, c,
                    [&](double time, int step) { return arpeggiator->velocity(time, step); }, arpeggioRhythm);
        if (useParent && !arpeggioRhythm)
            arp::keepLocked(c, *parent);
    };
    auto architecture = [&](Clip& c) {
        if (s.phraseType >= 2 || s.lockRhythm || s.mode == 2)
            return;
        const double bar = c.numerator * 4.0 / c.denominator;
        const double cell = std::min(c.length, bar * (s.phraseType == 1 ? 2 : 1));
        for (int i = 0; i < c.count; ++i) {
            auto& n = c.notes[size_t(i)];
            if (n.locked || n.start < cell)
                continue;
            if (s.phraseType == 1 && n.start >= cell && n.start < c.length - cell)
                continue;
            const double local = std::fmod(n.start, cell);
            for (int j = 0; j < i && c.notes[size_t(j)].start < cell; ++j)
                if (std::abs(c.notes[size_t(j)].start - local) < 1e-7) {
                    n.pitch = c.notes[size_t(j)].pitch;
                    break;
                }
        }
    };
    auto mutate = [&](Clip& c, double amount) {
        if (arpeggio) {
            auto pattern = arp::infer(c, arpeggiator->space);
            arp::mutate(pattern, random, float(amount), arpeggiator->targets, arpeggiator->space.steps());
            renderArpeggio(pattern, c);
            return;
        }
        for (int i = 0; i < c.count; ++i)
            if (!c.notes[size_t(i)].locked && unit() < amount) {
                auto& n = c.notes[size_t(i)];
                const int radius = std::max(1, int(s.tuning.divisions * (0.1 + s.motion * 0.65)));
                n.pitch = s.mode == 1     ? 0
                           : unit() < 0.12 ? integer(top + 1)
                                           : std::clamp(n.pitch + integer(radius * 2 + 1) - radius, 0, top);
                n.pitch = paletteDegree(s, n.pitch);
                n.velocity = 78 + integer(35);
            }
        architecture(c);
    };
    composer::Clip source;
    if (useParent) {
        source.length = parent->length;
        source.grid = parent->grid;
        source.numerator = parent->numerator;
        source.denominator = parent->denominator;
        source.groups = parent->groups;
        source.groupCount = parent->groupCount;
        source.groupUnit = parent->groupUnit;
        source.count = parent->count;
        for (int i = 0; i < parent->count; ++i) {
            const auto& n = parent->notes[size_t(i)];
            source.notes[size_t(i)] = {n.start, n.duration, 60, n.velocity, n.locked, 0};
        }
    }
    uint64_t rhythmEvaluations = 0;
    int rhythmGeneration = 0, rhythmGenerations = 0;
    // An arpeggio's rhythm is part of its pattern, so it needs no rhythm planner.
    std::vector<composer::Clip> rhythmic;
    if (!arpeggio)
        rhythmic = composer::generate(rhythmSettings(effective), useParent ? &source : nullptr, cancelled,
                                       {}, [&](const composer::SearchStats& stat) {
                                           rhythmEvaluations = stat.evaluations;
                                           rhythmGeneration = stat.generation;
                                           rhythmGenerations = stat.generations;
                                           if (progress) {
                                               Stats running;
                                               running.rhythmEvaluations = rhythmEvaluations;
                                               running.rhythmGeneration = rhythmGeneration;
                                               running.rhythmGenerations = rhythmGenerations;
                                               progress(running);
                                           }
                                       });
    if (cancelled.load() || (rhythmic.empty() && !arpeggio))
        return {};
    auto freshPitch = [&](const Clip& c, int index, double beat) {
        if (s.mode == 1)
            return 0;
        const auto& vocabulary = objective.vocabulary;
        if (s.grammar == PitchGrammar::scaleTonic) {
            // The first note and some strong beats start on stable degrees; the line then moves
            // by scale steps.
            const bool strong = composer::metricWeight(beat, objective.rhythm) > 0;
            if (index == 0 || (strong && unit() < 0.3)) {
                // Over chords most of these notes are chord tones.
                if (objective.harmony && objective.harmony->count > 0 && unit() < 0.6) {
                    const auto chord = objective.chordAt(beat);
                    std::array<int, 16> tones{};
                    int count = 0;
                    for (int j = chord.begin; j < chord.end && count < 16; ++j) {
                        const auto& tone = objective.harmony->notes[size_t(j)];
                        if (chord.time < tone.start + tone.duration)
                            tones[size_t(count++)] = tone.pitch % vocabulary.n;
                    }
                    if (count > 0)
                        return std::min(top, integer(s.octaves) * vocabulary.n + tones[size_t(integer(count))]);
                }
                double total = 0;
                for (int i = 0; i < vocabulary.size; ++i)
                    total += std::pow(objective.stability[size_t(vocabulary.steps[size_t(i)])], 2.0) + 1e-3;
                double pick = unit() * total;
                int step = vocabulary.steps[size_t(vocabulary.size - 1)];
                for (int i = 0; i < vocabulary.size; ++i) {
                    pick -= std::pow(objective.stability[size_t(vocabulary.steps[size_t(i)])], 2.0) + 1e-3;
                    if (pick <= 0) {
                        step = vocabulary.steps[size_t(i)];
                        break;
                    }
                }
                return std::min(top, integer(s.octaves) * vocabulary.n + step);
            }
            if (unit() < 0.8) {
                const int previous = paletteDegree(s, c.notes[size_t(index - 1)].pitch);
                const int rank = previous / vocabulary.n * vocabulary.size +
                                 vocabulary.rank[size_t(previous % vocabulary.n)];
                const int stride = unit() < s.motion * 0.5 ? 2 : 1;
                const int delta = integer(2) ? stride : -stride;
                const int next = std::clamp(rank + delta, 0, vocabulary.size * s.octaves);
                return (next / vocabulary.size) * vocabulary.n + vocabulary.steps[size_t(next % vocabulary.size)];
            }
            return paletteDegree(s, integer(top + 1));
        }
        if (s.grammar == PitchGrammar::scaleSteps && index > 0 && unit() < 0.8) {
            const int previous = paletteDegree(s, c.notes[size_t(index - 1)].pitch);
            const int rank = previous / vocabulary.n * vocabulary.size +
                             vocabulary.rank[size_t(previous % vocabulary.n)];
            const int stride = unit() < s.motion * 0.5 ? 2 : 1;
            const int delta = integer(2) ? stride : -stride;
            const int next = std::clamp(rank + delta, 0, vocabulary.size * s.octaves);
            return (next / vocabulary.size) * vocabulary.n + vocabulary.steps[size_t(next % vocabulary.size)];
        }
        if (s.grammar == PitchGrammar::harmonicSeries && unit() < 0.75) {
            const int slot = integer(PitchVocabulary::chordSlots);
            const int root = objective.chordAt(beat).root;
            return integer(s.octaves) * vocabulary.n + vocabulary.chordDegree(root, slot);
        }
        return paletteDegree(s, integer(top + 1));
    };
    auto fresh = [&](int index) {
        Clip c;
        c.tuning = s.tuning;
        c.baseHz = s.baseHz;
        c.length = phraseLength(effective);
        c.seed = s.seed;
        copyMeter(c, effective);
        if (arpeggio) {
            renderArpeggio(arp::randomPattern(random, arpeggiator->targets, arpeggiator->space.steps()), c);
            return c;
        }
        const auto& r = rhythmic[size_t(index) % rhythmic.size()];
        c.count = r.count;
        for (int i = 0; i < r.count; ++i) {
            const auto& n = r.notes[size_t(i)];
            c.notes[size_t(i)] = {n.start, n.duration, freshPitch(c, i, n.start), n.velocity, n.locked};
            if (useParent)
                for (int j = 0; j < parent->count; ++j)
                    if (std::abs(parent->notes[size_t(j)].start - n.start) < 1e-8 &&
                        (n.locked || s.lockRhythm || s.mode == 2)) {
                        c.notes[size_t(i)] = parent->notes[size_t(j)];
                        break;
                    }
        }
        architecture(c);
        return c;
    };
    struct Individual {
        Clip clip;
        Score score;
    };
    std::vector<Individual> population(size_t(s.population)), next(size_t(s.population));
    Stats stats;
    stats.rhythmEvaluations = rhythmEvaluations;
    stats.rhythmGeneration = rhythmGeneration;
    stats.rhythmGenerations = rhythmGenerations;
    auto assess = [&](Individual& item) {
        // Arpeggio pitches are chord tones, which may lie outside the palette when chords borrow them.
        for (int i = 0; i < item.clip.count && !arpeggio; ++i)
            if (!item.clip.notes[size_t(i)].locked)
                item.clip.notes[size_t(i)].pitch = paletteDegree(s, item.clip.notes[size_t(i)].pitch);
        if (s.mode == 1)
            for (int i = 0; i < item.clip.count; ++i)
                if (!item.clip.notes[size_t(i)].locked)
                    item.clip.notes[size_t(i)].pitch = 0;
        item.score = arpeggio ? arpeggiator->score(item.clip) : objective.score(item.clip);
        ++stats.evaluations;
    };
    for (int i = 0; i < s.population; ++i) {
        if (cancelled.load())
            return {};
        auto& item = population[size_t(i)];
        // An arpeggio evolves from the parent's pattern.
        item.clip = useParent && (i == 0 || s.lockRhythm || s.mode == 2 || arpeggio) ? *parent : fresh(i);
        if (useParent && i > 0)
            mutate(item.clip, s.mutation);
        assess(item);
    }
    auto sort = [&] {
        std::stable_sort(population.begin(), population.end(), [](const Individual& a, const Individual& b) {
            return a.score.total > b.score.total;
        });
    };
    // Retain evaluated, distinct proposals before tournament selection converges.
    std::vector<Individual> archive;
    auto remember = [&] {
        if (!alternatives) return;
        for (int i = 0; i < std::min(4, s.population); ++i) {
            const auto& candidate = population[size_t(i)];
            auto near = std::find_if(archive.begin(), archive.end(), [&](const Individual& previous) {
                return musicalSimilarity(previous.clip, candidate.clip) > .9;
            });
            if (near != archive.end()) {
                if (candidate.score.total > near->score.total) *near = candidate;
            } else if (archive.size() < 64)
                archive.push_back(candidate);
            else {
                auto worst = std::min_element(archive.begin(), archive.end(), [](const Individual& a, const Individual& b) {
                    return a.score.total < b.score.total;
                });
                if (candidate.score.total > worst->score.total) *worst = candidate;
            }
        }
    };
    sort();
    remember();
    stats.initialBest = population[0].score.total;
    stats.best = population[0].score;
    if (progress)
        progress(stats);
    for (int g = 0; g < s.generations; ++g) {
        next[0] = population[0];
        auto tournament = [&]() -> const Clip& {
            int best = integer(s.population);
            for (int j = 0; j < 2; ++j) {
                const int candidate = integer(s.population);
                if (population[size_t(candidate)].score.total > population[size_t(best)].score.total)
                    best = candidate;
            }
            return population[size_t(best)].clip;
        };
        for (int i = 1; i < s.population; ++i) {
            if (cancelled.load())
                return {};
            auto& child = next[size_t(i)];
            child.clip = tournament();
            const auto& mate = tournament();
            const int split = integer(std::max(1, child.clip.count));
            if (unit() < s.crossover && mate.count > 0) {
                if (arpeggio)
                    renderArpeggio(arp::cross(arp::infer(child.clip, arpeggiator->space),
                                              arp::infer(mate, arpeggiator->space), random),
                                   child.clip);
                else
                    for (int j = split; j < child.clip.count; ++j)
                        if (!child.clip.notes[size_t(j)].locked && s.mode != 1)
                            child.clip.notes[size_t(j)].pitch = mate.notes[size_t(j % mate.count)].pitch;
            }
            mutate(child.clip, s.mutation);
            assess(child);
        }
        population.swap(next);
        sort();
        if ((g + 1) % 8 == 0) remember();
        stats.generation = g + 1;
        stats.best = population[0].score;
        if (progress)
            progress(stats);
    }
    if (cancelled.load())
        return {};
    auto result = population[0].clip;
    result.seed = s.seed;
    if (alternatives) {
        const double minimumScore = population[0].score.total - std::max(8.0, std::abs(population[0].score.total) * .15);
        for (const auto& candidate : archive)
            if (candidate.score.total >= minimumScore)
                population.push_back(candidate);
        sort();
        std::vector<bool> used(population.size(), false);
        for (int slot = 0; slot < std::min(slotCount, s.population); ++slot) {
            int choice = -1;
            double leastSimilarity = 2;
            for (int i = 0; i < int(population.size()); ++i) {
                if (used[size_t(i)]) continue;
                double closest = 0;
                for (const auto& prior : *alternatives)
                    closest = std::max(closest, musicalSimilarity(prior, population[size_t(i)].clip));
                if (closest < 0.85) { choice = i; break; }
                if (closest < leastSimilarity) { choice = i; leastSimilarity = closest; }
            }
            used[size_t(choice)] = true;
            auto c = population[size_t(choice)].clip;
            c.seed = s.seed;
            alternatives->push_back(std::move(c));
        }
    }
    return result;
}

double musicalSimilarity(const Clip& a, const Clip& b) {
    if (a.count <= 0 || b.count <= 0 || a.count > maxEvents || b.count > maxEvents ||
        !std::isfinite(a.length) || !std::isfinite(b.length) || a.length <= 0 || b.length <= 0 ||
        !valid(a.tuning) || !valid(b.tuning) || !sameTuning(a.tuning, b.tuning))
        return 0;
    const int samples = std::min(32, std::max(a.count, b.count));
    double distance = 0;
    for (int i = 0; i < samples; ++i) {
        const auto& x = a.notes[size_t(i * (a.count - 1) / std::max(1, samples - 1))];
        const auto& y = b.notes[size_t(i * (b.count - 1) / std::max(1, samples - 1))];
        const double contour = std::abs((cents(a.tuning, x.pitch) - cents(a.tuning, a.notes[0].pitch)) -
                                        (cents(b.tuning, y.pitch) - cents(b.tuning, b.notes[0].pitch))) / 600.0;
        distance += std::min(2.0, contour) + 4 * std::abs(x.start / a.length - y.start / b.length) +
                    std::abs(x.duration / a.length - y.duration / b.length);
    }
    return std::exp(-2 * distance / samples);
}

namespace {
// Rule 3 chords (D14). The Colour slider moves the preference from triads to sevenths and the
// neutral triad, and admits a template with one tone outside the scale (fully at 100 %).
double templatePreference(const char* id, double colour) {
    struct Preference {
        const char* id;
        double plain, colourful;
    };
    static constexpr Preference table[]{{"maj", 1, 0.7},   {"min", 1, 0.7},   {"sub", 0.8, 0.8},
                                        {"sup", 0.8, 0.8}, {"sus4", 0.5, 0.6}, {"sus2", 0.4, 0.6},
                                        {"h7", 0.3, 1},    {"maj7", 0.2, 0.9}, {"m7", 0.3, 0.9},
                                        {"neu", 0.2, 0.8}};
    for (const auto& p : table)
        if (std::string_view(p.id) == id)
            return p.plain + colour * (p.colourful - p.plain);
    return 0; // the bare fifth is not a chord of rule 3
}
struct TemplateChords {
    struct Shape {
        int root = 0, type = 0, count = 0;
        std::array<int, 5> steps{};
        double quality = 0;
        bool suspended = false; // sus2 and sus4: the same tones on roots a fifth apart
        bool outside = false;   // one tone outside the scale (Colour)
    };
    int n = 0;
    bool active = false;
    std::vector<std::vector<Shape>> byRoot; // octave-relative root degree -> its templates
    std::vector<int> roots;                 // scale degrees with at least one template, ascending
    TemplateChords(const Settings& s, const ChordSettings& cs) : n(s.tuning.divisions), byRoot(size_t(n)) {
        if (s.grammar != PitchGrammar::scaleTonic || cs.voices < 3)
            return;
        std::array<bool, pitch::maxDegrees> inScale{};
        for (int d = 0; d < n; ++d)
            inScale[size_t(d)] = s.paletteCount == 0;
        for (int i = 0; i < s.paletteCount; ++i)
            inScale[size_t(s.palette[size_t(i)])] = true;
        // sus2 and sus4 count as one type: C sus2 has the tones of G sus4.
        std::vector<bool> typesInScale(pitch::chordTemplates().size() + 1);
        const auto isSus = [](int type) {
            const std::string_view id = pitch::chordTemplates()[size_t(type)].id;
            return id == "sus2" || id == "sus4";
        };
        int rootsInScale = 0;
        for (int root = 0; root < n; ++root) {
            if (!inScale[size_t(root)])
                continue;
            bool complete = false;
            for (const auto& shape : pitch::chordShapes(s.tuning, root)) {
                const double preference =
                    templatePreference(pitch::chordTemplates()[size_t(shape.type)].id, cs.colour);
                if (shape.count < 3 || shape.count > cs.voices || preference <= 0)
                    continue;
                int outside = 0, pairs = 0;
                double consonance = 0;
                for (int i = 0; i < shape.count; ++i) {
                    outside += !inScale[size_t((root + shape.steps[size_t(i)]) % n)];
                    for (int j = i + 1; j < shape.count; ++j, ++pairs)
                        consonance += pitch::harmonicConsonance(cents(s.tuning, root + shape.steps[size_t(j)]) -
                                                                cents(s.tuning, root + shape.steps[size_t(i)]));
                }
                const double scaleFit = outside == 0 ? 1.0 : outside == 1 ? cs.colour : 0.0;
                if (scaleFit <= 0)
                    continue;
                Shape out;
                out.root = root;
                out.type = shape.type;
                out.count = shape.count;
                out.steps = shape.steps;
                out.quality = preference * scaleFit * (0.7 + 0.3 * consonance / pairs) *
                              (1 - 0.3 * shape.errorCents / pitch::chordToleranceCents);
                out.suspended = isSus(shape.type);
                out.outside = outside > 0;
                byRoot[size_t(root)].push_back(out);
                if (outside == 0) {
                    complete = true;
                    typesInScale[out.suspended ? pitch::chordTemplates().size() : size_t(shape.type)] = true;
                }
            }
            if (!byRoot[size_t(root)].empty())
                roots.push_back(root);
            rootsInScale += complete;
        }
        active = rootsInScale >= 3 && std::count(typesInScale.begin(), typesInScale.end(), true) >= 2;
    }
    // The best template whose tones are exactly the degree classes of notes [begin, end), rooted on
    // one of them (or on `root` only); nullptr if none.
    const Shape* match(const Clip& c, int begin, int end, int root = -1) const {
        std::array<bool, pitch::maxDegrees> classes{};
        int distinct = 0;
        for (int i = begin; i < end; ++i) {
            auto& seen = classes[size_t(c.notes[size_t(i)].pitch % n)];
            distinct += !seen;
            seen = true;
        }
        const Shape* best = nullptr;
        for (int candidate = 0; candidate < n; ++candidate) {
            if (!classes[size_t(candidate)] || (root >= 0 && candidate != root))
                continue;
            for (const auto& shape : byRoot[size_t(candidate)]) {
                bool all = shape.count == distinct;
                for (int i = 0; all && i < shape.count; ++i)
                    all = classes[size_t((candidate + shape.steps[size_t(i)]) % n)];
                if (all && (!best || shape.quality > best->quality))
                    best = &shape;
            }
        }
        return best;
    }
};
struct ChordObjective {
    const Settings& s;
    const ChordSettings& cs;
    Objective intervals;
    TemplateChords templates;
    ChordObjective(const Settings& settings, const ChordSettings& chords)
        : s(settings), cs(chords), intervals(settings), templates(settings, chords) {}
    Score score(const Clip& c) const {
        Score result;
        if (c.count == 0)
            return result;
        int groups = 0, pairs = 0, changes = 0, previous = -1, previousCount = 0;
        double affinity = 0, grammarFit = 0, movement = 0, registerCost = 0, closePairs = 0, spanCost = 0;
        std::array<bool, pitch::maxDegrees> classes{};
        for (int begin = 0; begin < c.count;) {
            int end = begin + 1;
            while (end < c.count && c.notes[size_t(end)].start == c.notes[size_t(begin)].start)
                ++end;
            if (templates.active) {
                const auto* shape = templates.match(c, begin, end);
                grammarFit += shape ? shape->quality : 0.0;
            } else if (s.grammar != PitchGrammar::ratioAffinity)
                grammarFit += intervals.vocabulary.chordFit(c, begin, end).second;
            const int tones = end - begin;
            double mean = 0;
            for (int i = begin; i < end; ++i) {
                const int d = c.notes[size_t(i)].pitch;
                classes[size_t(d % c.tuning.divisions)] = true;
                mean += intervals.heights[size_t(d)];
                for (int j = i + 1; j < end; ++j) {
                    affinity += s.grammar == PitchGrammar::scaleTonic
                                    ? intervals.entropyAffinity(d, c.notes[size_t(j)].pitch)
                                    : intervals.intervalAffinity(c, d, c.notes[size_t(j)].pitch);
                    const double distance =
                        intervals.heights[size_t(c.notes[size_t(j)].pitch)] - intervals.heights[size_t(d)];
                    closePairs += std::max(0.0, (90.0 - distance) / 90.0);
                    ++pairs;
                }
                if (previous >= 0) {
                    const int old = c.notes[size_t(previous + std::min(i - begin, previousCount - 1))].pitch;
                    movement +=
                        std::abs(intervals.heights[size_t(d)] - intervals.heights[size_t(old)]) / 1200.0;
                }
            }
            registerCost += std::abs(mean / tones / 1200.0 - s.octaves * (0.25 + 0.5 * cs.brightness));
            const double span = (intervals.heights[size_t(c.notes[size_t(end - 1)].pitch)] -
                                 intervals.heights[size_t(c.notes[size_t(begin)].pitch)]) /
                                1200.0;
            const double spanTarget = cs.voicing == 0   ? 0.45 + 0.4 * cs.colour
                                      : cs.voicing == 1 ? 1.0 + 0.8 * cs.colour
                                                        : 0.65 + 0.6 * cs.colour;
            spanCost += std::abs(span - spanTarget);
            if (previous >= 0) {
                bool changed = previousCount != tones;
                for (int i = 0; i < std::min(previousCount, tones); ++i)
                    changed |= c.notes[size_t(previous + i)].pitch != c.notes[size_t(begin + i)].pitch;
                changes += changed;
            }
            previous = begin;
            previousCount = tones;
            ++groups;
            begin = end;
        }
        const int unique = int(std::count(classes.begin(), classes.end(), true));
        result.harmonicity = affinity / std::max(1, pairs);
        if (s.grammar != PitchGrammar::ratioAffinity)
            result.harmonicity = 0.2 * result.harmonicity + 0.8 * grammarFit / groups;
        result.variety =
            std::exp(-std::abs(double(changes) / std::max(1, groups - 1) - (0.2 + 0.8 * cs.originality))) *
            std::min(1.0, double(unique) / std::min(c.tuning.divisions, 2 + cs.voices));
        const double movementTarget = 0.02 + (cs.voicing == 2 ? 0.15 : 0.6) * cs.originality;
        result.movement =
            std::exp(-3 * std::abs(movement / std::max(1, c.count - previousCount) - movementTarget));
        const int last = c.notes[size_t(previous)].pitch;
        bool tonicInLast = false;
        for (int i = previous; i < c.count; ++i)
            tonicInLast |= c.notes[size_t(i)].pitch % c.tuning.divisions == s.tonic;
        // Rule 3 with templates resolves to a chord on the tonic; the tonic as a chord tone counts half.
        result.closure = templates.active && cs.resolve
                             ? (templates.match(c, previous, c.count, s.tonic) ? 1.0 : tonicInLast ? 0.5 : 0.0)
                         : cs.resolve ? (last % c.tuning.divisions == s.tonic ? 1.0 : 0.0)
                         : s.grammar == PitchGrammar::scaleTonic ? intervals.entropyAffinity(c.notes[0].pitch, last)
                                                                 : intervals.intervalAffinity(c, c.notes[0].pitch, last);
        result.total = (50 + 50 * s.consonance) * result.harmonicity + 30 * result.variety +
                       24 * result.movement + 15 * result.closure - 15 * registerCost / groups -
                       (20 - 12 * cs.colour) * closePairs / std::max(1, pairs) - 12 * spanCost / groups;
        return result;
    }
};
} // namespace
Score evaluateChords(const Clip& c, const Settings& s, const ChordSettings& cs) {
    if (c.count == 0 || !valid(c) || !c.polyphonic || !valid(s) || !valid(cs) || !sameTuning(c.tuning, s.tuning))
        return {};
    const Settings effective = absolute(s);
    return ChordObjective(effective, cs).score(c);
}
Clip generateChords(const Settings& input, const ChordSettings& cs, const std::atomic<bool>& cancelled,
                    const std::function<void(const Stats&)>& progress) {
    if (!valid(input) || !valid(cs) || cancelled.load())
        return {};
    const Settings s = absolute(input);
    Clip base;
    base.tuning = s.tuning;
    base.baseHz = s.baseHz;
    base.seed = s.seed;
    base.polyphonic = true;
    base.length = cs.bars > 0 ? cs.bars * s.numerator * 4.0 / s.denominator : phraseLength(s);
    if (base.length < 0.125 || base.length > 128)
        return {};
    copyMeter(base, s);
    const int top = s.tuning.divisions * s.octaves;
    std::vector<int> allowed;
    for (int degree = 0; degree <= top; ++degree)
        if (paletteDegree(s, degree) == degree)
            allowed.push_back(degree);
    const int voices = std::min(cs.voices, int(allowed.size()));
    const double bar = s.numerator * 4.0 / s.denominator;
    std::vector<std::pair<double, double>> cells;
    std::array<int, 16> groups = s.groups;
    int groupCount = s.groupCount, unit = s.groupUnit;
    if (groupCount == 0)
        composer::defaultGrouping(s.numerator, s.denominator, groups, groupCount, unit);
    for (double start = 0; start < base.length - 1e-8;) {
        double duration = cs.rhythm == 0 ? bar
                          : cs.rhythm == 1
                              ? bar * 0.5
                              : groups[cells.size() % size_t(std::max(1, groupCount))] * 4.0 / unit;
        if (cs.rhythmShape != 0 && cs.rhythm != 2)
            duration *= ((cells.size() % 2 == 0) == (cs.rhythmShape == 1)) ? 1.5 : 0.5;
        duration = std::min(duration, base.length - start);
        if (cells.size() >= 64 || (cells.size() + 1) * size_t(voices) > maxEvents)
            return {};
        cells.push_back({start, duration});
        start += duration;
    }
    for (const auto& cell : cells)
        for (int v = 0; v < voices; ++v)
            base.notes[size_t(base.count++)] = {cell.first, cell.second, v, 92, false};
    std::mt19937 random(s.seed);
    auto integer = [&](int count) { return int(random() % uint32_t(std::max(1, count))); };
    auto unitRandom = [&] { return double(random()) / 4294967296.0; };
    ChordObjective objective(s, cs);
    auto repairChord = [&](Clip& c, int begin) {
        std::array<bool, pitch::maxDegrees * 3 + 1> used{};
        std::array<bool, pitch::maxDegrees> classes{};
        for (int v = 0; v < voices; ++v) {
            auto& n = c.notes[size_t(begin + v)];
            n.pitch = std::clamp(n.pitch, 0, top);
            if (s.paletteCount > 0) {
                int best = -1;
                double distance = 1e9;
                for (int candidate : allowed) {
                    if (used[size_t(candidate)] ||
                        (voices <= s.paletteCount && classes[size_t(candidate % s.tuning.divisions)]))
                        continue;
                    const double delta = s.tuning.rational
                        ? std::abs(objective.intervals.heights[size_t(candidate)] -
                                   objective.intervals.heights[size_t(n.pitch)])
                        : std::abs(candidate - n.pitch);
                    if (delta < distance) {
                        best = candidate;
                        distance = delta;
                    }
                }
                n.pitch = best;
            } else
                while (used[size_t(n.pitch)] ||
                       (voices <= s.tuning.divisions && classes[size_t(n.pitch % s.tuning.divisions)]))
                    n.pitch = (n.pitch + 1) % (top + 1);
            used[size_t(n.pitch)] = true;
            classes[size_t(n.pitch % s.tuning.divisions)] = true;
        }
        if (cs.resolve && begin + voices == c.count && !used[size_t(s.tonic)]) {
            int target = begin;
            for (int v = 0; v < voices; ++v)
                if (c.notes[size_t(begin + v)].pitch % s.tuning.divisions == s.tonic)
                    target = begin + v;
            c.notes[size_t(target)].pitch = s.tonic;
        }
        std::sort(c.notes.begin() + begin, c.notes.begin() + begin + voices,
                  [](const composer::Note& a, const composer::Note& b) { return a.pitch < b.pitch; });
    };
    // Rule 3 with templates (D14). Chords are always templates: a search step changes a root, a
    // type or one voice, and the voices then move onto the template.
    const auto& templates = objective.templates;
    const auto& heights = objective.intervals.heights;
    const int n = s.tuning.divisions;
    using Shape = TemplateChords::Shape;
    // Common tones stay; each missing tone takes the voice that reaches it most closely; the
    // other voices double the nearest template tone.
    auto realize = [&](Clip& c, int begin, const Shape& shape) {
        std::array<int, 6> pitch{}, order{};
        std::array<bool, 6> placed{};
        std::array<bool, 5> covered{};
        std::array<int, 5> tones{};
        std::array<bool, pitch::maxDegrees * 3 + 1> used{};
        for (int i = 0; i < shape.count; ++i)
            tones[size_t(i)] = (shape.root + shape.steps[size_t(i)]) % n;
        for (int v = 0; v < voices; ++v) {
            pitch[size_t(v)] = std::clamp(c.notes[size_t(begin + v)].pitch, 0, top);
            order[size_t(v)] = v;
        }
        std::sort(order.begin(), order.begin() + voices,
                  [&](int a, int b) { return pitch[size_t(a)] < pitch[size_t(b)]; });
        for (int k = 0; k < voices; ++k) {
            const int v = order[size_t(k)], p = pitch[size_t(v)];
            for (int i = 0; i < shape.count; ++i)
                if (!covered[size_t(i)] && !used[size_t(p)] && p % n == tones[size_t(i)]) {
                    covered[size_t(i)] = placed[size_t(v)] = used[size_t(p)] = true;
                    break;
                }
        }
        auto distance = [&](int a, int b) {
            return b < 0 ? 1e9 : std::abs(heights[size_t(a)] - heights[size_t(b)]);
        };
        // The free pitch of a degree class nearest to `from`; -1 if every one is taken.
        auto nearest = [&](int from, int degreeClass) {
            int best = -1;
            for (int d = degreeClass; d <= top; d += n)
                if (!used[size_t(d)] && distance(from, d) < distance(from, best))
                    best = d;
            return best;
        };
        for (int i = 0; i < shape.count; ++i) {
            if (covered[size_t(i)])
                continue;
            int voice = -1, target = -1;
            for (int v = 0; v < voices; ++v) {
                if (placed[size_t(v)])
                    continue;
                const int candidate = nearest(pitch[size_t(v)], tones[size_t(i)]);
                if (candidate >= 0 &&
                    (voice < 0 || distance(pitch[size_t(v)], candidate) < distance(pitch[size_t(voice)], target))) {
                    voice = v;
                    target = candidate;
                }
            }
            if (voice < 0)
                break;
            pitch[size_t(voice)] = target;
            placed[size_t(voice)] = used[size_t(target)] = covered[size_t(i)] = true;
        }
        for (int v = 0; v < voices; ++v) {
            if (placed[size_t(v)])
                continue;
            int target = -1;
            for (int i = 0; i < shape.count; ++i) {
                const int candidate = nearest(pitch[size_t(v)], tones[size_t(i)]);
                if (candidate >= 0 && distance(pitch[size_t(v)], candidate) < distance(pitch[size_t(v)], target))
                    target = candidate;
            }
            // Every pitch of the template in range is taken (one octave, many voices).
            for (int d = 0; target < 0 && d <= top; ++d)
                if (!used[size_t(d)])
                    target = nearest(pitch[size_t(v)], d % n);
            pitch[size_t(v)] = target;
            placed[size_t(v)] = used[size_t(target)] = true;
        }
        for (int v = 0; v < voices; ++v)
            c.notes[size_t(begin + v)].pitch = pitch[size_t(v)];
        std::sort(c.notes.begin() + begin, c.notes.begin() + begin + voices,
                  [](const composer::Note& a, const composer::Note& b) { return a.pitch < b.pitch; });
    };
    // The template nearest to the current voices: fewest voices to move, then the best quality.
    auto nearestShape = [&](const Clip& c, int begin, int onlyRoot) -> const Shape& {
        std::array<bool, pitch::maxDegrees> classes{};
        int bass = c.notes[size_t(begin)].pitch;
        for (int v = 0; v < voices; ++v) {
            classes[size_t(c.notes[size_t(begin + v)].pitch % n)] = true;
            bass = std::min(bass, c.notes[size_t(begin + v)].pitch);
        }
        const Shape* best = nullptr;
        int bestCost = 0;
        // A resolution keeps to the scale and is not suspended, when the tonic has such a template.
        bool stableOnly = false;
        if (onlyRoot >= 0)
            for (const auto& shape : templates.byRoot[size_t(onlyRoot)])
                stableOnly |= !shape.suspended && !shape.outside;
        auto consider = [&](int root) {
            for (const auto& shape : templates.byRoot[size_t(root)]) {
                if (stableOnly && (shape.suspended || shape.outside))
                    continue;
                std::array<bool, pitch::maxDegrees> tone{};
                int cost = 0;
                for (int i = 0; i < shape.count; ++i) {
                    const int d = (root + shape.steps[size_t(i)]) % n;
                    tone[size_t(d)] = true;
                    cost += !classes[size_t(d)];
                }
                for (int v = 0; v < voices; ++v)
                    cost += !tone[size_t(c.notes[size_t(begin + v)].pitch % n)];
                if (!best || cost < bestCost || (cost == bestCost && shape.quality > best->quality)) {
                    best = &shape;
                    bestCost = cost;
                }
            }
        };
        if (onlyRoot >= 0)
            consider(onlyRoot);
        else
            for (int root : templates.roots)
                if (classes[size_t(root)])
                    consider(root);
        if (!best) {
            // No voice is on a chord root: the root nearest the bass.
            auto gap = [&](int root) {
                const int d = std::abs(root - bass % n);
                return std::min(d, n - d);
            };
            int root = templates.roots.front();
            for (int candidate : templates.roots)
                if (gap(candidate) < gap(root))
                    root = candidate;
            consider(root);
        }
        return *best;
    };
    auto randomShape = [&](int root) -> const Shape& {
        const auto& shapes = templates.byRoot[size_t(root)];
        double total = 0;
        for (const auto& shape : shapes)
            total += shape.quality;
        double pick = unitRandom() * total;
        for (const auto& shape : shapes)
            if ((pick -= shape.quality) <= 0)
                return shape;
        return shapes.back();
    };
    // With Resolve the last chord stands on the tonic; without a template there, the tonic joins
    // the chord as in the older rules.
    auto templateRepair = [&](Clip& c, int begin) {
        const bool last = cs.resolve && begin + voices == c.count;
        const bool onTonic = last && !templates.byRoot[size_t(s.tonic)].empty();
        realize(c, begin, nearestShape(c, begin, onTonic ? s.tonic : -1));
        if (last && !onTonic)
            repairChord(c, begin);
    };
    struct Individual {
        Clip clip;
        Score score;
    };
    std::vector<Individual> population(size_t(s.population)), next(size_t(s.population));
    Stats stats;
    auto assess = [&](Individual& c) {
        c.score = objective.score(c.clip);
        ++stats.evaluations;
    };
    for (auto& individual : population) {
        if (cancelled.load())
            return {};
        individual.clip = base;
        for (int begin = 0; begin < base.count && templates.active; begin += voices) {
            const int root = templates.roots[size_t(integer(int(templates.roots.size())))];
            const auto& shape = randomShape(root);
            const int bass = root + n * integer(std::max(1, s.octaves));
            for (int v = 0; v < voices; ++v)
                individual.clip.notes[size_t(begin + v)].pitch =
                    std::min(top, bass + shape.steps[size_t(v % shape.count)] + n * (v / shape.count));
            realize(individual.clip, begin, shape);
            if (cs.resolve && begin + voices == base.count)
                templateRepair(individual.clip, begin);
        }
        for (int begin = 0; begin < base.count && !templates.active; begin += voices) {
            const int root = integer(std::max(1, top - voices + 2));
            const bool useGrammar = s.grammar != PitchGrammar::ratioAffinity && unitRandom() < 0.8;
            const int placedRoot = paletteDegree(s, root);
            for (int v = 0; v < voices; ++v) {
                if (useGrammar) {
                    const int localRoot = placedRoot % s.tuning.divisions;
                    const int tone = objective.intervals.vocabulary.chordDegree(localRoot, v);
                    int degree = placedRoot + (tone - localRoot + s.tuning.divisions) % s.tuning.divisions;
                    if (degree > top)
                        degree -= s.tuning.divisions;
                    individual.clip.notes[size_t(begin + v)].pitch = degree;
                    continue;
                }
                const int span =
                    cs.voicing == 0 ? std::min(top - root + 1, s.tuning.divisions + 1) : top - root + 1;
                individual.clip.notes[size_t(begin + v)].pitch = root + integer(span);
            }
            repairChord(individual.clip, begin);
        }
        assess(individual);
    }
    auto sort = [&] {
        std::stable_sort(population.begin(), population.end(), [](const Individual& a, const Individual& b) {
            return a.score.total > b.score.total;
        });
    };
    sort();
    stats.initialBest = population[0].score.total;
    stats.best = population[0].score;
    if (progress)
        progress(stats);
    for (int generation = 0; generation < s.generations; ++generation) {
        next[0] = population[0];
        auto parent = [&]() -> const Clip& {
            int best = integer(s.population);
            for (int k = 0; k < 2; ++k) {
                const int candidate = integer(s.population);
                if (population[size_t(candidate)].score.total > population[size_t(best)].score.total)
                    best = candidate;
            }
            return population[size_t(best)].clip;
        };
        for (int i = 1; i < s.population; ++i) {
            if (cancelled.load())
                return {};
            auto& child = next[size_t(i)];
            child.clip = parent();
            const auto& mate = parent();
            if (templates.active) {
                // Whole chords cross over; a mutation moves the root a scale step or two, picks
                // another type on the same root or moves one voice by an octave. Parents hold
                // repaired chords only, so only a mutated chord needs a repair.
                const int cellCount = int(cells.size());
                for (int cell = integer(cellCount); cell < cellCount; ++cell)
                    if (unitRandom() < s.crossover)
                        for (int v = 0; v < voices; ++v)
                            child.clip.notes[size_t(cell * voices + v)].pitch =
                                mate.notes[size_t(cell * voices + v)].pitch;
                for (int begin = 0; begin < child.clip.count; begin += voices) {
                    if (unitRandom() < s.mutation) {
                        const auto& current = nearestShape(child.clip, begin, -1);
                        const double kind = unitRandom();
                        if (kind < 0.45) {
                            const auto& roots = templates.roots;
                            const int size = int(roots.size());
                            const int index =
                                int(std::find(roots.begin(), roots.end(), current.root) - roots.begin());
                            const int step = 1 + integer(2);
                            const int root = roots[size_t((index + (integer(2) ? step : size - step % size)) % size)];
                            const Shape* same = nullptr;
                            for (const auto& shape : templates.byRoot[size_t(root)])
                                if (shape.type == current.type)
                                    same = &shape;
                            realize(child.clip, begin, same ? *same : randomShape(root));
                        } else if (kind < 0.8) {
                            realize(child.clip, begin, randomShape(current.root));
                        } else {
                            auto& note = child.clip.notes[size_t(begin + integer(voices))];
                            const int moved = note.pitch + (integer(2) ? n : -n);
                            if (moved >= 0 && moved <= top)
                                note.pitch = moved;
                        }
                        templateRepair(child.clip, begin);
                    }
                }
                assess(child);
                continue;
            }
            const int split = integer(int(cells.size())) * voices;
            for (int n = 0; n < child.clip.count; ++n) {
                if (n >= split && unitRandom() < s.crossover)
                    child.clip.notes[size_t(n)].pitch = mate.notes[size_t(n)].pitch;
                if (unitRandom() < s.mutation) {
                    const int radius = std::max(1, int(s.tuning.divisions * (0.1 + cs.originality * 0.7)));
                    child.clip.notes[size_t(n)].pitch += integer(radius * 2 + 1) - radius;
                }
            }
            for (int begin = 0; begin < child.clip.count; begin += voices)
                repairChord(child.clip, begin);
            assess(child);
        }
        population.swap(next);
        sort();
        stats.generation = generation + 1;
        stats.best = population[0].score;
        if (progress)
            progress(stats);
    }
    return cancelled.load() ? Clip{} : population[0].clip;
}
Clip revoiceChords(const Clip& original, const Settings& s, const ChordSettings& cs) {
    if (!valid(original) || !original.polyphonic || !valid(s) || !valid(cs))
        return {};
    Clip result = original;
    const int n = result.tuning.divisions, top = n * s.octaves;
    const double range = s.octaves * 1200.0;
    std::array<double, 6> previous{};
    bool hasPrevious = false;
    for (int begin = 0; begin < result.count;) {
        int end = begin + 1;
        while (end < result.count && result.notes[size_t(end)].start == result.notes[size_t(begin)].start)
            ++end;
        std::array<bool, pitch::maxDegrees * 3 + 1> used{};
        for (int v = 0; v < end - begin; ++v) {
            const int pitchClass = original.notes[size_t(begin + v)].pitch % n;
            int best = original.notes[size_t(begin + v)].pitch;
            double cost = 1e9;
            const double centre = cs.voicing == 1 ? range * (v % 2 == 0 ? 0.3 : 0.8)
                                  : cs.voicing == 2 && hasPrevious && v < 6
                                      ? previous[size_t(v)]
                                      : range * (0.25 + 0.5 * cs.brightness);
            for (int degree = pitchClass; degree <= top; degree += n) {
                const double distance = std::abs(cents(result.tuning, degree) - centre);
                if (!used[size_t(degree)] && distance < cost) {
                    best = degree;
                    cost = distance;
                }
            }
            if (cost == 1e9)
                return {};
            result.notes[size_t(begin + v)].pitch = best;
            used[size_t(best)] = true;
        }
        std::sort(result.notes.begin() + begin, result.notes.begin() + end,
                  [](const composer::Note& a, const composer::Note& b) { return a.pitch < b.pitch; });
        for (int v = 0; v < std::min(6, end - begin); ++v)
            previous[size_t(v)] = cents(result.tuning, result.notes[size_t(begin + v)].pitch);
        hasPrevious = true;
        begin = end;
    }
    return valid(result) ? result : Clip{};
}
bool usesChordTemplates(const Settings& s, const ChordSettings& cs) {
    return valid(s) && valid(cs) && TemplateChords(absolute(s), cs).active;
}
std::vector<pitch::ChordLabel> chordLabels(const Clip& c) {
    std::vector<pitch::ChordLabel> labels;
    if (!valid(c))
        return labels;
    std::vector<int> degrees;
    for (int begin = 0; begin < c.count;) {
        int end = begin + 1;
        while (end < c.count && c.notes[size_t(end)].start == c.notes[size_t(begin)].start)
            ++end;
        degrees.clear();
        for (int i = begin; i < end; ++i)
            degrees.push_back(c.notes[size_t(i)].pitch);
        labels.push_back(pitch::identifyChord(c.tuning, degrees));
        begin = end;
    }
    return labels;
}
Clip combine(const Clip& melody, const Clip& chords, std::string* error) {
    if (error)
        error->clear();
    auto reject = [error](const char* message) {
        if (error)
            *error = message;
        return Clip{};
    };
    if (melody.count == 0)
        return reject("Choose a variation containing a melody.");
    if (chords.count == 0)
        return reject("Generate chords to play both layers.");
    if (melody.polyphonic || !chords.polyphonic || !valid(melody) || !valid(chords))
        return reject("The pair needs a valid melody and chord sequence.");
    if (!sameTuning(melody.tuning, chords.tuning) || melody.baseHz != chords.baseHz)
        return reject("The melody and chords have different tunings or base frequencies. Generate a melody from these chords.");
    Clip result = melody;
    result.count = 0;
    result.polyphonic = true;
    result.length = std::max(melody.length, chords.length);
    for (const auto* source : {&melody, &chords})
        for (double offset = 0; offset < result.length - 1e-8; offset += source->length)
            for (int i = 0; i < source->count; ++i) {
                auto n = source->notes[size_t(i)];
                n.start += offset;
                if (n.start >= result.length)
                    continue;
                if (result.count >= maxEvents)
                    return reject("The pair exceeds 512 notes after looping. Shorten a phrase or use fewer notes.");
                n.duration = std::min(n.duration, result.length - n.start);
                if (n.duration < 0.001)
                    return reject("The last repeat leaves a note shorter than 0.001 beats. Adjust the phrase lengths.");
                result.notes[size_t(result.count++)] = n;
            }
    std::stable_sort(result.notes.begin(), result.notes.begin() + result.count,
                     [](const composer::Note& a, const composer::Note& b) {
                         return a.start < b.start || (a.start == b.start && a.pitch < b.pitch);
                     });
    // Unison melody/chord voices may intentionally overlap; the playback voices own independent channels.
    if (!valid(result))
        return reject("The pair needs more than 15 simultaneous MPE voices. Use fewer chord voices or shorten notes.");
    return result;
}
composer::Note performedEvent(const Clip& clip, int index, const Settings& s) {
    auto n = clip.notes[size_t(index)];
    if (clip.polyphonic)
        return n;
    auto swing = [&](double beat) {
        const double pair = std::floor(beat / (2 * clip.grid)) * (2 * clip.grid);
        const double offset = beat - pair;
        // Odd meters and imported loops can end inside a swing pair. Delay its
        // offbeat only as far as the available second half allows.
        const double secondHalf = std::clamp(clip.length - pair - clip.grid, 0.0, clip.grid);
        const double delay = s.swing * secondHalf;
        return offset <= clip.grid ? beat + delay * offset / clip.grid
                                   : beat + s.swing * (secondHalf - (offset - clip.grid));
    };
    auto onset = [&](int i) {
        const double original = swing(clip.notes[size_t(i)].start);
        if (s.humanize <= 0)
            return std::min(clip.length - 0.001, original);
        uint32_t hash = (clip.seed ^ uint32_t(i) * 3266489917u) * 1664525u + 1013904223u;
        const double shift = (double(hash >> 8) / 16777216.0 * 2 - 1) * clip.grid * s.humanize * 0.2;
        const double low = i > 0 ? (swing(clip.notes[size_t(i - 1)].start) + original) * 0.5 + 1e-7 : 0;
        const double high = i + 1 < clip.count
                                ? (original + swing(clip.notes[size_t(i + 1)].start)) * 0.5 - 1e-7
                                : clip.length - 0.001;
        return std::clamp(original + shift, low, std::max(low, high));
    };
    n.start = onset(index);
    if (s.humanize > 0) {
        const uint32_t hash = (clip.seed ^ uint32_t(index) * 3266489917u) * 1664525u + 1013904223u;
        n.velocity = std::clamp(n.velocity + int((int(hash % 25) - 12) * s.humanize), 1, 127);
    }
    const double end = index + 1 < clip.count ? onset(index + 1) : clip.length;
    n.duration = std::max(0.001, std::min(n.duration * s.gate, end - n.start));
    return n;
}
} // namespace microtonal
