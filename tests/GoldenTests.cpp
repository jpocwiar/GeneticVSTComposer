// Golden regression fingerprints for the musical engines.
//
// Step 0 of docs/TUNING_SYSTEMS_PLAN_PL.md: while tuning systems become theory modules, the
// conventional 12-TET engine and the microtonal engine must keep producing bit-identical results.
// Every case hashes every stored field of its results, with doubles compared by bit pattern.
//
// Results depend on the standard library (std::uniform_int_distribution) and on floating-point
// contraction, so each toolchain keeps its own reference file in tests/golden/<platform>.txt.
//   golden_tests <dir>            compare with <dir>/<platform>.txt (skipped when absent)
//   golden_tests <dir> --write    record the current results as the reference
#include "ChordGenerator.h"
#include "GoldenHash.h"
#include "CompositionTools.h"
#include "MicrotonalEngine.h"
#include "RiffFamily.h"
#include <atomic>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <map>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
constexpr int skipped = 77;
using golden::Hash;
using golden::add;
using golden::platform;

class Recorder {
  public:
    void record(const std::string& name, const Hash& h) {
        if (!results.emplace(name, h.hex()).second)
            throw std::runtime_error("duplicate golden case " + name);
    }
    const std::map<std::string, std::string>& all() const { return results; }

  private:
    std::map<std::string, std::string> results;
};

composer::Settings quick(int seed) {
    composer::Settings s;
    s.quality = 0;
    s.seed = uint32_t(seed);
    return s;
}
composer::Harmony harmony(const char* text) {
    composer::Harmony h;
    std::string error;
    if (!composer::parseHarmony(text, h, error))
        throw std::runtime_error("golden harmony text: " + error);
    return h;
}
std::vector<composer::Clip> generated(const composer::Settings& s, const composer::Clip* parent = nullptr,
                                      const std::vector<composer::Clip>* mates = nullptr) {
    std::atomic<bool> cancelled{false};
    auto result = composer::generate(s, parent, cancelled, {}, {}, mates);
    if (result.empty())
        throw std::runtime_error("golden generation returned no results");
    return result;
}

void conventionalMelodies(Recorder& r, std::vector<composer::Clip>& keep) {
    const int scales[]{0, 1, 2, 4, 6, 10, 13, 15};
    int index = 0;
    for (int type = 0; type < 3; ++type)
        for (int harmonyMode = 0; harmonyMode < 3; ++harmonyMode)
            for (int seed : {1, 7}) {
                auto s = quick(seed + 10 * type + 100 * harmonyMode);
                s.phraseType = type;
                s.root = (seed * 5 + type) % 12;
                s.scale = scales[size_t(index++ % 8)];
                if (harmonyMode == 1)
                    s.progression = 2;
                else if (harmonyMode == 2)
                    s.harmony = harmony("Cm:4 Fm:4 Ab:4 G7:4");
                const auto result = generated(s);
                Hash h;
                add(h, result);
                r.record("melody/type" + std::to_string(type) + "/harmony" + std::to_string(harmonyMode) +
                             "/seed" + std::to_string(seed),
                         h);
                if (seed == 1)
                    keep.push_back(result.front());
            }
}

void conventionalMeters(Recorder& r, const composer::Clip& source) {
    struct Meter {
        const char* name;
        int numerator, denominator, division;
        const char* grouping;
    };
    const Meter meters[]{{"7-8", 7, 8, 16, "2+2+3"}, {"3-4", 3, 4, 8, ""}, {"6-8", 6, 8, 16, ""},
                         {"5-4", 5, 4, 32, "3+2"},   {"11-8", 11, 8, 16, "3+3+3+2"}};
    for (const auto& m : meters) {
        auto s = quick(31);
        s.numerator = m.numerator;
        s.denominator = m.denominator;
        s.division = m.division;
        s.bars = 2;
        if (*m.grouping) {
            std::string error;
            if (!composer::parseGrouping(m.grouping, s.groups, s.groupCount, error))
                throw std::runtime_error("golden grouping: " + error);
            s.groupUnit = m.denominator;
        }
        Hash h;
        add(h, generated(s));
        r.record(std::string("meter/") + m.name, h);
    }
    for (int mode = 1; mode < 3; ++mode) {
        auto s = quick(5);
        s.mode = mode;
        Hash h;
        add(h, generated(s, mode == 2 ? &source : nullptr));
        r.record("mode/" + std::to_string(mode), h);
    }
    auto locked = quick(6);
    locked.lockRhythm = true;
    Hash h;
    add(h, generated(locked, &source));
    r.record("mode/keep-rhythm", h);
}

