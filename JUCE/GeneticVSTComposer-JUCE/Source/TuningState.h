#pragma once
#include "TuningSystem.h"
#include <JuceHeader.h>
#include <cmath>
#include <string>

// ValueTree form of a tuning, shared by bank clips and the microtonal workspace.
inline juce::ValueTree tuningState(const pitch::Tuning& t) {
    return juce::ValueTree("PitchSpace",
                           {{"rational", t.rational},
                            {"divisions", t.divisions},
                            {"ratios", t.rational ? juce::String(pitch::ratioText(t)) : juce::String()}});
}
inline bool readTuning(const juce::ValueTree& state, pitch::Tuning& t) {
    if (!state.isValid())
        return false;
    t.rational = state.getProperty("rational", false);
    const double divisions = state.getProperty("divisions", 0);
    if (!std::isfinite(divisions) || divisions < 2 || divisions > pitch::maxDegrees ||
        std::floor(divisions) != divisions)
        return false;
    t.divisions = int(divisions);
    if (t.rational) {
        const int expected = t.divisions;
        std::string error;
        if (!pitch::parseRatios(state.getProperty("ratios").toString().toStdString(), t, error) ||
            t.divisions != expected)
            return false;
    }
    return pitch::valid(t);
}
