#pragma once
// Field-by-field fingerprints shared by the engine and plugin golden tests.
// Doubles are hashed by bit pattern; structs are never hashed as raw bytes (padding).
#include "ComposerEngine.h"
#include "MicrotonalEngine.h"
#include <cstdint>
#include <cstring>
#include <iomanip>
#include <sstream>
#include <string>
#include <vector>

namespace golden {
// FNV-1a over an explicit field sequence.
class Hash {
  public:
    Hash& u(uint64_t value) {
        for (int i = 0; i < 8; ++i) {
            state ^= (value >> (8 * i)) & 0xffu;
            state *= 1099511628211ull;
        }
        return *this;
    }
    Hash& i(int64_t value) { return u(uint64_t(value)); }
    Hash& b(bool value) { return u(value ? 1 : 0); }
    Hash& d(double value) {
        uint64_t bits = 0;
        std::memcpy(&bits, &value, sizeof bits);
        return u(bits);
    }
    Hash& s(const std::string& text) {
        u(text.size());
        for (unsigned char c : text)
            u(c);
        return *this;
    }
    Hash& bytes(const void* data, size_t size) {
        u(size);
        const auto* p = static_cast<const unsigned char*>(data);
        for (size_t k = 0; k < size; ++k)
            u(p[k]);
        return *this;
    }
    std::string hex() const {
        std::ostringstream out;
        out << std::hex << std::setw(16) << std::setfill('0') << state;
        return out.str();
    }

  private:
    uint64_t state = 1469598103934665603ull;
};

inline const char* platform() {
#if defined(_MSC_VER) && defined(_M_X64)
    return "windows-msvc-x64";
#elif defined(_MSC_VER)
    return "windows-msvc";
#elif defined(__APPLE__) && defined(__aarch64__)
    return "macos-arm64";
#elif defined(__APPLE__)
    return "macos-x64";
#elif defined(__linux__) && defined(__clang__)
    return "linux-clang";
#elif defined(__linux__)
    return "linux-gcc";
#else
    return "unknown";
#endif
}

inline void add(Hash& h, const composer::Clip& c) {
    h.i(c.count).i(c.numerator).i(c.denominator).d(c.length).d(c.grid).b(c.favourite).u(c.seed);
    h.i(c.groupCount).i(c.groupUnit);
    for (int g = 0; g < c.groupCount && g < 16; ++g)
        h.i(c.groups[size_t(g)]);
    h.i(c.family).i(c.riffKey).i(c.phraseBass);
    // Standard 12-TET adds nothing, so references recorded before clips carried a tuning stay valid.
    if (!c.standardTuning()) {
        h.s("tuning").b(c.tuning.rational).i(c.tuning.divisions).d(c.baseHz).b(c.polyphonic);
        if (c.tuning.rational)
            for (int r = 0; r < c.tuning.divisions; ++r)
                h.i(c.tuning.ratios[size_t(r)].numerator).i(c.tuning.ratios[size_t(r)].denominator);
    }
    for (int n = 0; n < c.count; ++n) {
        const auto& note = c.notes[size_t(n)];
        h.d(note.start).d(note.duration).i(note.pitch).i(note.velocity).b(note.locked).i(note.cents);
    }
}
inline void add(Hash& h, const composer::Harmony& harmony) {
    h.i(harmony.count).d(harmony.length);
    for (int c = 0; c < harmony.count; ++c) {
        const auto& chord = harmony.chords[size_t(c)];
        h.d(chord.start).d(chord.duration).i(chord.root).i(chord.quality).i(chord.bass);
    }
}
inline void add(Hash& h, const std::vector<composer::Clip>& clips) {
    h.u(clips.size());
    for (const auto& c : clips)
        add(h, c);
}
inline void add(Hash& h, const microtonal::Tuning& t) {
    h.b(t.rational).i(t.divisions);
    if (t.rational)
        for (int r = 0; r < t.divisions; ++r)
            h.i(t.ratios[size_t(r)].numerator).i(t.ratios[size_t(r)].denominator);
}
inline void add(Hash& h, const microtonal::Clip& c) {
    add(h, c.tuning);
    h.d(c.baseHz).d(c.length).i(c.count).u(c.seed).i(c.numerator).i(c.denominator).d(c.grid);
    h.i(c.groupCount).i(c.groupUnit);
    for (int g = 0; g < c.groupCount && g < 16; ++g)
        h.i(c.groups[size_t(g)]);
    h.b(c.polyphonic).b(c.favourite);
    for (int n = 0; n < c.count; ++n) {
        const auto& e = c.notes[size_t(n)];
        h.d(e.start).d(e.duration).i(e.pitch).i(e.velocity).b(e.locked);
    }
}
inline void add(Hash& h, const microtonal::Score& score) {
    h.d(score.total).d(score.harmonicity).d(score.variety).d(score.movement).d(score.closure);
}
inline void add(Hash& h, const microtonal::Settings& s) {
    add(h, s.tuning);
    h.d(s.baseHz).d(s.beats).d(s.tempo).d(s.consonance).d(s.diversity).d(s.motion).d(s.density).d(s.mutation);
    h.i(s.octaves).i(s.population).i(s.generations).u(s.seed).b(s.monitor).b(s.followHost).b(s.mpe);
    h.i(s.bars).i(s.numerator).i(s.denominator).i(s.division).i(s.groupCount).i(s.groupUnit);
    for (int g = 0; g < s.groupCount && g < 16; ++g)
        h.i(s.groups[size_t(g)]);
    h.i(s.phraseType).i(s.mode).d(s.dynamics).d(s.syncopation).d(s.space).d(s.arousal).d(s.weirdness);
    h.d(s.swing).d(s.gate).d(s.humanize).d(s.crossover).b(s.lockRhythm).b(s.hostMeter).b(s.evolveEachLoop);
    h.b(s.midiPads).i(s.paletteCount);
    for (int p = 0; p < s.paletteCount; ++p)
        h.i(s.palette[size_t(p)]);
    h.i(int(s.grammar));
}
inline void add(Hash& h, const microtonal::ChordSettings& s) {
    h.i(s.bars).i(s.rhythm).i(s.rhythmShape).i(s.voices).i(s.voicing).d(s.originality).d(s.colour);
    h.d(s.brightness).b(s.resolve);
}
} // namespace golden
