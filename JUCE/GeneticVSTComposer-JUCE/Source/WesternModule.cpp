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
