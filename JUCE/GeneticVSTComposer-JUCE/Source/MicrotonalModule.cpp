#include "TheoryModule.h"
#include <string>

// Every tuning other than standard 12-TET until stage 1: MicrotonalEngine, unchanged.
namespace theory {
namespace {
constexpr double defaultBaseHz = 130.8127826503;

class MicrotonalModule final : public Module {
  public:
    std::string_view id() const override { return "microtonal"; }
    bool supports(Feature feature) const override {
        switch (feature) {
        case Feature::melody:
        case Feature::evolve:
        case Feature::melodyOnChords:
        case Feature::chords:
        case Feature::revoiceChords:
        case Feature::explainScore:
            return true;
        default:
            return false;
        }
    }
    bool owns(const pitch::Tuning& tuning, double baseHz) const override {
        return pitch::valid(tuning) && !westernModule().owns(tuning, baseHz);
    }
    std::vector<SystemChoice> systems() const override {
        // The tunings the microtonal workspace lists today. Ratio tunings are entered by the user.
        std::vector<SystemChoice> result;
        for (int divisions : {7, 8, 9, 10, 12, 13, 17, 19, 22, 24, 31, 53}) {
            const auto name = std::to_string(divisions) + "-EDO";
            result.push_back({std::to_string(divisions) + "-edo", name, pitch::edo(divisions), defaultBaseHz});
        }
        return result;
    }
    std::vector<composer::Clip> generateMelody(const Request& request, const MelodyContext& context,
                                               const std::atomic<bool>& cancelled,
                                               const Progress& progress) const override {
        const microtonal::Clip parent = context.parent ? microtonal::Clip(*context.parent) : microtonal::Clip();
        const microtonal::Clip chords = context.chords ? microtonal::Clip(*context.chords) : microtonal::Clip();
        std::vector<microtonal::Clip> alternatives;
        const auto best = microtonal::generate(request.microtonal, context.parent ? &parent : nullptr, cancelled,
                                               progress.microtonal, &alternatives,
                                               context.chords ? &chords : nullptr);
        if (cancelled.load() || best.count == 0)
            return {};
        return {alternatives.begin(), alternatives.end()};
    }
    Chords generateChords(const Request& request, const std::atomic<bool>& cancelled,
                          const Progress& progress) const override {
        Chords result;
        result.voiced = microtonal::generateChords(request.microtonal, request.microtonalChords, cancelled,
                                                   progress.microtonal);
        return result;
    }
    Chords revoice(const Chords& chords, const Request& request) const override {
        Chords result;
        result.voiced = microtonal::revoiceChords(microtonal::Clip(chords.voiced), request.microtonal,
                                                  request.microtonalChords);
        return result;
    }
    std::vector<composer::FitnessTerm> explain(const composer::Clip& clip, const Request& request,
                                               const composer::Clip* chords) const override {
        const microtonal::Clip melody(clip);
        const microtonal::Clip harmony = chords ? microtonal::Clip(*chords) : microtonal::Clip();
        const auto score = microtonal::evaluate(melody, request.microtonal, chords ? &harmony : nullptr);
        // The weights of the microtonal objective; the rest is its repetition and accent terms.
        const double harmonicity = 60 * request.microtonal.consonance * score.harmonicity;
        const double variety = 30 * score.variety, movement = 25 * score.movement, closure = 10 * score.closure;
        return {{"Harmonicity", harmonicity},
                {"Variety", variety},
                {"Movement", movement},
                {"Closure", closure},
                {"Repetition and accents", score.total - harmonicity - variety - movement - closure}};
    }
};
} // namespace
const Module& microtonalModule() {
    static const MicrotonalModule module;
    return module;
}
} // namespace theory
