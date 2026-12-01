#pragma once
#include "ComposerEngine.h"

namespace composer {
// Values follow consecutive semitones from C so the keyboard layout is independent of language.
enum class RiffKey {
    Theme,
    Ending,
    Sparse,
    Regroup,
    Drive,
    Call,
    Motif,
    Answer,
    Falling,
    Intro,
    Lift,
    Close
};
const char* riffKeyName(int key);
// A three-attack figure within the riff cell. A negative index means the cell is too sparse.
struct RiffGesture {
    int first = -1;
    double strength = 0;
};
RiffGesture findRiffGesture(const Clip&, const Settings&, double cellLength);
struct RiffObjective {
    RiffKey key;
    const Clip& theme;
    const Clip& pattern;
    std::vector<int> gestureStarts; // Note indices in the theme, including its later repetitions.
};
double riffRoleScore(const Clip&, const RiffObjective&, const Settings&);
int riffChordRoot(double beat, const Settings&);
Clip searchRiffPart(const Clip& theme, const Clip& call, RiffKey key, Settings, const std::atomic<bool>&,
                    const Clip* previous = nullptr);
Clip riffBass(const Clip&, Settings, bool roots);
} // namespace composer