void conventionalMicrotones(Recorder& r) {
    for (int tuning = 1; tuning < composer::tuningCount; ++tuning) {
        auto s = quick(3 + tuning);
        s.microEnabled = true;
        s.tuning = tuning;
        s.phraseType = tuning % 3;
        s.scale = tuning == 1 ? 2 : 1;
        Hash h;
        add(h, generated(s));
        r.record("micro/tuning" + std::to_string(tuning), h);
    }
}

void conventionalEvolution(Recorder& r, const std::vector<composer::Clip>& keep) {
    auto s = quick(11);
    s.mutation = 0.6f;
    const std::vector<composer::Clip> mates(keep.begin() + 1, keep.begin() + 4);
    Hash a, b, c;
    add(a, generated(s, &keep[0]));
    r.record("evolve/parent", a);
    add(b, generated(s, &keep[0], &mates));
    r.record("evolve/mates", b);
    s.regionOnly = true;
    s.regionStart = 4;
    s.regionEnd = 10;
    add(c, generated(s, &keep[0]));
    r.record("evolve/region", c);

    auto custom = quick(12);
    custom.population = 24;
    custom.generations = 5;
    custom.crossover = 0.4f;
    Hash d;
    add(d, generated(custom));
    r.record("budget/custom", d);
    const float extremes[][6]{{0.9f, 0.1f, 0.8f, 0.2f, 0.9f, 0.7f}, {0.1f, 0.9f, 0.1f, 0.8f, 0.1f, 0.0f}};
    for (int e = 0; e < 2; ++e) {
        auto t = quick(13 + e);
        t.tension = extremes[e][0];
        t.valence = extremes[e][1];
        t.arousal = extremes[e][2];
        t.weirdness = extremes[e][3];
        t.density = extremes[e][4];
        t.motion = extremes[e][5];
        t.space = 0.4f * e;
        t.syncopation = 0.7f - 0.5f * e;
        t.dynamics = 0.2f + 0.6f * e;
        t.diversity = 0.3f + 0.4f * e;
        Hash h;
        add(h, generated(t));
        r.record("character/" + std::to_string(e), h);
    }
    auto creative = quick(15);
    auto context = std::make_shared<composer::CreativeContext>();
    context->hook = keep[1];
    context->bass = keep[2];
    context->role = composer::InstrumentRole::Riff;
    context->preference.weights[0] = 0.5;
    context->preference.weights[3] = -0.25;
    context->preference.comparisons = 4;
    creative.creative = context;
    Hash h;
    add(h, generated(creative));
    r.record("creative/riff-role", h);
}

void conventionalHarmony(Recorder& r, const std::vector<composer::Clip>& keep) {
    for (int character = 0; character < 5; ++character)
        for (float colour : {0.2f, 0.8f})
            for (int seed : {1, 41}) {
                composer::ChordGenerationSettings cs;
                cs.character = character;
                cs.colour = colour;
                cs.seed = uint32_t(seed);
                cs.root = (character * 7 + seed) % 12;
                cs.scale = character == 3 ? 2 : character == 4 ? 1 : seed % 2;
                cs.bars = seed == 1 ? 4 : 8;
                cs.harmonicRhythm = (character + seed) % 3;
                cs.rhythmShape = character % 3;
                cs.originality = 0.2f + 0.15f * character;
                cs.mood = colour;
                cs.resolve = seed == 1;
                const auto h = composer::generateHarmony(cs);
                Hash hash;
                add(hash, h);
                for (int style = 0; style < 3; ++style) {
                    composer::VoicingSettings vs;
                    vs.style = style;
                    vs.centre = 52 + 4 * style;
                    const auto voiced = composer::voiceHarmony(h, 4, 4, vs);
                    add(hash, voiced);
                    for (int c = 0; c < h.count; ++c)
                        hash.s(composer::voicedChordName(h.chords[size_t(c)], voiced));
                }
                for (int c = 0; c < h.count; ++c)
                    hash.s(composer::chordName(h.chords[size_t(c)]));
                r.record("harmony/character" + std::to_string(character) + "/colour" +
                             std::to_string(int(colour * 10)) + "/seed" + std::to_string(seed),
                         hash);
            }
    for (size_t m = 0; m < 3; ++m) {
        composer::ChordGenerationSettings cs;
        cs.character = int(m);
        cs.originality = 0.3f + 0.3f * float(m);
        cs.seed = uint32_t(m + 2);
        Hash h;
        add(h, composer::harmonizeMelody(keep[m * 2], cs));
        r.record("harmonize/" + std::to_string(m), h);
    }
    const auto info = composer::harmonyModelInfo();
    Hash model;
    model.i(info.sourceEvents).i(info.sourceSequences).i(info.transitions).i(info.validationSequences);
    model.i(info.validationTransitions).d(info.firstOrderPerplexity).d(info.contextPerplexity);
    r.record("harmony/model", model);
}

