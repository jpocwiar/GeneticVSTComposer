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
struct RiffObjective {
    RiffKey key;
    const Clip& theme;
    const Clip& pattern;
};
double riffRoleScore(const Clip&, const RiffObjective&, const Settings&);
int riffChordRoot(double beat, const Settings&);
Clip searchRiffPart(const Clip& theme, const Clip& call, RiffKey key, Settings, const std::atomic<bool>&,
                    const Clip* previous = nullptr);
Clip riffBass(const Clip&, Settings, bool roots);
} // namespace composer
