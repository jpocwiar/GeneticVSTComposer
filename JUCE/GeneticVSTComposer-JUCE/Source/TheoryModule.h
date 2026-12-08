#pragma once
#include "ChordGenerator.h"
#include "ComposerEngine.h"
#include "MicrotonalEngine.h"
#include "PitchTheory.h"
#include "TuningSystem.h"
#include <atomic>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

// A system is a tuning plus the theory module that composes in it (docs/TUNING_SYSTEMS_PLAN_PL.md).
// Modules wrap the existing engines without changing them. Work on an existing phrase goes to the
// module of that phrase's tuning; fresh generation goes to the module of the selected system.
// The interface holds only what both modules do. Functions of one module alone (region edits,
// Riff family, Compose...) stay direct engine calls, guarded by supports().
namespace theory {
enum class Feature {
    melody,            // fresh melodies
    evolve,            // variations of a parent phrase
    melodyOnChords,    // a melody composed against the current chords
    chords,            // a new chord sequence
    revoiceChords,     // the same chords with a new voicing
    harmonizeMelody,   // chords for an existing melody
    adaptMelody,       // retarget a melody to the chords
    regionEdit,        // Simplify, More movement, Answer, Resolve and range evolution
    phraseAdjust,      // Denser, Sparser, syncopation and movement
    riffFamily,
    bass,
    compose,
    aiIdeas,
    explainScore,
    passingMicrotones, // cents inflections inside 12-TET
};
// One entry of the System selector: a tuning and the frequency of its degree 0.
struct SystemChoice {
    std::string id, name;
    pitch::Tuning tuning;
    double baseHz = pitch::midiZeroHz;
};
// Until the character and rhythm sliders are shared (D5), each module reads its own settings.
struct Request {
    composer::Settings western;
    composer::ChordGenerationSettings westernChords;
    composer::VoicingSettings voicing;
    microtonal::Settings microtonal;
    microtonal::ChordSettings microtonalChords;
};
// Raw statistics for the existing displays. Each module calls only its own callbacks.
struct Progress {
    std::function<void(float)> fraction;
    std::function<void(const composer::SearchStats&)> western;
    std::function<void(const microtonal::Stats&)> microtonal;
};
// Optional inputs of a melody search. The caller decides which ones a given action uses.
struct MelodyContext {
    const composer::Clip* parent = nullptr;              // evolution source
    const composer::Clip* chords = nullptr;              // voiced chords to compose against
    const std::vector<composer::Clip>* mates = nullptr;  // extra crossover parents
};
// The voiced chords always; chord symbols only where the theory names its chords. Western
// symbols are composer::Harmony; the general module labels each chord with a template (D14).
struct Chords {
    composer::Harmony symbols;
    composer::Clip voiced;
    std::vector<pitch::ChordLabel> labels;
};

class Module {
  public:
    virtual ~Module() = default;
    virtual std::string_view id() const = 0;
    virtual bool supports(Feature) const = 0;
    // Whether this module composes in the tuning at this base.
    virtual bool owns(const pitch::Tuning&, double baseHz) const = 0;
    virtual std::vector<SystemChoice> systems() const = 0;
    // The scales a tuning offers (D9) and the name of a degree (D11), for the shared UI.
    virtual std::vector<pitch::Scale> scales(const pitch::Tuning&) const = 0;
    virtual std::string pitchName(const pitch::Tuning&, double baseHz, int degree, int tonic) const = 0;
    // Ranked melodies, best first. Empty when cancelled or when the request is invalid.
    virtual std::vector<composer::Clip> generateMelody(const Request&, const MelodyContext&,
                                                       const std::atomic<bool>& cancelled,
                                                       const Progress&) const = 0;
    // An empty voiced clip reports a request the module cannot fulfil.
    virtual Chords generateChords(const Request&, const std::atomic<bool>& cancelled, const Progress&) const = 0;
    virtual Chords revoice(const Chords&, const Request&) const = 0;
    // Signed score terms of a phrase, adding up to its total. chords may be null.
    virtual std::vector<composer::FitnessTerm> explain(const composer::Clip&, const Request&,
                                                       const composer::Clip* chords) const = 0;
};

const Module& westernModule();
const Module& generalModule();
const std::vector<const Module*>& modules();
const Module* findModule(std::string_view id);
// Standard 12-TET belongs to the Western module, every other valid tuning to the general one.
// An invalid tuning falls back to Western, as composer::sanitise falls back to 12-TET.
const Module& moduleFor(const pitch::Tuning&, double baseHz);
inline const Module& moduleFor(const composer::Clip& clip) { return moduleFor(clip.tuning, clip.baseHz); }
} // namespace theory
