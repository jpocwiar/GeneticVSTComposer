#include "ComposerEngine.h"
#include "MicrotonalEngine.h"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {
void check(bool b, const char* message) {
    if (!b)
        throw std::runtime_error(message);
}
bool same(const microtonal::Clip& a, const microtonal::Clip& b) {
    if (a.count != b.count || a.baseHz != b.baseHz || a.length != b.length ||
        !pitch::sameTuning(a.tuning, b.tuning))
        return false;
    for (int i = 0; i < a.count; ++i) {
        const auto& x = a.notes[size_t(i)];
        const auto& y = b.notes[size_t(i)];
        if (x.pitch != y.pitch || x.start != y.start || x.duration != y.duration ||
            x.velocity != y.velocity || x.locked != y.locked)
            return false;
    }
    return true;
}
void testDegreePalettes() {
    using namespace microtonal;
    std::atomic<bool> cancelled{false};
    for (int edo : {7, 8, 19, 31, 72}) {
        Settings s;
        s.tuning.divisions = edo;
        s.population = 24;
        s.generations = 12;
        s.seed = 42;
        std::string error;
        const auto degrees = "0 " + std::to_string(edo / 3) + " " + std::to_string(edo * 2 / 3);
        check(setDegreePalette(s, degrees, error) && valid(s) && degreePaletteText(s) == degrees,
              "valid degree palette was rejected");
        const auto before = s;
        for (const auto& invalid : {"1 2", "0 0", "0 -1", "0 99999999999", "0 2x"})
            check(!setDegreePalette(s, invalid, error) && s.palette == before.palette &&
                      s.paletteCount == before.paletteCount, "invalid palette partially changed settings");
        Stats stats;
        std::vector<Clip> alternatives;
        const auto melody = generate(s, nullptr, cancelled, [&](const Stats& value) { stats = value; }, &alternatives);
        check(same(melody, generate(s, nullptr, cancelled)) && same(melody, alternatives.front()),
              "degree palette broke determinism or the best bank slot");
        check(std::abs(evaluate(melody, s).total - stats.best.total) < 1e-9, "palette winner was changed after scoring");
        for (const auto& clip : alternatives)
            for (int i = 0; i < clip.count; ++i)
                check(std::find(s.palette.begin(), s.palette.begin() + s.paletteCount,
                                clip.notes[size_t(i)].pitch % edo) != s.palette.begin() + s.paletteCount,
                      "microtonal melody left the selected degree palette");
        const auto chords = generateChords(s, {}, cancelled);
        check(valid(chords) && chords.count > 0, "palette chord generation failed");
        for (int i = 0; i < chords.count; ++i)
            check(std::find(s.palette.begin(), s.palette.begin() + s.paletteCount,
                            chords.notes[size_t(i)].pitch % edo) != s.palette.begin() + s.paletteCount,
                  "microtonal chords left the selected degree palette");
        auto parent = melody;
        parent.notes[0].pitch = 1;
        parent.notes[0].locked = true;
        const auto evolved = generate(s, &parent, cancelled);
        check(evolved.notes[0].pitch == 1 && evolved.notes[0].locked &&
                  evolved.notes[0].start == parent.notes[0].start && evolved.notes[0].duration == parent.notes[0].duration,
              "degree palette overwrote a locked source pitch");
    }
    Settings ratios;
    ratios.population = 16;
    ratios.generations = 8;
    std::string error;
    check(pitch::parseRatios("1/1 9/8 7/6 5/4 4/3 3/2 7/4", ratios.tuning, error) &&
              setDegreePalette(ratios, "0 2 5", error), "rational palette setup");
    const auto rational = generate(ratios, nullptr, cancelled);
    check(valid(rational) && rational.count > 0, "rational degree palette failed");
    for (int i = 0; i < rational.count; ++i)
        check(rational.notes[size_t(i)].pitch % 7 == 0 || rational.notes[size_t(i)].pitch % 7 == 2 ||
                  rational.notes[size_t(i)].pitch % 7 == 5, "rational palette rounded to a different degree");
    auto transposed = rational;
    for (int i = 0; i < transposed.count; ++i) transposed.notes[size_t(i)].pitch += 7;
    check(std::abs(musicalSimilarity(rational, transposed) - 1) < 1e-9,
          "microtonal diversity treats a whole-octave transposition as a new contour");
    check(setDegreePalette(ratios, "", error) && ratios.paletteCount == 0, "clearing the degree palette failed");
}

// The tonic (D10): the palette lies above it, melodies close on it and the resolving chord
// contains it.
// Note names typed as degrees (step 6): counted from the tonic, in any order, tonic required.
void testNamedDegrees() {
    using namespace microtonal;
    Settings s;
    s.tuning = pitch::edo(19);
    s.tonic = 3; // D
    std::string error;
    check(setDegreePalette(s, "D E F# G A B C#", error) && degreePaletteText(s) == "0 3 6 8 11 14 17",
          "D major by name in 19-EDO");
    check(setDegreePalette(s, "C# D A F# E B G", error) && degreePaletteText(s) == "0 3 6 8 11 14 17",
          "names in another order");
    check(setDegreePalette(s, "0 F# A", error) && degreePaletteText(s) == "0 6 11", "numbers and names mixed");
    const auto before = degreePaletteText(s);
    check(!setDegreePalette(s, "E F# G", error) && degreePaletteText(s) == before, "names without the tonic");
    check(!setDegreePalette(s, "D H", error) && degreePaletteText(s) == before, "an unknown name was accepted");
    s.tuning = pitch::edo(53);
    s.tonic = 0;
    check(setDegreePalette(s, "C D vE F G vA vB", error) && degreePaletteText(s) == "0 9 17 22 31 39 48",
          "53-EDO 5-limit major by name");
}

