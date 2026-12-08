#include "PitchTheory.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>
#include <numeric>
#include <set>
#include <sstream>
#include <string_view>

namespace pitch {
namespace {
constexpr int primes[]{2, 3, 5, 7, 11, 13};
// Letters C D E F G A B and their positions on the chain of fifths.
constexpr int letterFifths[7]{0, 2, 4, -1, 1, 3, 5};
constexpr char letterNames[] = "CDEFGAB";

int mod(int a, int n) { return ((a % n) + n) % n; }
int floorDiv(int a, int n) { return (a - mod(a, n)) / n; }

// A spelled note: letter, chromatic semitones (#/b) and single steps (^/v).
struct Spelling {
    int letter = 0, sharps = 0, ups = 0;
};
int letterSteps(int divisions, int letter) { return mod(letterFifths[letter] * fifthSteps(divisions), divisions); }
int spelledSteps(int divisions, const Spelling& s) {
    return letterSteps(divisions, s.letter) + s.sharps * sharpSteps(divisions) + s.ups;
}
int fifthsOf(const Spelling& s) { return letterFifths[s.letter] + 7 * s.sharps; }

// The 12-TET note nearest a frequency: its MIDI key and the conventional key-signature spelling.
int anchorKey(double baseHz) {
    return int(std::lround(69.0 + 12.0 * std::log2(baseHz / 440.0)));
}
Spelling anchorSpelling(int key) {
    static constexpr Spelling spellings[12]{{0, 0, 0}, {0, 1, 0}, {1, 0, 0}, {2, -1, 0}, {2, 0, 0}, {3, 0, 0},
                                            {3, 1, 0}, {4, 0, 0}, {5, -1, 0}, {5, 0, 0}, {6, -1, 0}, {6, 0, 0}};
    return spellings[mod(key, 12)];
}

// The simplest spelling of `steps` above C. The context (a tonic's spelling) prefers names
// inside its major key signature and its number of ups, so ^C major is spelled ^C ^D ^E.
Spelling spell(int divisions, int steps, const Spelling* context) {
    const int sharp = sharpSteps(divisions);
    const int centre = context ? fifthsOf(*context) : 0, ups = context ? context->ups : 0;
    Spelling best;
    int bestCost = 1 << 30;
    for (int letter = 0; letter < 7; ++letter)
        for (int sharps = -2; sharps <= 2; ++sharps)
            for (int up = -2; up <= 2; ++up) {
                const Spelling s{letter, sharps, up};
                if (mod(spelledSteps(divisions, s), divisions) != mod(steps, divisions))
                    continue;
                // Sharps and flats must move: 7-EDO has none, so its notes are the seven letters.
                if (sharps != 0 && sharp == 0)
                    continue;
                // Distance on the chain of fifths, steeply worse far out: 53-EDO names 5/4 vE,
                // not F-flat. One ^ or v costs more than any 12-EDO spelling, so 12-EDO never uses them.
                const int fifths = fifthsOf(s);
                const int distance = context ? std::max({0, centre - 1 - fifths, fifths - (centre + 5)})
                                             : std::abs(fifths);
                const int far = context ? 3 * std::max(0, distance - 3) : 4 * std::max(0, distance - 6);
                int cost = 10 * std::abs(up - ups) + (std::abs(sharps) == 2 ? 8 : 0) + distance + far;
                // Equal costs: flats before sharps (A-flat, not G-sharp, in C).
                cost = 2 * cost + (sharps > 0 ? 1 : 0);
                if (cost < bestCost) {
                    bestCost = cost;
                    best = s;
                }
            }
    return best;
}
std::string spellingText(const Spelling& s) {
    std::string text;
    for (int i = 0; i < std::abs(s.ups); ++i)
        text += s.ups > 0 ? '^' : 'v';
    text += letterNames[s.letter];
    for (int i = 0; i < std::abs(s.sharps); ++i)
        text += s.sharps > 0 ? '#' : 'b';
    return text;
}
// Steps from the C below the anchor note to degree 0, and that C's octave number.
void anchor(const Tuning& t, double baseHz, int& degreeZero, int& octave) {
    const int key = anchorKey(baseHz);
    degreeZero = spelledSteps(t.divisions, anchorSpelling(key));
    octave = floorDiv(key, 12) - 1;
}
Spelling tonicSpelling(const Tuning& t, double baseHz, int tonic) {
    int zero = 0, octave = 0;
    anchor(t, baseHz, zero, octave);
    return spell(t.divisions, zero + tonic, nullptr);
}

int nearestDegree(const Tuning& t, double targetCents, int from, int to) {
    int best = from;
    for (int d = from; d <= to; ++d)
        if (std::abs(cents(t, d) - targetCents) < std::abs(cents(t, best) - targetCents))
            best = d;
    return best;
}

// ---- Scales
struct WesternSpelling {
    int engineScale;
    const char* name;
    std::vector<Spelling> notes;
};
const std::vector<WesternSpelling>& westernSpellings() {
    // Letter and sharps of every note on C; the engine's scale numbers (ComposerEngine::scaleIntervals).
    auto n = [](std::initializer_list<std::pair<int, int>> notes) {
        std::vector<Spelling> out;
        for (const auto& [letter, sharps] : notes)
            out.push_back({letter, sharps, 0});
        return out;
    };
    static const std::vector<WesternSpelling> scales{
        {0, "Major", n({{0, 0}, {1, 0}, {2, 0}, {3, 0}, {4, 0}, {5, 0}, {6, 0}})},
        {1, "Natural minor", n({{0, 0}, {1, 0}, {2, -1}, {3, 0}, {4, 0}, {5, -1}, {6, -1}})},
        {2, "Dorian", n({{0, 0}, {1, 0}, {2, -1}, {3, 0}, {4, 0}, {5, 0}, {6, -1}})},
        {3, "Mixolydian", n({{0, 0}, {1, 0}, {2, 0}, {3, 0}, {4, 0}, {5, 0}, {6, -1}})},
        {4, "Major pentatonic", n({{0, 0}, {1, 0}, {2, 0}, {4, 0}, {5, 0}})},
        {5, "Minor pentatonic", n({{0, 0}, {2, -1}, {3, 0}, {4, 0}, {6, -1}})},
        {6, "Harmonic minor", n({{0, 0}, {1, 0}, {2, -1}, {3, 0}, {4, 0}, {5, -1}, {6, 0}})},
        {7, "Lydian", n({{0, 0}, {1, 0}, {2, 0}, {3, 1}, {4, 0}, {5, 0}, {6, 0}})},
        {10, "Phrygian", n({{0, 0}, {1, -1}, {2, -1}, {3, 0}, {4, 0}, {5, -1}, {6, -1}})},
        {11, "Locrian", n({{0, 0}, {1, -1}, {2, -1}, {3, 0}, {4, -1}, {5, -1}, {6, -1}})},
        {12, "Melodic minor", n({{0, 0}, {1, 0}, {2, -1}, {3, 0}, {4, 0}, {5, 0}, {6, 0}})},
        {13, "Whole tone", {}},
        {14, "Blues", n({{0, 0}, {2, -1}, {3, 0}, {4, -1}, {4, 0}, {6, -1}})},
        {15, "Phrygian dominant", n({{0, 0}, {1, -1}, {2, 0}, {3, 0}, {4, 0}, {5, -1}, {6, -1}})},
    };
    return scales;
}
// Major and minor with just thirds and sixths (5/4, 6/5, 5/3, 8/5, 15/8, 9/5) in ups and downs.
// They differ from the chain-of-fifths spellings only where the tuning splits the syntonic comma.
const std::vector<WesternSpelling>& fiveLimitSpellings() {
    auto n = [](std::initializer_list<Spelling> notes) { return std::vector<Spelling>(notes); };
    static const std::vector<WesternSpelling> scales{
        {0, "Major (5-limit)", n({{0, 0, 0}, {1, 0, 0}, {2, 0, -1}, {3, 0, 0}, {4, 0, 0}, {5, 0, -1}, {6, 0, -1}})},
        {1, "Natural minor (5-limit)", n({{0, 0, 0}, {1, 0, 0}, {2, -1, 1}, {3, 0, 0}, {4, 0, 0}, {5, -1, 1}, {6, -1, 1}})},
        {6, "Harmonic minor (5-limit)", n({{0, 0, 0}, {1, 0, 0}, {2, -1, 1}, {3, 0, 0}, {4, 0, 0}, {5, -1, 1}, {6, 0, -1}})},
    };
    return scales;
}
// The spelled notes of a Western or 5-limit catalog scale on C; nullptr for other scales.
const WesternSpelling* spellingOf(const std::string& id) {
    for (const auto* list : {&westernSpellings(), &fiveLimitSpellings()})
        for (const auto& w : *list)
            if (id == (list == &westernSpellings() ? "western:" : "western5:") + std::to_string(w.engineScale))
                return w.notes.empty() ? nullptr : &w;
    return nullptr;
}
// True where 5/4 is a step below the Pythagorean third and 4:5:6 is within the chord tolerance
// (22-, 41-, 53-, 65-, 72-EDO); elsewhere the 5-limit scales equal the Western ones or do not exist.
bool splitsComma(int divisions) {
    const int major = mod(4 * fifthSteps(divisions), divisions);
    if (mappedSteps(divisions, 5, 4) != major - 1)
        return false;
    for (const auto& shape : chordShapes(edo(divisions), 0))
        if (std::string_view(chordTemplates()[size_t(shape.type)].id) == "maj")
            return true;
    return false;
}
std::vector<int> westernDegrees(int divisions, const WesternSpelling& scale) {
    std::vector<int> degrees;
    if (scale.notes.empty()) { // Whole tone: six equal steps, only where they exist.
        if (divisions % 6 == 0)
            for (int i = 0; i < 6; ++i)
                degrees.push_back(i * divisions / 6);
        return degrees;
    }
    for (const auto& note : scale.notes) {
        const int d = spelledSteps(divisions, note);
        if (d < 0 || d >= divisions || (!degrees.empty() && d <= degrees.back()))
            return {};
        degrees.push_back(d);
    }
    return degrees;
}

std::string mosFamily(int large, int small) {
    return std::to_string(large) + "L " + std::to_string(small) + "s";
}
std::string mosName(int large, int small) {
    struct Known {
        int large, small;
        const char* name;
    };
    static constexpr Known known[]{{5, 2, "Diatonic"},    {2, 5, "Antidiatonic"}, {2, 3, "Pentatonic"},
                                   {5, 3, "Oneirotonic"}, {3, 4, "Mosh"},         {4, 3, "Smitonic"},
                                   {7, 5, "Chromatic"},   {2, 8, "Jaric (pajara)"}, {7, 1, "Porcupine"}};
    for (const auto& k : known)
        if (k.large == large && k.small == small)
            return k.name;
    return mosFamily(large, small);
}
std::string stepPattern(const std::vector<int>& degrees, int divisions) {
    int large = 0;
    for (size_t i = 0; i < degrees.size(); ++i)
        large = std::max(large, (i + 1 < degrees.size() ? degrees[i + 1] : divisions) - degrees[i]);
    std::string pattern;
    for (size_t i = 0; i < degrees.size(); ++i)
        pattern += (i + 1 < degrees.size() ? degrees[i + 1] : divisions) - degrees[i] == large ? 'L' : 's';
    return pattern;
}
// Myhill's property: every interval class (k scale steps) comes in at most two sizes. Two step
// sizes alone are not enough; in 7-EDO a chain of 2-step generators gives LLsss, not LsLss.
bool myhill(const std::vector<int>& degrees, int divisions) {
    const int k = int(degrees.size());
    for (int span = 1; span < k; ++span) {
        int first = -1, second = -1;
        for (int i = 0; i < k; ++i) {
            const int j = i + span;
            const int size = (j < k ? degrees[size_t(j)] : degrees[size_t(j - k)] + divisions) - degrees[size_t(i)];
            if (size == first || size == second)
                continue;
            if (first < 0)
                first = size;
            else if (second < 0)
                second = size;
            else
                return false;
        }
    }
    return true;
}
// Sums degrees of the chain-upward mode; the brighter orientation of a generator has the larger sum.
int brightness(const std::vector<int>& degrees) { return std::accumulate(degrees.begin(), degrees.end(), 0); }
double meanConsonance(const Tuning& t, const std::vector<int>& degrees) {
    double sum = 0;
    int pairs = 0;
    for (size_t i = 0; i < degrees.size(); ++i)
        for (size_t j = i + 1; j < degrees.size(); ++j, ++pairs)
            sum += harmonicConsonance(cents(t, degrees[j]) - cents(t, degrees[i]));
    return pairs ? sum / pairs : 0;
}
Scale mosScale(int divisions, int period, int generator, int size, int mode, std::vector<int> degrees) {
    const auto [large, small] = stepCounts(degrees, divisions);
    Scale s;
    s.id = "mos:" + std::to_string(period) + ":" + std::to_string(generator) + ":" + std::to_string(size) + ":" +
           std::to_string(mode);
    s.family = mosFamily(large, small);
    s.name = mosName(large, small);
    s.pattern = stepPattern(degrees, divisions);
    s.group = ScaleGroup::mos;
    s.mode = mode;
    s.degrees = std::move(degrees);
    return s;
}
// MOS families of 5-12 notes, oriented so that mode 0 is the brightest. Chains of the EDO's
// fifth come first (today's "degrees from fifths"), then named families, then the most consonant,
// with families of a single odd step (1L ns, nL 1s) last.
struct Family {
    int period, generator, size;
    double score;
    bool fifths, named, single;
};
std::vector<Family> mosFamilies(const Tuning& t) {
    std::vector<Family> families;
    const int n = t.divisions;
    for (int periods = 1; periods <= 6; ++periods) {
        if (n % periods)
            continue;
        const int period = n / periods;
        for (int g = 1; 2 * g <= period; ++g) {
            if (std::gcd(g, period) != 1)
                continue;
            const int fifth = fifthSteps(n);
            const bool fifths = period == n && (g == fifth || g == n - fifth);
            for (int size = 5; size <= 12; ++size) {
                if (size % periods || size / periods >= period)
                    continue;
                // At most two thirds of the degrees: 11 of 12 is "all degrees but one", not a
                // scale. Five and seven fifths stay, as today's "degrees from fifths" palettes.
                if (3 * size > 2 * n && !(fifths && (size == 5 || size == 7)))
                    continue;
                auto up = mosDegrees(n, period, g, size, 0), down = mosDegrees(n, period, period - g, size, 0);
                if (up.empty())
                    continue;
                int steps[2]{0, 0};
                for (size_t i = 0; i < up.size(); ++i) {
                    const int step = (i + 1 < up.size() ? up[i + 1] : n) - up[i];
                    steps[0] = std::max(steps[0], step);
                    steps[1] = steps[1] ? std::min(steps[1], step) : step;
                }
                // Fifth chains up to L/s = 4 (22-EDO's diatonic), other generators up to 3.
                if (steps[0] > (fifths ? 4 : 3) * steps[1])
                    continue;
                // A single odd step in steps of almost one size is an almost equal scale, e.g. 1L 4s
                // as 7 6 6 6 6 in 31-EDO. Porcupine (7L 1s as 3 ... 3 1 in 22-EDO) stays.
                const auto [large, small] = stepCounts(up, n);
                if (!fifths && (large == 1 || small == 1) && 2 * steps[0] < 3 * steps[1])
                    continue;
                const int bright = brightness(down) > brightness(up) ? period - g : g;
                families.push_back({period, bright, size, meanConsonance(t, up), fifths,
                                    mosName(large, small) != mosFamily(large, small), large == 1 || small == 1});
            }
        }
    }
    std::stable_sort(families.begin(), families.end(), [](const Family& a, const Family& b) {
        if (a.fifths != b.fifths)
            return a.fifths;
        if (a.named != b.named)
            return a.named;
        return a.single != b.single ? b.single : a.score > b.score;
    });
    return families;
}
std::vector<int> harmonicDegrees(const Tuning& t) {
    std::set<int> classes;
    for (int h = 8; h < 16; ++h) {
        const double target = 1200.0 * std::log2(h / 8.0);
        classes.insert(mod(t.rational ? nearestDegree(t, target, 0, t.divisions)
                                      : int(std::lround(t.divisions * std::log2(h / 8.0))),
                           t.divisions));
    }
    return {classes.begin(), classes.end()};
}
} // namespace

int fifthSteps(int divisions) { return int(std::lround(divisions * std::log2(1.5))); }
bool hasDiatonicFifth(int divisions) {
    const int f = fifthSteps(divisions);
    return divisions >= 7 && divisions <= maxDegrees && 7 * f >= 4 * divisions && 5 * f < 3 * divisions;
}
int sharpSteps(int divisions) { return 7 * fifthSteps(divisions) - 4 * divisions; }
int mappedSteps(int divisions, int numerator, int denominator) {
    int steps = 0;
    for (const int p : primes) {
        const int stepsOfPrime = int(std::lround(divisions * std::log2(double(p))));
        for (; numerator % p == 0; numerator /= p)
            steps += stepsOfPrime;
        for (; denominator % p == 0; denominator /= p)
            steps -= stepsOfPrime;
    }
    // Primes above 13 round the remaining interval directly.
    if (numerator != 1 || denominator != 1)
        steps += int(std::lround(divisions * std::log2(double(numerator) / denominator)));
    return steps;
}

std::vector<int> mosDegrees(int divisions, int period, int generator, int size, int mode) {
    if (divisions < 2 || period < 2 || divisions % period || size < 2 || size > divisions)
        return {};
    const int periods = divisions / period;
    if (size % periods)
        return {};
    std::vector<int> degrees;
    for (int i = 0; i < size / periods; ++i)
        for (int r = 0; r < periods; ++r)
            degrees.push_back(mod((i - mode) * generator, period) + r * period);
    std::sort(degrees.begin(), degrees.end());
    if (std::adjacent_find(degrees.begin(), degrees.end()) != degrees.end())
        return {};
    // Rotate so that the tonic is degree 0.
    const int first = degrees.front();
    for (auto& d : degrees)
        d -= first;
    if (stepCounts(degrees, divisions).first == 0 || !myhill(degrees, divisions))
        return {};
    return degrees;
}
std::pair<int, int> stepCounts(const std::vector<int>& degrees, int divisions) {
    std::vector<int> steps;
    for (size_t i = 0; i < degrees.size(); ++i)
        steps.push_back((i + 1 < degrees.size() ? degrees[i + 1] : divisions + degrees.front()) - degrees[i]);
    const auto [low, high] = std::minmax_element(steps.begin(), steps.end());
    if (steps.empty() || *low == *high || *low <= 0)
        return {0, 0};
    int large = 0, small = 0;
    for (const int s : steps) {
        if (s == *high)
            ++large;
        else if (s == *low)
            ++small;
        else
            return {0, 0};
    }
    return {large, small};
}

double fitFrequency(const Tuning& t, double baseHz, const int* degrees, int count, double hz) {
    if (!valid(t) || !(baseHz > 0) || !(hz > 0) || !std::isfinite(hz))
        return hz;
    const int n = t.divisions;
    const double target = 1200.0 * std::log2(hz / baseHz);
    double best = target, distance = std::numeric_limits<double>::infinity();
    for (int i = 0; i < (count > 0 ? count : n); ++i) {
        const int degree = count > 0 ? ((degrees[i] % n) + n) % n : i;
        const double pc = cents(t, degree);
        const double below = pc + 1200.0 * std::floor((target - pc) / 1200.0);
        for (const double candidate : {below, below + 1200.0}) {
            const double d = std::abs(candidate - target);
            if (d < distance - 1e-9 || (std::abs(d - distance) <= 1e-9 && candidate < best)) {
                distance = d;
                best = candidate;
            }
        }
    }
    double fitted = baseHz * std::exp2(best / 1200.0);
    // Stay inside the MIDI range like transposedFrequency, keeping the pitch class.
    const double top = midiZeroHz * std::exp2(127.0 / 12.0);
    while (fitted > top * (1 + 1e-9))
        fitted *= 0.5;
    while (fitted < midiZeroHz * (1 - 1e-9))
        fitted *= 2.0;
    return fitted;
}

std::vector<Scale> scaleCatalog(const Tuning& t) {
    std::vector<Scale> catalog;
    if (!valid(t))
        return catalog;
    const int n = t.divisions;
    std::set<std::vector<int>> seen;
    auto add = [&](Scale s) {
        if (s.degrees.size() < 2 || !seen.insert(s.degrees).second)
            return;
        catalog.push_back(std::move(s));
    };
    std::vector<int> all(static_cast<size_t>(n));
    std::iota(all.begin(), all.end(), 0);
    seen.insert(all);
    if (!t.rational && hasDiatonicFifth(n))
        for (const auto& w : westernSpellings()) {
            Scale s;
            s.id = "western:" + std::to_string(w.engineScale);
            s.name = w.name;
            s.group = ScaleGroup::western;
            s.degrees = westernDegrees(n, w);
            add(std::move(s));
        }
    if (!t.rational && hasDiatonicFifth(n) && splitsComma(n))
        for (const auto& w : fiveLimitSpellings()) {
            Scale s;
            s.id = "western5:" + std::to_string(w.engineScale);
            s.name = w.name;
            s.group = ScaleGroup::western;
            s.degrees = westernDegrees(n, w);
            add(std::move(s));
        }
    if (!t.rational) {
        const auto families = mosFamilies(t);
        int kept = 0;
        for (const auto& f : families) {
            if (!f.fifths && kept == 8)
                break;
            const size_t before = catalog.size();
            for (int mode = 0; mode < f.size / (n / f.period); ++mode) {
                auto degrees = mosDegrees(n, f.period, f.generator, f.size, mode);
                if (!degrees.empty())
                    add(mosScale(n, f.period, f.generator, f.size, mode, std::move(degrees)));
            }
            kept += !f.fifths && catalog.size() > before;
        }
        // The earlier "5 / 7 degrees from fifths" palettes stay available where the chain of the
        // nearest fifth is no MOS above: three step sizes in 13- and 18-EDO, equal steps in 10-EDO.
        const int fifth = int(std::lround(n * std::log2(1.5)));
        for (int tones : {5, 7})
            if (n / std::gcd(n, fifth) >= tones) {
                Scale s;
                s.id = "fifths:" + std::to_string(tones);
                s.name = tones == 5 ? "5 degrees from fifths" : "7 degrees from fifths";
                s.group = ScaleGroup::fifths;
                for (int i = 0; i < tones; ++i)
                    s.degrees.push_back(mod((i - (tones == 7)) * fifth, n));
                std::sort(s.degrees.begin(), s.degrees.end());
                add(std::move(s));
            }
    }
    Scale harmonic;
    harmonic.id = "harmonic";
    harmonic.name = "Harmonic series";
    harmonic.group = ScaleGroup::harmonic;
    harmonic.degrees = harmonicDegrees(t);
    if (harmonic.degrees.size() >= 5)
        add(std::move(harmonic));
    Scale every;
    every.id = "all";
    every.name = "All degrees";
    every.group = ScaleGroup::all;
    every.degrees = all;
    catalog.push_back(std::move(every));
    return catalog;
}
std::optional<Scale> findScale(const Tuning& t, const std::string& id) {
    for (auto& s : scaleCatalog(t))
        if (s.id == id)
            return s;
    // A MOS outside the short list, e.g. from a session saved with another catalog.
    int period = 0, generator = 0, size = 0, mode = 0, used = 0;
    if (!t.rational &&
        std::sscanf(id.c_str(), "mos:%d:%d:%d:%d%n", &period, &generator, &size, &mode, &used) == 4 &&
        used == int(id.size()) && mode >= 0 && mode < size) {
        auto degrees = mosDegrees(t.divisions, period, generator, size, mode);
        if (!degrees.empty())
            return mosScale(t.divisions, period, generator, size, mode, std::move(degrees));
    }
    // A Western scale the catalog lists under another entry: Major in 7-EDO is every degree.
    if (!t.rational && hasDiatonicFifth(t.divisions))
        for (const auto& w : westernSpellings())
            if (id == "western:" + std::to_string(w.engineScale)) {
                Scale s;
                s.id = id;
                s.name = w.name;
                s.group = ScaleGroup::western;
                s.degrees = westernDegrees(t.divisions, w);
                if (s.degrees.size() >= 2)
                    return s;
            }
    return std::nullopt;
}
std::optional<Scale> identifyScale(const Tuning& t, const std::vector<int>& degrees) {
    for (auto& s : scaleCatalog(t))
        if (s.degrees == degrees)
            return s;
    return std::nullopt;
}

bool hasNoteNames(const Tuning& t) { return valid(t) && !t.rational && hasDiatonicFifth(t.divisions); }
std::string noteName(const Tuning& t, double baseHz, int degree, int tonic, bool withOctave) {
    if (!valid(t))
        return {};
    if (!hasNoteNames(t)) {
        if (!t.rational)
            return std::to_string(degree);
        const auto r = t.ratios[size_t(mod(degree, t.divisions))];
        return std::to_string(r.numerator) + "/" + std::to_string(r.denominator);
    }
    int zero = 0, octave = 0;
    anchor(t, baseHz, zero, octave);
    const auto context = tonicSpelling(t, baseHz, tonic);
    const auto s = spell(t.divisions, zero + degree, &context);
    auto text = spellingText(s);
    if (withOctave)
        text += std::to_string(octave + floorDiv(zero + degree - spelledSteps(t.divisions, s), t.divisions));
    return text;
}
std::string scaleNoteName(const Tuning& t, double baseHz, int degree, int tonic, const Scale& scale,
                          bool withOctave) {
    const auto* spelled = hasNoteNames(t) ? spellingOf(scale.id) : nullptr;
    const int n = t.divisions;
    if (!spelled || spelled->notes.size() != scale.degrees.size())
        return noteName(t, baseHz, degree, tonic, withOctave);
    const auto found = std::find(scale.degrees.begin(), scale.degrees.end(), mod(degree - tonic, n));
    if (found == scale.degrees.end())
        return noteName(t, baseHz, degree, tonic, withOctave);
    // The tonic's spelling plus the scale note's interval above C, on the chain of fifths.
    const auto root = tonicSpelling(t, baseHz, tonic);
    const auto& interval = spelled->notes[size_t(found - scale.degrees.begin())];
    const int fifths = fifthsOf(root) + fifthsOf(interval);
    Spelling s;
    s.ups = root.ups + interval.ups;
    s.sharps = floorDiv(fifths + 1, 7);
    for (int letter = 0; letter < 7; ++letter)
        if (letterFifths[letter] == fifths - 7 * s.sharps)
            s.letter = letter;
    if (std::abs(s.sharps) > 2 || std::abs(s.ups) > 2)
        return noteName(t, baseHz, degree, tonic, withOctave);
    int zero = 0, octave = 0;
    anchor(t, baseHz, zero, octave);
    auto text = spellingText(s);
    if (withOctave)
        text += std::to_string(octave + floorDiv(zero + degree - spelledSteps(n, s), n));
    return text;
}
std::optional<int> degreeOfName(const Tuning& t, double baseHz, const std::string& name) {
    if (!valid(t) || name.empty())
        return std::nullopt;
    if (t.rational) {
        for (int d = 0; d < t.divisions; ++d) {
            const auto& r = t.ratios[size_t(d)];
            if (name == std::to_string(r.numerator) + "/" + std::to_string(r.denominator))
                return d;
        }
        return std::nullopt;
    }
    if (!hasNoteNames(t))
        return std::nullopt;
    // [^ or v]* letter [# or b]* [octave]; # and b also as the Unicode signs.
    size_t i = 0;
    Spelling s;
    while (i < name.size() && (name[i] == '^' || name[i] == 'v'))
        s.ups += name[i++] == '^' ? 1 : -1;
    if (i == name.size())
        return std::nullopt;
    const char letter = char(std::toupper(static_cast<unsigned char>(name[i++])));
    const char* at = std::strchr(letterNames, letter);
    if (!at || letter == 0)
        return std::nullopt;
    s.letter = int(at - letterNames);
    for (;;) {
        if (i < name.size() && name[i] == '#')
            ++s.sharps, ++i;
        else if (i < name.size() && name[i] == 'b')
            --s.sharps, ++i;
        else if (name.compare(i, 3, "\xe2\x99\xaf") == 0)
            ++s.sharps, i += 3;
        else if (name.compare(i, 3, "\xe2\x99\xad") == 0)
            --s.sharps, i += 3;
        else
            break;
    }
    if (std::abs(s.sharps) > 2 || std::abs(s.ups) > 2 || (s.sharps != 0 && sharpSteps(t.divisions) == 0))
        return std::nullopt;
    int zero = 0, octave = 0;
    anchor(t, baseHz, zero, octave);
    const int steps = spelledSteps(t.divisions, s);
    if (i == name.size())
        return mod(steps - zero, t.divisions);
    // With an octave number: the absolute degree, which must exist.
    int written = 0;
    for (; i < name.size(); ++i) {
        if (!std::isdigit(static_cast<unsigned char>(name[i])) || written > 20)
            return std::nullopt;
        written = written * 10 + (name[i] - '0');
    }
    const int degree = steps - zero + (written - octave) * t.divisions;
    if (degree < 0)
        return std::nullopt;
    return degree;
}
std::string intervalName(const Tuning& t, int steps) {
    if (!hasNoteNames(t))
        return {};
    steps = std::abs(steps);
    const auto s = spell(t.divisions, steps, nullptr);
    const int octaves = floorDiv(steps - spelledSteps(t.divisions, s), t.divisions);
    const int fifths = fifthsOf(s);
    const bool perfect = s.letter == 0 || s.letter == 3 || s.letter == 4;
    std::string quality;
    if (perfect)
        quality = fifths >= -1 && fifths <= 1 ? "P" : fifths > 1 ? "A" : "d";
    else
        quality = fifths >= 2 && fifths <= 5 ? "M" : fifths <= -2 && fifths >= -5 ? "m" : fifths > 5 ? "A" : "d";
    std::string ups;
    for (int i = 0; i < std::abs(s.ups); ++i)
        ups += s.ups > 0 ? '^' : 'v';
    return ups + quality + std::to_string(s.letter + 1 + 7 * octaves);
}
double anchorOffsetCents(double baseHz) {
    const double position = 69.0 + 12.0 * std::log2(baseHz / 440.0);
    return 100.0 * (position - std::lround(position));
}

namespace {
struct EntropyTable {
    std::vector<double> values; // 0 to 2400 cents at 1 cent
    double highest = 0, fifth = 0;
    EntropyTable() {
        constexpr int limit = 10000;
        const double s = 1200.0 * std::log2(1.01), window = 6 * s;
        struct Candidate {
            double cents, weight;
        };
        std::vector<Candidate> ratios;
        for (int d = 1; d * d <= limit; ++d)
            for (int n = d; n * d <= limit && n < 5 * d; ++n)
                if (std::gcd(n, d) == 1)
                    ratios.push_back({1200.0 * std::log2(double(n) / d), 1.0 / std::sqrt(double(n) * d)});
        std::sort(ratios.begin(), ratios.end(), [](const Candidate& a, const Candidate& b) { return a.cents < b.cents; });
        values.resize(2401);
        std::vector<double> weights;
        for (int c = 0; c <= 2400; ++c) {
            const auto first = std::lower_bound(ratios.begin(), ratios.end(), c - window,
                                                [](const Candidate& r, double x) { return r.cents < x; });
            weights.clear();
            double total = 0;
            for (auto r = first; r != ratios.end() && r->cents <= c + window; ++r) {
                const double distance = (c - r->cents) / s;
                weights.push_back(std::exp(-0.5 * distance * distance) * r->weight);
                total += weights.back();
            }
            double entropy = 0;
            for (const double w : weights)
                if (w > 0)
                    entropy -= w / total * std::log(w / total);
            values[size_t(c)] = entropy;
        }
        highest = *std::max_element(values.begin(), values.end());
        fifth = lookup(1200.0 * std::log2(1.5));
    }
    double lookup(double c) const {
        c = std::abs(c);
        if (!std::isfinite(c))
            return highest;
        while (c > 2400)
            c -= 1200;
        const int i = std::min(2399, int(c));
        const double f = c - i;
        return values[size_t(i)] * (1 - f) + values[size_t(i + 1)] * f;
    }
};
const EntropyTable& entropy() {
    static const EntropyTable table;
    return table;
}
} // namespace

double harmonicEntropy(double c) { return entropy().lookup(c); }
double harmonicConsonance(double c) {
    const auto& table = entropy();
    return std::clamp((table.highest - table.lookup(c)) / (table.highest - table.fifth), 0.0, 1.0);
}

const std::vector<ChordTemplate>& chordTemplates() {
    static const std::vector<ChordTemplate> templates{
        {"5", "fifth", {2, 3}, 2},
        {"maj", "major", {4, 5, 6}, 3},
        {"min", "minor", {10, 12, 15}, 3},
        {"h7", "harmonic seventh", {4, 5, 6, 7}, 4},
        {"maj7", "major seventh", {8, 10, 12, 15}, 4},
        {"m7", "minor seventh", {10, 12, 15, 18}, 4},
        {"sub", "subminor", {6, 7, 9}, 3},
        {"sup", "supermajor", {14, 18, 21}, 3},
        {"neu", "neutral", {18, 22, 27}, 3},
        {"sus4", "sus4", {6, 8, 9}, 3},
        {"sus2", "sus2", {8, 9, 12}, 3},
    };
    return templates;
}
std::vector<ChordShape> chordShapes(const Tuning& t, int root, double tolerance) {
    std::vector<ChordShape> shapes;
    if (!valid(t))
        return shapes;
    const int n = t.divisions;
    root = mod(root, n);
    const auto& templates = chordTemplates();
    for (int type = 0; type < int(templates.size()); ++type) {
        const auto& c = templates[size_t(type)];
        ChordShape shape;
        shape.type = type;
        shape.count = c.count;
        bool ascending = true;
        for (int i = 0; i < c.count; ++i) {
            const double target = 1200.0 * std::log2(double(c.harmonics[size_t(i)]) / c.harmonics[0]);
            shape.steps[size_t(i)] =
                t.rational ? nearestDegree(t, cents(t, root) + target, root, root + 2 * n) - root
                           : mappedSteps(n, c.harmonics[size_t(i)], c.harmonics[0]);
            ascending &= i == 0 || shape.steps[size_t(i)] > shape.steps[size_t(i - 1)];
        }
        if (!ascending || shape.steps[size_t(c.count - 1)] >= 2 * n)
            continue;
        for (int i = 0; i < c.count; ++i)
            for (int j = i + 1; j < c.count; ++j) {
                const double actual =
                    cents(t, root + shape.steps[size_t(j)]) - cents(t, root + shape.steps[size_t(i)]);
                const double just = 1200.0 * std::log2(double(c.harmonics[size_t(j)]) / c.harmonics[size_t(i)]);
                shape.errorCents = std::max(shape.errorCents, std::abs(actual - just));
            }
        if (shape.errorCents <= tolerance + 1e-9)
            shapes.push_back(shape);
    }
    return shapes;
}
ChordLabel identifyChord(const Tuning& t, const std::vector<int>& degrees, double tolerance) {
    ChordLabel label;
    if (!valid(t) || degrees.empty())
        return label;
    const int n = t.divisions;
    std::set<int> classes;
    for (const int d : degrees)
        classes.insert(mod(d, n));
    std::vector<int> roots{mod(*std::min_element(degrees.begin(), degrees.end()), n)};
    for (const int c : classes)
        if (c != roots.front())
            roots.push_back(c);
    // Every root is tried, so the label does not depend on the voicing; the earlier template
    // wins, then the bass.
    for (const int root : roots)
        for (const auto& shape : chordShapes(t, root, tolerance)) {
            std::set<int> tones;
            for (int i = 0; i < shape.count; ++i)
                tones.insert(mod(root + shape.steps[size_t(i)], n));
            if (tones == classes && (label.type < 0 || shape.type < label.type))
                label = {root, shape.type, shape.errorCents};
        }
    return label;
}
std::string chordName(const Tuning& t, double baseHz, const ChordLabel& label, int tonic) {
    if (label.type < 0 || label.type >= int(chordTemplates().size()))
        return {};
    return noteName(t, baseHz, label.root, tonic, false) + " " + chordTemplates()[size_t(label.type)].name;
}
std::string chordSymbol(const Tuning& t, double baseHz, const ChordLabel& label, int tonic) {
    if (label.type < 0 || label.type >= int(chordTemplates().size()))
        return {};
    const std::string id = chordTemplates()[size_t(label.type)].id;
    const auto root = noteName(t, baseHz, label.root, tonic, false);
    // Without letters the root is a number or a ratio, so the type is always spelled out.
    if (!hasNoteNames(t))
        return root + " " + id;
    return root + (id == "maj" ? "" : id == "min" ? "m" : id == "h7" ? "7" : id);
}
} // namespace pitch
