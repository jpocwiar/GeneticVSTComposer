#pragma once
#include <array>
#include <string>

// Tuning systems shared by every theory module (docs/TUNING_SYSTEMS_PLAN_PL.md).
// A pitch is an integer degree of a tuning that sounds at baseHz * 2^(cents(degree) / 1200).
// Standard 12-TET uses midiZeroHz as its base, so its degrees are exactly MIDI keys.
namespace pitch {
constexpr int maxDegrees = 72;
// 440 * 2^(-69 / 12), the frequency of MIDI key 0.
constexpr double midiZeroHz = 8.1757989156437073336828122976033;

struct Ratio {
    int numerator = 1, denominator = 1;
};
struct Tuning {
    // EDO: octave / divisions. Ratios: an ordered, octave-repeating rational scale.
    bool rational = false;
    int divisions = 12;
    std::array<Ratio, maxDegrees> ratios{};
};
Tuning edo(int divisions);
inline Tuning standard12() { return edo(12); }

bool valid(const Tuning&);
bool sameTuning(const Tuning&, const Tuning&);
// Reduced, increasing fractions in [1, 2) starting at 1/1, for example "1/1 9/8 5/4 3/2".
// A failed parse leaves the tuning unchanged.
bool parseRatios(const std::string&, Tuning&, std::string& error);
std::string ratioText(const Tuning&);
// Cents above the base; degrees may be negative or span several octaves. Invalid tunings give 0.
double cents(const Tuning&, int degree);
double frequency(const Tuning&, double baseHz, int degree);
// Bases a stored clip may use. Standard 12-TET sits at midiZeroHz; other tunings at 20-1000 Hz in the UI.
constexpr double minBaseHz = midiZeroHz, maxBaseHz = 1000.0;
// The highest degree sounding at or below MIDI key 127, the top of every output path. -1 if none.
int highestDegree(const Tuning&, double baseHz);
// A degree moved up by `steps` steps of its tuning (D7), in Hz. Equal divisions move by whole
// steps. Tunings from ratios multiply by the ratio of degree `steps`, which keeps the phrase's
// intervals. Octaves fold the result into the MIDI range, so every pitch keeps its pitch class.
double transposedFrequency(const Tuning&, double baseHz, int degree, int steps);

// MIDI is an output encoding only: the nearest key (clamped to 0-127) and the remaining offset.
struct MidiPitch {
    int key = 0;
    double cents = 0;
};
MidiPitch midiPitch(double hz);

// Octave-equivalent low-integer approximation of an interval, used for scoring and annotations.
// An EDO pitch itself is never retuned towards it.
struct RatioMatch {
    Ratio ratio;
    double errorCents = 0, simplicity = 0, affinity = 0;
};
RatioMatch approximateRatio(double intervalCents);
} // namespace pitch