// The old Chords-page presets "5 / 7 degrees from fifths" (step 6 replaced them with Tonic and
// Scale): each palette they produced is a scale of the catalog, so nothing a user could pick is lost.
void testFifthsPresetsInCatalog() {
    using namespace microtonal;
    int missing = 0;
    for (int n = 2; n <= 72; ++n)
        for (int tones : {5, 7}) {
            Settings s;
            s.tuning = pitch::edo(n);
            std::string error;
            if (!setGeneratedPalette(s, tones, error))
                continue;
            const std::vector<int> degrees(s.palette.begin(), s.palette.begin() + s.paletteCount);
            if (s.paletteCount == 0 || pitch::identifyScale(s.tuning, degrees))
                continue;
            ++missing;
            std::cout << n << "-EDO " << tones << " from fifths not in the catalog: " << degreePaletteText(s)
                      << '\n';
        }
    check(missing == 0, "a palette of the old fifths presets is missing from the scale catalog");
    // Only where no MOS covers it: 13-EDO lists 7 fifths, 12-EDO does not repeat its diatonic scale.
    const auto has = [](int n, const char* id) { return pitch::findScale(pitch::edo(n), id).has_value(); };
    check(has(13, "fifths:7") && has(10, "fifths:5") && !has(12, "fifths:7") && !has(12, "fifths:5") &&
              !has(19, "fifths:7"),
          "fifths scales appear only where the catalog lacks the chain");
}

void testTonic() {
    using namespace microtonal;
    std::atomic<bool> cancelled{false};
    Settings s;
    s.tuning = pitch::edo(19);
    s.grammar = PitchGrammar::scaleSteps;
    s.population = 48;
    s.generations = 40;
    std::string error;
    check(setDegreePalette(s, "0 3 6 8 11 14 17", error), "tonic palette");
    s.tonic = 5;
    check(valid(s), "tonic 5 of 19-EDO was rejected");
    for (int tonic : {-1, 19}) {
        auto wrong = s;
        wrong.tonic = tonic;
        check(!valid(wrong), "a tonic outside the tuning was accepted");
    }
    const auto inScale = [&](int pitch) {
        const int above = ((pitch - s.tonic) % 19 + 19) % 19;
        return std::find(s.palette.begin(), s.palette.begin() + s.paletteCount, above) !=
               s.palette.begin() + s.paletteCount;
    };
    int closed = 0;
    for (uint32_t seed = 1; seed <= 6; ++seed) {
        s.seed = seed;
        const auto melody = generate(s, nullptr, cancelled);
        check(valid(melody) && melody.count > 0, "melody on a tonic failed");
        for (int i = 0; i < melody.count; ++i)
            check(inScale(melody.notes[size_t(i)].pitch), "melody left the scale above its tonic");
        closed += melody.notes[size_t(melody.count - 1)].pitch % 19 == s.tonic;
    }
    check(closed >= 5, "melodies did not close on the tonic");
    ChordSettings cs;
    cs.resolve = true;
    s.seed = 3;
    const auto chords = generateChords(s, cs, cancelled);
    check(valid(chords) && chords.count > 0, "chords on a tonic failed");
    double last = 0;
    for (int i = 0; i < chords.count; ++i) {
        check(inScale(chords.notes[size_t(i)].pitch), "chords left the scale above their tonic");
        last = std::max(last, chords.notes[size_t(i)].start);
    }
    bool resolved = false;
    for (int i = 0; i < chords.count; ++i)
        resolved |= chords.notes[size_t(i)].start == last && chords.notes[size_t(i)].pitch % 19 == s.tonic;
    check(resolved, "the resolving chord lacks the tonic");
}