void conventionalEdits(Recorder& r, const std::vector<composer::Clip>& keep) {
    auto s = quick(21);
    s.harmony = harmony("C:4 Am:4 F:4 G7:4");
    const auto& source = keep[2];
    const composer::RegionAction actions[]{composer::RegionAction::Simplify, composer::RegionAction::MoreMovement,
                                           composer::RegionAction::Answer, composer::RegionAction::Resolve};
    for (int a = 0; a < 4; ++a) {
        Hash h;
        add(h, composer::transformRegion(source, 2, 12, actions[a], s));
        r.record("region/" + std::to_string(a), h);
    }
    const composer::PhraseAdjustment adjustments[]{
        composer::PhraseAdjustment::Denser,          composer::PhraseAdjustment::Sparser,
        composer::PhraseAdjustment::MoreSyncopation, composer::PhraseAdjustment::LessSyncopation,
        composer::PhraseAdjustment::MoreMovement,    composer::PhraseAdjustment::LessMovement};
    for (int a = 0; a < 6; ++a) {
        Hash h;
        add(h, composer::adjustPhrase(source, 0, 16, adjustments[a], s, 0.25 + 0.1 * a));
        r.record("adjust/" + std::to_string(a), h);
    }
    {
        Hash h;
        add(h, composer::adaptToHarmony(keep[0], 0, 16, s));
        add(h, composer::adaptToHarmony(keep[4], 4, 12, s));
        r.record("adapt", h);
    }
    for (int tuning : {1, 2, 6}) {
        auto micro = s;
        micro.microEnabled = true;
        micro.tuning = tuning;
        micro.microtones = 0.7f;
        Hash h;
        add(h, composer::retuneRegion(source, 0, 16, micro));
        r.record("retune/" + std::to_string(tuning), h);
    }
    {
        Hash h;
        add(h, composer::applyGroove(keep[0], keep[3], 0.5f, 0.7f));
        add(h, composer::combineParts(keep[1], keep[2], keep[5]));
        add(h, composer::inferHarmony(keep[3]));
        r.record("groove-combine-infer", h);
    }
    {
        Hash h;
        for (const auto& clip : keep) {
            const auto d = composer::analysePhrase(clip, s);
            h.d(d.meanIntervalCents).d(d.intervalPenalty).d(d.smallStepRatio).d(d.loopIntervalCents);
            h.d(d.repetition).d(d.rhythmicRepetition).d(d.motifReturn).d(d.middleContrast).d(d.contourArc);
            h.d(d.rhythmVariation).d(d.pitchSpan).d(d.meanPitch).d(d.upwardRatio).d(d.offbeatRatio);
            h.i(d.microtonalNotes).i(d.resolvedPassingNotes).i(d.invalidPassingNotes);
            h.d(composer::fitnessScore(clip, s));
            for (const auto& term : composer::fitnessBreakdown(clip, s))
                h.s(term.name).d(term.value);
            for (int n = 0; n < clip.count; ++n)
                h.b(composer::isValidMicrotonalPassing(clip, n, s));
            for (const auto& other : keep)
                h.d(composer::similarity(clip, other)).b(composer::samePlayback(clip, other));
        }
        r.record("analysis", h);
    }
}

