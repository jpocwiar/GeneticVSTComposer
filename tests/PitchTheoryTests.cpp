// Pitch theory of the general module (docs/TUNING_SYSTEMS_STAGE1_PL.md, step 1): scales,
// note names, harmonic entropy and chords approximated by the tuning.
#include "ComposerEngine.h"
#include "MicrotonalEngine.h"
#include "PitchTheory.h"
#include <chrono>
#include <cmath>
#include <iostream>
#include <set>
#include <stdexcept>
#include <string>

namespace {
void check(bool condition, const std::string& message) {
    if (!condition)
        throw std::runtime_error(message);
}
std::string list(const std::vector<int>& degrees) {
    std::string text;
    for (const int d : degrees)
        text += (text.empty() ? "" : " ") + std::to_string(d);
    return "[" + text + "]";
}
constexpr double c3 = 130.8127826503;
const int menuEdos[]{7, 8, 9, 10, 12, 13, 17, 19, 22, 24, 31, 53};

void edoStructure() {
    for (const int n : menuEdos) {
        const bool letters = n != 8 && n != 9 && n != 10 && n != 13;
        check(pitch::hasDiatonicFifth(n) == letters, std::to_string(n) + "-EDO letter names");
    }
    check(pitch::sharpSteps(7) == 0 && pitch::sharpSteps(12) == 1 && pitch::sharpSteps(31) == 2 &&
              pitch::sharpSteps(22) == 3 && pitch::sharpSteps(53) == 5,
          "chromatic semitones");
    check(pitch::mappedSteps(31, 5, 4) == 10 && pitch::mappedSteps(31, 7, 4) == 25 && pitch::mappedSteps(22, 5, 4) == 7 &&
              pitch::mappedSteps(53, 5, 4) == 17 && pitch::mappedSteps(12, 7, 4) == 10,
          "patent val mapping");
    check(pitch::mappedSteps(19, 5, 4) + pitch::mappedSteps(19, 6, 5) == pitch::mappedSteps(19, 3, 2),
          "val mapping is consistent");
}

void westernScales() {
    const auto twelve = pitch::edo(12);
    for (const int scale : {0, 1, 2, 3, 4, 5, 6, 7, 10, 11, 12, 13, 14, 15}) {
        const auto found = pitch::findScale(twelve, "western:" + std::to_string(scale));
        check(found.has_value(), "12-EDO lacks Western scale " + std::to_string(scale));
        check(found->degrees == composer::scaleIntervals(scale),
              "12-EDO Western scale " + std::to_string(scale) + " is " + list(found->degrees));
    }
    // Spelled scales differ by temperament: harmonic minor in 31-EDO (meantone) and 22-EDO.
    check(pitch::findScale(pitch::edo(31), "western:6")->degrees == std::vector<int>{0, 5, 8, 13, 18, 21, 28},
          "31-EDO harmonic minor");
    check(pitch::findScale(pitch::edo(22), "western:6")->degrees == std::vector<int>{0, 4, 5, 9, 13, 14, 21},
          "22-EDO harmonic minor");
    check(!pitch::findScale(pitch::edo(19), "western:13"), "19-EDO has no whole-tone scale");
    check(pitch::findScale(pitch::edo(24), "western:13")->degrees == std::vector<int>{0, 4, 8, 12, 16, 20},
          "24-EDO whole-tone scale");
    check(!pitch::findScale(pitch::edo(13), "western:0"), "13-EDO has no letter names, so no spelled scales");
    // 5-limit major and minor where 5/4 is a step below the Pythagorean third (D9 addition).
    const auto just53 = pitch::findScale(pitch::edo(53), "western5:0");
    check(just53 && just53->degrees == std::vector<int>{0, 9, 17, 22, 31, 39, 48} &&
              just53->name == "Major (5-limit)",
          "53-EDO 5-limit major");
    check(pitch::findScale(pitch::edo(53), "western5:1")->degrees == std::vector<int>{0, 9, 14, 22, 31, 36, 45},
          "53-EDO 5-limit minor");
    check(pitch::findScale(pitch::edo(22), "western5:0")->degrees == std::vector<int>{0, 4, 7, 9, 13, 16, 20},
          "22-EDO 5-limit major");
    check(pitch::findScale(pitch::edo(41), "western5:0").has_value(), "41-EDO 5-limit major");
    for (const int n : {12, 17, 19, 24, 31})
        check(!pitch::findScale(pitch::edo(n), "western5:0"),
              std::to_string(n) + "-EDO lists a 5-limit major it does not need");
    for (const int n : menuEdos)
        check(pitch::scaleCatalog(pitch::edo(n)).back().id == "all", std::to_string(n) + "-EDO lacks All degrees");
}

void mos() {
    auto counts = [](int n, int period, int g, int size, int mode) {
        return pitch::stepCounts(pitch::mosDegrees(n, period, g, size, mode), n);
    };
    check(pitch::mosDegrees(12, 12, 7, 7, 1) == std::vector<int>{0, 2, 4, 5, 7, 9, 11}, "12-EDO Ionian");
    check(pitch::mosDegrees(12, 12, 7, 7, 0) == std::vector<int>{0, 2, 4, 6, 7, 9, 11}, "12-EDO Lydian is mode 0");
    for (const auto& [n, large, small] : std::initializer_list<std::array<int, 3>>{
             {19, 3, 2}, {31, 5, 3}, {22, 4, 1}, {53, 9, 4}, {17, 3, 1}}) {
        const auto d = pitch::mosDegrees(n, n, pitch::fifthSteps(n), 7, 1);
        std::set<int> steps;
        for (size_t i = 0; i < d.size(); ++i)
            steps.insert((i + 1 < d.size() ? d[i + 1] : n) - d[i]);
        check(steps == std::set<int>{small, large} && pitch::stepCounts(d, n) == std::pair<int, int>{5, 2},
              std::to_string(n) + "-EDO diatonic steps " + list(d));
    }
    check(counts(9, 9, 5, 7, 0) == std::pair<int, int>{2, 5}, "9-EDO mavila is 2L 5s");
    check(counts(22, 11, 2, 10, 0) == std::pair<int, int>{2, 8}, "22-EDO pajara is 2L 8s");
    check(counts(13, 13, 5, 8, 0) == std::pair<int, int>{5, 3}, "13-EDO oneirotonic is 5L 3s");
    check(pitch::mosDegrees(7, 7, 4, 7, 0).empty(), "equal steps are not a MOS");

    auto hasFamily = [](int n, const char* family) {
        for (const auto& s : pitch::scaleCatalog(pitch::edo(n)))
            if (s.family == family)
                return true;
        return false;
    };
    check(hasFamily(22, "2L 8s") && hasFamily(13, "5L 3s"), "catalog lacks pajara or oneirotonic");
    check(!hasFamily(12, "5L 2s") && !hasFamily(31, "5L 2s"), "diatonic modes repeat the Western scales");
    for (const int n : menuEdos)
        for (const auto& s : pitch::scaleCatalog(pitch::edo(n))) {
            if (s.group != pitch::ScaleGroup::mos)
                continue;
            check(pitch::findScale(pitch::edo(n), s.id)->degrees == s.degrees, "MOS id does not round-trip: " + s.id);
            check(s.degrees.size() >= 5 && s.degrees.size() <= 12 && s.pattern.size() == s.degrees.size(),
                  "MOS size or pattern: " + s.id);
        }
    // Today's "5/7 degrees from fifths" palettes are catalog scales with the same degrees.
    for (const int n : menuEdos)
        for (const int tones : {5, 7}) {
            microtonal::Settings s;
            s.tuning = pitch::edo(n);
            std::string error;
            if (!microtonal::setGeneratedPalette(s, tones, error))
                continue;
            const std::vector<int> palette(s.palette.begin(), s.palette.begin() + s.paletteCount);
            const auto scale = pitch::identifyScale(s.tuning, palette);
            // Equal steps (10-EDO's five fifths are 5-EDO) are not a MOS; they stay custom degrees.
            const bool trivial = int(palette.size()) == n || pitch::stepCounts(palette, n).first == 0;
            check(trivial || scale.has_value(), std::to_string(n) + "-EDO fifths palette " + std::to_string(tones) +
                                                    " is not in the catalog: " + list(palette));
            if (pitch::hasDiatonicFifth(n) && !trivial)
                check(scale->id == (tones == 7 ? "western:0" : "western:4"),
                      std::to_string(n) + "-EDO fifths palette is " + scale->id);
        }
}

void names() {
    const auto twelve = pitch::edo(12);
    const int semitone[7]{0, 2, 4, 5, 7, 9, 11};
    for (int d = 0; d < 24; ++d) {
        const auto name = pitch::noteName(twelve, c3, d);
        const int letter = int(std::string("CDEFGAB").find(name[0]));
        int sharps = 0;
        size_t i = 1;
        for (; i < name.size() && (name[i] == '#' || name[i] == 'b'); ++i)
            sharps += name[i] == '#' ? 1 : -1;
        check(letter >= 0 && (semitone[letter] + sharps + 120) % 12 == d % 12 &&
                  std::stoi(name.substr(i)) == 3 + d / 12,
              "12-EDO degree " + std::to_string(d) + " is " + name);
    }
    check(pitch::noteName(twelve, c3, 10, 5) == "Bb3", "F major spells B-flat");
    check(pitch::noteName(twelve, c3, 6, 7) == "F#3", "G major spells F-sharp");
    const char* thirtyOne[]{"C3", "^C3", "C#3", "Db3", "vD3", "D3"};
    for (int d = 0; d < 6; ++d)
        check(pitch::noteName(pitch::edo(31), c3, d) == thirtyOne[d],
              "31-EDO degree " + std::to_string(d) + " is " + pitch::noteName(pitch::edo(31), c3, d));
    check(pitch::noteName(pitch::edo(24), c3, 1) == "^C3", "24-EDO quarter tone");
    check(pitch::noteName(pitch::edo(19), c3, 19) == "C4", "octave number");
    check(pitch::noteName(pitch::edo(31), c3, 28) == "B3" && pitch::noteName(pitch::edo(31), c3, 30) == "vC4",
          "31-EDO degree 30 is " + pitch::noteName(pitch::edo(31), c3, 30));
    check(pitch::noteName(pitch::edo(19), 440.0, 0) == "A4", "anchor 440 Hz");
    check(std::abs(pitch::anchorOffsetCents(200.0) - 34.99) < 0.05 && pitch::noteName(pitch::edo(19), 200.0, 0) == "G3",
          "anchor between notes");
    check(pitch::noteName(pitch::edo(13), c3, 5) == "5", "13-EDO uses degree numbers");
    microtonal::Settings just;
    std::string error;
    check(microtonal::parseRatios("1/1 9/8 5/4 4/3 3/2 5/3 15/8", just.tuning, error), error);
    check(pitch::noteName(just.tuning, c3, 9) == "5/4", "ratio tunings name ratios");
    // A tonic on ^C spells its scale with ups rather than enharmonic letters.
    check(pitch::noteName(pitch::edo(31), c3, 11, 1, false) == "^E", "^C major third");
    for (const int n : menuEdos) {
        if (!pitch::hasDiatonicFifth(n))
            continue;
        for (int tonic : {0, 1, n / 2}) {
            std::set<std::string> seen;
            for (int d = 0; d < 3 * n; ++d)
                check(seen.insert(pitch::noteName(pitch::edo(n), c3, d, tonic)).second,
                      std::to_string(n) + "-EDO repeats the name " + pitch::noteName(pitch::edo(n), c3, d, tonic));
        }
    }
    check(pitch::intervalName(twelve, 7) == "P5" && pitch::intervalName(twelve, 1) == "m2" &&
              pitch::intervalName(twelve, 4) == "M3" && pitch::intervalName(twelve, 12) == "P8",
          "12-EDO interval names");
    check(pitch::intervalName(pitch::edo(31), 10) == "M3" && pitch::intervalName(pitch::edo(22), 7) == "vM3" &&
              pitch::intervalName(pitch::edo(53), 17) == "vM3" &&
              (pitch::intervalName(pitch::edo(24), 7) == "^m3" || pitch::intervalName(pitch::edo(24), 7) == "vM3"),
          "interval names " + pitch::intervalName(pitch::edo(22), 7) + " " + pitch::intervalName(pitch::edo(24), 7));
}

// Scale spellings and names typed as degrees (step 6).
void spellingAndParsing() {
    const auto twelve = pitch::edo(12);
    const auto phrygian = *pitch::findScale(twelve, "western:10");
    check(pitch::scaleNoteName(twelve, c3, 1, 0, phrygian) == "Db3", "C Phrygian spells D flat");
    check(pitch::noteName(twelve, c3, 1, 0) == "C#3" || pitch::noteName(twelve, c3, 1, 0) == "Db3",
          "plain name of degree 1");
    const auto lydian = *pitch::findScale(twelve, "western:7");
    check(pitch::scaleNoteName(twelve, c3, 6, 0, lydian) == "F#3", "C Lydian spells F sharp");
    // D Phrygian in 12-EDO: D Eb F G A Bb C; Eb, not D#.
    check(pitch::scaleNoteName(twelve, c3, 3, 2, phrygian, false) == "Eb", "D Phrygian spells E flat");
    const auto t53 = pitch::edo(53);
    const auto just = *pitch::findScale(t53, "western5:0");
    check(pitch::scaleNoteName(t53, c3, 17, 0, just) == "vE3" && pitch::scaleNoteName(t53, c3, 39, 0, just) == "vA3",
          "53-EDO 5-limit major spells vE and vA");
    // Off the scale the plain spelling stays.
    check(pitch::scaleNoteName(twelve, c3, 1, 0, lydian) == pitch::noteName(twelve, c3, 1, 0),
          "a degree outside the scale changed its name");

    const auto t31 = pitch::edo(31);
    auto degree = [](const pitch::Tuning& t, const char* name) { return pitch::degreeOfName(t, c3, name).value_or(-1); };
    check(degree(t31, "C") == 0 && degree(t31, "vE") == 9 && degree(t31, "E") == 10 && degree(t31, "C#") == 2 &&
              degree(t31, "Db") == 3 && degree(t31, "^C") == 1 && degree(t31, "e") == 10,
          "31-EDO names to degrees");
    check(degree(t31, "C4") == 31 && degree(t31, "vE3") == 9 && degree(t31, "B2") == -1,
          "names with octaves");
    check(degree(twelve, "A3") == 9 && degree(twelve, "Bb") == 10 && degree(twelve, "B\xe2\x99\xad") == 10,
          "12-EDO names and the flat sign");
    check(degree(t31, "H") == -1 && degree(t31, "") == -1 && degree(t31, "vv") == -1, "nonsense names");
    check(degree(pitch::edo(13), "C") == -1, "13-EDO has no letter names");
    pitch::Tuning ratios;
    std::string error;
    check(pitch::parseRatios("1/1 9/8 5/4 3/2", ratios, error), "ratios");
    check(degree(ratios, "5/4") == 2 && degree(ratios, "7/4") == -1, "ratio names");
    // Names round-trip for every degree of the menu EDOs with letters.
    for (const int n : {12, 17, 19, 22, 24, 31, 53}) {
        const auto t = pitch::edo(n);
        for (int d = 0; d < 2 * n; ++d)
            check(pitch::degreeOfName(t, c3, pitch::noteName(t, c3, d, 0)) == d,
                  std::to_string(n) + "-EDO name of degree " + std::to_string(d) + " does not read back");
    }
}

void entropy() {
    const auto start = std::chrono::steady_clock::now();
    const double fifth = pitch::harmonicEntropy(701.955);
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    std::cout << "harmonic entropy table: " << ms << " ms\n";
    check(ms < 100, "harmonic entropy table took too long");
    for (const double target : {498.04, 386.31, 701.96, 1200.0}) {
        int best = int(target) - 12;
        for (int c = best; c <= int(target) + 12; ++c)
            if (pitch::harmonicEntropy(c) < pitch::harmonicEntropy(best))
                best = c;
        check(std::abs(best - target) <= 3, "harmonic entropy minimum near " + std::to_string(target) + " at " +
                                                std::to_string(best));
    }
    check(pitch::harmonicEntropy(0) < pitch::harmonicEntropy(20), "unison minimum");
    check(fifth < pitch::harmonicEntropy(386.31) && pitch::harmonicEntropy(386.31) < pitch::harmonicEntropy(315.64) &&
              pitch::harmonicEntropy(550) > pitch::harmonicEntropy(386.31),
          "harmonic entropy order");
    check(std::abs(pitch::harmonicConsonance(701.955) - 1) < 1e-4 && pitch::harmonicConsonance(0) == 1 &&
              pitch::harmonicConsonance(1200) == 1 && pitch::harmonicConsonance(50) < 0.05,
          "consonance scale: " + std::to_string(pitch::harmonicConsonance(701.955)) + " " +
              std::to_string(pitch::harmonicConsonance(0)) + " " + std::to_string(pitch::harmonicConsonance(1200)) +
              " " + std::to_string(pitch::harmonicConsonance(50)));
    check(pitch::harmonicConsonance(386.31) > pitch::harmonicConsonance(400), "just third beats the 12-TET third");
    check(std::abs(pitch::harmonicEntropy(3102) - pitch::harmonicEntropy(1902)) < 1e-12, "folding above two octaves");
}

void chords() {
    auto shape = [](const pitch::Tuning& t, int root, const char* id) -> const pitch::ChordShape* {
        static std::vector<pitch::ChordShape> shapes;
        shapes = pitch::chordShapes(t, root);
        for (const auto& s : shapes)
            if (std::string(pitch::chordTemplates()[size_t(s.type)].id) == id)
                return &s;
        return nullptr;
    };
    auto steps = [](const pitch::ChordShape* s) {
        return s ? std::vector<int>(s->steps.begin(), s->steps.begin() + s->count) : std::vector<int>{};
    };
    const auto twelve = pitch::edo(12);
    check(steps(shape(twelve, 0, "maj")) == std::vector<int>{0, 4, 7}, "12-EDO major");
    check(steps(shape(twelve, 0, "min")) == std::vector<int>{0, 3, 7}, "12-EDO minor");
    check(!shape(twelve, 0, "h7"), "12-EDO harmonic seventh is 31 c off");
    const auto* h7 = shape(pitch::edo(31), 0, "h7");
    check(steps(h7) == std::vector<int>{0, 10, 18, 25} && h7->errorCents < 6.1, "31-EDO harmonic seventh");
    check(!shape(pitch::edo(17), 0, "maj") && shape(pitch::edo(17), 0, "sub") && shape(pitch::edo(17), 0, "sup") &&
              shape(pitch::edo(17), 0, "neu"),
          "17-EDO chords");
    check(!shape(pitch::edo(19), 0, "h7"), "19-EDO 7/4 is 21 c off");
    check(steps(shape(pitch::edo(53), 0, "maj")) == std::vector<int>{0, 17, 31}, "53-EDO major");
    microtonal::Settings just;
    std::string error;
    check(microtonal::parseRatios("1/1 9/8 5/4 4/3 3/2 5/3 15/8", just.tuning, error), error);
    const auto major = pitch::identifyChord(just.tuning, {0, 2, 4});
    check(major.root == 0 && pitch::chordTemplates()[size_t(major.type)].id == std::string("maj") &&
              major.errorCents < 1e-6,
          "just C major");
    check(pitch::identifyChord(just.tuning, {1, 3, 5}).type == -1, "just D-F-A has a 22 c minor third");
    const auto inversion = pitch::identifyChord(twelve, {4, 7, 12});
    check(inversion.root == 0 && pitch::chordName(twelve, c3, inversion) == "C major", "first inversion");
    check(pitch::chordName(pitch::edo(22), c3, pitch::identifyChord(pitch::edo(22), {0, 7, 13})) == "C major",
          "22-EDO 4:5:6 on C");
    check(pitch::chordName(pitch::edo(22), c3, pitch::identifyChord(pitch::edo(22), {4, 11, 17})) == "D major",
          "22-EDO 4:5:6 on D");
    // Symbols for chord charts.
    check(pitch::chordSymbol(twelve, c3, pitch::identifyChord(twelve, {2, 5, 9})) == "Dm", "symbol Dm");
    check(pitch::chordSymbol(pitch::edo(31), c3, pitch::identifyChord(pitch::edo(31), {0, 10, 18, 25})) == "C7",
          "symbol of 4:5:6:7");
    check(pitch::chordSymbol(just.tuning, c3, pitch::identifyChord(just.tuning, {4, 6, 8})) == "3/2 maj",
          "symbol without letter names");
    // The label does not depend on the voicing: C-D-G is G sus4 with either note in the bass.
    check(pitch::identifyChord(twelve, {0, 2, 7}).root == pitch::identifyChord(twelve, {7, 12, 14}).root &&
              pitch::identifyChord(twelve, {0, 2, 7}).type == pitch::identifyChord(twelve, {7, 12, 14}).type,
          "a new voicing changed the chord label");
}
// Prints what the general module offers in every EDO of the menu, for review.
// Fit to scale outside 12-TET: the nearest scale pitch, ties downward, octaves kept.
void fit() {
    const double base = 130.8127826503;
    const auto t19 = pitch::edo(19);
    const int major[]{0, 3, 6, 8, 11, 14, 17};
    auto fitted = [&](const pitch::Tuning& t, const int* degrees, int count, double cents) {
        const double hz = pitch::fitFrequency(t, base, degrees, count, base * std::exp2(cents / 1200));
        return 1200 * std::log2(hz / base);
    };
    auto step = [](double degree) { return degree * 1200.0 / 19; };
    auto same = [](double a, double b) { return std::abs(a - b) < 1e-6; };
    check(same(fitted(t19, major, 7, step(1)), step(0)), "fit: degree 1 goes to 0");
    check(same(fitted(t19, major, 7, step(2)), step(3)), "fit: degree 2 goes to 3");
    check(same(fitted(t19, major, 7, step(18.6)), step(19)), "fit: near the octave goes to the octave");
    check(same(fitted(t19, major, 7, step(-1)), step(-2)), "fit: below the base keeps the octave");
    check(same(fitted(t19, major, 7, step(12.5)), step(11)), "fit: between degrees, ties go down");
    check(same(fitted(t19, nullptr, 0, step(4) + 20), step(4)), "fit: no palette means every degree");
    // Degrees above a tonic: D major on degree 3 takes degree 3 for a pitch at degree 4.
    const int dMajor[]{3, 6, 9, 11, 14, 17, 20};
    check(same(fitted(t19, dMajor, 7, step(4)), step(3)), "fit: degrees above a tonic");
    check(same(fitted(t19, dMajor, 7, step(0)), step(1)), "fit: degree 20 wraps to degree 1");
    // Ratio tunings: a transposed product goes to the nearest degree.
    pitch::Tuning just;
    std::string error;
    check(pitch::parseRatios("1/1 9/8 5/4 3/2", just, error), "fit: ratios");
    check(same(fitted(just, nullptr, 0, 1200 * std::log2(45.0 / 32)), 1200 * std::log2(3.0 / 2)),
          "fit: 45/32 goes to 3/2 in 1/1 9/8 5/4 3/2");
}

void printCatalog() {
    for (const int n : menuEdos) {
        const auto t = pitch::edo(n);
        std::cout << "== " << n << "-EDO\n";
        for (const auto& s : pitch::scaleCatalog(t)) {
            std::cout << "  " << s.id << "  " << s.name;
            if (!s.family.empty())
                std::cout << " [" << s.family << " " << s.pattern << "]";
            std::cout << "  ";
            for (const int d : s.degrees)
                std::cout << pitch::scaleNoteName(t, c3, d, 0, s, false) << ' ';
            std::cout << '\n';
        }
        std::cout << "  chords:";
        for (const auto& c : pitch::chordShapes(t, 0))
            std::cout << ' ' << pitch::chordTemplates()[size_t(c.type)].id << '(' << int(std::lround(c.errorCents)) << ')';
        std::cout << '\n';
    }
}
} // namespace

int main(int argc, char** argv) {
    if (argc > 1 && std::string(argv[1]) == "catalog") {
        printCatalog();
        return 0;
    }
    try {
        entropy(); // First: it times building the table.
        edoStructure();
        westernScales();
        mos();
        names();
        spellingAndParsing();
        chords();
        fit();
        std::cout << "Pitch theory tests passed\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "FAILED: " << e.what() << "\n";
        return 1;
    }
}
