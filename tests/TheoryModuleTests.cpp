// Theory modules wrap the engines without changing them: every module result must equal the
// direct engine call field for field (docs/TUNING_SYSTEMS_PLAN_PL.md, step 3).
#include "GoldenHash.h"
#include "TheoryModule.h"
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <string>

namespace {
void check(bool condition, const std::string& message) {
    if (!condition)
        throw std::runtime_error(message);
}
template <typename T> std::string print(const T& value) {
    golden::Hash h;
    golden::add(h, value);
    return h.hex();
}
std::string print(const std::vector<composer::FitnessTerm>& terms) {
    golden::Hash h;
    h.u(terms.size());
    for (const auto& t : terms)
        h.s(t.name).d(t.value);
    return h.hex();
}
std::vector<composer::Clip> plain(const std::vector<microtonal::Clip>& clips) { return {clips.begin(), clips.end()}; }

void registry() {
    using theory::Feature;
    check(theory::modules().size() == 2, "two modules");
    const auto& western = theory::westernModule();
    const auto& micro = theory::generalModule();
    check(theory::findModule("western12") == &western && theory::findModule("general") == &micro &&
              theory::findModule("maqam") == nullptr,
          "module lookup");
    composer::Clip standard;
    check(&theory::moduleFor(standard) == &western, "12-TET clip is Western");
    check(&theory::moduleFor(pitch::edo(31), 130.8127826503) == &micro, "31-EDO is microtonal");
    // 12 equal steps above another base is a different system.
    check(&theory::moduleFor(pitch::edo(12), 130.8127826503) == &micro, "12-EDO at C3 is microtonal");
    pitch::Tuning ratios;
    std::string error;
    check(pitch::parseRatios("1/1 5/4 3/2 7/4", ratios, error), "ratios");
    check(&theory::moduleFor(ratios, pitch::midiZeroHz) == &micro, "ratio tuning is microtonal");
    check(&theory::moduleFor(pitch::edo(500), 200.0) == &western, "invalid tuning falls back to Western");
    for (const auto* module : theory::modules()) {
        check(!module->systems().empty(), "module offers systems");
        for (const auto& system : module->systems())
            check(&theory::moduleFor(system.tuning, system.baseHz) == module, "system routes to its module");
    }
    for (int f = 0; f <= int(Feature::passingMicrotones); ++f)
        check(western.supports(Feature(f)), "Western supports every feature");
    for (auto f : {Feature::melody, Feature::evolve, Feature::melodyOnChords, Feature::chords,
                   Feature::revoiceChords, Feature::explainScore})
        check(micro.supports(f), "microtonal core feature");
    for (auto f : {Feature::harmonizeMelody, Feature::adaptMelody, Feature::regionEdit, Feature::phraseAdjust,
                   Feature::riffFamily, Feature::bass, Feature::compose, Feature::aiIdeas,
                   Feature::passingMicrotones})
        check(!micro.supports(f), "microtonal module does not claim Western tools");
    // Scales and names for the shared UI (stage 1, D9 and D11).
    check(western.pitchName(pitch::standard12(), pitch::midiZeroHz, 61, 0) == "C#4" &&
              western.pitchName(pitch::standard12(), pitch::midiZeroHz, 0, 0) == "C-1",
          "Western note names");
    check(micro.pitchName(pitch::edo(31), 130.8127826503, 1, 0) == "^C3", "general module note names");
    const auto westernScales = western.scales(pitch::standard12());
    check(westernScales.size() == 16 && westernScales[6].degrees == composer::scaleIntervals(6),
          "Western scales are the engine's");
    for (const auto& s : westernScales)
        if (const auto spelled = pitch::findScale(pitch::edo(12), s.id))
            check(spelled->degrees == s.degrees, "spelled 12-EDO scale differs from the Western one: " + s.id);
    check(micro.scales(pitch::edo(22)).back().id == "all", "general module scale catalog");
}

void western() {
    const auto& module = theory::westernModule();
    std::atomic<bool> cancelled{false};
    for (int seed = 1; seed <= 3; ++seed) {
        theory::Request request;
        auto& s = request.western;
        s.quality = 0;
        s.seed = uint32_t(seed);
        s.phraseType = seed % 3;
        s.root = 2 * seed;
        s.scale = seed;
        std::vector<float> fractions;
        int statistics = 0;
        theory::Progress progress;
        progress.fraction = [&](float value) { fractions.push_back(value); };
        progress.western = [&](const composer::SearchStats&) { ++statistics; };
        const auto viaModule = module.generateMelody(request, {}, cancelled, progress);
        const auto direct = composer::generate(s, nullptr, cancelled);
        check(!viaModule.empty() && print(viaModule) == print(direct), "Western melody equals the engine");
        check(!fractions.empty() && statistics > 0, "Western progress reaches the caller");

        auto evolve = s;
        evolve.seed += 50;
        const std::vector<composer::Clip> mates{direct[1], direct[2]};
        auto evolveRequest = request;
        evolveRequest.western = evolve;
        theory::MelodyContext context;
        context.parent = &direct[0];
        context.mates = &mates;
        check(print(module.generateMelody(evolveRequest, context, cancelled, {})) ==
                  print(composer::generate(evolve, &direct[0], cancelled, {}, {}, &mates)),
              "Western evolution equals the engine");

        auto& c = request.westernChords;
        c.seed = uint32_t(seed + 10);
        c.root = seed;
        c.scale = seed % 2;
        c.character = seed % 5;
        request.voicing.style = seed % 3;
        const auto chords = module.generateChords(request, cancelled, {});
        const auto harmony = composer::generateHarmony(c);
        const auto voiced = composer::voiceHarmony(harmony, c.numerator, c.denominator, request.voicing);
        check(harmony.count > 0 && print(chords.symbols) == print(harmony) && print(chords.voiced) == print(voiced),
              "Western chords equal the engine");
        auto revoicing = request;
        revoicing.voicing.style = (seed + 1) % 3;
        const auto revoiced = module.revoice(chords, revoicing);
        check(print(revoiced.symbols) == print(harmony) &&
                  print(revoiced.voiced) ==
                      print(composer::voiceHarmony(harmony, voiced.numerator, voiced.denominator, revoicing.voicing)),
              "Western revoicing equals the engine");
        check(print(module.explain(direct[0], request, nullptr)) == print(composer::fitnessBreakdown(direct[0], s)),
              "Western explanation equals the engine");
    }
    theory::Request tooLong;
    tooLong.westernChords.bars = 64;
    tooLong.westernChords.numerator = 7;
    check(module.generateChords(tooLong, cancelled, {}).voiced.count == 0, "Western rejects an over-long phrase");
}

void microtonalModule() {
    const auto& module = theory::generalModule();
    std::atomic<bool> cancelled{false};
    std::string error;
    struct Case {
        int divisions;
        const char* ratios;
        microtonal::PitchGrammar grammar;
    };
    const Case cases[]{{19, "", microtonal::PitchGrammar::scaleSteps},
                       {31, "", microtonal::PitchGrammar::harmonicSeries},
                       {7, "1/1 9/8 5/4 4/3 3/2 5/3 15/8", microtonal::PitchGrammar::ratioAffinity}};
    int seed = 1;
    for (const auto& c : cases) {
        theory::Request request;
        auto& s = request.microtonal;
        s.tuning.divisions = c.divisions;
        if (*c.ratios)
            check(microtonal::parseRatios(c.ratios, s.tuning, error), "ratios: " + error);
        s.grammar = c.grammar;
        s.population = 24;
        s.generations = 20;
        s.bars = 2;
        s.seed = uint32_t(seed);
        s.baseHz = 110.0 + 10.0 * seed;
        int reports = 0;
        theory::Progress progress;
        progress.microtonal = [&](const microtonal::Stats&) { ++reports; };
        const auto viaModule = module.generateMelody(request, {}, cancelled, progress);
        std::vector<microtonal::Clip> alternatives;
        const auto best = microtonal::generate(s, nullptr, cancelled, {}, &alternatives);
        check(best.count > 0 && !viaModule.empty() && print(viaModule) == print(plain(alternatives)),
              "microtonal melody equals the engine");
        check(reports > 0, "microtonal progress reaches the caller");
        check(&theory::moduleFor(viaModule.front()) == &module && viaModule.front().baseHz == s.baseHz,
              "a generated phrase keeps its system");

        auto evolve = s;
        evolve.mutation = 0.5;
        evolve.seed += 100;
        evolve.mode = 2;
        auto evolveRequest = request;
        evolveRequest.microtonal = evolve;
        theory::MelodyContext fromParent;
        const composer::Clip parent = best;
        fromParent.parent = &parent;
        std::vector<microtonal::Clip> evolved;
        microtonal::generate(evolve, &best, cancelled, {}, &evolved);
        check(print(module.generateMelody(evolveRequest, fromParent, cancelled, {})) == print(plain(evolved)),
              "microtonal evolution equals the engine");

        auto& cs = request.microtonalChords;
        cs.voices = 2 + seed;
        cs.voicing = seed % 3;
        const auto chords = module.generateChords(request, cancelled, {});
        const auto direct = microtonal::generateChords(s, cs, cancelled);
        check(direct.count > 0 && chords.symbols.count == 0 && print(chords.voiced) == print(composer::Clip(direct)),
              "microtonal chords equal the engine");
        auto other = request;
        other.microtonalChords.voicing = (cs.voicing + 1) % 3;
        check(print(module.revoice(chords, other).voiced) ==
                  print(composer::Clip(microtonal::revoiceChords(direct, s, other.microtonalChords))),
              "microtonal revoicing equals the engine");

        auto overChords = request;
        overChords.microtonal.seed += 7;
        theory::MelodyContext withChords;
        withChords.chords = &chords.voiced;
        std::vector<microtonal::Clip> fromChords;
        microtonal::generate(overChords.microtonal, nullptr, cancelled, {}, &fromChords, &direct);
        const auto melodies = module.generateMelody(overChords, withChords, cancelled, {});
        check(print(melodies) == print(plain(fromChords)), "microtonal melody on chords equals the engine");

        const auto terms = module.explain(melodies.front(), overChords, &chords.voiced);
        double sum = 0;
        for (const auto& t : terms)
            sum += t.value;
        const auto score = microtonal::evaluate(fromChords.front(), overChords.microtonal, &direct);
        check(terms.size() == 5 && std::abs(sum - score.total) < 1e-9 && score.total != 0,
              "microtonal explanation adds up to the engine score");
        ++seed;
    }
    std::atomic<bool> stop{true};
    theory::Request request;
    check(module.generateMelody(request, {}, stop, {}).empty(), "cancelled search returns nothing");
}
} // namespace

int main() {
    try {
        registry();
        western();
        microtonalModule();
        std::cout << "Theory modules: registry, routing, features and engine-identical wrappers passed.\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "FAILED: " << e.what() << '\n';
        return 1;
    }
}