void conventionalTables(Recorder& r) {
    Hash scales, tuning, metric, pitch, text;
    for (int scale = 0; scale < 16; ++scale) {
        for (int v : composer::scaleIntervals(scale))
            scales.i(v);
        scales.i(composer::harmonicScale(scale));
        for (int t = 0; t < composer::tuningCount; ++t)
            scales.i(composer::tuningScale(t, scale));
    }
    for (int t = 0; t < composer::tuningCount; ++t) {
        tuning.b(composer::tuningOwnsScale(t));
        for (int pc = 0; pc < 12; ++pc)
            tuning.i(composer::microOffset(t, pc));
        for (int p = 40; p < 90; p += 3)
            for (int cents : {-50, 0, 50}) {
                const auto snapped = composer::snapTuned(p, cents, 2, 1, t, 36, 96);
                tuning.i(snapped.first).i(snapped.second);
            }
    }
    for (int p = 0; p < 128; p += 5)
        for (int scale = 0; scale < 16; ++scale)
            pitch.i(composer::snapPitch(p, p % 12, scale, 24, 108));
    for (double c = -2500; c <= 2500; c += 37.5)
        pitch.d(composer::intervalCost(c));
    auto s = quick(1);
    s.harmony = harmony("Dm7:2 G7:2 Cmaj7:4 A7/C#:4 Fm:4");
    for (int p = 48; p < 84; ++p)
        for (double beat = 0; beat < 16; beat += 1.75)
            pitch.i(composer::harmonicPitchTarget(p, beat, s));
    for (int c = 0; c < s.harmony.count; ++c)
        for (int pc : composer::chordPitchClasses(s.harmony.chords[size_t(c)]))
            pitch.i(pc);
    for (const auto& meter : composer::timeSignatures())
        for (double beat = 0; beat < 8; beat += 0.25) {
            auto m = s;
            m.numerator = meter.numerator;
            m.denominator = meter.denominator;
            metric.i(composer::metricWeight(beat, m)).i(composer::metricLevel(beat, meter.numerator, meter.denominator));
        }
    for (int numerator : {2, 3, 4, 5, 6, 7, 9, 11, 12, 13, 15})
        for (int denominator : {4, 8, 16})
            for (const auto& choice : composer::groupingChoices(numerator, denominator))
                metric.s(choice);
    for (int quality = 0; quality < 3; ++quality)
        for (int population : {0, 16, 200}) {
            auto b = s;
            b.quality = quality;
            b.population = population;
            b.generations = population ? 17 : 0;
            const auto budget = composer::searchBudget(b);
            metric.i(budget.population).i(budget.generations);
        }
    text.s(composer::harmonyText(s.harmony));
    for (const auto& preset : composer::progressionPresets()) {
        text.s(preset.name);
        for (int degree : preset.degrees)
            text.i(degree);
    }
    for (const auto& clip : composer::makeInitialBank())
        add(text, clip);
    r.record("tables/scales", scales);
    r.record("tables/tuning", tuning);
    r.record("tables/metric", metric);
    r.record("tables/pitch", pitch);
    r.record("tables/text", text);
}

void conventionalRiffs(Recorder& r) {
    auto s = quick(17);
    s.phraseType = 0;
    s.harmony = harmony("Am:4 F:4 C:4 G:4");
    const auto theme = generated(s).front();
    std::atomic<bool> cancelled{false};
    Hash gesture;
    for (double cell : {2.0, 4.0, 8.0}) {
        const auto g = composer::findRiffGesture(theme, s, cell);
        gesture.i(g.first).d(g.strength);
    }
    for (double beat = 0; beat < 16; beat += 0.5)
        gesture.i(composer::riffChordRoot(beat, s));
    r.record("riff/gesture", gesture);
    const composer::RiffKey keys[]{composer::RiffKey::Call, composer::RiffKey::Answer, composer::RiffKey::Lift,
                                   composer::RiffKey::Close};
    composer::Clip previous = theme;
    for (auto key : keys) {
        const auto part = composer::searchRiffPart(theme, theme, key, s, cancelled, &previous);
        Hash h;
        add(h, part);
        r.record(std::string("riff/part/") + composer::riffKeyName(int(key)), h);
        previous = part;
    }
    for (bool roots : {false, true}) {
        Hash h;
        add(h, composer::riffBass(theme, s, roots));
        r.record(std::string("riff/bass/") + (roots ? "roots" : "line"), h);
    }
}

