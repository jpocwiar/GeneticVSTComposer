#include "ScaleControls.h"
#include "InterfaceText.h"
#include "PitchTheory.h"
#include <algorithm>
#include <cmath>
#include <utility>

namespace scalecontrols {
void fillTonics(juce::ComboBox& box, const pitch::Tuning& tuning, double baseHz) {
    box.clear(juce::dontSendNotification);
    for (int degree = 0; degree < tuning.divisions; ++degree)
        box.addItem(juce::String::fromUTF8(pitch::noteName(tuning, baseHz, degree, degree, false).c_str()),
                    degree + 1);
}

std::vector<std::string> fillScales(juce::ComboBox& box, const pitch::Tuning& tuning, int language) {
    auto tr = [language](const juce::String& text) { return interfaceText(text, language); };
    box.clear(juce::dontSendNotification);
    std::vector<std::string> ids;
    auto* root = box.getRootMenu();
    const auto catalog = pitch::scaleCatalog(tuning);
    auto add = [&](juce::PopupMenu& menu, const std::string& id, const juce::String& text) {
        ids.push_back(id);
        menu.addItem(int(ids.size()), text);
    };
    bool heading = false;
    for (const auto& scale : catalog)
        if (scale.group == pitch::ScaleGroup::western) {
            if (!std::exchange(heading, true))
                root->addSectionHeader(tr("Western scales"));
            add(*root, scale.id, tr(scale.name));
        }
    // A family is "mos:period:generator:size"; two families with one name (53-EDO has two
    // pentatonics) also show their generator, e.g. 22\53.
    const auto familyOf = [](const std::string& id) { return id.substr(0, id.find_last_of(':')); };
    const auto titleOf = [&tr](const pitch::Scale& s) {
        return s.name == s.family ? juce::String(s.family) : tr(s.name) + "  " + s.family;
    };
    std::vector<std::string> families;
    std::vector<juce::String> titles;
    for (const auto& scale : catalog)
        if (scale.group == pitch::ScaleGroup::mos &&
            std::find(families.begin(), families.end(), familyOf(scale.id)) == families.end()) {
            families.push_back(familyOf(scale.id));
            titles.push_back(titleOf(scale));
        }
    if (!families.empty())
        root->addSectionHeader(tr("Two step sizes (MOS)"));
    for (size_t f = 0; f < families.size(); ++f) {
        auto title = titles[f];
        if (std::count(titles.begin(), titles.end(), titles[f]) > 1) {
            const auto parts = juce::StringArray::fromTokens(juce::String(families[f]), ":", "");
            title << "  (" << parts[2] << "\\" << tuning.divisions << ")";
        }
        juce::PopupMenu family;
        for (const auto& mode : catalog)
            if (mode.group == pitch::ScaleGroup::mos && familyOf(mode.id) == families[f])
                add(family, mode.id, title + "  " + mode.pattern);
        root->addSubMenu(title, family);
    }
    root->addSeparator();
    for (const auto& scale : catalog)
        if (scale.group == pitch::ScaleGroup::fifths || scale.group == pitch::ScaleGroup::harmonic ||
            scale.group == pitch::ScaleGroup::all)
            add(*root, scale.id, tr(scale.name));
    add(*root, "custom", tr("Custom degrees"));
    box.setItemEnabled(int(ids.size()), false);
    return ids;
}

std::string scaleIdOf(const microtonal::Settings& s, const std::string& storedId) {
    if (!storedId.empty())
        return storedId;
    if (s.paletteCount == 0)
        return "all";
    const std::vector<int> degrees(s.palette.begin(), s.palette.begin() + s.paletteCount);
    if (const auto scale = pitch::identifyScale(s.tuning, degrees))
        return scale->id;
    return "custom";
}

void showScale(juce::ComboBox& box, const std::vector<std::string>& ids, const microtonal::Settings& s,
               const std::string& storedId) {
    auto found = std::find(ids.begin(), ids.end(), scaleIdOf(s, storedId));
    if (found == ids.end()) {
        // A scale the catalog lists under another entry, e.g. Major in 7-EDO is All degrees.
        std::vector<int> degrees(s.palette.begin(), s.palette.begin() + s.paletteCount);
        if (degrees.empty())
            for (int degree = 0; degree < s.tuning.divisions; ++degree)
                degrees.push_back(degree);
        if (const auto scale = pitch::identifyScale(s.tuning, degrees))
            found = std::find(ids.begin(), ids.end(), scale->id);
    }
    box.setSelectedId(found != ids.end() ? int(found - ids.begin()) + 1 : int(ids.size()),
                      juce::dontSendNotification);
}

void retune(microtonal::Settings& s, const pitch::Tuning& next, const std::string& scaleId) {
    const double tonicCents = pitch::cents(s.tuning, s.tonic);
    const auto distance = [tonicCents](double cents) {
        const double d = std::fmod(std::abs(cents - tonicCents), 1200.0);
        return std::min(d, 1200.0 - d);
    };
    s.tuning = next;
    s.tonic = 0;
    for (int degree = 1; degree < next.divisions; ++degree)
        if (distance(pitch::cents(next, degree)) < distance(pitch::cents(next, s.tonic)) - 1e-9)
            s.tonic = degree;
    s.palette.fill(0);
    s.paletteCount = 0;
    const auto scale = scaleId == "custom" ? std::nullopt : pitch::findScale(next, scaleId);
    if (scale && scale->group != pitch::ScaleGroup::all && int(scale->degrees.size()) < next.divisions) {
        std::copy(scale->degrees.begin(), scale->degrees.end(), s.palette.begin());
        s.paletteCount = int(scale->degrees.size());
    }
}
} // namespace scalecontrols
