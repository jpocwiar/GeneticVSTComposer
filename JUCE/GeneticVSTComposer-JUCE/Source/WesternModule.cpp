#include "TheoryModule.h"

// Western tonality in standard 12-TET: ComposerEngine, ChordGenerator and their tools, unchanged.
namespace theory {
namespace {
class WesternModule final : public Module {
  public:
    std::string_view id() const override { return "western12"; }
    bool supports(Feature) const override { return true; }
    bool owns(const pitch::Tuning& tuning, double baseHz) const override {
        return !tuning.rational && tuning.divisions == 12 && baseHz == pitch::midiZeroHz;
    }
    std::vector<SystemChoice> systems() const override {
        return {{"12-tet", "12-TET", pitch::standard12(), pitch::midiZeroHz}};
    }
    // The engine's scales by number, as the Scale parameters choose them.
    std::vector<pitch::Scale> scales(const pitch::Tuning&) const override {
        static const char* names[]{"Major",          "Natural minor", "Dorian",     "Mixolydian",
                                   "Major pentatonic", "Minor pentatonic", "Harmonic minor", "Lydian",
                                   "Chromatic",      "Maqam Saba",    "Phrygian",   "Locrian",
                                   "Melodic minor",  "Whole tone",    "Blues",      "Phrygian dominant"};
        std::vector<pitch::Scale> result;
        for (int i = 0; i < 16; ++i) {
            pitch::Scale s;
            s.id = "western:" + std::to_string(i);
            s.name = names[i];
            s.group = i == 8 ? pitch::ScaleGroup::all : pitch::ScaleGroup::western;
            s.degrees = composer::scaleIntervals(i);
            result.push_back(std::move(s));
        }
        return result;
    }
    // MIDI key names with sharps and middle C as C4, like the piano roll.
    std::string pitchName(const pitch::Tuning&, double, int degree, int) const override {
        static const char* names[]{"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
        return names[((degree % 12) + 12) % 12] + std::to_string(degree / 12 - 1);
    }
    std::vector<composer::Clip> generateMelody(const Request& request, const MelodyContext& context,
                                               const std::atomic<bool>& cancelled,
                                               const Progress& progress) const override {
        return composer::generate(request.western, context.parent, cancelled, progress.fraction, progress.western,
                                  context.mates);
    }
    Chords generateChords(const Request& request, const std::atomic<bool>&, const Progress&) const override {
        const auto& s = request.westernChords;
        Chords result;
        result.symbols = composer::generateHarmony(s);
        if (result.symbols.count > 0)
            result.voiced = composer::voiceHarmony(result.symbols, s.numerator, s.denominator, request.voicing);
        return result;
    }
    Chords revoice(const Chords& chords, const Request& request) const override {
        Chords result = chords;
        if (chords.symbols.count > 0)
            result.voiced = composer::voiceHarmony(chords.symbols, chords.voiced.numerator,
                                                   chords.voiced.denominator, request.voicing);
        return result;
    }
    std::vector<composer::FitnessTerm> explain(const composer::Clip& clip, const Request& request,
                                               const composer::Clip*) const override {
        // Chords reach this objective through the settings' harmony.
        return composer::fitnessBreakdown(clip, request.western);
    }
};
} // namespace
const Module& westernModule() {
    static const WesternModule module;
    return module;
}
} // namespace theory
