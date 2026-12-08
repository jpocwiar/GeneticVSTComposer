#pragma once
#include "MicrotonalEngine.h"
#include <JuceHeader.h>
#include <string>
#include <vector>

// The Tonic and Scale controls of the general module (D9, D10, docs/TUNING_SYSTEMS_STAGE1_PL.md),
// shared by the Melody page and the Chords page in another tuning.
namespace scalecontrols {
// Every degree spelled as the tonic of its own scale (D11); numbers or ratios without letters.
void fillTonics(juce::ComboBox&, const pitch::Tuning&, double baseHz);
// Western scales, a submenu per MOS family, the harmonic series and every degree, then a disabled
// "Custom degrees". Item i + 1 is the returned id i.
std::vector<std::string> fillScales(juce::ComboBox&, const pitch::Tuning&, int language);
// The scale of these settings: the stored catalog id, else the catalog scale its degrees form,
// "all" or "custom".
std::string scaleIdOf(const microtonal::Settings&, const std::string& storedId);
// Selects the item of the scale of these settings; Custom degrees when the catalog lacks it.
void showScale(juce::ComboBox&, const std::vector<std::string>& ids, const microtonal::Settings&,
               const std::string& storedId);
// Moves settings to another tuning. The scale stays when the next tuning offers it (Major from 19-
// to 31-EDO) and the tonic goes to the nearest degree; otherwise every degree is available.
void retune(microtonal::Settings&, const pitch::Tuning& next, const std::string& scaleId);
} // namespace scalecontrols
