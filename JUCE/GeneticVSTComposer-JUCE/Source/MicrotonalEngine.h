#pragma once
#include <array>
#include <atomic>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>
#include "ComposerEngine.h"
#include "PitchTheory.h"
#include "TuningSystem.h"

// An independent pitch domain. A degree is never a MIDI key or a diatonic pitch class.
namespace microtonal {
constexpr int maxDegrees = pitch::maxDegrees, maxEvents = 512, slotCount = 12;
using pitch::Ratio;
using pitch::RatioMatch;
using pitch::Tuning;
// Rules 0-2 predate stage 1 and keep generating identically. Rule 3, "Scale and tonic" (D13),
// scores harmonic entropy, the stability of each degree above the tonic, scale-step motion and
// chord tones on strong beats.
enum class PitchGrammar { ratioAffinity, scaleSteps, harmonicSeries, scaleTonic };
struct Settings {
    Tuning tuning = pitch::edo(7);
    double baseHz = 130.8127826503, beats = 16, tempo = 120;
    double consonance = 0.7, diversity = 0.5, motion = 0.35, density = 0.6, mutation = 0.25;
    int octaves = 2, population = 64, generations = 80;
    uint32_t seed = 1;
    bool monitor = true, followHost = false, mpe = false;
    // bars == 0 retains explicit quarter-note length for older workspaces/imported phrases.
    int bars = 0, numerator = 4, denominator = 4, division = 8;
    std::array<int, 16> groups{};
    int groupCount = 0, groupUnit = 4;
    int phraseType = 2, mode = 0;
    double dynamics = 0.5, syncopation = 0.25, space = 0.15, arousal = 0.5, weirdness = 0.1;
    double swing = 0, gate = 1, humanize = 0, crossover = 0.9;
    bool lockRhythm = false;
    bool hostMeter = false, evolveEachLoop = false;
    bool midiPads = false;
    // Empty means the complete pitch space; otherwise sorted degrees above the tonic, including 0.
    std::array<int, maxDegrees> palette{};
    int paletteCount = 0;
    // The degree the scale starts on (D10). Phrases end on it and resolving chords contain it.
    // 0 is degree 0 at baseHz, as before stage 1.
    int tonic = 0;
    PitchGrammar grammar = PitchGrammar::ratioAffinity;
};
// One clip type for every tuning system: a note's pitch is a degree of the clip's tuning.
using Event = composer::Note;
// The shared clip with this workspace's historical defaults: 7-EDO at C3 on an eighth-note grid.
struct Clip : composer::Clip {
    Clip() {
        tuning = pitch::edo(7);
        baseHz = 130.8127826503;
        grid = 0.5;
    }
    explicit Clip(const composer::Clip& clip) : composer::Clip(clip) {}
};
static_assert(maxEvents == composer::maxNotes, "microtonal clips share the conventional note capacity");
using Bank = std::array<Clip, slotCount>;
struct ChordSettings {
    // 0 follows melody length; otherwise a separate number of bars.
    int bars = 0, rhythm = 0, rhythmShape = 0, voices = 3, voicing = 0;
    double originality = 0.5, colour = 0.45, brightness = 0.5;
    bool resolve = true;
};
struct Score {
    double total = 0, harmonicity = 0, variety = 0, movement = 0, closure = 0;
    // Parts of harmonicity under rule 3, each 0-1; 0 under the older rules.
    double consonance = 0, hierarchy = 0, scaleMotion = 0, chordTones = 0;
};
// A melody score as the points of its named terms (English, translated by the UI); they add up
// to Score::total. withChords: the melody was scored over chords.
struct ScoreTerm {
    const char* name;
    double points;
};
std::vector<ScoreTerm> scoreTerms(const Score&, const Settings&, bool withChords);
struct Stats {
    int generation = 0;
    uint64_t evaluations = 0;
    uint64_t rhythmEvaluations = 0;
    int rhythmGeneration = 0, rhythmGenerations = 0;
    double initialBest = 0;
    Score best;
};
using pitch::valid;
bool valid(const Settings&);
bool valid(const Clip&);
bool valid(const ChordSettings&);
double phraseLength(const Settings&);
int metricWeight(double beat, const Settings&);
bool setGrouping(Settings&, const std::string&, std::string& error);
bool setDegreePalette(Settings&, const std::string&, std::string& error);
bool setGeneratedPalette(Settings&, int tones, std::string& error);
std::string degreePaletteText(const Settings&);
double musicalSimilarity(const Clip&, const Clip&);
using pitch::sameTuning;
using pitch::parseRatios;
using pitch::ratioText;
using pitch::cents;
double frequency(const Clip&, int degree);
using pitch::approximateRatio;
Score evaluate(const Clip&, const Settings&, const Clip* harmony = nullptr);
Clip generate(const Settings&, const Clip* parent, const std::atomic<bool>& cancelled,
              const std::function<void(const Stats&)>& progress = {},
              std::vector<Clip>* alternatives = nullptr, const Clip* harmony = nullptr);
Clip generateChords(const Settings&, const ChordSettings&, const std::atomic<bool>& cancelled,
                    const std::function<void(const Stats&)>& progress = {});
Score evaluateChords(const Clip&, const Settings&, const ChordSettings&);
Clip revoiceChords(const Clip&, const Settings&, const ChordSettings&);
// Rule 3 builds chords from the templates of D14 on scale degrees. False for rules 0-2, and for
// rule 3 when the scale has too few template chords (fewer than three degrees with one, or a
// single chord type) or the chords have two voices: chords then stack every other scale degree.
bool usesChordTemplates(const Settings&, const ChordSettings&);
// One label per chord of a chord clip (notes sharing a start), from its degree classes alone, so
// a new voicing keeps the label. type -1 where no template matches.
std::vector<pitch::ChordLabel> chordLabels(const Clip&);
Clip combine(const Clip& melody, const Clip& chords, std::string* error = nullptr);
Event performedEvent(const Clip&, int index, const Settings&);
} // namespace microtonal