void conventionalComposition(Recorder& r, const std::vector<composer::Clip>& keep) {
    auto s = quick(19);
    s.harmony = harmony("C:4 G:4 Am:4 F:4");
    std::atomic<bool> cancelled{false};
    const std::vector<composer::Clip> companions{keep[1], keep[3]};
    for (int role = 0; role < 4; ++role) {
        Hash h;
        add(h, composer::generateLayer(keep[0], companions, composer::InstrumentRole(role), s, &cancelled));
        r.record("compose/layer/" + std::to_string(role), h);
    }
    for (int action = 0; action < 4; ++action) {
        Hash h;
        add(h, composer::developMotif(keep[2], composer::DevelopmentAction(action), s, 99u + uint32_t(action)));
        add(h, composer::developSection(keep[2], composer::DevelopmentAction(action), s, 0.3f + 0.2f * action,
                                        0.8f - 0.2f * action, 7u * uint32_t(action + 1)));
        r.record("compose/develop/" + std::to_string(action), h);
    }
    Hash h;
    composer::PreferenceModel model;
    for (size_t a = 0; a + 1 < keep.size(); ++a)
        composer::learnPreference(model, keep[a], keep[a + 1], s);
    for (double w : model.weights)
        h.d(w);
    h.u(model.comparisons);
    for (const auto& clip : keep) {
        for (double f : composer::phraseFeatures(clip, s))
            h.d(f);
        const auto scores = composer::evaluateCreative(clip, s);
        h.d(scores.identity).d(scores.gestures).d(scores.context).d(scores.role).d(scores.preference);
        h.d(composer::preferenceScore(model, clip, s)).d(composer::musicalSimilarity(clip, keep[0]));
        h.d(composer::motifIdentity(clip, keep[1]));
    }
    r.record("compose/features", h);
}

microtonal::Settings microSettings(int divisions, int seed) {
    microtonal::Settings s;
    s.tuning.divisions = divisions;
    s.population = 24;
    s.generations = 20;
    s.seed = uint32_t(seed);
    s.bars = 2;
    return s;
}

