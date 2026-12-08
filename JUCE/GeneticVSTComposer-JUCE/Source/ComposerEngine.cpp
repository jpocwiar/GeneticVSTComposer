#include "ComposerEngine.h"
#include "Arpeggio.h"
#include "CompositionTools.h"
#include "RiffFamily.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <condition_variable>
#include <iomanip>
#include <limits>
#include <locale>
#include <mutex>
#include <numeric>
#include <random>
#include <sstream>
#include <thread>

namespace composer {
bool samePlayback(const Clip& a, const Clip& b) {
    if (a.length != b.length || a.grid != b.grid || a.count != b.count || a.riffKey != b.riffKey ||
        a.baseHz != b.baseHz || !pitch::sameTuning(a.tuning, b.tuning))
        return false;
    for (int i = 0; i < a.count; ++i) {
        const auto& x = a.notes[i];
        const auto& y = b.notes[i];
        if (x.start != y.start || x.duration != y.duration || x.pitch != y.pitch ||
            x.velocity != y.velocity || x.cents != y.cents)
            return false;
    }
    return true;
}

const std::vector<TimeSignature>& timeSignatures() {
    // Keep the original five first: their automation indices must remain stable.
    static const std::vector<TimeSignature> meters{
        {4, 4},  {3, 4},  {5, 4},  {7, 8},  {6, 8},  {2, 4},  {6, 4},   {7, 4},   {8, 4},
        {9, 4},  {2, 2},  {3, 2},  {4, 2},  {3, 8},  {5, 8},  {9, 8},   {10, 8},  {11, 8},
        {12, 8}, {13, 8}, {15, 8}, {5, 16}, {7, 16}, {9, 16}, {11, 16}, {13, 16}, {15, 16}};
    return meters;
}
bool parseMeter(const std::string& text, TimeSignature& result, std::string& error) {
    std::istringstream input(text);
    int numerator = 0, denominator = 0;
    char slash = 0;
    if (!(input >> numerator >> slash >> denominator) || slash != '/' || numerator < 1 || numerator > 32 ||
        denominator < 1 || denominator > 32 || (denominator & (denominator - 1)) != 0) {
        error = "Use numerator/denominator: 1-32 over 1, 2, 4, 8, 16 or 32 (e.g. 11/8).";
        return false;
    }
    input >> std::ws;
    if (!input.eof()) {
        error = "Enter one time signature, e.g. 11/8.";
        return false;
    }
    result = {numerator, denominator};
    error.clear();
    return true;
}
const std::vector<ProgressionPreset>& progressionPresets() {
    static const std::vector<ProgressionPreset> presets{
        {"Scale only", {}},
        {"I - IV - V - I", {0, 3, 4, 0}},
        {"I - VI - IV - V", {0, 5, 3, 4}},
        {"I - IV - VI - V", {0, 3, 5, 4}},
        {"II - V - I - I", {1, 4, 0, 0}},
        {"I - V - VI - IV", {0, 4, 5, 3}},
        {"VI - IV - I - V", {5, 3, 0, 4}},
        {"I - VI - II - V", {0, 5, 1, 4}},
        {"I - III - IV - V", {0, 2, 3, 4}},
        {"I - II - IV - V", {0, 1, 3, 4}},
        {"I - V - IV - I", {0, 4, 3, 0}},
        {"I - IV - I - V", {0, 3, 0, 4}},
        {"I - VI - IV - I", {0, 5, 3, 0}},
        {"VI - II - V - I", {5, 1, 4, 0}},
        {"II - V - I - VI", {1, 4, 0, 5}},
        {"I - IV - II - V", {0, 3, 1, 4}},
        {"VI - V - IV - V", {5, 4, 3, 4}},
        {"I - VII - VI - VII", {0, 6, 5, 6}},
        {"I - VI - III - VII", {0, 5, 2, 6}},
        {"I - VII - IV - I", {0, 6, 3, 0}},
        {"Circle / 8 bars", {0, 3, 6, 2, 5, 1, 4, 0}},
        {"I / IV / V / 12 bars", {0, 0, 0, 0, 3, 3, 0, 0, 4, 3, 0, 4}},
        {"I - IV", {0, 3}},
        {"I - V", {0, 4}},
        {"Tonic pedal / I", {0}},
        {"II - V - I", {1, 4, 0}}};
    return presets;
}
SearchBudget searchBudget(const Settings& s) {
    static constexpr SearchBudget presets[]{{64, 40}, {128, 100}, {256, 300}};
    const auto preset = presets[std::clamp(s.quality, 0, 2)];
    return {s.population > 0 ? std::clamp(s.population, 16, 512) : preset.population,
            s.generations > 0 ? std::clamp(s.generations, 1, 2000) : preset.generations};
}
bool unitDenominator(int d) {
    return d >= 1 && d <= 32 && (d & (d - 1)) == 0;
}
void fillDefaultGroups(int numerator, int denominator, std::array<int, 16>& groups, int& groupCount,
                       int& groupUnit) {
    numerator = std::clamp(numerator, 1, 32);
    if (!unitDenominator(denominator))
        denominator = 4;
    groups.fill(0);
    if (denominator >= 8) {
        groupUnit = denominator;
        int remaining = numerator;
        groupCount = 0;
        // Compound meters use groups of three; other additive meters end with a three.
        const bool compound = remaining > 3 && remaining % 3 == 0;
        while (remaining > 0 && groupCount < 16) {
            int group = remaining == 1 ? 1 : (compound || remaining == 3 ? 3 : 2);
            if (groupCount == 15 || group > remaining)
                group = remaining;
            groups[size_t(groupCount++)] = group;
            remaining -= group;
        }
        return;
    }
    groupUnit = denominator;
    const int count = std::min(16, numerator);
    groupCount = count;
    const int base = numerator / count;
    const int extra = numerator % count;
    for (int i = 0; i < count; ++i)
        groups[size_t(i)] = base + (i < extra ? 1 : 0);
}
struct ResolvedGroups {
    std::array<int, 16> groups{};
    int count = 0, unit = 4;
};
ResolvedGroups resolveGroups(const Settings& s) {
    ResolvedGroups g;
    const int numerator = std::clamp(s.numerator, 1, 32);
    const int denominator = unitDenominator(s.denominator) ? s.denominator : 4;
    if (s.groupCount > 0) {
        g.count = std::clamp(s.groupCount, 1, 16);
        g.unit = unitDenominator(s.groupUnit) ? s.groupUnit : denominator;
        for (int i = 0; i < g.count; ++i)
            g.groups[size_t(i)] = std::clamp(s.groups[size_t(i)] > 0 ? s.groups[size_t(i)] : 1, 1, 32);
        return g;
    }
    fillDefaultGroups(numerator, denominator, g.groups, g.count, g.unit);
    return g;
}
void defaultGrouping(int numerator, int denominator, std::array<int, 16>& groups, int& groupCount,
                     int& groupUnit) {
    fillDefaultGroups(numerator, denominator, groups, groupCount, groupUnit);
}
std::string groupingText(const std::array<int, 16>& groups, int count) {
    std::string text;
    count = std::clamp(count, 0, 16);
    for (int i = 0; i < count; ++i) {
        if (i)
            text += '+';
        text += std::to_string(std::max(1, groups[size_t(i)]));
    }
    return text;
}
bool parseGrouping(const std::string& text, std::array<int, 16>& groups, int& count, std::string& error) {
    error.clear();
    groups.fill(0);
    count = 0;
    std::string token;
    auto flush = [&](const std::string& number) {
        if (count >= 16) {
            error = "Use at most 16 groups.";
            return false;
        }
        if (number.empty()) {
            error = "Enter a grouping such as 2+2+3.";
            return false;
        }
        int value = 0;
        for (char c : number) {
            if (c < '0' || c > '9') {
                error = "Groups must be whole numbers separated by +.";
                return false;
            }
            value = value * 10 + (c - '0');
            if (value > 32) {
                error = "Each group must be from 1 to 32.";
                return false;
            }
        }
        if (value < 1) {
            error = "Each group must be from 1 to 32.";
            return false;
        }
        groups[size_t(count++)] = value;
        return true;
    };
    for (char c : text) {
        if (c == ' ' || c == '\t')
            continue;
        if (c == '+') {
            if (!flush(token))
                return false;
            token.clear();
            continue;
        }
        token.push_back(c);
    }
    if (!flush(token) || count == 0) {
        if (error.empty())
            error = "Enter a grouping such as 2+2+3.";
        return false;
    }
    return true;
}
std::vector<std::string> groupingChoices(int numerator, int denominator) {
    std::array<int, 16> groups{};
    int count = 0, unit = 4;
    defaultGrouping(numerator, denominator, groups, count, unit);
    const int total = std::max(
        1, count == 0 ? numerator : [&] {
            int sum = 0;
            for (int i = 0; i < count; ++i)
                sum += groups[size_t(i)];
            return sum;
        }());
    std::vector<std::string> options;
    std::vector<int> candidate;
    const auto emit = [&](auto&& self, int remaining) -> void {
        if (options.size() >= 48)
            return;
        if (remaining == 0) {
            std::string text;
            for (size_t i = 0; i < candidate.size(); ++i) {
                if (i)
                    text += '+';
                text += std::to_string(candidate[i]);
            }
            options.push_back(text);
            return;
        }
        if (candidate.size() >= 16)
            return;
        for (int group : {2, 3}) {
            if (group <= remaining) {
                candidate.push_back(group);
                self(self, remaining - group);
                candidate.pop_back();
            }
        }
    };
    emit(emit, total);
    const auto preferred = groupingText(groups, count);
    if (std::find(options.begin(), options.end(), preferred) == options.end())
        options.insert(options.begin(), preferred);
    else
        std::stable_partition(options.begin(), options.end(),
                              [&](const std::string& text) { return text == preferred; });
    return options;
}
int metricWeight(double beat, const Settings& settings) {
    if (!std::isfinite(beat))
        return 0;
    const int numerator = std::clamp(settings.numerator, 1, 32);
    const int denominator = (settings.denominator >= 1 && settings.denominator <= 32 &&
                             (settings.denominator & (settings.denominator - 1)) == 0)
                                ? settings.denominator
                                : 4;
    const double barLength = numerator * 4.0 / denominator;
    if (!(barLength > 0.0))
        return 0;
    double wrapped = std::fmod(beat, barLength);
    if (wrapped < 0.0)
        wrapped += barLength;
    if (wrapped < 0.01 || barLength - wrapped < 0.01)
        return 3;
    if (settings.groupCount <= 0 && denominator <= 4) {
        // Simple meters retain one beat per denominator unit, including numerators
        // above the sixteen entries available to an explicit grouping.
        const double unit = 4.0 / denominator;
        if (std::abs(wrapped - std::round(wrapped / unit) * unit) < 0.01)
            return 2;
        const double half = unit * 0.5;
        return std::abs(wrapped - std::round(wrapped / half) * half) < 0.01 ? 1 : 0;
    }
    const auto g = resolveGroups(settings);
    if (g.count <= 0 || g.unit <= 0)
        return 0;
    const double unit = 4.0 / g.unit;
    int sum = 0;
    for (int i = 0; i < g.count; ++i)
        sum += g.groups[size_t(i)];
    if (sum <= 0)
        return 0;
    double pos = std::fmod(beat, sum * unit);
    if (pos < 0.0)
        pos += sum * unit;
    double cursor = 0.0;
    for (int i = 0; i < g.count; ++i) {
        const double groupLength = g.groups[size_t(i)] * unit;
        if (std::abs(pos - cursor) < 0.01)
            return 2;
        if (pos < cursor + groupLength - 0.01) {
            // A one-unit beat divides in half; larger groups divide into their units.
            const double step = g.groups[size_t(i)] == 1 ? unit * 0.5 : unit;
            const double offset = pos - cursor;
            return std::abs(offset - std::round(offset / step) * step) < 0.01 ? 1 : 0;
        }
        cursor += groupLength;
    }
    return 0;
}

bool usesLegacyQuarterGrid(const Settings& s) {
    const int denominator = unitDenominator(s.denominator) ? s.denominator : 4;
    if (s.groupCount <= 0)
        return denominator == 4;
    if (s.groupUnit != 4)
        return false;
    const int numerator = std::clamp(s.numerator, 1, 32);
    if (numerator > 16 || s.groupCount != numerator)
        return false;
    for (int i = 0; i < s.groupCount; ++i)
        if (s.groups[size_t(i)] != 1)
            return false;
    return true;
}
namespace {
bool validDenominator(int d) {
    return d >= 1 && d <= 32 && (d & (d - 1)) == 0;
}
int progressionDegree(int progression, double time, double bar) {
    const auto& presets = progressionPresets();
    const auto& degrees = presets[size_t(std::clamp(progression, 0, int(presets.size()) - 1))].degrees;
    if (degrees.empty())
        return 0;
    return degrees[size_t(std::max(0.0, std::floor(time / bar))) % degrees.size()];
}
} // namespace
const std::vector<int>& scaleIntervals(int scale) {
    static const std::array<std::vector<int>, 16> scales{{{0, 2, 4, 5, 7, 9, 11},
                                                          {0, 2, 3, 5, 7, 8, 10},
                                                          {0, 2, 3, 5, 7, 9, 10},
                                                          {0, 2, 4, 5, 7, 9, 10},
                                                          {0, 2, 4, 7, 9},
                                                          {0, 3, 5, 7, 10},
                                                          {0, 2, 3, 5, 7, 8, 11},
                                                          {0, 2, 4, 6, 7, 9, 11},
                                                          {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11},
                                                          // Maqam Saba; selected only by its tuning.
                                                          {0, 2, 3, 4, 7, 8, 10},
                                                          {0, 1, 3, 5, 7, 8, 10},   // Phrygian
                                                          {0, 1, 3, 5, 6, 8, 10},   // Locrian
                                                          {0, 2, 3, 5, 7, 9, 11},   // Melodic minor
                                                          {0, 2, 4, 6, 8, 10},      // Whole tone
                                                          {0, 3, 5, 6, 7, 10},      // Hexatonic blues
                                                          {0, 1, 4, 5, 7, 8, 10}}}; // Phrygian dominant
    return scales[std::clamp(scale, 0, int(scales.size()) - 1)];
}
int harmonicScale(int scale) {
    switch (scale) {
    case 4:
    case 8:
    case 13:
        return 0;
    case 5:
    case 9:
    case 14:
        return 1;
    default:
        return std::clamp(scale, 0, 15);
    }
}
int metricLevel(double time, int numerator, int denominator) {
    Settings meter;
    meter.numerator = numerator;
    meter.denominator = denominator;
    return metricWeight(time, meter);
}

int snapPitch(int pitch, int root, int scale, int low, int high) {
    low = std::clamp(low, 0, 127);
    high = std::clamp(high, low, 127);
    const auto& tones = scaleIntervals(scale);
    int result = std::clamp(pitch, low, high), best = 999;
    for (int p = low; p <= high; ++p) {
        const int pc = ((p - root) % 12 + 12) % 12;
        if (std::find(tones.begin(), tones.end(), pc) != tones.end() && std::abs(p - pitch) < best) {
            best = std::abs(p - pitch);
            result = p;
        }
    }
    return result;
}
namespace {
// Inflections (and 12-TET) keep the selected scale: -1.
constexpr int tuningScales[tuningCount]{-1, -1, 0, 1, 9, 5, 8};
} // namespace
int tuningScale(int tuning, int scale) {
    // An explicit extended scale is not folded back into the original nine, and a tuning
    // that owns a scale does not replace it.
    if (scale >= 10)
        return std::clamp(scale, 10, 15);
    const int own = tuningScales[std::clamp(tuning, 0, tuningCount - 1)];
    return own < 0 ? std::clamp(scale, 0, 8) : own;
}
bool tuningOwnsScale(int tuning) {
    return tuningScales[std::clamp(tuning, 0, tuningCount - 1)] >= 0;
}
int microOffset(int tuning, int pitchClass) {
    static constexpr int offsets[tuningCount][12]{
        {},
        // Neutral 2nds, 3rds, 6ths and 7ths, midway between the minor and major forms.
        {0, 50, -50, 50, -50, 0, 0, 0, 50, -50, 50, -50},
        {0, 0, 0, 0, -50, 0, 0, 0, 0, 0, 0, -50},         // Rast: half-flat 3rd and 7th
        {0, 0, -50, 0, 0, 0, 0, 0, 0, 0, 0, 0},           // Bayati: half-flat 2nd
        {0, 0, -50, 0, 0, 0, 0, 0, 0, 0, 0, 0},           // Saba: half-flat 2nd
        {0, 0, 0, 50, 0, 0, 0, 0, 0, 0, 50, 0},           // blues: neutral 3rd and 7th
        {0, 50, 50, 50, 50, 50, 50, 50, 50, 50, 50, 50}}; // 24-EDO: a quarter tone either way
    return offsets[std::clamp(tuning, 0, tuningCount - 1)][(pitchClass % 12 + 12) % 12];
}
std::pair<int, int> snapTuned(int pitch, int cents, int root, int scale, int tuning, int low, int high) {
    low = std::clamp(low, 0, 127);
    high = std::clamp(high, low, 127);
    tuning = std::clamp(tuning, 0, tuningCount - 1);
    const auto& tones = scaleIntervals(tuning ? tuningScale(tuning, scale) : scale);
    const auto inScale = [&](int p) {
        return std::find(tones.begin(), tones.end(), ((p - root) % 12 + 12) % 12) != tones.end();
    };
    // A key's forms in rising pitch; 24-EDO forms go either way.
    const auto forms = [&](int p) {
        const int offset = microOffset(tuning, p - root);
        return std::array<int, 3>{tuning == tuningCount - 1 ? -offset : std::min(offset, 0), 0,
                                  std::max(offset, 0)};
    };
    if (pitch >= low && pitch <= high && inScale(pitch)) {
        // Already allowed: keep the note's own spelling.
        const auto own = forms(pitch);
        if (std::find(own.begin(), own.end(), cents) != own.end())
            return {pitch, cents};
    }
    const int target = std::clamp(pitch, -1, 128) * 100 + std::clamp(cents, -100, 100);
    std::pair<int, int> result{std::clamp(pitch, low, high), 0};
    int best = std::numeric_limits<int>::max();
    for (int p = low; p <= high; ++p)
        if (inScale(p))
            // Candidates rise in pitch, so ties resolve downwards as in snapPitch.
            for (int form : forms(p))
                if (std::abs(p * 100 + form - target) < best) {
                    best = std::abs(p * 100 + form - target);
                    result = {p, form};
                }
    return result;
}
void sanitise(Clip& clip) {
    clip.length = std::isfinite(clip.length) ? std::clamp(clip.length, 0.125, 128.0) : 16.0;
    clip.grid = std::isfinite(clip.grid) ? std::clamp(clip.grid, 0.03125, 1.0) : 0.25;
    clip.grid = std::min(clip.grid, clip.length);
    clip.numerator = std::clamp(clip.numerator, 1, 32);
    if (!validDenominator(clip.denominator))
        clip.denominator = 4;
    clip.groupCount = std::clamp(clip.groupCount, 0, 16);
    clip.family = std::clamp(clip.family, -1, 2);
    clip.phraseBass = std::clamp(clip.phraseBass, -1, 2);
    if (clip.riffKey < 0 || clip.riffKey >= slotCount)
        clip.riffKey = -1;
    if (!unitDenominator(clip.groupUnit))
        clip.groupUnit = clip.denominator;
    for (int i = 0; i < clip.groupCount; ++i)
        clip.groups[size_t(i)] = std::clamp(clip.groups[size_t(i)], 1, 32);
    clip.count = std::clamp(clip.count, 0, maxNotes);
    // A clip that cannot name its tuning falls back to standard 12-TET.
    if (!clip.standardTuning()) {
        if (!pitch::valid(clip.tuning) || !std::isfinite(clip.baseHz)) {
            clip.tuning = pitch::standard12();
            clip.baseHz = pitch::midiZeroHz;
        } else {
            clip.baseHz = std::clamp(clip.baseHz, pitch::minBaseHz, pitch::maxBaseHz);
        }
    }
    // Standard 12-TET pitches are MIDI keys. Other tunings keep degrees from the base up to MIDI 127's
    // frequency and carry no passing-tone cents: their microtones are degrees of the tuning itself.
    const bool standard = clip.standardTuning();
    const int top = standard ? 127 : std::max(0, pitch::highestDegree(clip.tuning, clip.baseHz));
    int count = 0;
    for (int i = 0; i < clip.count; ++i) {
        auto n = clip.notes[i];
        if (!std::isfinite(n.start) || !std::isfinite(n.duration) || n.start < 0.0 ||
            n.start >= clip.length || n.duration <= 0.0)
            continue;
        n.duration = std::min(n.duration, clip.length - n.start);
        if (!standard) {
            n.pitch = std::clamp(n.pitch, 0, top);
            n.cents = 0;
            n.velocity = std::clamp(n.velocity, 1, 127);
            clip.notes[count++] = n;
            continue;
        }
        n.pitch = std::clamp(n.pitch, 0, 127);
        // Larger offsets move to the nearer key, keeping the sounding pitch where possible.
        n.cents = std::clamp(n.cents, -1200, 1200);
        for (; n.cents > 50 && n.pitch < 127; n.cents -= 100)
            ++n.pitch;
        for (; n.cents < -50 && n.pitch > 0; n.cents += 100)
            --n.pitch;
        n.cents = std::clamp(n.cents, -50, 50);
        n.velocity = std::clamp(n.velocity, 1, 127);
        clip.notes[count++] = n;
    }
    clip.count = count;
    std::stable_sort(clip.notes.begin(), clip.notes.begin() + count,
                     [](const auto& a, const auto& b) { return a.start < b.start; });
}
void sanitise(Harmony& harmony) {
    harmony.length = std::isfinite(harmony.length) ? std::clamp(harmony.length, 0.125, 128.0) : 16.0;
    harmony.count = std::clamp(harmony.count, 0, int(harmony.chords.size()));
    int count = 0;
    for (int i = 0; i < harmony.count; ++i) {
        auto chord = harmony.chords[i];
        if (!std::isfinite(chord.start) || !std::isfinite(chord.duration) || chord.start < 0.0 ||
            chord.start >= harmony.length || chord.duration <= 0.0)
            continue;
        chord.root = (chord.root % 12 + 12) % 12;
        chord.quality = std::clamp(chord.quality, 0, 16);
        chord.bass = chord.bass < 0 ? -1 : (chord.bass % 12 + 12) % 12;
        harmony.chords[count++] = chord;
    }
    std::stable_sort(harmony.chords.begin(), harmony.chords.begin() + count,
                     [](const auto& a, const auto& b) { return a.start < b.start; });
    harmony.count = 0;
    for (int i = 0; i < count; ++i) {
        if (harmony.count &&
            std::abs(harmony.chords[harmony.count - 1].start - harmony.chords[i].start) < 1e-8)
            harmony.chords[harmony.count - 1] = harmony.chords[i];
        else
            harmony.chords[harmony.count++] = harmony.chords[i];
    }
    // Sustain chords through gaps in reference MIDI. Canonical contiguous durations
    // also make text export and reparsing lossless.
    if (harmony.count)
        harmony.chords[0].start = 0.0;
    for (int i = 0; i < harmony.count; ++i)
        harmony.chords[i].duration =
            (i + 1 < harmony.count ? harmony.chords[i + 1].start : harmony.length) - harmony.chords[i].start;
}
namespace {
constexpr int chordIntervals[17][4]{
    {0, 4, 7, -1}, {0, 3, 7, -1}, {0, 3, 6, -1},  {0, 4, 8, -1},  {0, 4, 7, 10}, {0, 4, 7, 11},
    {0, 3, 7, 10}, {0, 2, 7, -1}, {0, 5, 7, -1},  {0, 3, 6, 10},  {0, 3, 6, 9},  {0, 4, 7, 9},
    {0, 3, 7, 9},  {0, 4, 7, 14}, {0, 4, 10, 14}, {0, 4, 11, 14}, {0, 3, 7, 11}};
constexpr const char* chordSuffixes[]{"",     "m",    "dim", "aug", "7",    "maj7", "m7",   "sus2", "sus4",
                                      "m7b5", "dim7", "6",   "m6",  "add9", "9",    "maj9", "mM7"};
struct ChordAlias {
    const char* text;
    int quality;
};
// Longer spellings first so "m7(b5)" is not read as minor plus junk.
constexpr ChordAlias chordAliases[]{
    {"m(maj7)", 16}, {"m7(b5)", 9}, {"min7", 6},  {"mmaj7", 16}, {"maj7", 5}, {"dim7", 10}, {"sus4", 8},
    {"sus2", 7},     {"m7b5", 9},   {"add9", 13}, {"maj9", 15},  {"Δ7", 5},   {"°7", 10},   {"o7", 10},
    {"ø7", 9},       {"mM7", 16},   {"min", 1},   {"maj", 0},    {"dim", 2},  {"aug", 3},   {"sus", 8},
    {"M7", 5},       {"j7", 5},     {"-7", 6},    {"Δ", 5},      {"ø", 9},    {"°", 2},     {"+", 3},
    {"M", 0},        {"-", 1},      {"o", 2},
};
bool validPassing(const Clip&, int, const Settings&);
const ChordEvent* chordAt(const Harmony& harmony, double time) {
    if (!harmony.count || !std::isfinite(time) || harmony.length <= 0.0)
        return nullptr;
    time = std::fmod(std::max(0.0, time), harmony.length);
    for (int i = harmony.count - 1; i >= 0; --i)
        if (time + 1e-8 >= harmony.chords[i].start)
            return &harmony.chords[i];
    return &harmony.chords[0];
}
bool belongsToChord(int pitch, const ChordEvent& chord) {
    const int pc = ((pitch - chord.root) % 12 + 12) % 12;
    for (int interval : chordIntervals[std::clamp(chord.quality, 0, 16)])
        if (interval >= 0 && pc == interval % 12)
            return true;
    return false;
}
float unitAmount(float value) {
    return std::isfinite(value) ? std::clamp(value, 0.0f, 1.0f) : 0.0f;
}
// At 100%, half of all 24-EDO pitch classes take a quarter-tone form, so the 24 steps are about
// equally likely.
float microChance(const Settings& s) {
    return unitAmount(s.microtones) * (s.tuning == tuningCount - 1 ? 0.5f : 1.0f);
}
// Plain, or by chance the pitch class's microtonal form. 24-EDO forms go either way, so every
// quarter tone is reachable while the tonic stays equal-tempered: C#-50 is the step above C.
template <typename Random> int chooseForm(const Settings& s, int pitchClass, Random&& random) {
    const int offset = microOffset(s.tuning, pitchClass);
    if (!offset || random() >= microChance(s))
        return 0;
    return s.tuning == tuningCount - 1 && random() < 0.5f ? -offset : offset;
}
int harmonicPitch(int desired, double time, const Settings& s, bool rootOnly = false) {
    const int low = std::clamp(s.low, 0, 127), high = std::clamp(s.high, low, 127);
    const auto* chord = chordAt(s.harmony, time);
    if (!chord && s.progression == 0 && !rootOnly)
        return snapPitch(desired, s.root, s.scale, low, high);
    // Progression degrees need seven scale steps; five- and six-note scales use their parent.
    const auto& scale = scaleIntervals(harmonicScale(s.scale));
    const double bar =
        std::clamp(s.numerator, 1, 32) * 4.0 / (validDenominator(s.denominator) ? s.denominator : 4);
    const int degree = progressionDegree(s.progression, time, bar);
    const int progressionRoot = s.root + (s.progression > 0 ? scale[degree % scale.size()] : 0);
    const int root = ((chord ? chord->root : progressionRoot) % 12 + 12) % 12;
    int best = std::clamp(desired, low, high), distance = 999;
    for (int p = low; p <= high; ++p) {
        bool eligible = p % 12 == root;
        if (!rootOnly && chord)
            eligible = belongsToChord(p, *chord);
        else if (!rootOnly && s.progression > 0) {
            const int relative = ((p - s.root) % 12 + 12) % 12;
            eligible = false;
            for (int third : {0, 2, 4})
                eligible |= relative == scale[(degree + third) % scale.size()];
        }
        if (eligible && std::abs(p - desired) < distance) {
            distance = std::abs(p - desired);
            best = p;
        }
    }
    return best;
}
} // namespace
bool parseHarmony(const std::string& text, Harmony& harmony, std::string& error) {
    error.clear();
    if (text.size() > 8192) {
        error = "Chord text is too long (maximum 64 chords).";
        return false;
    }
    Harmony parsed;
    double position = 0.0;
    std::istringstream input(text);
    input.imbue(std::locale::classic());
    std::string token;
    while (input >> token) {
        const auto colon = token.find(':');
        if (colon == std::string::npos || colon == 0 || colon + 1 == token.size() ||
            token.find(':', colon + 1) != std::string::npos) {
            error = "Use chord:beats, for example Cm:4 Fm:2 G7:2.";
            return false;
        }
        const std::string symbol = token.substr(0, colon);
        const auto slash = symbol.rfind('/');
        const std::string name = slash == std::string::npos ? symbol : symbol.substr(0, slash);
        const std::string bassName = slash == std::string::npos ? std::string{} : symbol.substr(slash + 1);
        if (name.empty()) {
            error = "Unknown chord '" + symbol + "'.";
            return false;
        }
        int root = -1;
        switch (std::toupper(static_cast<unsigned char>(name[0]))) {
        case 'C':
            root = 0;
            break;
        case 'D':
            root = 2;
            break;
        case 'E':
            root = 4;
            break;
        case 'F':
            root = 5;
            break;
        case 'G':
            root = 7;
            break;
        case 'A':
            root = 9;
            break;
        case 'B':
            root = 11;
            break;
        default:
            break;
        }
        size_t suffixStart = 1;
        if (name.size() > 1 && (name[1] == '#' || name[1] == 'b')) {
            root += name[1] == '#' ? 1 : -1;
            suffixStart = 2;
        }
        const auto suffix = name.substr(suffixStart);
        int quality = -1;
        for (int q = 0; q < 17; ++q)
            if (suffix == chordSuffixes[q])
                quality = q;
        if (quality < 0)
            for (const auto& alias : chordAliases)
                if (suffix == alias.text)
                    quality = alias.quality;
        auto pitchClass = [](const std::string& note, int& pc) {
            if (note.empty())
                return false;
            int value = -1;
            switch (std::toupper(static_cast<unsigned char>(note[0]))) {
            case 'C':
                value = 0;
                break;
            case 'D':
                value = 2;
                break;
            case 'E':
                value = 4;
                break;
            case 'F':
                value = 5;
                break;
            case 'G':
                value = 7;
                break;
            case 'A':
                value = 9;
                break;
            case 'B':
                value = 11;
                break;
            default:
                return false;
            }
            size_t used = 1;
            if (note.size() > 1 && (note[1] == '#' || note[1] == 'b')) {
                value += note[1] == '#' ? 1 : -1;
                used = 2;
            }
            if (used != note.size())
                return false;
            pc = (value + 12) % 12;
            return true;
        };
        int bass = -1;
        if (!bassName.empty() && !pitchClass(bassName, bass)) {
            error = "Unknown slash bass in '" + symbol + "'.";
            return false;
        }
        const bool validLetter =
            std::string("ABCDEFG").find(char(std::toupper(static_cast<unsigned char>(name[0])))) !=
            std::string::npos;
        if (!validLetter || quality < 0) {
            error = "Unknown chord '" + symbol +
                    "'. Use A-G, optional #/b, a quality such as m/maj/min/dim/aug/7/maj7, and an optional "
                    "/bass.";
            return false;
        }
        std::istringstream durationInput(token.substr(colon + 1));
        durationInput.imbue(std::locale::classic());
        double duration = 0.0;
        char remainder = 0;
        if (!(durationInput >> duration) || (durationInput >> remainder) || !std::isfinite(duration) ||
            duration < 0.03125 || position + duration > 128.0 + 1e-8) {
            error =
                "Durations must be positive beats (minimum 0.03125); total length must not exceed 128 beats.";
            return false;
        }
        if (parsed.count == int(parsed.chords.size())) {
            error = "A progression can contain at most 64 chords.";
            return false;
        }
        ChordEvent chord{position, duration, (root + 12) % 12, quality, bass};
        parsed.chords[parsed.count++] = chord;
        position += duration;
    }
    if (parsed.count && position < 0.125) {
        error = "The progression must be at least 0.125 beats long.";
        return false;
    }
    parsed.length = parsed.count ? position : 16.0;
    sanitise(parsed);
    harmony = parsed;
    return true;
}
std::string harmonyText(const Harmony& source) {
    auto harmony = source;
    sanitise(harmony);
    static constexpr const char* names[]{"C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B"};
    std::ostringstream text;
    text.imbue(std::locale::classic());
    text << std::setprecision(std::numeric_limits<double>::max_digits10);
    for (int i = 0; i < harmony.count; ++i) {
        const auto& chord = harmony.chords[i];
        if (i)
            text << ' ';
        text << names[chord.root] << chordSuffixes[std::clamp(chord.quality, 0, 16)];
        if (chord.bass >= 0 && chord.bass != chord.root)
            text << '/' << names[chord.bass];
        text << ':' << chord.duration;
    }
    return text.str();
}
Harmony inferHarmony(const Clip& source) {
    auto clip = source;
    sanitise(clip);
    Harmony harmony;
    harmony.length = clip.length;
    std::vector<double> boundaries{0.0, clip.length};
    for (int i = 0; i < clip.count; ++i) {
        boundaries.push_back(clip.notes[i].start);
        boundaries.push_back(clip.notes[i].start + clip.notes[i].duration);
    }
    std::sort(boundaries.begin(), boundaries.end());
    boundaries.erase(std::unique(boundaries.begin(), boundaries.end(),
                                 [](double a, double b) { return std::abs(a - b) < 0.015625; }),
                     boundaries.end());
    for (size_t index = 0; index + 1 < boundaries.size(); ++index) {
        const double start = boundaries[index], end = boundaries[index + 1];
        // Ignore tiny transitions caused by imperfectly simultaneous MIDI notes.
        if (end - start < 0.03125)
            continue;
        const double time = (start + end) * 0.5;
        std::array<bool, 12> present{};
        int bass = 128;
        for (int i = 0; i < clip.count; ++i) {
            const auto& note = clip.notes[i];
            if (note.start <= time && note.start + note.duration > time) {
                present[note.pitch % 12] = true;
                bass = std::min(bass, note.pitch);
            }
        }
        const int pitchCount = int(std::count(present.begin(), present.end(), true));
        // Single notes and dyads are too ambiguous; hold the previous identified chord.
        if (pitchCount < 3)
            continue;
        int bestRoot = 0, bestQuality = 0;
        double bestScore = -1e9;
        for (int root = 0; root < 12; ++root)
            for (int quality = 0; quality < 16; ++quality) {
                int hits = 0, missing = 0;
                for (int interval : chordIntervals[quality])
                    if (interval >= 0) {
                        if (present[(root + interval) % 12])
                            ++hits;
                        else
                            ++missing;
                    }
                const double score =
                    hits * 3.0 - missing * 3.5 - (pitchCount - hits) * 2.0 + (bass % 12 == root ? 0.2 : 0.0);
                if (score > bestScore) {
                    bestScore = score;
                    bestRoot = root;
                    bestQuality = quality;
                }
            }
        if (harmony.count && harmony.chords[harmony.count - 1].root == bestRoot &&
            harmony.chords[harmony.count - 1].quality == bestQuality)
            continue;
        if (harmony.count == int(harmony.chords.size()))
            break;
        harmony.chords[harmony.count++] = {start, end - start, bestRoot, bestQuality};
    }
    sanitise(harmony);
    return harmony;
}
Clip transformRegion(const Clip& source, double start, double end, RegionAction action,
                     const Settings& settings) {
    auto clip = source;
    sanitise(clip);
    if (!std::isfinite(start) || !std::isfinite(end))
        return clip;
    start = std::clamp(start, 0.0, clip.length);
    end = std::clamp(end, start, clip.length);
    if (end - start < 1e-8)
        return clip;
    auto s = settings;
    sanitise(s.harmony);
    s.timeOffset = std::isfinite(s.timeOffset) ? std::max(0.0, s.timeOffset) : 0.0;
    s.numerator = clip.numerator;
    s.denominator = clip.denominator;
    if (clip.groupCount > 0) {
        s.groups = clip.groups;
        s.groupCount = clip.groupCount;
        s.groupUnit = clip.groupUnit;
    }
    s.tuning = std::clamp(s.tuning, 0, tuningCount - 1);
    std::vector<int> editable;
    for (int i = 0; i < clip.count; ++i)
        if (!clip.notes[i].locked && clip.notes[i].start >= start && clip.notes[i].start < end)
            editable.push_back(i);
    if (editable.empty())
        return clip;
    const auto protectedOverlap = [&](double onset, double finish) {
        for (int i = 0; i < clip.count; ++i) {
            const auto& note = clip.notes[i];
            if ((note.locked || note.start < start || note.start >= end) &&
                onset < note.start + note.duration - 1e-8 && finish > note.start + 1e-8)
                return true;
        }
        return false;
    };
    std::array<bool, maxNotes> remove{};
    const int anchor = clip.notes[editable.front()].pitch;
    std::mt19937 random(s.seed);
    std::uniform_int_distribution<int> direction(0, 1);
    // Region tools do not invent unscored microtonal genes. A moved note becomes
    // an ordinary anchor; unchanged valid passing notes can keep their offsets.
    const auto setPitch = [&](Note& note, int pitch, bool stable = false) {
        if (pitch == note.pitch && !stable)
            return;
        note.cents = 0;
        note.pitch = pitch;
    };
    for (size_t position = 0; position < editable.size(); ++position) {
        const int index = editable[position];
        auto& note = clip.notes[index];
        if (action == RegionAction::Simplify) {
            // Keep the opening and cadence while thinning the interior of the phrase.
            if ((position % 2 == 1 && position + 1 < editable.size()) ||
                (editable.size() == 2 && position == 1))
                remove[index] = true;
        } else if (action == RegionAction::MoreMovement) {
            const int step = direction(random) ? 2 : -2;
            setPitch(note, harmonicPitch(note.pitch + step, note.start + s.timeOffset, s));
            const double split =
                std::max(clip.grid, std::floor(note.duration / (2.0 * clip.grid)) * clip.grid);
            const double secondStart = note.start + split;
            double secondEnd = std::min(note.start + note.duration, end);
            // Existing following events keep their timing; do not add a note over them.
            for (int i = 0; i < clip.count; ++i)
                if (clip.notes[i].start > note.start + 1e-8)
                    secondEnd = std::min(secondEnd, clip.notes[i].start);
            if (note.duration >= 2.0 * clip.grid - 1e-8 && secondEnd - secondStart >= clip.grid - 1e-8 &&
                clip.count < maxNotes && !protectedOverlap(secondStart, secondEnd)) {
                Note added = note;
                added.start = secondStart;
                added.duration = secondEnd - secondStart;
                setPitch(added, harmonicPitch(note.pitch + step, added.start + s.timeOffset, s));
                added.velocity = std::clamp(note.velocity - 5, 1, 127);
                note.duration = split;
                clip.notes[clip.count++] = added;
            }
        } else if (action == RegionAction::Answer) {
            // Invert the selected contour around its first pitch, then give the response
            // a settled final note. The rhythm remains recognisable.
            setPitch(note, harmonicPitch(anchor - (note.pitch - anchor), note.start + s.timeOffset, s));
            if (position + 1 == editable.size())
                setPitch(note, harmonicPitch(note.pitch, note.start + s.timeOffset, s, true), true);
        } else if (action == RegionAction::Resolve) {
            // Cadential motion is limited to the final two editable events.
            if (position + 1 == editable.size())
                setPitch(note, harmonicPitch(note.pitch, note.start + s.timeOffset, s, true), true);
            else if (position + 2 == editable.size())
                setPitch(note, harmonicPitch(note.pitch, note.start + s.timeOffset, s));
        }
    }
    if (action == RegionAction::Simplify) {
        int retained = 0;
        for (int i = 0; i < clip.count; ++i)
            if (!remove[i])
                clip.notes[retained++] = clip.notes[i];
        clip.count = retained;
    }
    sanitise(clip);
    for (int i = clip.count - 1; i >= 0; --i) {
        auto& note = clip.notes[size_t(i)];
        if (!note.locked && note.start >= start && note.start < end &&
            (!s.microEnabled || !validPassing(clip, i, s)))
            note.cents = 0;
    }
    return clip;
}
Clip retuneRegion(const Clip& source, double start, double end, const Settings& settings) {
    auto clip = source;
    sanitise(clip);
    if (!std::isfinite(start) || !std::isfinite(end))
        return clip;
    auto s = settings;
    s.tuning = std::clamp(s.tuning, 0, tuningCount - 1);
    std::mt19937 random(s.seed);
    std::array<int, 12> forms{};
    for (int pc = 0; pc < 12; ++pc)
        forms[size_t(pc)] = chooseForm(s, pc, [&] { return std::generate_canonical<float, 24>(random); });
    for (int i = 0; i < clip.count; ++i) {
        auto& note = clip.notes[i];
        if (!note.locked && note.start >= start && note.start < end)
            note.cents = forms[((note.pitch - s.root) % 12 + 12) % 12];
    }
    return clip;
}
Clip applyGroove(const Clip& source, const Clip& referenceSource, float timingAmount, float velocityAmount) {
    auto target = source, reference = referenceSource;
    sanitise(target);
    sanitise(reference);
    timingAmount = unitAmount(timingAmount);
    velocityAmount = unitAmount(velocityAmount);
    if (reference.count == 0 || (timingAmount == 0.0f && velocityAmount == 0.0f))
        return target;
    const auto original = target;
    // Nearest grid positions on a looping reference. A one-bar groove repeats over
    // a longer target, while a long reference contributes its opening bars.
    for (int i = 0; i < target.count; ++i) {
        auto& note = target.notes[i];
        if (note.locked)
            continue;
        const double gridPosition = std::round(note.start / target.grid) * target.grid;
        const double phase = std::fmod(gridPosition, reference.length) / reference.length;
        int nearest = 0;
        double distance = 2.0;
        for (int j = 0; j < reference.count; ++j) {
            const double refGrid = std::round(reference.notes[j].start / reference.grid) * reference.grid;
            const double refPhase = std::fmod(refGrid, reference.length) / reference.length;
            const double direct = std::abs(phase - refPhase);
            const double candidate = std::min(direct, 1.0 - direct);
            // At a shared onset prefer the loudest accent from polyphonic references.
            if (candidate < distance - 1e-8 ||
                (std::abs(candidate - distance) < 1e-8 &&
                 reference.notes[j].velocity > reference.notes[nearest].velocity)) {
                distance = candidate;
                nearest = j;
            }
        }
        const auto& ref = reference.notes[nearest];
        const double refGrid = std::round(ref.start / reference.grid) * reference.grid;
        const double deviation = ref.start - refGrid;
        const double proposed = note.start + timingAmount * (gridPosition + deviation - note.start);
        // Keep the note's duration and the order of distinct onsets, including locked notes.
        // Exact simultaneous events receive the same offset.
        double lower = 0.0, upper = target.length - note.duration;
        for (int j = 0; j < original.count; ++j) {
            const auto& other = original.notes[j];
            if (other.start < original.notes[i].start - 1e-8)
                lower = std::max(lower, (other.start + original.notes[i].start) * 0.5);
            else if (other.start > original.notes[i].start + 1e-8)
                upper = std::min(upper, (other.start + original.notes[i].start) * 0.5);
            if (other.locked && other.pitch == note.pitch) {
                if (other.start + other.duration <= original.notes[i].start + 1e-8)
                    lower = std::max(lower, other.start + other.duration);
                if (other.start >= original.notes[i].start + note.duration - 1e-8)
                    upper = std::min(upper, other.start - note.duration);
            }
        }
        if (upper >= lower)
            note.start = std::clamp(proposed, lower, upper);
        note.velocity = std::clamp(
            int(std::lround(note.velocity + velocityAmount * (ref.velocity - note.velocity))), 1, 127);
    }
    sanitise(target);
    return target;
}
Clip combineParts(const Clip& rhythmSource, const Clip& pitchSource, const Clip& accentSource) {
    auto result = rhythmSource, pitches = pitchSource, accents = accentSource;
    sanitise(result);
    sanitise(pitches);
    sanitise(accents);
    const auto nearest = [](const Clip& source, double phase) {
        int index = 0;
        double distance = 2.0;
        for (int i = 0; i < source.count; ++i) {
            const double candidate = std::abs(source.notes[i].start / source.length - phase);
            if (candidate < distance) {
                distance = candidate;
                index = i;
            }
        }
        return index;
    };
    for (int i = 0; i < result.count; ++i) {
        auto& note = result.notes[i];
        if (note.locked)
            continue;
        const double phase = note.start / result.length;
        if (pitches.count) {
            const auto& source = pitches.notes[nearest(pitches, phase)];
            note.pitch = source.pitch;
            note.cents = source.cents;
        }
        if (accents.count)
            note.velocity = accents.notes[nearest(accents, phase)].velocity;
    }
    return result;
}
double similarity(const Clip& a, const Clip& b) {
    const int countA = std::clamp(a.count, 0, maxNotes), countB = std::clamp(b.count, 0, maxNotes);
    // Equal pitch numbers in different tunings are different notes.
    if (countA == 0 || countB == 0 || a.baseHz != b.baseHz || !pitch::sameTuning(a.tuning, b.tuning))
        return 0.0;
    // Walk both onset lists together. Each note of b can match once, so simultaneous
    // notes of imported polyphony are not counted twice.
    constexpr double window = 0.01;
    std::array<bool, maxNotes> used{};
    int matches = 0, first = 0;
    for (int i = 0; i < countA; ++i) {
        const auto& note = a.notes[size_t(i)];
        while (first < countB && b.notes[size_t(first)].start < note.start - window)
            ++first;
        for (int j = first; j < countB && b.notes[size_t(j)].start <= note.start + window; ++j) {
            const auto& other = b.notes[size_t(j)];
            if (!used[size_t(j)] && other.pitch == note.pitch && other.cents == note.cents) {
                used[size_t(j)] = true;
                ++matches;
                break;
            }
        }
    }
    return double(matches) / std::max(countA, countB);
}
double intervalCost(double cents) {
    if (!std::isfinite(cents))
        return 20.0;
    const double distance = std::abs(cents);
    // Small steps are inexpensive. Register-sized leaps remain expensive rather
    // than disappearing through pitch-class modulo arithmetic.
    constexpr double positions[]{0, 50, 100, 200, 300, 400, 500, 600, 700, 900, 1200};
    constexpr double costs[]{0.03, 0.06, 0.10, 0.22, 0.40, 0.62, 0.83, 1.15, 1.05, 1.55, 2.0};
    for (int i = 1; i < 11; ++i)
        if (distance <= positions[i]) {
            const double fraction = (distance - positions[i - 1]) / (positions[i] - positions[i - 1]);
            return costs[i - 1] + fraction * (costs[i] - costs[i - 1]);
        }
    const double octaves = (distance - 1200.0) / 1200.0;
    return 2.0 + 3.0 * octaves + octaves * octaves;
}
namespace {
double actualPitch(const Note& note) {
    return note.pitch * 100.0 + note.cents;
}
double passingLimit(const Clip& clip) {
    return std::min(0.5, std::max(0.03125, clip.grid));
}
int genePalette(const Settings& s) {
    return s.microEnabled ? std::clamp(s.tuning ? s.tuning : tuningCount - 1, 1, tuningCount - 1) : 0;
}
bool validPassing(const Clip& clip, int index, const Settings& settings) {
    const auto& note = clip.notes[size_t(index)];
    if (!note.cents || note.duration > passingLimit(clip) + 1e-8 || index == 0 || index + 1 >= clip.count)
        return false;
    const int palette = genePalette(settings);
    const int offset = microOffset(palette, note.pitch - settings.root);
    if (!palette || !offset ||
        (note.cents != offset && !(palette == tuningCount - 1 && note.cents == -offset)))
        return false;
    for (int ahead = 1; ahead <= 2 && index + ahead < clip.count; ++ahead) {
        const auto& anchor = clip.notes[size_t(index + ahead)];
        if (anchor.cents == 0)
            return std::abs(actualPitch(anchor) - actualPitch(note)) <= 250.0 &&
                   anchor.start >= note.start + note.duration - 1e-8 &&
                   anchor.start - (note.start + note.duration) <= 0.5 + 1e-8;
    }
    return false;
}
struct Repetition {
    double exact = 0, rhythm = 0;
};
Repetition repetitionAt(const Clip& clip, double lag, double begin = -1) {
    Repetition result;
    if (lag <= 0 || clip.length < lag * 1.5)
        return result;
    int considered = 0;
    for (int i = 0; i < clip.count; ++i) {
        const auto& note = clip.notes[size_t(i)];
        if (note.start + 1e-8 < std::max(lag, begin))
            continue;
        ++considered;
        const double target = note.start - lag;
        const auto found =
            std::lower_bound(clip.notes.begin(), clip.notes.begin() + clip.count, target - 1e-8,
                             [](const Note& n, double time) { return n.start < time; });
        if (found != clip.notes.begin() + clip.count && std::abs(found->start - target) < 1e-7 &&
            std::abs(found->duration - note.duration) < 0.02) {
            result.rhythm += 1;
            if (std::abs(actualPitch(*found) - actualPitch(note)) < 1)
                result.exact += 1;
        }
    }
    if (considered) {
        result.exact /= considered;
        result.rhythm /= considered;
    }
    return result;
}
} // namespace
int riffChordRoot(double time, const Settings& s) {
    if (const auto* chord = chordAt(s.harmony, time))
        return 36 + chord->root;
    const double bar = s.numerator * 4.0 / s.denominator;
    const auto& scale = scaleIntervals(harmonicScale(s.scale));
    return 36 + (s.root + scale[progressionDegree(s.progression, time, bar) % scale.size()]) % 12;
}
int harmonicPitchTarget(int pitch, double beat, const Settings& settings) {
    return harmonicPitch(pitch, beat, settings);
}
std::array<int, 4> chordPitchClasses(const ChordEvent& chord) {
    std::array<int, 4> result;
    const auto& intervals = chordIntervals[std::clamp(chord.quality, 0, 16)];
    for (int i = 0; i < 4; ++i)
        result[size_t(i)] = intervals[i] < 0 ? -1 : ((chord.root + intervals[i]) % 12 + 12) % 12;
    return result;
}
bool isValidMicrotonalPassing(const Clip& clip, int index, const Settings& settings) {
    return index >= 0 && index < clip.count && clip.count <= maxNotes && validPassing(clip, index, settings);
}
PhraseDiagnostics analysePhrase(const Clip& source, const Settings& settings) {
    auto clip = source;
    sanitise(clip);
    auto meter = settings;
    meter.numerator = clip.numerator;
    meter.denominator = clip.denominator;
    if (clip.groupCount > 0) {
        meter.groups = clip.groups;
        meter.groupCount = clip.groupCount;
        meter.groupUnit = clip.groupUnit;
    }
    PhraseDiagnostics result;
    if (!clip.count)
        return result;
    double middle = 0, edges = 0, first = 0, third = 0;
    double durationSum = 0, durationSquared = 0;
    double lowest = 12800, highest = 0;
    int directed = 0, ascending = 0;
    int middleCount = 0, edgeCount = 0, firstCount = 0, thirdCount = 0;
    for (int i = 0; i < clip.count; ++i) {
        const auto& note = clip.notes[size_t(i)];
        if (clip.count > 1) {
            const auto& previous = clip.notes[size_t(i ? i - 1 : clip.count - 1)];
            const double delta = std::abs(actualPitch(note) - actualPitch(previous));
            result.meanIntervalCents += delta / clip.count;
            result.intervalPenalty += intervalCost(delta) / clip.count;
            result.smallStepRatio += delta > 0 && delta <= 250 ? 1.0 / clip.count : 0;
            if (i == 0)
                result.loopIntervalCents = delta;
            if (i > 0 && delta > 0) {
                ++directed;
                ascending += actualPitch(note) > actualPitch(previous);
            }
        }
        if (note.cents) {
            ++result.microtonalNotes;
            if (validPassing(clip, i, settings))
                ++result.resolvedPassingNotes;
            else
                ++result.invalidPassingNotes;
        }
        const double phase = note.start / clip.length;
        lowest = std::min(lowest, actualPitch(note));
        highest = std::max(highest, actualPitch(note));
        result.meanPitch += actualPitch(note) / (100.0 * clip.count);
        result.offbeatRatio += metricWeight(note.start, meter) < 2 ? 1.0 / clip.count : 0;
        const double duration = std::log2(std::max(0.03125, note.duration));
        durationSum += duration;
        durationSquared += duration * duration;
        if (phase >= 0.25 && phase < 0.75) {
            middle += actualPitch(note);
            ++middleCount;
        } else {
            edges += actualPitch(note);
            ++edgeCount;
        }
        if (phase < 0.25) {
            first += actualPitch(note);
            ++firstCount;
        } else if (phase >= 0.5 && phase < 0.75) {
            third += actualPitch(note);
            ++thirdCount;
        }
    }
    const double bar = clip.numerator * 4.0 / clip.denominator;
    for (double lag : {bar * 0.5, bar, bar * 2.0}) {
        const auto repetition = repetitionAt(clip, lag);
        result.repetition = std::max(result.repetition, repetition.exact);
        result.rhythmicRepetition = std::max(result.rhythmicRepetition, repetition.rhythm);
    }
    result.motifReturn = repetitionAt(clip, clip.length * 0.75, clip.length * 0.75).exact;
    // The final quarter compares to the first even though the lag exceeds half the clip.
    if (clip.length >= clip.grid * 4) {
        int matches = 0, total = 0;
        for (int i = 0; i < clip.count; ++i) {
            const auto& note = clip.notes[size_t(i)];
            if (note.start < clip.length * 0.75 - 1e-8)
                continue;
            ++total;
            const double target = note.start - clip.length * 0.75;
            const auto found =
                std::lower_bound(clip.notes.begin(), clip.notes.begin() + clip.count, target - 1e-8,
                                 [](const Note& n, double time) { return n.start < time; });
            if (found != clip.notes.begin() + clip.count && std::abs(found->start - target) < 1e-7 &&
                std::abs(found->duration - note.duration) < 0.02 &&
                std::abs(actualPitch(*found) - actualPitch(note)) < 1)
                ++matches;
        }
        result.motifReturn = total ? double(matches) / total : 0;
    }
    if (middleCount && edgeCount)
        result.contourArc = (middle / middleCount - edges / edgeCount) / 1200.0;
    if (firstCount && thirdCount)
        result.middleContrast = std::abs(third / thirdCount - first / firstCount) / 1200.0;
    result.rhythmVariation =
        std::sqrt(std::max(0.0, durationSquared / clip.count - std::pow(durationSum / clip.count, 2)));
    result.pitchSpan = (highest - lowest) / 100.0;
    result.upwardRatio = directed ? double(ascending) / directed : 0.5;
    return result;
}
namespace {
Settings normaliseSearchSettings(Settings s) {
    s.bars = std::clamp(s.bars, 1, 16);
    s.low = std::clamp(s.low, 0, 126);
    s.high = std::clamp(s.high, s.low + 1, 127);
    s.root = (s.root % 12 + 12) % 12;
    s.scale = std::clamp(s.scale, 0, 15);
    s.phraseType = std::clamp(s.phraseType, 0, 3);
    s.riffCellBars = s.riffCellBars < 0.75 ? 0.5 : s.riffCellBars > 1.5 ? 2.0 : 1.0;
    s.numerator = std::clamp(s.numerator, 1, 32);
    if (!validDenominator(s.denominator))
        s.denominator = 4;
    if (s.division != 8 && s.division != 16 && s.division != 32)
        s.division = 16;
    s.density = unitAmount(s.density);
    s.diversity = unitAmount(s.diversity);
    s.syncopation = unitAmount(s.syncopation);
    s.tension = unitAmount(s.tension);
    s.space = unitAmount(s.space);
    s.mutation = unitAmount(s.mutation);
    s.crossover = unitAmount(s.crossover);
    s.dynamics = unitAmount(s.dynamics);
    s.motion = std::isfinite(s.motion) && s.motion >= 0 ? unitAmount(s.motion) : -1.0f;
    s.valence = unitAmount(s.valence);
    s.arousal = unitAmount(s.arousal);
    s.weirdness = unitAmount(s.weirdness);
    s.tuning = std::clamp(s.tuning, 0, tuningCount - 1);
    sanitise(s.harmony);
    return s;
}
// Starting velocity at a metric level, six steps per level, so downbeats lead.
int accentVelocity(int level) {
    return 80 + 6 * std::clamp(level, 0, 3);
}
struct Evolution {
    Settings s;
    std::mt19937 rng;
    const Clip* parent;
    int family = -1;
    double bar, grid, length;
    explicit Evolution(Settings settings, const Clip* p)
        : s(settings), rng(s.seed), parent(p), bar(s.numerator * 4.0 / s.denominator), grid(4.0 / s.division),
          length(s.lengthOverride > 0 ? s.lengthOverride : s.bars * bar) {
        if (parent) {
            length = parent->length;
            grid = parent->grid;
            bar = parent->numerator * 4.0 / parent->denominator;
        }
        prepareArpeggio();
    }
    // Arpeggio phrases (phrase type 3) evolve a pattern over chord tones; see Arpeggio.h. The
    // microtonal forms of the tuning are chosen once per pitch class, so the phrase keeps one mode.
    arp::Space arpSpace;
    arp::Targets arpTargets;
    std::vector<int> arpInflectable; // Chord pitch classes with a microtonal form in the tuning.
    bool arp() const { return s.phraseType == 3; }
    // Pitch classes of the chord at a beat: the custom chord, the progression's triad (with its
    // seventh from 50% Jazziness), or the tonic triad. A triad outside a five- or six-note scale
    // stacks every other step of that scale instead.
    std::array<bool, 12> arpChord(double time) const {
        std::array<bool, 12> tones{};
        if (const auto* chord = chordAt(s.harmony, time)) {
            for (int pc : chordPitchClasses(*chord))
                if (pc >= 0)
                    tones[size_t(pc)] = true;
            return tones;
        }
        const auto& seven = scaleIntervals(harmonicScale(s.scale));
        const auto& actual = scaleIntervals(s.scale);
        const int degree = s.progression > 0 ? progressionDegree(s.progression, time, bar) : 0;
        const int voices = s.tension >= 0.5f ? 4 : 3;
        bool inScale = true;
        for (int v = 0; v < voices; ++v) {
            const int interval = seven[size_t((degree + 2 * v) % seven.size())];
            tones[size_t((s.root + interval) % 12)] = true;
            inScale = inScale && std::find(actual.begin(), actual.end(), interval) != actual.end();
        }
        if (inScale)
            return tones;
        tones.fill(false);
        const int rootInterval = seven[size_t(degree % seven.size())];
        size_t first = 0;
        while (first < actual.size() && actual[first] < rootInterval)
            ++first;
        for (int v = 0; v < voices; ++v)
            tones[size_t((s.root + actual[(first + size_t(2 * v)) % actual.size()]) % 12)] = true;
        return tones;
    }
    void prepareArpeggio() {
        if (!arp())
            return;
        arpSpace = {};
        arpSpace.length = length;
        arpSpace.bar = bar;
        arpSpace.grid = grid;
        const int low = std::clamp(s.low, 0, 127), high = std::clamp(s.high, low, 127);
        const auto& intervals = scaleIntervals(s.scale);
        for (int key = low; key <= high; ++key)
            if (std::find(intervals.begin(), intervals.end(), (key - s.root + 120) % 12) != intervals.end())
                arpSpace.scale.push_back(key);
        const double rolePosition = s.creative && s.creative->role == InstrumentRole::Bass ? 0.22 : 0.5;
        const int centre = low + int((high - low) * rolePosition) + int((s.valence - 0.5f) * 10);
        const int palette = genePalette(s);
        std::array<bool, 12> inflectable{};
        arpSpace.forEachStep([&](double time, int) {
            const auto tones = arpChord(time);
            std::vector<int> ladder;
            for (int key = low; key <= high; ++key)
                if (tones[size_t(key % 12)])
                    ladder.push_back(key);
            for (int pc = 0; pc < 12; ++pc)
                inflectable[size_t(pc)] =
                    inflectable[size_t(pc)] || (tones[size_t(pc)] && palette && microOffset(palette, pc - s.root));
            arpSpace.add(time, std::move(ladder), centre);
        });
        arpInflectable.clear();
        for (int pc = 0; pc < 12; ++pc)
            if (inflectable[size_t(pc)])
                arpInflectable.push_back(pc);
        const double motion = melodicMotion();
        // At the default controls every step sounds a chord tone. Pause amount adds rests, low
        // Density holds notes over steps, Jazziness and Weirdness add scale neighbours.
        arpTargets.rests = 0.6 * std::max(0.0, s.space - 0.1);
        arpTargets.onsets = std::clamp(1.0 - arpTargets.rests - 0.4 * std::max(0.0, 0.5 - double(s.density)), 0.3, 1.0);
        arpTargets.period = 3.0 + 5.0 * s.diversity;
        arpTargets.turns = 2.0 + std::round(2.0 * s.diversity + 4.0 * s.weirdness);
        arpTargets.leap = 1.0 + 0.6 * motion;
        arpTargets.span = 2.0 + 2.0 * s.arousal + 3.0 * motion;
        arpTargets.ladder = std::clamp(
            1.0 - 0.5 * std::max(0.0, s.tension - 0.2) - 0.3 * std::max(0.0, s.weirdness - 0.2), 0.4, 1.0);
        arpTargets.regularity = 1.0 - s.weirdness;
        arpTargets.syncopation = s.syncopation;
    }
    bool arpForm(int pitch, int cents) const {
        const int palette = genePalette(s);
        if (!s.microEnabled || s.mode == 1 || !palette)
            return false;
        const int offset = microOffset(palette, pitch - s.root);
        return offset && (cents == offset || (palette == tuningCount - 1 && cents == -offset));
    }
    std::array<int, 12> arpForms(const Clip& c) const {
        std::array<int, 12> forms{};
        for (int i = 0; i < c.count; ++i) {
            const auto& n = c.notes[size_t(i)];
            if (n.cents && !forms[size_t(n.pitch % 12)] && arpForm(n.pitch, n.cents))
                forms[size_t(n.pitch % 12)] = n.cents;
        }
        return forms;
    }
    void flipForm(std::array<int, 12>& forms) {
        if (arpInflectable.empty())
            return;
        const int pc = arpInflectable[size_t(integer(0, int(arpInflectable.size()) - 1))];
        const int palette = genePalette(s);
        const int offset = microOffset(palette, pc - s.root);
        forms[size_t(pc)] = forms[size_t(pc)] ? 0 : palette == tuningCount - 1 && random() < 0.5f ? -offset : offset;
    }
    void renderArp(const arp::Pattern& pattern, const std::array<int, 12>& forms, Clip& c) const {
        const Clip* rhythm = parent && (s.lockRhythm || s.mode == 2) ? parent : nullptr;
        arp::render(pattern, arpSpace, c,
                    [this](double time, int step) { return accentVelocity(level(time)) + (step == 0 ? 6 : 0); },
                    rhythm);
        for (int i = 0; i < c.count; ++i) {
            auto& n = c.notes[size_t(i)];
            if (n.locked)
                continue;
            if (s.mode == 1) {
                n.pitch = snapPitch(60 + s.root, s.root, s.scale, s.low, s.high);
                n.cents = 0;
            } else
                n.cents = forms[size_t(n.pitch % 12)];
        }
        if (parent && !rhythm && !s.regionOnly)
            arp::keepLocked(c, *parent);
    }
    float random() { return std::generate_canonical<float, 24>(rng); }
    int integer(int lo, int hi) { return std::uniform_int_distribution<int>(lo, std::max(lo, hi))(rng); }
    double activity() const {
        if (!s.creative)
            return std::clamp(double(s.density + (s.arousal - 0.5f) * 0.65f), 0.0, 1.0);
        double value = s.density + (s.arousal - 0.5f) * 0.65;
        if (s.creative) {
            if (s.creative->role == InstrumentRole::Bass)
                value -= 0.12;
            else if (s.creative->role == InstrumentRole::Arpeggio)
                value += 0.12;
        }
        return std::clamp(value, 0.0, 1.0);
    }
    double targetDuration() const {
        // Reference generator scores rhythmic values in log2 space. At the
        // default activity this targets eighth-note motion with shorter pickups,
        // instead of the previous approximately four onsets per 4/4 bar.
        return std::max(grid, 0.25 * std::exp2(1.65 - 1.5 * activity()));
    }
    double offbeatTarget() const {
        return std::clamp(double(s.syncopation + (s.weirdness - 0.1f) * 0.55f), 0.0, 1.0);
    }
    double melodicMotion() const { return s.motion < 0 ? s.dynamics : s.motion; }
    // Pitch and cents are independent genes; changing the key keeps the offset
    // until the deterministic passing-note constraints below have been checked.
    void setPitch(Note& n, int pitch, bool reroll) {
        (void)reroll;
        n.pitch = pitch;
    }
    double cellLength() const {
        return s.phraseType == 0 ? std::min(bar * s.riffCellBars, length)
                                 : std::max(std::min(grid, length), std::min(bar * 0.5, length / 4.0));
    }
    int level(double time) const { return metricWeight(time, s); }
    bool structured() const {
        if ((s.creative && !s.creative->ensemble) || s.regionOnly || s.lockRhythm || s.mode == 2 || s.phraseType >= 2)
            return false;
        return !parent || (s.mutation > 0 && parent->count && parent->notes[0].start < cellLength() &&
                           std::none_of(parent->notes.begin(), parent->notes.begin() + parent->count,
                                        [](const Note& note) { return note.locked; }));
    }
    bool editable(const Note& n) const {
        return !n.locked && (!s.regionOnly || (n.start >= s.regionStart && n.start < s.regionEnd));
    }
    void constrainRegion(Clip& c) const {
        if (!s.regionOnly || !parent)
            return;
        Clip merged = *parent;
        merged.count = 0;
        std::array<int, maxNotes> locks;
        int lockCount = 0;
        // Reserve capacity for every protected event before admitting candidate notes.
        for (int i = 0; i < parent->count; ++i) {
            if (!editable(parent->notes[i]))
                merged.notes[merged.count++] = parent->notes[i];
            if (parent->notes[i].locked)
                locks[lockCount++] = i;
        }
        for (int i = 0; i < c.count && merged.count < maxNotes; ++i) {
            auto n = c.notes[i];
            if (!editable(n))
                continue;
            bool overlapsLock = false;
            for (int j = 0; j < lockCount; ++j) {
                const auto& fixed = parent->notes[locks[j]];
                if (fixed.pitch == n.pitch && n.start < fixed.start + fixed.duration &&
                    fixed.start < n.start + n.duration)
                    overlapsLock = true;
            }
            if (overlapsLock && !s.lockRhythm && s.mode != 2)
                continue;
            if (!s.lockRhythm && s.mode != 2)
                n.duration = std::min(n.duration, s.regionEnd - n.start);
            merged.notes[merged.count++] = n;
        }
        // Avoid sanitise here: protected events must remain byte-for-field identical.
        std::stable_sort(merged.notes.begin(), merged.notes.begin() + merged.count,
                         [](const Note& a, const Note& b) { return a.start < b.start; });
        if (s.riffObjective && s.riffObjective->key == RiffKey::Regroup && merged.count == parent->count)
            for (int i = 0; i < merged.count; ++i) {
                merged.notes[i].pitch = parent->notes[i].pitch;
                merged.notes[i].cents = parent->notes[i].cents;
            }
        c = merged;
    }
    void constrainMicro(Clip& c) const {
        // This repair only removes invalid genes. It never adds random cents
        // after scoring or changes locked events/rhythmic templates.
        if (arp()) {
            for (int i = 0; i < c.count; ++i) {
                auto& n = c.notes[size_t(i)];
                if (editable(n) && n.cents && !arpForm(n.pitch, n.cents))
                    n.cents = 0;
            }
            return;
        }
        for (int i = c.count - 1; i >= 0; --i) {
            auto& n = c.notes[size_t(i)];
            if (!editable(n))
                continue;
            if (!s.microEnabled || s.mode == 1 || !validPassing(c, i, s)) {
                const bool wasPassing = n.cents != 0;
                n.cents = 0;
                // A rejected chromatic approach becomes a stable chord anchor.
                if (wasPassing && s.harmony.count && s.tension == 0 && s.mode != 1)
                    n.pitch = harmonicPitch(n.pitch, n.start, s);
            }
        }
    }
    void mutateMicro(Clip& c, int index) {
        auto& note = c.notes[size_t(index)];
        if (!editable(note) || !s.microEnabled || s.mode == 1 || index == 0 || index + 1 >= c.count)
            return;
        if (random() < 0.30f) {
            note.cents = 0;
            return;
        }
        const auto& target = c.notes[size_t(index + 1)];
        if (target.cents != 0 || target.start <= note.start ||
            target.start - (note.start + note.duration) > 0.5 + 1e-8)
            return;
        if (note.duration > passingLimit(c) + 1e-8) {
            if (s.lockRhythm || s.mode == 2)
                return;
            // Retain the onset and put a short approach immediately before the
            // next anchor only when the existing note already reaches it.
            if (target.start - note.start > passingLimit(c) + 1e-8)
                return;
            note.duration = std::min(note.duration, passingLimit(c));
        }
        std::array<std::pair<int, int>, 12> options{};
        int count = 0;
        const int palette = genePalette(s);
        for (int key = std::max(s.low, target.pitch - 2); key <= std::min(s.high, target.pitch + 2); ++key) {
            const int offset = microOffset(palette, key - s.root);
            // A resolving passing note may sit outside the chord even at zero
            // Jazziness. Stable anchors still follow the harmonic constraints.
            if (!offset)
                continue;
            for (int sign : {1, -1}) {
                if (sign < 0 && palette != tuningCount - 1)
                    continue;
                const int cents = sign * offset;
                if (std::abs(key * 100 + cents - target.pitch * 100) <= 250)
                    options[size_t(count++)] = {key, cents};
            }
        }
        if (count) {
            const auto selected = options[size_t(integer(0, count - 1))];
            note.pitch = selected.first;
            note.cents = selected.second;
        }
    }
    void shape(Clip& c) const {
        if (!structured() || c.count == 0)
            return;
        const double cell = cellLength();
        const auto source = c;
        c.count = 0;
        const int anchor = source.notes[0].pitch;
        const int segments = int(std::ceil(c.length / cell - 1e-9));
        int releaseNote = -1;
        if (s.phraseType == 0 && segments > 1 && s.space > 0) {
            const auto gesture = findRiffGesture(source, s, cell);
            if (gesture.first >= 0) {
                // Vary one release on alternate returns, leaving the figure and its approach audible.
                for (int i = 1; i < source.count && source.notes[i].start < cell; ++i)
                    if ((i < gesture.first - 1 || i > gesture.first + 2) &&
                        source.notes[i].duration >= grid - 1.e-8 && level(source.notes[i].start) < 2)
                        releaseNote = i;
            }
        }
        for (int segment = 0; segment < segments && c.count < maxNotes; ++segment) {
            const double offset = segment * cell;
            const int section = std::min(3, int(offset / c.length * 4.0 + 1e-8));
            for (int i = 0; i < source.count && source.notes[size_t(i)].start < cell - 1e-8; ++i) {
                auto n = source.notes[size_t(i)];
                const double originalStart = n.start;
                n.start += offset;
                if (n.start >= c.length - 1e-8)
                    break;
                n.duration = std::min({n.duration, cell - originalStart, c.length - n.start});
                if (segment % 2 && i == releaseNote)
                    n.duration -= std::min(grid, n.duration * .4);
                if (s.mode != 1 && segment) {
                    int desired = n.pitch;
                    if (s.phraseType == 1) {
                        if (section == 1 && originalStart >= cell * 0.5)
                            desired += 2;
                        else if (section == 2)
                            desired = anchor + 4 - (n.pitch - anchor);
                    }
                    if (s.progression || s.harmony.count)
                        desired +=
                            harmonicPitch(60, n.start, s, true) - harmonicPitch(60, originalStart, s, true);
                    n.pitch = n.cents != 0 ? std::clamp(desired, s.low, s.high)
                              : ((s.progression || s.harmony.count) &&
                                 (s.tension == 0 || metricWeight(n.start, s) >= 2))
                                  ? harmonicPitch(desired, n.start, s)
                                  : snapPitch(desired, s.root, s.scale, s.low, s.high);
                }
                // An imported/custom harmonic boundary may not coincide with the
                // repeated cell's grid. Split there before the candidate is scored.
                while (n.duration > 1e-8 && c.count < maxNotes) {
                    auto piece = n;
                    if (const auto* custom = chordAt(s.harmony, n.start)) {
                        const double boundary =
                            custom->start + custom->duration - std::fmod(n.start, s.harmony.length);
                        if (boundary > 1e-8)
                            piece.duration = std::min(piece.duration, boundary);
                        if (s.tension == 0 && piece.cents == 0)
                            piece.pitch = harmonicPitch(piece.pitch, piece.start, s);
                    }
                    c.notes[size_t(c.count++)] = piece;
                    n.start += piece.duration;
                    n.duration -= piece.duration;
                }
            }
        }
    }
    bool chordTone(int pitch, double time) const {
        if (const auto* custom = chordAt(s.harmony, time))
            return belongsToChord(pitch, *custom);
        if (s.progression == 0)
            return true;
        const auto& scale = scaleIntervals(harmonicScale(s.scale));
        const int degree = progressionDegree(s.progression, time, bar);
        const int pc = ((pitch - s.root) % 12 + 12) % 12;
        for (int third : {0, 2, 4})
            if (pc == scale[(degree + third) % scale.size()])
                return true;
        return false;
    }
    int pitch(int previous, double time) {
        if (s.creative && s.creative->role == InstrumentRole::Arpeggio && s.mode != 1) {
            const auto* chord = chordAt(s.harmony, time);
            const auto& scale = scaleIntervals(harmonicScale(s.scale));
            const int scaleDegree = progressionDegree(s.progression, time, bar);
            const auto tones =
                chord ? chordPitchClasses(*chord)
                      : std::array<int, 4>{(s.root + scale[size_t(scaleDegree % 7)]) % 12,
                                           (s.root + scale[size_t((scaleDegree + 2) % 7)]) % 12,
                                           (s.root + scale[size_t((scaleDegree + 4) % 7)]) % 12, -1};
            const int voices =
                int(std::count_if(tones.begin(), tones.end(), [](int tone) { return tone >= 0; }));
            const int degree = int(std::floor(time / std::max(grid, targetDuration()))) % std::max(1, voices);
            const int desired = s.low + (s.high - s.low) / 2;
            const int tone = tones[size_t(degree)];
            int best = std::clamp(desired, s.low, s.high), distance = 200;
            for (int key = s.low; key <= s.high; ++key)
                if ((key % 12 + 12) % 12 == tone && std::abs(key - desired) < distance) {
                    best = key;
                    distance = std::abs(key - desired);
                }
            return best;
        }
        if (s.creative && s.creative->role == InstrumentRole::Bass && s.mode != 1 &&
            metricWeight(time, s) >= 2 && random() < 0.65f)
            return harmonicPitch(s.low + (s.high - s.low) / 5, time, s, true);
        // Mostly adjacent movement, with occasional wider gestures for diversity.
        int step = integer(-2, 2);
        if (random() < s.diversity * 0.16f + s.weirdness * 0.24f)
            step = integer(-int(4 + melodicMotion() * 5 + s.weirdness * 5),
                           int(4 + melodicMotion() * 5 + s.weirdness * 5));
        if (random() < std::abs(s.valence - 0.5f) * 0.5f)
            step = s.valence >= 0.5f ? std::abs(step) : -std::abs(step);
        int p = std::clamp(previous + step, s.low, s.high);
        if (random() > s.tension * 0.25f)
            p = snapPitch(p, s.root, s.scale, s.low, s.high);
        const bool strongBeat = metricWeight(time, s) >= 2;
        // Preserve strict chord-only requests, but leave weak beats available
        // for diatonic movement. Previously custom chords snapped almost every
        // proposal to a triad, including all the connecting notes.
        const double chordChance = s.tension == 0 ? 1.0 : strongBeat ? 0.85 : 0.25;
        if ((s.harmony.count || s.progression > 0) && random() < chordChance * (1.0 - s.tension))
            for (int distance = 0; distance < 12; ++distance) {
                if (p - distance >= s.low && chordTone(p - distance, time))
                    return p - distance;
                if (p + distance <= s.high && chordTone(p + distance, time))
                    return p + distance;
            }
        return p;
    }
    Clip fresh() {
        Clip c;
        c.length = length;
        c.grid = grid;
        c.numerator = s.numerator;
        c.denominator = s.denominator;
        c.groups = s.groups;
        c.groupCount = s.groupCount;
        c.groupUnit = s.groupUnit > 0 ? s.groupUnit : s.denominator;
        c.seed = s.seed;
        if (arp()) {
            const auto pattern = arp::randomPattern(rng, arpTargets, arpSpace.steps());
            std::array<int, 12> forms{};
            if (s.microEnabled && s.mode != 1)
                for (int flips = integer(0, std::min(2, int(arpInflectable.size()))); flips > 0; --flips)
                    flipForm(forms);
            renderArp(pattern, forms, c);
            return c;
        }
        const double rolePosition = s.creative && s.creative->role == InstrumentRole::Bass ? 0.22 : 0.5;
        const int centre = s.low + int((s.high - s.low) * rolePosition);
        int previous = snapPitch(centre + int((s.valence - 0.5f) * 10), s.root, s.scale, s.low, s.high);
        double time = 0.0;
        // A phrase may enter after a short rest, as offbeat riffs do. The rhythm operators can
        // keep, move or remove that rest like any other.
        if (s.phraseType != 0 && random() < 0.12f + 0.3f * float(offbeatTarget()))
            time = std::min(length * 0.5, integer(1, std::max(1, int(std::round(0.5 / grid)))) * grid);
        while (time < length - 0.001 && c.count < maxNotes) {
            const int maxSteps = std::max(1, int(std::round(targetDuration() * 2.5 / grid)));
            int steps = integer(1, maxSteps);
            if (random() > offbeatTarget()) {
                if (usesLegacyQuarterGrid(s)) {
                    const int options[]{1, 2, 4, 8};
                    steps = options[integer(0, std::min(3, int(std::log2(maxSteps))))];
                } else {
                    const auto grouping = resolveGroups(s);
                    const double unit = 4.0 / std::max(1, grouping.unit);
                    const int choice = integer(0, 3);
                    const double boundary = std::ceil((time + 1e-6) / unit) * unit + choice * unit;
                    steps = std::max(
                        1, std::min(maxSteps, int(std::lround(std::max(grid, boundary - time) / grid))));
                }
            }
            if (random() > s.dynamics)
                steps = std::max(1, int(std::round(targetDuration() / grid)));
            double duration = std::min(steps * grid, length - time);
            if (const auto* custom = chordAt(s.harmony, time)) {
                const double localTime = std::fmod(time, s.harmony.length);
                const double untilChange = custom->start + custom->duration - localTime;
                if (untilChange > 1e-8)
                    duration = std::min(duration, untilChange);
            }
            if (random() >= s.space || c.count == 0) {
                int origin = previous;
                if (s.phraseType == 2 && s.mode != 1) {
                    const double arch = std::sin(3.141592653589793 * time / length);
                    const int contour =
                        centre - 3 + int((s.valence - 0.5f) * 10) + int(arch * (4 + s.arousal * 8));
                    origin = int(std::lround(previous * 0.70 + contour * 0.30));
                }
                previous = s.mode == 1 ? snapPitch(60 + s.root, s.root, s.scale, s.low, s.high)
                                       : pitch(origin, time);
                c.notes[c.count] = {time, duration, previous,
                                    std::clamp(accentVelocity(level(time)) + integer(-6, 6), 1, 127), false};
                ++c.count;
            }
            time += duration;
        }
        if (s.phraseType == 2 && s.mode != 1 && c.count)
            c.notes[size_t(c.count - 1)].pitch = harmonicPitch(c.notes[size_t(c.count - 1)].pitch,
                                                               c.notes[size_t(c.count - 1)].start, s, true);
        for (int i = c.count - 2; i > 0; --i)
            if (random() < 0.40f)
                mutateMicro(c, i);
        shape(c);
        constrainMicro(c);
        return c;
    }
    void cross(Clip& child, const Clip& other) {
        if (arp()) {
            const auto a = arp::infer(child, arpSpace), b = arp::infer(other, arpSpace);
            const auto forms = arpForms(random() < 0.5f ? child : other);
            renderArp(arp::cross(a, b, rng), forms, child);
            return;
        }
        const bool protectedTiming = s.lockRhythm || s.mode == 2 ||
                                     std::any_of(child.notes.begin(), child.notes.begin() + child.count,
                                                 [](const Note& n) { return n.locked; });
        if (protectedTiming) {
            // Locked events and rhythmic templates must keep exact boundaries.
            for (int i = child.count / 2; i < std::min(child.count, other.count); ++i)
                if (!child.notes[i].locked) {
                    if (s.mode != 1) {
                        child.notes[i].pitch = other.notes[i].pitch;
                        child.notes[i].cents = other.notes[i].cents;
                        if (s.harmony.count && s.tension == 0.0f && child.notes[i].cents == 0)
                            setPitch(child.notes[i],
                                     harmonicPitch(child.notes[i].pitch, child.notes[i].start, s), false);
                    }
                    child.notes[i].velocity = other.notes[i].velocity;
                }
            return;
        }
        // One-point crossover exchanges phrase sections, including the rhythm.
        // Cutting on the grid keeps both parents' musical positions meaningful.
        const double editableLength = structured() ? cellLength() : child.length;
        const int steps = std::max(1, int(std::ceil(editableLength / grid)) - 1);
        const double cut = std::min(editableLength, integer(1, steps) * grid);
        Clip mixed = child;
        mixed.count = 0;
        for (int i = 0; i < child.count && mixed.count < maxNotes; ++i)
            if (child.notes[i].start < cut) {
                auto note = child.notes[i];
                note.duration = std::min(note.duration, cut - note.start);
                mixed.notes[mixed.count++] = note;
            }
        for (int i = 0; i < other.count && mixed.count < maxNotes; ++i)
            if (other.notes[i].start >= cut)
                mixed.notes[mixed.count++] = other.notes[i];
        child = mixed;
    }
    void mutateRhythm(Clip& c, float amount) {
        if (s.lockRhythm || s.mode == 2 || c.count < 2 ||
            (!s.regionOnly &&
             std::any_of(c.notes.begin(), c.notes.begin() + c.count, [](const Note& n) { return n.locked; })))
            return;
        const double end = structured() ? cellLength() : c.length;
        int editable = 0;
        while (editable < c.count && c.notes[editable].start < end - 1e-8)
            ++editable;
        if (!editable || random() >= amount * 2.0f)
            return;
        const int operation = integer(0, 4), index = integer(0, editable - 1);
        if (operation == 0 && c.count < maxNotes) {
            // Turn a rest or a continuation into a fresh onset, as -1/-2 ->
            // pitch does in the reference grid chromosome. Any grid position is reachable.
            const double start = integer(1, std::max(1, int(std::ceil(end / grid)) - 1)) * grid;
            if (start >= end - 1e-8)
                return;
            double limit = end;
            int previous = c.notes[0].pitch;
            for (int i = 0; i < c.count; ++i) {
                auto& note = c.notes[i];
                if (std::abs(note.start - start) < 1e-8)
                    return;
                if (note.start > start)
                    limit = std::min(limit, note.start);
                else {
                    previous = note.pitch;
                    if (note.start + note.duration > start)
                        note.duration = start - note.start;
                }
            }
            const int key = s.mode == 1 ? c.notes[0].pitch : pitch(previous, start);
            c.notes[c.count++] = {start, std::min(limit - start, grid * integer(1, 2)),
                                  key,   std::clamp(accentVelocity(level(start)) + integer(-6, 6), 1, 127),
                                  false, 0};
        } else if (operation == 1 && editable > 2) {
            // Remove an onset to introduce a rest; locks/templates were excluded above.
            // Removing the first onset lets the phrase enter after a rest.
            for (int i = index; i + 1 < c.count; ++i)
                c.notes[i] = c.notes[i + 1];
            --c.count;
        } else if (operation == 2) {
            auto& note = c.notes[index];
            const double earlier = index > 0 ? c.notes[index - 1].start + c.notes[index - 1].duration : 0.0;
            const double later = index + 1 < editable ? c.notes[index + 1].start : end;
            const double start = note.start + (random() < .5f ? -grid : grid);
            if (start >= earlier - 1e-8 && start + grid <= later + 1e-8) {
                note.start = start;
                note.duration = std::min(note.duration, later - start);
                if (s.harmony.count && s.tension == 0 && !note.cents)
                    note.pitch = harmonicPitch(note.pitch, start, s);
            }
        } else if (operation == 3 && index + 1 < editable && editable > 2) {
            c.notes[index].duration =
                c.notes[index + 1].start + c.notes[index + 1].duration - c.notes[index].start;
            for (int i = index + 1; i + 1 < c.count; ++i)
                c.notes[i] = c.notes[i + 1];
            --c.count;
        } else if (operation == 4 && end >= grid * 4) {
            // Copy a short fragment, including its gaps, within the editable
            // phrase/cell. This restores the reference's fragment-copy operator.
            const double span =
                grid * integer(2, std::max(2, int(std::floor(std::min(bar, end) / (2 * grid)))));
            const int windows = int(std::floor(end / span));
            if (windows < 2)
                return;
            const int sourceWindow = integer(0, windows - 1);
            int destinationWindow = integer(0, windows - 2);
            if (destinationWindow >= sourceWindow)
                ++destinationWindow;
            const double source = sourceWindow * span, destination = destinationWindow * span;
            auto original = c;
            c.count = 0;
            for (int i = 0; i < original.count && c.count < maxNotes; ++i) {
                auto note = original.notes[i];
                if (note.start >= destination && note.start < destination + span)
                    continue;
                if (note.start < destination && note.start + note.duration > destination)
                    note.duration = destination - note.start;
                c.notes[c.count++] = note;
            }
            for (int i = 0; i < original.count && c.count < maxNotes; ++i) {
                auto note = original.notes[i];
                if (note.start < source || note.start >= source + span)
                    continue;
                note.duration = std::min(note.duration, source + span - note.start);
                note.start += destination - source;
                if (s.harmony.count && s.tension == 0 && !note.cents)
                    note.pitch = harmonicPitch(note.pitch, note.start, s);
                c.notes[c.count++] = note;
            }
            if (c.count == 0)
                c = original;
        }
        sanitise(c);
    }
    void mutate(Clip& c, float amount) {
        if (arp()) {
            if (!(amount > 0))
                return;
            auto pattern = arp::infer(c, arpSpace);
            auto forms = arpForms(c);
            arp::mutate(pattern, rng, amount, arpTargets, arpSpace.steps());
            if (s.microEnabled && s.mode != 1 && random() < 0.35f * std::min(1.0f, amount * 2))
                flipForm(forms);
            renderArp(pattern, forms, c);
            return;
        }
        RiffGesture moved;
        int transpose = 0;
        if (amount > 0 && s.phraseType == 0 && s.mode != 1 && structured() && random() < amount * .6f) {
            moved = findRiffGesture(c, s, cellLength());
            transpose = random() < .5f ? -2 : 2;
        }
        for (int i = 0; i < c.count; ++i) {
            auto& n = c.notes[i];
            if (structured() && n.start >= cellLength() - 1e-8)
                break;
            if (!editable(n))
                continue;
            if (moved.first >= 0 && i >= moved.first && i <= moved.first + 2) {
                setPitch(n, snapPitch(n.pitch + transpose, s.root, s.scale, s.low, s.high), true);
                continue;
            }
            if (random() >= amount)
                continue;
            if (s.mode != 1)
                setPitch(n, pitch(n.pitch, n.start), true);
            // Velocity is not scored: as a fitness term it only added noise to the selection of
            // pitch and rhythm. Instead each change moves towards the metric accent, so downbeats
            // stay louder than the notes between beats.
            n.velocity = std::clamp(
                n.velocity + int(std::lround((accentVelocity(level(n.start)) - n.velocity) * 0.35)) +
                    integer(-8, 8),
                40, 120);
            if (!s.lockRhythm && s.mode != 2) {
                double end = c.length;
                for (int j = i + 1; j < c.count; ++j)
                    if (c.notes[j].start > n.start) {
                        end = c.notes[j].start;
                        break;
                    }
                n.duration = std::clamp(n.duration + integer(-1, 1) * grid, std::min(grid, end - n.start),
                                        end - n.start);
            }
            if (s.microEnabled && random() < 0.60f)
                mutateMicro(c, i);
        }
        if (!s.lockRhythm && s.mode != 2 && random() < amount && c.count > 2) {
            int editableCount = c.count;
            if (structured()) {
                editableCount = 0;
                while (editableCount < c.count && c.notes[size_t(editableCount)].start < cellLength() - 1e-8)
                    ++editableCount;
            }
            const int i = integer(0, std::max(0, editableCount - 1));
            auto n = c.notes[i];
            if (!n.locked && n.duration >= 2 * grid && c.count < maxNotes) {
                c.notes[i].duration = grid;
                n.start += grid;
                n.duration -= grid;
                if (s.mode != 1)
                    setPitch(n, pitch(n.pitch, n.start), true);
                c.notes[c.count++] = n;
            }
        }
        sanitise(c);
        mutateRhythm(c, amount);
        shape(c);
        constrainMicro(c);
        if (s.creative && !s.creative->ensemble && amount > 0 && random() < amount * 0.45f) {
            const int classification = c.family >= 0 ? c.family : std::max(0, family);
            const auto action = classification == 1   ? DevelopmentAction::Answer
                                : classification == 2 ? DevelopmentAction::Contrast
                                                      : DevelopmentAction::Develop;
            c = developMotif(c, action, s, rng());
            c.family = classification;
            constrainMicro(c);
        }
    }
    double score(const Clip& c, std::vector<FitnessTerm>* terms = nullptr) const {
        // Every term goes through add(), so a breakdown always sums to the score.
        double result = 0.0;
        const auto add = [&](const char* name, double value) {
            result += value;
            if (terms)
                terms->push_back({name, value});
        };
        if (c.count == 0) {
            add("Empty phrase", -1000.0);
            return result;
        }
        if (arp()) {
            scoreArpeggio(c, add);
            return result;
        }
        double scaleFit = 0.0, harmonic = 0.0, occupied = 0.0, consonanceCost = 0.0, microDuration = 0.0;
        int offbeats = 0, strong = 0, stable = 0;
        std::array<bool, 384> unique{};
        for (int i = 0; i < c.count; ++i) {
            const auto& n = c.notes[i];
            unique[size_t(n.pitch * 3 + (n.cents < 0 ? 0 : n.cents > 0 ? 2 : 1))] = true;
            occupied += n.duration;
            if (n.cents != 0)
                microDuration += n.duration;
            // Borrowed/custom chord tones are valid even when absent from the global scale.
            scaleFit += (snapPitch(n.pitch, s.root, s.scale) == n.pitch ||
                         (s.harmony.count && chordTone(n.pitch, n.start)))
                            ? 1.0
                            : 0.0;
            // A short resolving approach earns partial harmonic credit through
            // its stable destination. Otherwise repeated passing genes lose the
            // entire chord reward on every copy despite resolving correctly.
            if (n.cents == 0)
                harmonic += chordTone(n.pitch, n.start) ? 1.0 : 0.0;
            else if (validPassing(c, i, s))
                for (int ahead = 1; ahead <= 2 && i + ahead < c.count; ++ahead) {
                    const auto& anchor = c.notes[size_t(i + ahead)];
                    if (anchor.cents == 0) {
                        harmonic += chordTone(anchor.pitch, anchor.start) ? 0.75 : 0.0;
                        break;
                    }
                }
            const auto* chord = chordAt(s.harmony, n.start);
            const int root = chord ? chord->root : s.root;
            double relative = std::fmod(actualPitch(n) - root * 100.0 + 13200.0, 1200.0) / 100.0;
            constexpr double tonalCosts[]{0, 0.9, 0.6, 0.2, 0.15, 0.1, 1.0, 0.0, 0.3, 0.2, 0.7, 0.8, 0};
            const int semitone = int(relative);
            consonanceCost += tonalCosts[semitone] +
                              (relative - semitone) * (tonalCosts[semitone + 1] - tonalCosts[semitone]);
            if (metricWeight(n.start, s) >= 2) {
                ++strong;
                stable += chordTone(n.pitch, n.start) && n.cents == 0;
            } else
                ++offbeats;
        }
        const double count = c.count;
        const double targetNotes = c.length * (1.0 - s.space) / targetDuration();
        const double harmonicTarget = s.tension == 0 ? 1.0
                                                     : (s.phraseType == 0   ? 0.8
                                                        : s.phraseType == 1 ? 0.75
                                                                            : 0.6) -
                                                           s.tension * 0.25;
        add("Scale fit", -6.0 * std::abs(scaleFit / count - (1.0 - s.tension * 0.25)));
        if (s.progression || s.harmony.count)
            add("Chord tones", -3.0 * std::abs(harmonic / count - harmonicTarget));
        add("Density", -3.5 * std::abs(count - targetNotes) / std::max(1.0, targetNotes));
        add("Rests", -2.0 * std::abs(1.0 - std::min(1.0, occupied / c.length) - s.space));
        add("Offbeats", -std::abs(offbeats / count - offbeatTarget()) * 1.5);
        const auto musical = analysePhrase(c, s);
        add("Rhythmic variety", -std::abs(musical.rhythmVariation - s.dynamics * 1.1) * 0.8);
        if (s.mode != 1) {
            add("Interval size", -musical.intervalPenalty * (1.8 - s.diversity * 0.4 - s.weirdness * 0.6));
            add("Small steps", musical.smallStepRatio * 0.65);
            if (s.motion >= 0)
                add("Melodic motion", -std::abs(musical.meanIntervalCents - (60 + 440 * s.motion)) / 300.0);
            const double variety =
                std::min(1.0, std::count(unique.begin(), unique.end(), true) / double(std::min(c.count, 8)));
            add("Pitch variety", -1.5 * std::abs(variety - (0.35 + s.diversity * 0.6)));
            int unisons = 0;
            for (int i = 1; i < c.count; ++i)
                if (actualPitch(c.notes[i]) == actualPitch(c.notes[i - 1]))
                    ++unisons;
            add("Repeated pitches", -1.8 * std::max(0.0, double(unisons) / std::max(1, c.count - 1) -
                                                             (0.15 + (1.0 - s.diversity) * 0.3)));
            if ((s.harmony.count || s.progression) && strong)
                add("Stable beats", 0.75 * stable / strong);
            const double registerSpan = std::max(1, s.high - s.low);
            const double spanTarget = std::min(registerSpan, 4.0 + melodicMotion() * 6.0 + s.arousal * 8.0);
            add("Range", -std::abs(musical.pitchSpan - spanTarget) / 12.0 * 0.8);
            const double rolePosition = !s.creative                                ? 0.5
                                        : s.creative->role == InstrumentRole::Bass ? 0.22
                                        : s.creative->role == InstrumentRole::Riff ? 0.40
                                                                                   : 0.55;
            const double pitchTarget =
                s.low + (s.high - s.low) * rolePosition + (s.valence - 0.5) * 10.0 + (s.arousal - 0.5) * 4.0;
            add("Register", -std::abs(musical.meanPitch - pitchTarget) / registerSpan * 1.5);
            add("Contour direction", -std::abs(musical.upwardRatio - (0.3 + s.valence * 0.4)) * 0.6);
            add("Consonance", -consonanceCost / count * (0.2 + s.valence * 0.8));
            if (s.phraseType == 0) {
                // Duration and the gap before an attack can outweigh a louder MIDI downbeat.
                // Compare against the strongest rival entrance in the first bar, across the loop seam.
                double entrance = 0, rival = 0;
                const double beat = 4.0 / s.denominator;
                for (int i = 0; i < c.count && c.notes[i].start < bar; ++i) {
                    const auto& n = c.notes[i];
                    const auto& prev = c.notes[i ? i - 1 : c.count - 1];
                    const double rest = n.start + (i ? 0.0 : c.length) - prev.start - prev.duration;
                    const double prominence =
                        .65 * std::min(n.duration / beat, 1.0) + .35 * std::clamp(rest / beat, 0.0, 1.0);
                    if (n.start < .001)
                        entrance = std::max(entrance, prominence);
                    else
                        rival = std::max(rival, prominence);
                }
                add("Riff downbeat", (c.notes[0].start < .001 ? 0.5 : -1.0) + entrance - .6 * rival);
                add("Riff repetition", musical.repetition * 1.8 + musical.rhythmicRepetition * 0.7);
                if (!s.riffObjective)
                    add("Riff gesture", findRiffGesture(c, s, cellLength()).strength * .9);
                add("Loop leap", -std::max(0.0, musical.loopIntervalCents - 500.0) / 1200.0);
            } else if (s.phraseType == 1) {
                add("Motif return", musical.motifReturn * 1.5 + musical.rhythmicRepetition * 0.5);
                add("Middle contrast", -std::abs(musical.middleContrast - 0.30) * 1.4);
                add("Motif repetition", -std::abs(musical.repetition - 0.50) * 0.7);
            } else {
                add("Contour arc", -std::abs(musical.contourArc - 0.32) * 2.2);
                add("Melody repetition", -std::max(0.0, musical.repetition - 0.45) * 1.5);
                const auto& final = c.notes[size_t(c.count - 1)];
                const int destination = harmonicPitch(final.pitch, final.start, s, true);
                add("Cadence", -intervalCost(actualPitch(final) - destination * 100.0) * 0.7);
            }
            if (s.microEnabled) {
                // Optional but audible embellishment, not a fixed percentage
                // painted onto the winner. Both absence and excess affect fitness.
                // Short repeated approaches may be a third of the events but
                // only a small part of the sounding time. The target measures
                // duration, avoiding an accidental penalty for short motifs.
                add("Microtone share", -std::abs(microDuration / std::max(0.03125, occupied) - 0.14) * 3.0);
                add("Resolved passing notes", musical.resolvedPassingNotes / count * 1.6);
                add("Unresolved microtones", -musical.invalidPassingNotes / count * 5.0);
            }
        }
        addRelations(c, add);
        return result;
    }
    // Terms about the phrase's relation to the riff role, the parent and the project.
    template <typename Add> void addRelations(const Clip& c, Add& add) const {
        if (s.riffObjective)
            add("Riff role", riffRoleScore(c, *s.riffObjective, s));
        if (parent)
            add("Distance from parent", -std::abs(similarity(c, *parent) - (1.0 - s.mutation)) * 3.0);
        if (s.creative) {
            const auto creative = evaluateCreative(c, s);
            add("Motif identity", creative.identity);
            add("Musical gestures", creative.gestures);
            add("Track context", creative.context);
            add("Instrument role", creative.role);
            add("Your preferences", creative.preference);
        }
    }
    template <typename Add> void scoreArpeggio(const Clip& c, Add& add) const {
        arp::score(arp::analyse(arp::infer(c, arpSpace), arpSpace), arpTargets, s.mode == 1,
                   [&](const char* name, double value) { add(name, value); });
        if (s.mode != 1) {
            const auto& intervals = scaleIntervals(s.scale);
            double fit = 0, micro = 0, mean = 0;
            for (int i = 0; i < c.count; ++i) {
                const auto& n = c.notes[size_t(i)];
                const bool inScale =
                    std::find(intervals.begin(), intervals.end(), ((n.pitch - s.root) % 12 + 12) % 12) != intervals.end();
                fit += inScale || (s.harmony.count && chordTone(n.pitch, n.start)) ? 1.0 : 0.0;
                micro += n.cents != 0 ? 1.0 : 0.0;
                mean += actualPitch(n) / 100.0;
            }
            add("Scale fit", -6.0 * std::abs(fit / c.count - (1.0 - s.tension * 0.25)));
            const double rolePosition = s.creative && s.creative->role == InstrumentRole::Bass ? 0.22 : 0.5;
            const double target =
                s.low + (s.high - s.low) * rolePosition + (s.valence - 0.5) * 10.0 + (s.arousal - 0.5) * 4.0;
            add("Register", -std::abs(mean / c.count - target) / std::max(1, s.high - s.low) * 1.5);
            // A third of the notes in their microtonal form keeps the tuning audible.
            if (s.microEnabled && !arpInflectable.empty())
                add("Microtone share", -2.0 * std::abs(micro / c.count - 0.3));
        }
        addRelations(c, add);
    }
};
double standaloneScore(const Clip& source, const Settings& settings, std::vector<FitnessTerm>* terms) {
    auto clip = source;
    sanitise(clip);
    auto s = normaliseSearchSettings(settings);
    s.numerator = clip.numerator;
    s.denominator = clip.denominator;
    if (clip.groupCount > 0) {
        s.groups = clip.groups;
        s.groupCount = clip.groupCount;
        s.groupUnit = clip.groupUnit;
    }
    return Evolution(s, nullptr).score(clip, terms);
}
} // namespace
double fitnessScore(const Clip& source, const Settings& settings) {
    return standaloneScore(source, settings, nullptr);
}
std::vector<FitnessTerm> fitnessBreakdown(const Clip& source, const Settings& settings) {
    std::vector<FitnessTerm> terms;
    standaloneScore(source, settings, &terms);
    return terms;
}
void articulateCustomHarmony(Clip& clip, const Settings& s) {
    // Strict custom harmony already cuts fresh phrases at each change. Mutation and
    // crossover may erase that onset; put it back before scoring so the evaluated
    // phrase still speaks the chord boundary. Locked rhythms stay untouched.
    if (s.tension != 0.0f || !s.harmony.count || s.lockRhythm || s.mode == 2 || clip.count <= 0 ||
        !(s.harmony.length > 0.0))
        return;
    if (std::any_of(clip.notes.begin(), clip.notes.begin() + clip.count,
                    [](const Note& note) { return note.locked; }))
        return;
    bool changed = false;
    for (double origin = 0.0; origin < clip.length - 1e-8; origin += s.harmony.length) {
        for (int chord = 0; chord < s.harmony.count; ++chord) {
            const double start = origin + s.harmony.chords[size_t(chord)].start;
            if (start < 1e-6 || start >= clip.length - 1e-8 || clip.count >= maxNotes)
                continue;
            bool present = false;
            int covering = -1;
            for (int i = 0; i < clip.count; ++i) {
                const auto& note = clip.notes[size_t(i)];
                if (std::abs(note.start - start) < 1e-6) {
                    present = true;
                    break;
                }
                if (covering < 0 && note.start < start && note.start + note.duration > start + 1e-8)
                    covering = i;
            }
            if (present)
                continue;
            Note inserted{};
            if (covering >= 0) {
                auto& previous = clip.notes[size_t(covering)];
                inserted = previous;
                inserted.start = start;
                inserted.duration = previous.start + previous.duration - start;
                previous.duration = start - previous.start;
            } else {
                double limit = clip.length;
                int previousPitch = clip.notes[0].pitch;
                for (int i = 0; i < clip.count; ++i) {
                    if (clip.notes[size_t(i)].start > start)
                        limit = std::min(limit, clip.notes[size_t(i)].start);
                    else
                        previousPitch = clip.notes[size_t(i)].pitch;
                }
                inserted.duration = std::min(clip.grid, limit - start);
                if (inserted.duration < 0.03125)
                    continue;
                inserted.start = start;
                inserted.pitch = previousPitch;
                inserted.velocity = accentVelocity(metricWeight(start, s));
            }
            inserted.pitch = harmonicPitch(inserted.pitch, start, s);
            inserted.cents = 0;
            inserted.locked = false;
            clip.notes[size_t(clip.count++)] = inserted;
            changed = true;
        }
    }
    if (changed)
        sanitise(clip);
}
namespace {
// Helper threads live for one search, rather than being started for every island in every
// generation. The calling thread scores too. Two cores stay free for the host's audio work.
class ScoringPool {
  public:
    ScoringPool() {
        const unsigned cores = std::thread::hardware_concurrency();
        const unsigned helpers = cores > 3 ? std::min(cores - 3, 7u) : 0u;
        for (unsigned i = 0; i < helpers; ++i)
            threads.emplace_back([this] { serve(); });
    }
    ~ScoringPool() {
        {
            std::lock_guard<std::mutex> lock(mutex);
            stopping = true;
        }
        wake.notify_all();
        for (auto& thread : threads)
            thread.join();
    }
    // Calls task(i) once for every i in [0, count) and returns when all calls have finished.
    void run(int count, const std::function<void(int)>& task) {
        if (threads.empty() || count < 2) {
            for (int i = 0; i < count; ++i)
                task(i);
            return;
        }
        {
            std::lock_guard<std::mutex> lock(mutex);
            job = &task;
            total = count;
            next.store(0);
            working = int(threads.size());
            ++round;
        }
        wake.notify_all();
        work(task, count);
        std::unique_lock<std::mutex> lock(mutex);
        finished.wait(lock, [&] { return working == 0; });
        job = nullptr;
    }