void testPitchGrammars() {
    using namespace microtonal;
    Settings s;
    s.population = 16;
    s.generations = 5;
    s.beats = 4;
    s.tuning.divisions = 19;
    std::string error;
    check(setGeneratedPalette(s, 7, error) && degreePaletteText(s) == "0 3 6 8 11 14 17",
          "19-EDO generated fifth chain");
    s.tuning.divisions = 12;
    check(setGeneratedPalette(s, 5, error) && degreePaletteText(s) == "0 2 4 7 9",
          "five-degree generator orientation");
    s.tuning.divisions = 10; // nearest fifth spans six steps; the cycle closes after five.
    const auto oldPalette = s.palette;
    check(!setGeneratedPalette(s, 7, error) && !error.empty() && s.palette == oldPalette &&
              s.paletteCount == 5, "a short generator cycle overwrote the palette");
    s.tuning.divisions = 19;
    setGeneratedPalette(s, 7, error);
    auto phrase = [&](std::initializer_list<int> degrees, bool chord) {
        Clip c;
        c.tuning = s.tuning;
        c.polyphonic = chord;
        for (int d : degrees) {
            c.notes[size_t(c.count)] = {chord ? 0.0 : double(c.count), 1., d, 90};
            ++c.count;
        }
        return c;
    };
    s.grammar = PitchGrammar::scaleSteps;
    check(evaluate(phrase({0, 3, 6, 3}, false), s).harmonicity >
              evaluate(phrase({0, 8, 17, 8}, false), s).harmonicity,
          "scale-step movement counted raw EDO degrees");
    check(evaluateChords(phrase({6, 11, 19}, true), s, {}).harmonicity >
              evaluateChords(phrase({0, 3, 6}, true), s, {}).harmonicity,
          "scale chord stack lost its identity in first inversion");
    auto localChord = phrase({1, 7, 12}, true);
    for (int i = 0; i < localChord.count; ++i)
        localChord.notes[size_t(i)].duration = 4.;
    auto localMelody = phrase({1, 7, 12, 1}, false);
    s.grammar = PitchGrammar::ratioAffinity;
    const double pairAffinity = evaluate(localMelody, s, &localChord).harmonicity -
                                evaluate(localMelody, s).harmonicity;
    s.grammar = PitchGrammar::harmonicSeries;
    check(evaluate(localMelody, s, &localChord).harmonicity >
              evaluate(localMelody, s).harmonicity + pairAffinity + 0.25,
          "harmonic melody ignored the local root of a transposed sounding chord");

    check(pitch::parseRatios("1/1 9/8 7/6 5/4 11/8 3/2 5/3 7/4", s.tuning, error) &&
              setDegreePalette(s, "", error), "rational grammar setup");
    s.grammar = PitchGrammar::harmonicSeries;
    const auto overtone = phrase({0, 3, 5, 7}, true);
    const auto altered = phrase({0, 2, 5, 7}, true);
    check(evaluateChords(overtone, s, {}).harmonicity >
              evaluateChords(altered, s, {}).harmonicity + 0.12,
          "harmonic grammar missed the exact 4:5:6:7 tetrad");
    check(evaluate(phrase({0, 3, 5, 7}, false), s).harmonicity >
              evaluate(phrase({0, 2, 5, 6}, false), s).harmonicity + 0.15,
          "harmonic grammar ignored the sounding melody ratios");
    const auto voiced = revoiceChords(phrase({0, 4}, true), s, {});
    check(voiced.count == 2 && voiced.notes[0].pitch == 8 && voiced.notes[1].pitch == 12,
          "rational revoicing measured register distance in ordinal degrees");
    check(!setGeneratedPalette(s, 5, error) && s.paletteCount == 0,
          "EDO fifth chain silently changed a just-intonation scale");
    std::atomic<bool> cancelled{false};
    for (auto grammar : {PitchGrammar::scaleSteps, PitchGrammar::harmonicSeries, PitchGrammar::scaleTonic}) {
        s.grammar = grammar;
        Stats stats;
        const auto chords = generateChords(s, {}, cancelled, [&](const Stats& v) { stats = v; });
        check(chords.count > 0 && valid(chords) && same(chords, generateChords(s, {}, cancelled)) &&
                  std::abs(evaluateChords(chords, s, {}).total - stats.best.total) < 1e-9,
              "grammar chord search returned an unscored or nonrepeatable winner");
        const auto melody = generate(s, nullptr, cancelled, [&](const Stats& v) { stats = v; }, nullptr, &chords);
        check(melody.count > 0 && valid(melody) && same(melody, generate(s, nullptr, cancelled, {}, nullptr, &chords)) &&
                  std::abs(evaluate(melody, s, &chords).total - stats.best.total) < 1e-9,
              "grammar chord-conditioned melody lost its evaluated winner");
    }
}