void microtonalEngine(Recorder& r) {
    std::atomic<bool> cancelled{false};
    std::string error;
    struct Case {
        const char* name;
        int divisions;
        const char* ratios;
        const char* palette;
        int tones;
        microtonal::PitchGrammar grammar;
    };
    const Case cases[]{
        {"7edo", 7, "", "", 0, microtonal::PitchGrammar::ratioAffinity},
        {"12edo", 12, "", "", 7, microtonal::PitchGrammar::scaleSteps},
        {"19edo-diatonic", 19, "", "0 3 6 8 11 14 17", 0, microtonal::PitchGrammar::scaleSteps},
        {"22edo", 22, "", "", 5, microtonal::PitchGrammar::ratioAffinity},
        {"31edo-harmonic", 31, "", "", 0, microtonal::PitchGrammar::harmonicSeries},
        {"53edo", 53, "", "", 7, microtonal::PitchGrammar::ratioAffinity},
        {"72edo", 72, "", "", 0, microtonal::PitchGrammar::ratioAffinity},
        {"just-diatonic", 7, "1/1 9/8 5/4 4/3 3/2 5/3 15/8", "", 0, microtonal::PitchGrammar::scaleSteps},
        {"4567", 4, "1/1 5/4 3/2 7/4", "", 0, microtonal::PitchGrammar::harmonicSeries},
    };
    int seed = 1;
    for (const auto& c : cases) {
        auto s = microSettings(c.divisions, seed++);
        s.grammar = c.grammar;
        if (*c.ratios && !pitch::parseRatios(c.ratios, s.tuning, error))
            throw std::runtime_error("golden ratios: " + error);
        if (*c.palette && !microtonal::setDegreePalette(s, c.palette, error))
            throw std::runtime_error("golden palette: " + error);
        if (c.tones && !microtonal::setGeneratedPalette(s, c.tones, error))
            throw std::runtime_error("golden generated palette: " + error);
        s.phraseType = seed % 3;
        s.octaves = 1 + seed % 3;
        s.baseHz = 110.0 + 7.5 * seed;
        Hash h;
        h.s(microtonal::degreePaletteText(s)).s(pitch::ratioText(s.tuning));
        std::vector<microtonal::Clip> alternatives;
        microtonal::Stats stats;
        const auto melody = microtonal::generate(s, nullptr, cancelled,
                                                 [&](const microtonal::Stats& st) { stats = st; }, &alternatives);
        add(h, melody);
        h.u(alternatives.size());
        for (const auto& a : alternatives)
            add(h, a);
        h.i(stats.generation).u(stats.evaluations).u(stats.rhythmEvaluations).i(stats.rhythmGeneration);
        h.i(stats.rhythmGenerations).d(stats.initialBest);
        add(h, stats.best);
        add(h, microtonal::evaluate(melody, s));
        for (int d = -3; d < 2 * c.divisions + 3; ++d)
            h.d(pitch::cents(s.tuning, d)).d(microtonal::frequency(melody, d));
        for (int n = 0; n < melody.count; ++n) {
            auto performed = s;
            performed.swing = 0.3;
            performed.gate = 0.7;
            performed.humanize = 0.5;
            const auto e = microtonal::performedEvent(melody, n, performed);
            h.d(e.start).d(e.duration).i(e.pitch).i(e.velocity).b(e.locked);
        }
        r.record(std::string("micro/melody/") + c.name, h);

        auto evolve = s;
        evolve.mutation = 0.5;
        evolve.seed += 100;
        Hash e;
        add(e, microtonal::generate(evolve, &melody, cancelled));
        evolve.lockRhythm = true;
        add(e, microtonal::generate(evolve, &melody, cancelled));
        r.record(std::string("micro/evolve/") + c.name, e);

        microtonal::ChordSettings cs;
        cs.voices = 2 + seed % 5;
        cs.voicing = seed % 3;
        cs.rhythm = seed % 3;
        cs.rhythmShape = (seed + 1) % 3;
        cs.colour = 0.2 + 0.07 * seed;
        cs.brightness = 0.8 - 0.06 * seed;
        cs.originality = 0.3 + 0.05 * seed;
        cs.resolve = seed % 2 == 0;
        const auto chords = microtonal::generateChords(s, cs, cancelled);
        Hash k;
        add(k, chords);
        if (chords.count > 0) {
            add(k, microtonal::evaluate(chords, s));
            const auto scores = microtonal::evaluateChords(chords, s, cs);
            add(k, scores);
            auto other = cs;
            other.voicing = (cs.voicing + 1) % 3;
            add(k, microtonal::revoiceChords(chords, s, other));
            auto overChords = s;
            overChords.seed += 7;
            const auto fromChords = microtonal::generate(overChords, nullptr, cancelled, {}, nullptr, &chords);
            add(k, fromChords);
            add(k, microtonal::evaluate(fromChords, overChords, &chords));
            std::string combineError;
            add(k, microtonal::combine(fromChords, chords, &combineError));
            k.s(combineError);
            k.d(microtonal::musicalSimilarity(fromChords, melody));
        }
        r.record(std::string("micro/chords/") + c.name, k);
    }
    Hash ratios;
    for (double c = -1300; c <= 2500; c += 13.7) {
        const auto m = pitch::approximateRatio(c);
        ratios.i(m.ratio.numerator).i(m.ratio.denominator).d(m.errorCents).d(m.simplicity).d(m.affinity);
    }
    r.record("micro/ratios", ratios);
    Hash meter;
    auto s = microSettings(19, 3);
    s.numerator = 7;
    s.denominator = 8;
    if (!microtonal::setGrouping(s, "3+2+2", error))
        throw std::runtime_error("golden micro grouping: " + error);
    for (double beat = 0; beat < 7; beat += 0.25)
        meter.i(microtonal::metricWeight(beat, s));
    meter.d(microtonal::phraseLength(s));
    add(meter, microtonal::generate(s, nullptr, cancelled));
    r.record("micro/meter-7-8", meter);
}