  private:
    void work(const std::function<void(int)>& task, int count) {
        for (int i = next.fetch_add(1); i < count; i = next.fetch_add(1))
            task(i);
    }
    void serve() {
        uint64_t seen = 0;
        std::unique_lock<std::mutex> lock(mutex);
        for (;;) {
            wake.wait(lock, [&] { return stopping || round != seen; });
            if (stopping)
                return;
            seen = round;
            const auto* task = job;
            const int count = total;
            lock.unlock();
            work(*task, count);
            lock.lock();
            if (--working == 0)
                finished.notify_one();
        }
    }
    std::vector<std::thread> threads;
    std::mutex mutex;
    std::condition_variable wake, finished;
    const std::function<void(int)>* job = nullptr;
    std::atomic<int> next{0};
    int total = 0, working = 0;
    uint64_t round = 0;
    bool stopping = false;
};
} // namespace
std::vector<Clip> generate(Settings s, const Clip* source, const std::atomic<bool>& cancelled,
                           const std::function<void(float)>& progress,
                           const std::function<void(const SearchStats&)>& statistics,
                           const std::vector<Clip>* mates) {
    s = normaliseSearchSettings(s);
    Clip parent;
    if (source) {
        parent = *source;
        sanitise(parent);
        if (parent.count == 0)
            source = nullptr;
        else {
            source = &parent;
            s.numerator = parent.numerator;
            s.denominator = parent.denominator;
            s.groups = parent.groups;
            s.groupCount = parent.groupCount;
            s.groupUnit = parent.groupUnit > 0 ? parent.groupUnit : parent.denominator;
        }
    }
    if (s.regionOnly && (!source || !std::isfinite(s.regionStart) || !std::isfinite(s.regionEnd) ||
                         s.regionStart < 0 || s.regionEnd > source->length || s.regionEnd <= s.regionStart))
        return {};
    if (!source &&
        (!std::isfinite(s.lengthOverride) || s.lengthOverride < 0 ||
         (s.lengthOverride > 0 ? s.lengthOverride : s.bars * s.numerator * 4.0 / s.denominator) > 128.0))
        return {};
    const auto budget = searchBudget(s);
    const int size = budget.population, rounds = budget.generations;
    const bool layerSearch = s.creative && s.creative->ensemble;
    const bool searchFamilies = s.creative && !layerSearch;
    const int islands = searchFamilies ? 3 : size >= 64 ? 4 : 1;
    std::vector<int> counts(size_t(islands), size / islands);
    for (int extra = 0; extra < size % islands; ++extra)
        ++counts[size_t(extra)];
    auto mixSeed = [](uint32_t seed, int island) {
        uint32_t mixed = seed ^ (0x9E3779B9u * uint32_t(island + 1));
        mixed ^= mixed >> 16;
        mixed *= 0x7feb352du;
        mixed ^= mixed >> 15;
        mixed *= 0x846ca68bu;
        mixed ^= mixed >> 16;
        return mixed ? mixed : 1u;
    };
    struct Island {
        Evolution evolution;
        std::vector<Clip> population;
        std::vector<double> scores;
        std::vector<int> order;
        double best = -1e100;
        int stagnant = 0;
        float mutationScale = 1;
        Island(Settings settings, const Clip* parentIn, int count)
            : evolution(std::move(settings), parentIn), population(size_t(count)), scores(size_t(count)),
              order(size_t(count)) {}
    };
    std::vector<Island> island;
    island.reserve(size_t(islands));
    for (int index = 0; index < islands; ++index) {
        auto settings = s;
        settings.seed = mixSeed(s.seed, index);
        island.emplace_back(settings, source, counts[size_t(index)]);
        auto& current = island.back();
        current.evolution.family = searchFamilies ? index : -1;
        int memberIndex = 0;
        for (auto& clip : current.population) {
            if (cancelled.load())
                return {};
            clip = source ? *source : current.evolution.fresh();
            if (searchFamilies) {
                // Each specialist searches a different relationship to the same source idea.
                if (!source && s.phraseType != 3 && s.creative->preserveHook && s.creative->hook.count > 0) {
                    auto hook = s.creative->hook;
                    sanitise(hook);
                    if (hook.count > 0) {
                        const auto fallback = clip;
                        clip.count = 0;
                        for (double origin = 0; origin < clip.length - 1e-8 && clip.count < maxNotes;
                             origin += hook.length) {
                            for (int i = 0; i < hook.count && clip.count < maxNotes; ++i) {
                                auto note = hook.notes[size_t(i)];
                                note.start += origin;
                                if (note.start >= clip.length)
                                    break;
                                note.duration = std::min(note.duration, clip.length - note.start);
                                note.locked = false;
                                note.pitch = std::clamp(note.pitch, s.low, s.high);
                                if (s.mode == 1) {
                                    note.pitch = snapPitch(60 + s.root, s.root, s.scale, s.low, s.high);
                                    note.cents = 0;
                                } else if (!note.cents)
                                    note.pitch = harmonicPitch(note.pitch, note.start, s);
                                clip.notes[size_t(clip.count++)] = note;
                            }
                        }
                        if (!clip.count)
                            clip = fallback;
                    }
                }
                if ((!source || s.mutation > 0) && memberIndex > 0 && s.phraseType != 3) {
                    const auto action = index == 1   ? DevelopmentAction::Answer
                                        : index == 2 ? DevelopmentAction::Contrast
                                                     : DevelopmentAction::Develop;
                    clip = developMotif(clip, action, settings, current.evolution.rng());
                }
                clip.family = index;
                current.evolution.constrainMicro(clip);
            }
            clip.favourite = false;
            clip.seed = s.seed;
            if (source)
                current.evolution.mutate(clip, s.mutation);
            ++memberIndex;
        }
    }
    // Every individual of every island is scored in one pass. Each task writes only its own
    // score, and the score does not depend on the thread that computes it.
    std::vector<std::pair<int, int>> members;
    members.reserve(size_t(size));
    for (int index = 0; index < islands; ++index)
        for (int i = 0; i < int(island[size_t(index)].population.size()); ++i)
            members.emplace_back(index, i);
    ScoringPool pool;
    const std::function<void(int)> scoreMember = [&](int member) {
        if (cancelled.load())
            return;
        auto& current = island[size_t(members[size_t(member)].first)];
        auto& clip = current.population[size_t(members[size_t(member)].second)];
        // An arpeggio already sounds on every step; an inserted onset would break its pattern.
        if (s.tension == 0.0f && s.harmony.count && s.phraseType != 3)
            articulateCustomHarmony(clip, s);
        current.evolution.constrainRegion(clip);
        if (searchFamilies)
            clip.family = current.evolution.family;
        if (s.regionOnly)
            current.evolution.constrainMicro(clip);
        if (!source && !searchFamilies && s.phraseType == 0 && clip.count) {
            auto& first = clip.notes[0];
            first.duration += first.start;
            first.start = 0;
            first.velocity = std::max(104, first.velocity);
        }
        current.scores[size_t(members[size_t(member)].second)] = current.evolution.score(clip);
    };
    SearchStats stats;
    stats.population = size;
    stats.generations = rounds;
    const float baseMutation = source ? s.mutation * 0.4f : 0.25f;
    struct ArchiveEntry {
        Clip clip;
        double score;
    };
    std::vector<ArchiveEntry> creativeArchive;
    std::array<int, 81> archiveBins;
    archiveBins.fill(-1);
    if (searchFamilies)
        creativeArchive.reserve(81);
    for (int generation = 0; generation <= rounds; ++generation) {
        if (cancelled.load())
            return {};
        pool.run(size, scoreMember);
        if (cancelled.load())
            return {};
        if (searchFamilies) {
            // Quality-diversity archive: keep a scored elite for each family, density,
            // contour direction and syncopation band, including earlier generations.
            for (const auto& current : island)
                for (size_t index = 0; index < current.population.size(); ++index) {
                    const auto& clip = current.population[index];
                    if (!clip.count)
                        continue;
                    int weak = 0;
                    for (int i = 0; i < clip.count; ++i)
                        weak += metricWeight(clip.notes[size_t(i)].start, current.evolution.s) < 2;
                    const double density = clip.count / std::max(0.125, clip.length);
                    const int densityBand = density < 1.0 ? 0 : density < 2.5 ? 1 : 2;
                    const double direction =
                        actualPitch(clip.notes[size_t(clip.count - 1)]) - actualPitch(clip.notes[0]);
                    const int directionBand = direction < -200 ? 0 : direction > 200 ? 2 : 1;
                    const double offbeat = double(weak) / clip.count;
                    const int offbeatBand = offbeat < 0.2 ? 0 : offbeat < 0.55 ? 1 : 2;
                    const int bin = clip.family * 27 + densityBand * 9 + directionBand * 3 + offbeatBand;
                    auto& entry = archiveBins[size_t(bin)];
                    if (entry < 0) {
                        entry = int(creativeArchive.size());
                        creativeArchive.push_back({clip, current.scores[index]});
                    } else if (current.scores[index] > creativeArchive[size_t(entry)].score)
                        creativeArchive[size_t(entry)] = {clip, current.scores[index]};
                }
        }
        for (const auto& current : island)
            for (const auto& clip : current.population)
                if (std::any_of(clip.notes.begin(), clip.notes.begin() + clip.count,
                                [](const Note& note) { return note.cents != 0; }))
                    ++stats.microtonalEvaluations;
        double total = 0, globalBest = -1e100;
        for (auto& current : island) {
            std::iota(current.order.begin(), current.order.end(), 0);
            std::stable_sort(current.order.begin(), current.order.end(), [&](int a, int b) {
                return current.scores[size_t(a)] > current.scores[size_t(b)];
            });
            globalBest = std::max(globalBest, current.scores[size_t(current.order.front())]);
            total = std::accumulate(current.scores.begin(), current.scores.end(), total);
        }
        if (!searchFamilies && islands > 1 && generation > 0 && generation % 10 == 0) {
            for (int index = 0; index < islands; ++index) {
                auto& current = island[size_t(index)];
                const auto& neighbor = island[size_t((index + 1) % islands)];
                const int worst = current.order.back();
                const int immigrant = neighbor.order.front();
                current.population[size_t(worst)] = neighbor.population[size_t(immigrant)];
                current.scores[size_t(worst)] = neighbor.scores[size_t(immigrant)];
                std::stable_sort(current.order.begin(), current.order.end(), [&](int a, int b) {
                    return current.scores[size_t(a)] > current.scores[size_t(b)];
                });
            }
            globalBest = -1e100;
            total = 0;
            for (const auto& current : island) {
                globalBest = std::max(globalBest, current.scores[size_t(current.order.front())]);
                total = std::accumulate(current.scores.begin(), current.scores.end(), total);
            }
        }
        stats.generation = generation;
        stats.evaluations += uint64_t(size);
        stats.bestFitness = globalBest;
        stats.meanFitness = total / size;
        if (generation == 0)
            stats.initialBest = stats.bestFitness;
        if (statistics)
            statistics(stats);
        if (progress)
            progress(float(generation) / rounds);
        if (generation == rounds)
            break;
        for (auto& current : island) {
            const double leader = current.scores[size_t(current.order.front())];
            if (leader > current.best + 1e-12) {
                current.best = leader;
                current.stagnant = 0;
                current.mutationScale = 1;
            } else if (++current.stagnant >= 8)
                current.mutationScale = 1.5f;
            const int count = int(current.population.size());
            std::vector<Clip> next;
            next.reserve(size_t(count));
            next.push_back(current.population[size_t(current.order.front())]);
            while (int(next.size()) < count) {
                if (cancelled.load())
                    return {};
                auto select = [&] {
                    int chosen = current.evolution.integer(0, count - 1);
                    for (int tournament = 0; tournament < 3; ++tournament) {
                        const int candidate = current.evolution.integer(0, count - 1);
                        if (current.scores[size_t(candidate)] > current.scores[size_t(chosen)])
                            chosen = candidate;
                    }
                    return chosen;
                };
                Clip child = current.population[size_t(select())];
                const Clip* other = &current.population[size_t(select())];
                const bool useMate = source && mates && !mates->empty() && current.evolution.random() < 0.5f;
                if (useMate)
                    other = &(*mates)[size_t(current.evolution.integer(0, int(mates->size()) - 1))];
                if (current.evolution.random() < s.crossover) {
                    ++stats.crossovers;
                    current.evolution.cross(child, *other);
                    if (useMate)
                        sanitise(child);
                }
                current.evolution.mutate(child, std::min(1.0f, baseMutation * current.mutationScale));
                if (searchFamilies)
                    child.family = current.evolution.family;
                next.push_back(std::move(child));
            }
            current.population = std::move(next);
        }
    }
    std::vector<Clip> ranked;
    std::vector<double> rankedScores;
    ranked.reserve(size_t(size));
    for (const auto& current : island)
        for (int index : current.order) {
            ranked.push_back(current.population[size_t(index)]);
            rankedScores.push_back(current.scores[size_t(index)]);
        }
    for (const auto& entry : creativeArchive) {
        ranked.push_back(entry.clip);
        rankedScores.push_back(entry.score);
    }
    std::vector<int> rank(ranked.size());
    std::iota(rank.begin(), rank.end(), 0);
    std::stable_sort(rank.begin(), rank.end(),
                     [&](int a, int b) { return rankedScores[size_t(a)] > rankedScores[size_t(b)]; });
    if (layerSearch)
        return {ranked[size_t(rank.front())]};
    if (searchFamilies && !s.regionOnly) {
        std::vector<Clip> families;
        families.reserve(slotCount);
        std::vector<bool> used(ranked.size(), false);
        for (int family = 0; family < 3; ++family) {
            std::vector<Clip> chosen;
            for (int slot = 0; slot < 4; ++slot) {
                int choice = -1;
                double best = -1e100;
                for (int candidate : rank) {
                    if (used[size_t(candidate)] || ranked[size_t(candidate)].family != family)
                        continue;
                    double closest = 0;
                    for (const auto& prior : chosen)
                        closest = std::max(closest, musicalSimilarity(prior, ranked[size_t(candidate)]));
                    const double value =
                        rankedScores[size_t(candidate)] + (chosen.empty() ? 0.0 : 1.5 * (1.0 - closest));
                    if (value > best) {
                        best = value;
                        choice = candidate;
                    }
                }
                if (choice < 0)
                    choice = rank.front();
                used[size_t(choice)] = true;
                chosen.push_back(ranked[size_t(choice)]);
                families.push_back(ranked[size_t(choice)]);
            }
        }
        return families;
    }
    auto tooClose = [](const std::vector<Clip>& chosen, const Clip& clip) {
        for (const auto& existing : chosen)
            if (similarity(existing, clip) > 0.85)
                return true;
        return false;
    };
    std::vector<Clip> results;
    if (s.regionOnly)
        results.push_back(ranked[size_t(rank.front())]);
    // Island leaders come first, best first, so slot 1 holds the global best.
    std::vector<int> leaders(static_cast<size_t>(islands));
    std::iota(leaders.begin(), leaders.end(), 0);
    const auto leaderScore = [&](int index) {
        return island[size_t(index)].scores[size_t(island[size_t(index)].order.front())];
    };
    std::stable_sort(leaders.begin(), leaders.end(),
                     [&](int a, int b) { return leaderScore(a) > leaderScore(b); });
    for (int index : leaders) {
        const auto& current = island[size_t(index)];
        const auto& leader = current.population[size_t(current.order.front())];
        if (!tooClose(results, leader))
            results.push_back(leader);
    }
    for (int index : rank) {
        if (results.size() == slotCount)
            break;
        if (!tooClose(results, ranked[size_t(index)]))
            results.push_back(ranked[size_t(index)]);
    }
    // Too few distinct phrases: take the evaluated candidates least like those already chosen.
    // Every output is still an evaluated chromosome; a tiny search may repeat one.
    while (results.size() < slotCount) {
        if (cancelled.load())
            return {};
        int choice = rank.front();
        double closest = 2.0;
        for (int index : rank) {
            double closeness = 0.0;
            for (const auto& existing : results)
                closeness = std::max(closeness, similarity(existing, ranked[size_t(index)]));
            if (closeness < closest - 1e-12) {
                closest = closeness;
                choice = index;
            }
        }
        results.push_back(ranked[size_t(choice)]);
    }
    return results;
}
Bank makeInitialBank() {
    Bank bank;
    const int motif[]{60, 63, 67, 70, 67, 65, 63, 62, 60, 63, 67, 72, 70, 67, 65, 63};
    for (int slot = 0; slot < slotCount; ++slot) {
        auto& c = bank[slot];
        c.seed = uint32_t(slot + 1);
        for (int i = 0; i < 16; ++i) {
            const double start = i + ((i % 4 == 3) ? 0.25 : 0.0);
            int p = motif[i] + (slot / 4) * 12;
            if (slot % 4 && i % 4 == 2)
                p = snapPitch(p + slot % 4, 0, 1);
            c.notes[c.count++] = {start, i % 4 == 3 ? 0.5 : 0.75, p, 88 + (i % 4 == 0 ? 16 : 0), false};
        }
    }
    return bank;
}
} // namespace composer