// Rule 3 "Scale and tonic" (D12, D13): harmonic entropy, stable degrees above the tonic on strong
// beats, scale-step motion, chord tones and closure on the tonic.
void testScaleAndTonicRule() {
    using namespace microtonal;
    std::atomic<bool> cancelled{false};
    Settings s;
    s.tuning = pitch::edo(19);
    s.population = 48;
    s.generations = 40;
    s.beats = 8;
    std::string error;
    check(setDegreePalette(s, "0 3 6 8 11 14 17", error), "rule 3 palette");
    s.grammar = PitchGrammar::scaleTonic;
    check(valid(s), "rule 3 was rejected");
    auto beyond = s;
    beyond.grammar = static_cast<PitchGrammar>(4);
    check(!valid(beyond), "an unknown rule was accepted");
    auto phrase = [&](std::initializer_list<int> degrees) {
        Clip c;
        c.tuning = s.tuning;
        c.length = double(degrees.size());
        for (int d : degrees) {
            c.notes[size_t(c.count)] = {double(c.count), 1., d, 90};
            ++c.count;
        }
        return c;
    };
    check(evaluate(phrase({0, 11, 0, 11}), s).hierarchy > evaluate(phrase({3, 17, 3, 17}), s).hierarchy + 0.2,
          "rule 3 found the second and seventh as stable as the tonic and fifth");
    check(evaluate(phrase({0, 3, 6, 3}), s).scaleMotion > evaluate(phrase({0, 8, 17, 8}), s).scaleMotion,
          "rule 3 did not prefer scale steps");
    check(evaluate(phrase({0, 11, 0, 11}), s).consonance > evaluate(phrase({0, 3, 0, 3}), s).consonance,
          "rule 3 found a 19-EDO whole tone as consonant as its fifth");
    check(evaluate(phrase({6, 3, 0}), s).closure == 1.0 && evaluate(phrase({0, 3, 6}), s).closure < 0.5,
          "rule 3 closure does not target the tonic");
    // The tonic moves the hierarchy: on D (degree 3) the same phrase is more stable.
    auto onD = s;
    onD.tonic = 3;
    check(evaluate(phrase({3, 14, 3, 14}), onD).hierarchy > evaluate(phrase({3, 14, 3, 14}), s).hierarchy,
          "rule 3 stability ignored the tonic");

    // Explain score: named terms add up to the total, with and without chords, for every rule.
    const auto chords = generateChords(s, {}, cancelled);
    check(valid(chords) && chords.count > 0, "rule 3 chords");
    for (auto grammar : {PitchGrammar::ratioAffinity, PitchGrammar::scaleSteps, PitchGrammar::harmonicSeries,
                         PitchGrammar::scaleTonic})
        for (bool withChords : {false, true}) {
            auto rule = s;
            rule.grammar = grammar;
            const auto melody = generate(rule, nullptr, cancelled, {}, nullptr, withChords ? &chords : nullptr);
            const auto score = evaluate(melody, rule, withChords ? &chords : nullptr);
            const auto terms = scoreTerms(score, rule, withChords);
            double sum = 0;
            for (const auto& term : terms)
                sum += term.points;
            check(std::abs(sum - score.total) < 1e-9, "score terms do not add up to the total");
            const size_t expected = grammar != PitchGrammar::scaleTonic ? 5 : withChords ? 8 : 7;
            check(terms.size() == expected, "score terms of a rule changed");
            if (grammar == PitchGrammar::scaleTonic)
                for (double part : {score.consonance, score.hierarchy, score.scaleMotion, score.chordTones})
                    check(part >= 0 && part <= 1, "a rule 3 part left 0-1");
        }

    // A tonal centre: against rule 1 on the same seeds, rule 3 puts more stable degrees on strong
    // beats and ends on the tonic more often.
    double hierarchy[2]{}, closed[2]{};
    for (uint32_t seed = 1; seed <= 6; ++seed)
        for (int r = 0; r < 2; ++r) {
            auto rule = s;
            rule.seed = seed;
            rule.grammar = r ? PitchGrammar::scaleTonic : PitchGrammar::scaleSteps;
            const auto melody = generate(rule, nullptr, cancelled);
            hierarchy[r] += evaluate(melody, s).hierarchy;
            closed[r] += melody.notes[size_t(melody.count - 1)].pitch % 19 == 0;
        }
    check(hierarchy[1] > hierarchy[0], "rule 3 did not favour stable degrees");
    check(closed[1] >= closed[0] && closed[1] >= 5, "rule 3 did not end on the tonic");
}

