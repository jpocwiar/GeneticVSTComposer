#pragma once
#include "ComposerEngine.h"
#include <array>
#include <cstdint>
#include <functional>
#include <random>
#include <vector>

// Arpeggio phrases (phrase type 3). The genome is a short cycle of steps over the tones of the
// sounding chord. The cycle runs on the grid and starts again at every bar line. When the chord
// changes, each step moves to the tone of the new chord at the same position in the register.
// A clip is the rendering of a pattern; infer() reads the pattern back from the first bar.
// Pitches are abstract here: MIDI keys in 12-TET and degrees of the tuning in the microtonal engine.
namespace arp {
constexpr int maxPeriod = 16, maxTone = 24;
enum Kind : int8_t { note = 0, tie = 1, rest = 2 };
struct Pattern {
    int period = 4;
    // tone: chord-tone steps above (or below) the home tone. neighbour: -1 or 1 puts the note one
    // scale step below or above that chord tone.
    std::array<int8_t, maxPeriod> kind{}, tone{}, neighbour{};
};
// The chord tones of every harmonic segment as ascending pitches in the register.
struct Space {
    double length = 16, bar = 4, grid = 0.25;
    int octave = 12; // pitches in one octave, for pitch classes
    std::vector<double> starts;            // ascending; the first is 0
    std::vector<std::vector<int>> ladders; // one per segment, ascending and never empty
    std::vector<int> homes;                // per segment, the index of the tone nearest the centre
    std::vector<int> scale;                // ascending scale pitches, for neighbour notes
    // Grid steps in one bar, at least 1.
    int steps() const;
    int segment(double beat) const;
    int pitch(int segment, int tone, int neighbour) const;
    // Starts a segment at beat, unless the ladder equals the current one. An empty ladder holds
    // only the scale pitch nearest the centre.
    void add(double beat, std::vector<int> ladder, int centre);
    // Every onset position: (time, index of the step within its bar).
    template <typename Visit> void forEachStep(Visit&& visit) const {
        const int count = steps();
        for (int bars = 0; bars * bar < length - 1e-9; ++bars)
            for (int k = 0; k < count; ++k) {
                const double time = bars * bar + k * grid;
                if (time >= length - 1e-9)
                    return;
                visit(time, k);
            }
    }
};
// What the search aims for, derived by each engine from its controls.
struct Targets {
    double period = 5, onsets = 0.9, rests = 0.1, leap = 1.5, span = 5, ladder = 0.95;
    double turns = 2, regularity = 0.9, syncopation = 0.25;
};
struct Shape {
    int period = 1, steps = 1, notes = 0, rests = 0, turns = 0, span = 0, repeats = 0, neighbours = 0;
    double leap = 0, coverage = 1; // coverage: share of each chord's pitch classes the pattern plays
    bool downbeat = false;
};
Pattern randomPattern(std::mt19937&, const Targets&, int stepsPerBar);
// At least one operator; larger amounts apply more. An amount of 0 changes nothing.
void mutate(Pattern&, std::mt19937&, float amount, const Targets&, int stepsPerBar);
Pattern cross(const Pattern&, const Pattern&, std::mt19937&);
// The form infer() reads back: tones within the range every chord's ladder reaches, and each step
// encoded as decoding its pitch in the first bar gives it, so (tone, +1) and (tone + 1, -1) for the
// same pitch become one gene. A tie with nothing to hold becomes a rest, and the cycle is the
// shortest that sounds the same bar. render() applies it, so render(infer(render(p))) == render(p).
void fit(Pattern&, const Space&);
// Replaces clip.notes, keeping the clip's other fields. With a rhythm, its notes keep their timing,
// velocity and locks, and only their pitches come from the pattern.
void render(const Pattern&, const Space&, composer::Clip&, const std::function<int(double, int)>& velocity,
            const composer::Clip* rhythm = nullptr);
Pattern infer(const composer::Clip&, const Space&);
// Heights are ladder positions of the first chord, limited to the register as rendered.
Shape analyse(const Pattern&, const Space&);
// Named terms around 0, the same in both engines. rhythmOnly skips the terms about pitch.
void score(const Shape&, const Targets&, bool rhythmOnly, const std::function<void(const char*, double)>& add);
// Puts back every locked note of the parent and drops rendered notes that would overlap one.
void keepLocked(composer::Clip&, const composer::Clip& parent);
} // namespace arp
