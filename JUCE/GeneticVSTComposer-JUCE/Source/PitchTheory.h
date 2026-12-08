#pragma once
#include "TuningSystem.h"
#include <array>
#include <optional>
#include <string>
#include <vector>

// Pitch theory of a tuning for the general module (docs/TUNING_SYSTEMS_STAGE1_PL.md): scales
// (D9), note names (D11), harmonic entropy (D12) and chords approximated by the tuning (D14).
// Pure functions without JUCE. Degrees are degrees of the tuning, octave-relative where noted.
namespace pitch {
// ---- Equal divisions: the nearest fifth and the notation it supports.
// The fifth of an EDO in steps, round(n * log2(3/2)).
int fifthSteps(int divisions);
// True when the fifth lies from 4\7 (685.7 c) inclusive to 3\5 (720 c) exclusive: the chain of
// fifths then gives a diatonic scale and letter names (D11).
bool hasDiatonicFifth(int divisions);
// The chromatic semitone (7 fifths - 4 octaves) in steps; 0 in 7-EDO, 1 in 12-EDO, 2 in 31-EDO.
int sharpSteps(int divisions);
// Steps of an interval through the EDO's patent val (primes 2, 3, 5, 7, 11, 13); the interval
// must factor over those primes. Consistent: 5/4 + 6/5 always maps to 3/2.
int mappedSteps(int divisions, int numerator, int denominator);

// ---- Scales (D9). Degrees are octave-relative steps from the tonic, ascending, starting at 0.
// fifths: a chain of 5 or 7 fifths that is no MOS of the catalog (13-EDO, or 5-EDO inside 10-EDO).
enum class ScaleGroup { western, mos, fifths, harmonic, all };
struct Scale {
    std::string id;     // "western:6", "western5:0", "mos:31:18:7:1", "fifths:7", "harmonic", "all"
    std::string family; // MOS: "5L 2s"; otherwise empty
    std::string name;   // English name before translation, e.g. "Harmonic minor", "Oneirotonic"
    std::string pattern;// step sizes as L and s for MOS, e.g. "LLLsLLs"; otherwise empty
    ScaleGroup group = ScaleGroup::all;
    int mode = 0;       // MOS: 0 is the brightest rotation
    std::vector<int> degrees;
};
// Every scale this tuning offers, Western spellings first. Ratio tunings and EDOs without
// enough structure offer fewer groups; "all" is always present.
std::vector<Scale> scaleCatalog(const Tuning&);
std::optional<Scale> findScale(const Tuning&, const std::string& id);
// The catalog scale with exactly these octave-relative degrees from the tonic, if any.
std::optional<Scale> identifyScale(const Tuning&, const std::vector<int>& degrees);
// A MOS: `size` notes from a chain of `generator` within `period` steps, repeated every period.
// Mode m starts the chain m generators below the tonic. Empty if this is not a two-step scale.
std::vector<int> mosDegrees(int divisions, int period, int generator, int size, int mode);
// Number of large and small steps, or {0, 0} if the degrees do not form a two-step scale.
std::pair<int, int> stepCounts(const std::vector<int>& degrees, int divisions);
// Fit to scale outside 12-TET: the pitch of the scale nearest to `hz`, ties downward. `degrees`
// are octave-relative degrees of the tuning above baseHz (tonic already added); none means every
// degree. Allocation-free for the audio thread.
double fitFrequency(const Tuning&, double baseHz, const int* degrees, int count, double hz);

// ---- Names (D11). Letters come from the chain of fifths with # and b for the chromatic
// semitone and ^ and v for single steps. The anchor is the 12-TET note nearest baseHz.
bool hasNoteNames(const Tuning&);
// Name of a degree, e.g. "vE4", "C#3" or "^C3". Without letters: the degree number for EDOs and
// the ratio to degree 0 for ratio tunings. The tonic selects the enharmonic spelling.
std::string noteName(const Tuning&, double baseHz, int degree, int tonic = 0, bool withOctave = true);
// The name of a degree spelled by a Western or 5-limit scale of the catalog: C Phrygian has Db,
// not C#. Degrees outside the scale, and other scales, are named as noteName does.
std::string scaleNoteName(const Tuning&, double baseHz, int degree, int tonic, const Scale&,
                          bool withOctave = true);
// The degree a written name stands for: "vE", "C#", "^^Bb" give the degree class (0 to n-1) above
// degree 0; "vE3" with an octave gives the absolute degree. Ratio tunings accept their ratios
// ("5/4"). Empty if the name does not belong to the tuning.
std::optional<int> degreeOfName(const Tuning&, double baseHz, const std::string& name);
// The name of an interval of `steps` steps in an EDO with letter names, e.g. "P5", "vM3", "^m3",
// or "" when the tuning has no letter names.
std::string intervalName(const Tuning&, int steps);
// Cents between baseHz and its anchor note (the nearest 12-TET note).
double anchorOffsetCents(double baseHz);

// ---- Consonance (D12). Harmonic entropy with Tenney weights, n*d <= 10000, s = 1 % (17.2 c),
// tabulated at 1 c from 0 to 2400 c; larger intervals fold by octaves.
double harmonicEntropy(double cents);
// 0 (most dissonant) to 1 (3/2 or better): unison, octave and fifth give 1, 5/4 about 0.47.
double harmonicConsonance(double cents);

// ---- Chords (D14). Templates are harmonic-series chords, e.g. 4:5:6:7.
struct ChordTemplate {
    const char* id;   // "h7"
    const char* name; // "harmonic seventh"
    std::array<int, 5> harmonics;
    int count;
};
const std::vector<ChordTemplate>& chordTemplates();
constexpr double chordToleranceCents = 20;
struct ChordShape {
    int type = 0;                 // index into chordTemplates()
    std::array<int, 5> steps{};   // degrees above the root, ascending, steps[0] == 0
    int count = 0;
    double errorCents = 0;        // largest error over every pair of tones
};
// The templates this tuning approximates on a root degree (EDOs ignore the root). A template
// is available when no interval between two of its tones is off by more than the tolerance.
std::vector<ChordShape> chordShapes(const Tuning&, int root, double toleranceCents = chordToleranceCents);
struct ChordLabel {
    int root = 0;                 // octave-relative degree
    int type = -1;                // index into chordTemplates(); -1 when no template matches
    double errorCents = 0;
};
// The template whose tones equal these degrees as octave-relative classes, if any. The voicing
// does not matter: when two templates fit (C-D-G is C sus2 and G sus4), the earlier one in
// chordTemplates() wins, then the root in the bass.
ChordLabel identifyChord(const Tuning&, const std::vector<int>& degrees,
                         double toleranceCents = chordToleranceCents);
// "vE harmonic seventh", "D subminor"; empty if the label has no template.
std::string chordName(const Tuning&, double baseHz, const ChordLabel&, int tonic = 0);
// A short symbol for chord charts: "C", "Dm", "vE7" (4:5:6:7), "Dsub"; "3/2 maj" or "5 min" without
// letter names.
std::string chordSymbol(const Tuning&, double baseHz, const ChordLabel&, int tonic = 0);
} // namespace pitch