// Rule 3 chords (D14): templates on scale degrees, labels from the tones, the reserve.
void testChordTemplates() {
    using namespace microtonal;
    std::atomic<bool> cancelled{false};
    auto settings = [](int divisions, const char* degrees) {
        Settings s;
        s.tuning = pitch::edo(divisions);
        s.population = 40;
        s.generations = 30;
        s.beats = 16;
        s.grammar = PitchGrammar::scaleTonic;
        std::string error;
        check(setDegreePalette(s, degrees, error), "template palette");
        return s;
    };
    const ChordSettings plain;
    auto major12 = settings(12, "0 2 4 5 7 9 11");
    const auto major31 = settings(31, "0 5 10 13 18 23 28");
    const auto super17 = settings(17, "0 3 6 7 10 13 16");
    const auto oneiro13 = settings(13, "0 2 4 5 7 9 10 12");
    check(usesChordTemplates(major12, plain) && usesChordTemplates(major31, plain) &&
              usesChordTemplates(super17, plain),
          "a diatonic scale has no template chords");
    check(!usesChordTemplates(oneiro13, plain), "13-EDO oneirotonic did not fall back to stacked chords");
    // The chain-of-fifths diatonic of 53-EDO has Pythagorean thirds (21.5 c from 5/4): only sus
    // chords fit, and sus2 and sus4 are one type, so it falls back too.
    check(!usesChordTemplates(settings(53, "0 9 18 22 31 40 49"), plain), "53-EDO sus chords counted as two types");
    auto older = major12;
    older.grammar = PitchGrammar::scaleSteps;
    check(!usesChordTemplates(older, plain), "an older rule used templates");
    auto two = plain;
    two.voices = 2;
    check(!usesChordTemplates(major12, two), "two voices used templates");

    auto typeOf = [](const pitch::ChordLabel& label) {
        return label.type < 0 ? std::string() : std::string(pitch::chordTemplates()[size_t(label.type)].id);
    };
    auto cells = [](const Clip& c) {
        int count = 0;
        for (int i = 0; i < c.count; ++i)
            count += i == 0 || c.notes[size_t(i)].start != c.notes[size_t(i - 1)].start;
        return count;
    };
    // D major in 12-EDO without Colour: triads and sus chords of the scale, the last on the tonic.
    major12.tonic = 2;
    auto colourless = plain;
    colourless.colour = 0;
    const auto dMajor = generateChords(major12, colourless, cancelled);
    check(valid(dMajor) && dMajor.count > 0, "12-EDO template chords were not generated");
    check(same(dMajor, generateChords(major12, colourless, cancelled)), "template chords are not deterministic");
    const auto dLabels = chordLabels(dMajor);
    check(int(dLabels.size()) == cells(dMajor), "one label per chord");
    for (const auto& label : dLabels) {
        const auto type = typeOf(label);
        check(type == "maj" || type == "min" || type == "sus4" || type == "sus2",
              "a colourless 12-EDO chord is not a triad of the scale");
        bool inScale = false;
        for (int i = 0; i < major12.paletteCount; ++i)
            inScale |= (major12.palette[size_t(i)] + major12.tonic) % 12 == label.root;
        check(inScale, "a colourless chord root is outside D major");
    }
    check(evaluateChords(dMajor, major12, colourless).closure == 1.0, "the last chord does not stand on the tonic");
    const auto finalType = typeOf(dLabels.back());
    check(dLabels.back().root == 2 && finalType != "sus2" && finalType != "sus4", "the resolution is suspended");

    // 17-EDO has no 4:5:6, so its diatonic chords are subminor, supermajor and their relatives.
    const auto chords17 = generateChords(super17, plain, cancelled);
    for (const auto& label : chordLabels(chords17)) {
        check(label.type >= 0, "a 17-EDO rule 3 chord has no template");
        check(typeOf(label) != "maj" && typeOf(label) != "min", "17-EDO produced a 4:5:6 or 10:12:15");
    }

    // Colour moves 31-EDO from triads to sevenths; a new voicing keeps every label.
    int sevenths[2]{};
    for (uint32_t seed = 1; seed <= 4; ++seed)
        for (int bright = 0; bright < 2; ++bright) {
            auto s = major31;
            s.seed = seed;
            auto c = plain;
            c.voices = 4;
            c.colour = bright;
            const auto chords = generateChords(s, c, cancelled);
            const auto labels = chordLabels(chords);
            for (const auto& label : labels) {
                check(label.type >= 0, "a 31-EDO rule 3 chord has no template");
                const auto type = typeOf(label);
                sevenths[bright] += type == "h7" || type == "maj7" || type == "m7";
            }
            auto open = c;
            open.voicing = 1;
            const auto revoiced = chordLabels(revoiceChords(chords, s, open));
            check(revoiced.size() == labels.size(), "revoice changed the number of chords");
            for (size_t i = 0; i < labels.size(); ++i)
                check(revoiced[i].root == labels[i].root && revoiced[i].type == labels[i].type,
                      "revoice changed a chord label");
        }
    check(sevenths[1] > sevenths[0], "Colour did not favour seventh chords");
    // At 100 % Colour the harmonic seventh, one tone outside the diatonic scale, is admitted fully.
    {
        auto c = plain;
        c.voices = 4;
        c.colour = 1;
        int harmonic = 0;
        for (const auto& label : chordLabels(generateChords(major31, c, cancelled)))
            harmonic += typeOf(label) == "h7";
        check(harmonic > 0, "31-EDO at full Colour has no 4:5:6:7");
    }

    // The reserve still makes chords.
    const auto stacked = generateChords(oneiro13, plain, cancelled);
    check(valid(stacked) && stacked.count > 0, "the 13-EDO reserve made no chords");

    // Over template chords, rule 3 melodies put more chord tones on strong beats than rule 1.
    double chordTones[2]{};
    for (uint32_t seed = 1; seed <= 6; ++seed)
        for (int r = 0; r < 2; ++r) {
            auto s = major12;
            s.seed = seed;
            s.grammar = r ? PitchGrammar::scaleTonic : PitchGrammar::scaleSteps;
            const auto melody = generate(s, nullptr, cancelled, {}, nullptr, &dMajor);
            chordTones[r] += evaluate(melody, major12, &dMajor).chordTones;
        }
    check(chordTones[1] > chordTones[0], "rule 3 melodies ignore the chord tones");
}