// Stage 1 keeps the three existing rules bit-identical: every rule with every kind of palette
// in two EDOs and a ratio tuning, for melodies, chords, melodies over chords and revoicing.
void microtonalRules(Recorder& r) {
    std::atomic<bool> cancelled{false};
    std::string error;
    struct TuningCase {
        const char* name;
        int divisions;
        const char* ratios;
        const char* custom;
    };
    const TuningCase tunings[]{{"19edo", 19, "", "0 2 5 8 11 13 16"},
                               {"31edo", 31, "", "0 5 8 13 18 23 26"},
                               {"just", 7, "1/1 9/8 5/4 4/3 3/2 5/3 15/8", "0 2 4 6"}};
    const char* palettes[]{"all", "5", "7", "custom"};
    const char* grammars[]{"ratios", "steps", "harmonic"};
    int seed = 40;
    for (const auto& t : tunings)
        for (int grammar = 0; grammar < 3; ++grammar)
            for (const char* palette : palettes) {
                const bool generated = palette[0] == '5' || palette[0] == '7';
                if (*t.ratios && generated)
                    continue;
                auto s = microSettings(t.divisions, ++seed);
                s.population = 16;
                s.generations = 12;
                s.grammar = static_cast<microtonal::PitchGrammar>(grammar);
                if (*t.ratios && !pitch::parseRatios(t.ratios, s.tuning, error))
                    throw std::runtime_error("golden rule ratios: " + error);
                if (generated && !microtonal::setGeneratedPalette(s, palette[0] - '0', error))
                    throw std::runtime_error("golden rule palette: " + error);
                if (palette[0] == 'c' && !microtonal::setDegreePalette(s, t.custom, error))
                    throw std::runtime_error("golden rule custom palette: " + error);
                Hash h;
                h.s(microtonal::degreePaletteText(s));
                const auto melody = microtonal::generate(s, nullptr, cancelled);
                add(h, melody);
                add(h, microtonal::evaluate(melody, s));
                microtonal::ChordSettings cs;
                cs.voices = 3 + seed % 2;
                cs.colour = 0.3 + 0.01 * seed;
                const auto chords = microtonal::generateChords(s, cs, cancelled);
                add(h, chords);
                if (chords.count > 0) {
                    add(h, microtonal::evaluateChords(chords, s, cs));
                    const auto over = microtonal::generate(s, nullptr, cancelled, {}, nullptr, &chords);
                    add(h, over);
                    add(h, microtonal::evaluate(over, s, &chords));
                    auto other = cs;
                    other.voicing = 1;
                    add(h, microtonal::revoiceChords(chords, s, other));
                }
                r.record(std::string("micro/rules/") + t.name + "-" + grammars[grammar] + "-" + palette, h);
            }
}

// Rule 3, "Scale and tonic" (D13), with chords from the templates of D14: the listening cases A-H
// of stage 1, recorded with the weights described in docs/TUNING_SYSTEMS_STAGE1_PL.md.
void microtonalScaleTonic(Recorder& r) {
    std::atomic<bool> cancelled{false};
    std::string error;
    struct Case {
        const char* name;
        int divisions;
        const char* ratios;
        const char* scale;    // catalog id; empty uses `palette`
        const char* palette;
        int tonic, voices;
        double colour;
    };
    const Case cases[]{
        {"19edo-major", 19, "", "western:0", "", 0, 3, 0.45},
        {"31edo-major-d", 31, "", "western:0", "", 5, 4, 1.0},
        {"22edo-pajara", 22, "", "", "0 2 4 6 8 11 13 15 17 19", 0, 4, 1.0},
        {"17edo-major", 17, "", "western:0", "", 0, 3, 0.45},
        {"53edo-5limit", 53, "", "western5:0", "", 0, 3, 0.45},
        {"13edo-oneirotonic", 13, "", "", "0 2 4 5 7 9 10 12", 0, 3, 0.45},
        {"just-diatonic-d", 7, "1/1 9/8 5/4 4/3 3/2 5/3 15/8", "", "", 1, 3, 0.45},
        {"12edo-major-d", 12, "", "western:0", "", 2, 3, 0.45},
    };
    int seed = 70;
    for (const auto& c : cases) {
        auto s = microSettings(c.divisions, ++seed);
        s.population = 16;
        s.generations = 12;
        s.grammar = microtonal::PitchGrammar::scaleTonic;
        if (*c.ratios && !pitch::parseRatios(c.ratios, s.tuning, error))
            throw std::runtime_error("golden rule 3 ratios: " + error);
        if (*c.scale) {
            const auto scale = pitch::findScale(s.tuning, c.scale);
            if (!scale)
                throw std::runtime_error(std::string("golden rule 3 scale: ") + c.scale);
            s.paletteCount = 0;
            if (int(scale->degrees.size()) < s.tuning.divisions) {
                std::copy(scale->degrees.begin(), scale->degrees.end(), s.palette.begin());
                s.paletteCount = int(scale->degrees.size());
            }
        }
        if (*c.palette && !microtonal::setDegreePalette(s, c.palette, error))
            throw std::runtime_error("golden rule 3 palette: " + error);
        s.tonic = c.tonic;
        const auto score = [](Hash& h, const microtonal::Score& value) {
            add(h, value);
            h.d(value.consonance).d(value.hierarchy).d(value.scaleMotion).d(value.chordTones);
        };
        Hash h;
        h.s(microtonal::degreePaletteText(s)).i(s.tonic);
        const auto melody = microtonal::generate(s, nullptr, cancelled);
        add(h, melody);
        score(h, microtonal::evaluate(melody, s));
        microtonal::ChordSettings cs;
        cs.voices = c.voices;
        cs.colour = c.colour;
        h.b(microtonal::usesChordTemplates(s, cs));
        const auto chords = microtonal::generateChords(s, cs, cancelled);
        add(h, chords);
        for (const auto& label : microtonal::chordLabels(chords))
            h.i(label.root).i(label.type).d(label.errorCents);
        if (chords.count > 0) {
            add(h, microtonal::evaluateChords(chords, s, cs));
            const auto over = microtonal::generate(s, nullptr, cancelled, {}, nullptr, &chords);
            add(h, over);
            score(h, microtonal::evaluate(over, s, &chords));
            auto other = cs;
            other.voicing = 1;
            add(h, microtonal::revoiceChords(chords, s, other));
        }
        r.record(std::string("micro/scale-tonic/") + c.name, h);
    }
}

std::map<std::string, std::string> readReference(const std::string& path) {
    std::map<std::string, std::string> reference;
    std::ifstream in(path);
    std::string name, hash;
    while (in >> name >> hash)
        reference[name] = hash;
    return reference;
}
} // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::cerr << "usage: golden_tests <reference-directory> [--write]\n";
        return 2;
    }
    const bool write = argc > 2 && std::string(argv[2]) == "--write";
    const std::string path = std::string(argv[1]) + "/" + platform() + ".txt";
    try {
        Recorder r;
        std::vector<composer::Clip> keep;
        conventionalMelodies(r, keep);
        conventionalMeters(r, keep[0]);
        conventionalMicrotones(r);
        conventionalEvolution(r, keep);
        conventionalHarmony(r, keep);
        conventionalEdits(r, keep);
        conventionalTables(r);
        conventionalRiffs(r);
        conventionalComposition(r, keep);
        microtonalEngine(r);
        microtonalRules(r);
        microtonalScaleTonic(r);
        if (write) {
            std::ofstream out(path);
            for (const auto& [name, hash] : r.all())
                out << name << ' ' << hash << '\n';
            if (!out)
                throw std::runtime_error("cannot write " + path);
            std::cout << "Golden: recorded " << r.all().size() << " cases in " << path << "\n";
            return 0;
        }
        const auto reference = readReference(path);
        if (reference.empty()) {
            std::cout << "Golden: no reference for " << platform() << " at " << path
                      << "; record one on the base commit with --write.\n";
            return skipped;
        }
        int failures = 0;
        for (const auto& [name, hash] : r.all()) {
            const auto found = reference.find(name);
            if (found == reference.end()) {
                std::cerr << "NEW " << name << " (not in reference)\n";
                ++failures;
            } else if (found->second != hash) {
                std::cerr << "CHANGED " << name << "\n";
                ++failures;
            }
        }
        for (const auto& [name, hash] : reference)
            if (!r.all().count(name)) {
                std::cerr << "MISSING " << name << "\n";
                ++failures;
            }
        if (failures) {
            std::cerr << failures << " golden case(s) differ from " << path << "\n";
            return 1;
        }
        std::cout << "Golden: " << r.all().size() << " cases identical to " << platform() << " reference.\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "FAILED: " << e.what() << "\n";
        return 1;
    }
}