void testCombinedLimits() {
    using namespace microtonal;
    Clip melody, chords;
    melody.length = 0.5;
    chords.length = 1.25;
    chords.polyphonic = true;
    std::string error;
    auto rejected = [&](const char* reason) {
        const auto pair = combine(melody, chords, &error);
        check(pair.count == 0 && error.find(reason) != error.npos, "missing or incorrect pair diagnostic");
    };
    rejected("melody");
    melody.count = 1;
    melody.notes[0] = {0, .5, 2, 70};
    rejected("Generate chords");
    chords.count = 1;
    chords.notes[0] = {0, .5, 3, 60};
    chords.baseHz *= 2;
    rejected("tunings");
    chords.baseHz = melody.baseHz;
    const auto pair = combine(melody, chords, &error);
    check(error.empty() && valid(pair) && pair.length == 1.25 && pair.count == 4 &&
              pair.notes[2].start == .5 && pair.notes[3].start == 1 && pair.notes[3].duration == .25,
          "a partial final loop lost or stretched the shorter layer");
    chords.length = 128;
    melody.length = melody.notes[0].duration = .125;
    rejected("512");
    melody.length = chords.length = 1;
    for (int i = 0; i < 15; ++i)
        chords.notes[size_t(i)] = {0, .25, i, 85};
    chords.count = 14;
    check(combine(melody, chords).count == 15, "15 simultaneous MPE voices should fit");
    ++chords.count;
    rejected("15 simultaneous");
    melody.notes[0].start = .25;
    check(combine(melody, chords).count == 16, "note-off and new note on a shared boundary should fit");
}
void testSharedRhythmAndHarmony() {
    using namespace microtonal;
    std::atomic<bool> cancelled{false};
    Settings s;
    s.population = 16;
    s.generations = 10;
    s.bars = 2;
    s.numerator = 7;
    s.denominator = 8;
    s.division = 16;
    s.phraseType = 0;
    std::string error;
    check(setGrouping(s, "2+2+3", error), "micro grouping rejected");
    const auto previous = s;
    check(!setGrouping(s, "3+3", error) && s.groups == previous.groups,
          "invalid grouping partially changed settings");
    composer::Settings conventional;
    conventional.numerator = 7;
    conventional.denominator = 8;
    conventional.groups = s.groups;
    conventional.groupCount = s.groupCount;
    conventional.groupUnit = s.groupUnit;
    for (double beat = 0; beat < 7; beat += 0.25)
        check(metricWeight(beat, s) == composer::metricWeight(beat, conventional),
              "micro meter diverged from the shared metric rules");
    std::vector<Clip> bank;
    Stats stat;
    auto riff = generate(
        s, nullptr, cancelled, [&](const Stats& v) { stat = v; }, &bank);
    check(valid(riff) && riff.count > 0 && riff.length == 7 && riff.grid == 0.25 && riff.numerator == 7 &&
              riff.denominator == 8 && riff.groupCount == 3 && bank.size() == 12 &&
              stat.rhythmEvaluations > 0,
          "micro generator did not use meter, grid, grouping and rhythm planner");
    for (int i = 0; i < riff.count; ++i)
        if (riff.notes[size_t(i)].start >= 3.5)
            for (int j = 0; j < riff.count; ++j)
                if (std::abs(riff.notes[size_t(j)].start - (riff.notes[size_t(i)].start - 3.5)) < 1e-8)
                    check(riff.notes[size_t(j)].pitch == riff.notes[size_t(i)].pitch,
                          "micro riff lost repeated pitch structure");
    riff.notes[0].locked = true;
    s.lockRhythm = true;
    s.mutation = 0.9;
    s.numerator = 5;
    s.denominator = 4;
    s.groupCount = 0;
    const auto evolved = generate(s, &riff, cancelled);
    check(evolved.count == riff.count && evolved.length == riff.length && evolved.numerator == 7 &&
              evolved.denominator == 8,
          "evolution did not retain source meter and timing");
    for (int i = 0; i < riff.count; ++i)
        check(evolved.notes[size_t(i)].start == riff.notes[size_t(i)].start &&
                  evolved.notes[size_t(i)].duration == riff.notes[size_t(i)].duration,
              "Keep rhythm changed timing");
    check(evolved.notes[0].locked && evolved.notes[0].pitch == riff.notes[0].pitch &&
              evolved.notes[0].velocity == riff.notes[0].velocity,
          "locked micro event was changed");
    s.lockRhythm = false;
    s.mode = 2;
    const auto onRhythm = generate(s, &riff, cancelled);
    check(onRhythm.count == riff.count, "melody on rhythm changed note count");
    s = previous;
    s.mode = 1;
    auto rhythm = generate(s, nullptr, cancelled);
    for (int i = 0; i < rhythm.count; ++i)
        check(rhythm.notes[size_t(i)].pitch == 0, "rhythm-only generated pitches");
    s = previous;
    s.phraseType = 2;
    ChordSettings cs;
    cs.rhythm = 2;
    for (int edo : {7, 8, 19, 72}) {
        s.tuning.divisions = edo;
        s.seed = uint32_t(edo);
        Stats final;
        const auto chords = generateChords(s, cs, cancelled, [&](const Stats& v) { final = v; });
        const auto again = generateChords(s, cs, cancelled);
        check(valid(chords) && chords.polyphonic && chords.count == 18 && chords.length == 7 &&
                  same(chords, again),
              "micro chord timeline, polyphony or determinism");
        check(final.generation == s.generations && final.best.total >= final.initialBest &&
                  std::abs(evaluateChords(chords, s, cs).total - final.best.total) < 1e-9,
              "chord search reported an unscored result");
        for (int i = 0; i < chords.count; i += cs.voices) {
            check(chords.notes[size_t(i)].duration == (i / cs.voices % 3 == 2 ? 1.5 : 1.0),
                  "chord rhythm ignored grouping");
            for (int a = 0; a < cs.voices; ++a)
                for (int b = a + 1; b < cs.voices; ++b)
                    check(chords.notes[size_t(i + a)].pitch % edo !=
                              chords.notes[size_t(i + b)].pitch % edo,
                          "micro chord search collapsed to octave doublings");
        }
        cs.voicing = 1;
        const auto voiced = revoiceChords(chords, s, cs);
        check(valid(voiced) && voiced.count == chords.count, "micro revoicing lost events");
        for (int i = 0; i < chords.count; i += cs.voices) {
            std::array<int, 6> old{}, now{};
            for (int v = 0; v < cs.voices; ++v) {
                old[size_t(v)] = chords.notes[size_t(i + v)].pitch % edo;
                now[size_t(v)] = voiced.notes[size_t(i + v)].pitch % edo;
            }
            std::sort(old.begin(), old.end());
            std::sort(now.begin(), now.end());
            check(old == now, "revoicing changed chord pitch classes");
        }
        cs.voicing = 0;
        const auto melody = generate(s, nullptr, cancelled, {}, nullptr, &chords);
        const auto combined = combine(melody, chords);
        check(valid(combined) && combined.polyphonic && combined.count == melody.count + chords.count,
              "micro melody/chord combination");
    }
    check(pitch::parseRatios("1/1 9/8 7/6 5/4 4/3 3/2 7/4", s.tuning, error), "ratio chord test tuning");
    auto justChords = generateChords(s, cs, cancelled);
    check(valid(justChords) && justChords.count > 0, "rational chord generator");
    s.bars = 1;
    s.numerator = 1;
    s.denominator = 32;
    s.groupCount = 0;
    s.groupUnit = 32;
    check(valid(s) && generate(s, nullptr, cancelled).length == 0.125, "short meter cannot generate");
    Clip timing;
    timing.count = 4;
    timing.length = 2;
    timing.grid = 0.25;
    timing.seed = 42;
    for (int i = 0; i < 4; ++i)
        timing.notes[size_t(i)] = {i * 0.25, 0.2, i, 96, false};
    const auto unchanged = timing;
    s.swing = 0.5;
    s.gate = 0.5;
    s.humanize = 0.3;
    for (int i = 0; i < timing.count; ++i) {
        const auto a = performedEvent(timing, i, s), b = performedEvent(timing, i, s);
        check(a.start == b.start && a.duration == b.duration && a.velocity == b.velocity &&
                  a.duration <= 0.1 + 1e-10,
              "micro performance is not deterministic or ignores gate");
        if (i + 1 < timing.count)
            check(a.start + a.duration <= performedEvent(timing, i + 1, s).start + 1e-9,
                  "mono micro performance overlaps bends");
    }
    check(same(timing, unchanged) && performedEvent(timing, 1, s).start != timing.notes[1].start,
          "micro performance rewrote storage or ignored swing/humanize");
    timing.length = 0.375;
    timing.count = 3;
    timing.notes[0] = {0, 0.25, 0, 90};
    timing.notes[1] = {0.25, 0.10, 1, 90};
    timing.notes[2] = {0.35, 0.025, 2, 90};
    s.humanize = 0;
    s.gate = 1;
    auto swung = timing;
    for (int i = 0; i < swung.count; ++i)
        swung.notes[size_t(i)] = performedEvent(timing, i, s);
    check(valid(swung) && swung.notes[1].start == 0.3125 && swung.notes[2].start > swung.notes[1].start,
          "swing collapsed the final notes of a partial grid pair");
}
} // namespace
int main() {
    using namespace microtonal;
    try {
        // Standard 12-TET degrees are MIDI keys: same Hz, and MIDI encoding returns the key unbent.
        for (int key = 0; key < 128; ++key) {
            const double hz = pitch::frequency(pitch::standard12(), pitch::midiZeroHz, key);
            const double expected = 440.0 * std::exp2((key - 69) / 12.0);
            check(std::abs(hz / expected - 1) < 1e-12, "standard 12-TET degree is not its MIDI key frequency");
            const auto encoded = pitch::midiPitch(hz);
            check(encoded.key == key && std::abs(encoded.cents) < 1e-9, "12-TET MIDI encoding is bent");
        }
        check(pitch::Tuning{}.divisions == 12 && Settings{}.tuning.divisions == 7 && Clip{}.tuning.divisions == 7,
              "default tunings changed");
        std::atomic<bool> cancelled{false};
        Settings s;
        s.population = 16;
        s.generations = 12;
        s.beats = 8;
        for (int edo : {2, 7, 8, 19, 31, 72}) {
            s.tuning.divisions = edo;
            check(std::abs(pitch::cents(s.tuning, 1) - 1200.0 / edo) < 1e-10, "EDO step rounded to semitones");
            check(std::abs(pitch::cents(s.tuning, edo) - 1200) < 1e-10, "EDO octave");
            Stats final;
            const auto a = generate(s, nullptr, cancelled, [&](const Stats& stat) { final = stat; });
            const auto b = generate(s, nullptr, cancelled);
            check(valid(a) && a.count > 0 && same(a, b), "EDO validity or seeded determinism");
            check(final.evaluations == uint64_t(s.population + (s.population - 1) * s.generations),
                  "micro search budget is not real");
            check(final.generation == s.generations && final.best.total >= final.initialBest,
                  "micro elitism or generation count");
            check(std::abs(evaluate(a, s).total - final.best.total) < 1e-10,
                  "winner was changed after evaluation");
            const auto evolved = generate(s, &a, cancelled);
            check(valid(evolved) && evaluate(evolved, s).total + 1e-10 >= evaluate(a, s).total,
                  "micro evolution lost the elite");
            check(std::abs(frequency(a, edo) / frequency(a, 0) - 2) < 1e-12, "octave frequency");
        }
        std::string error;
        pitch::Tuning ratios;
        check(pitch::parseRatios("1/1 9/8 7/6 5/4 4/3 3/2 7/4", ratios, error), "rational tuning parser");
        const auto original = pitch::ratioText(ratios);
        for (const char* invalid : {"", "1/1", "0/0 3/2", "1/1 2/1", "1/1 3/2 5/4", "1/1 2/2", "1/1 3/2junk",
                                    "1/1 9999999999999/2"}) {
            check(!pitch::parseRatios(invalid, ratios, error), "invalid ratio accepted");
            check(pitch::ratioText(ratios) == original, "invalid parsing partially changed the tuning");
        }
        s.tuning = ratios;
        auto c = generate(s, nullptr, cancelled);
        check(valid(c), "ratio search invalid");
        check(std::abs(frequency(c, 5) / frequency(c, 0) - 1.5) < 1e-12, "pure 3/2 mistuned");
        // In a nonuniform scale, one degree from 7/6 to 5/4 is NOT the interval 1/1 to 9/8.
        c.count = 2;
        c.notes[0] = {0, 0.4, 2, 90};
        c.notes[1] = {1, 0.4, 3, 90};
        const double actual = pitch::approximateRatio(pitch::cents(ratios, 3) - pitch::cents(ratios, 2)).affinity;
        const double expected = 0.75 * actual + 0.125 * (pitch::approximateRatio(pitch::cents(ratios, 2)).affinity +
                                                         pitch::approximateRatio(pitch::cents(ratios, 3)).affinity);
        check(std::abs(evaluate(c, s).harmonicity - expected) < 1e-10,
              "ratio fitness assumed equally spaced degrees");
        check(std::abs(evaluate(c, s).closure - 0.5 * actual) < 1e-10,
              "ratio loop closure assumed equally spaced degrees");
        const auto fifth = pitch::approximateRatio(1200 * std::log2(1.5));
        check(fifth.ratio.numerator == 3 && fifth.ratio.denominator == 2 &&
                  std::abs(fifth.errorCents) < 1e-10,
              "rational approximation");
        check(fifth.affinity > pitch::approximateRatio(660).affinity, "simple ratio preference");
        check(std::abs(pitch::approximateRatio(1199.999).affinity - pitch::approximateRatio(0.001).affinity) < 1e-10,
              "octave affinity is discontinuous at the period boundary");
        Settings invalid = s;
        invalid.baseHz = NAN;
        check(!valid(invalid) && generate(invalid, nullptr, cancelled).count == 0,
              "invalid settings reached search");
        cancelled.store(true);
        check(generate(s, nullptr, cancelled).count == 0, "micro search ignored cancellation");
        cancelled.store(false);
        auto aborted = generate(s, nullptr, cancelled, [&](const Stats& stat) {
            if (stat.generation == 2)
                cancelled.store(true);
        });
        check(aborted.count == 0, "partial cancelled result was committed");
        cancelled.store(false);
        Settings large;
        large.population = 16;
        large.generations = 300;
        for (bool harmony : {false, true}) {
            Stats final;
            int reports = 0;
            auto observe = [&](const Stats& stats) {
                if (stats.evaluations > 0)
                    check(stats.generation == reports++, "large micro search skipped a generation");
                final = stats;
            };
            const auto result = harmony ? generateChords(large, {}, cancelled, observe)
                                        : generate(large, nullptr, cancelled, observe);
            check(result.count > 0 && reports == 301 && final.generation == 300 && final.evaluations == 4516,
                  "large micro search silently capped the generation/evaluation budget");
            check(harmony || final.rhythmEvaluations == 4816, "large micro rhythm planner capped its budget");
        }
        testSharedRhythmAndHarmony();
        testCombinedLimits();
        testDegreePalettes();
        testTonic();
        testNamedDegrees();
        testFifthsPresetsInCatalog();
        testScaleAndTonicRule();
        testChordTemplates();
        testPitchGrammars();
        std::cout << "Microtonal engine: EDO / rational pitches, exact Hz, independent fitness, real GA, "
                     "determinism and cancellation passed.\n";
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
