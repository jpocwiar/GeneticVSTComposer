#include "PluginProcessor.h"
#include "PlaybackHelpers.h"
#include "TuningState.h"
#include <cmath>

using Processor = GeneticVSTComposerJUCEAudioProcessor;

namespace {
constexpr int maxBankBytes = 12 * 1024 * 1024;
juce::ValueTree clipState(const composer::Clip& c, const char* type) {
    juce::ValueTree clip(type);
    clip.setProperty("length", c.length, nullptr);
    clip.setProperty("grid", c.grid, nullptr);
    clip.setProperty("numerator", c.numerator, nullptr);
    clip.setProperty("denominator", c.denominator, nullptr);
    clip.setProperty("favourite", c.favourite, nullptr);
    clip.setProperty("seed", juce::int64(c.seed), nullptr);
    if (c.phraseBass >= 0) clip.setProperty("phraseBass", c.phraseBass, nullptr);
    if (c.riffKey >= 0)
        clip.setProperty("riffKey", c.riffKey, nullptr);
    if (c.family >= 0)
        clip.setProperty("family", c.family, nullptr);
    if (c.groupCount > 0) {
        clip.setProperty("groupCount", c.groupCount, nullptr);
        clip.setProperty("groupUnit", c.groupUnit, nullptr);
        clip.setProperty("groups", juce::String(composer::groupingText(c.groups, c.groupCount)), nullptr);
    }
    // Standard 12-TET writes nothing, so its sessions stay byte-for-byte as before.
    if (!c.standardTuning()) {
        clip.setProperty("baseHz", c.baseHz, nullptr);
        if (c.polyphonic)
            clip.setProperty("polyphonic", true, nullptr);
        clip.addChild(tuningState(c.tuning), -1, nullptr);
    }
    for (int i = 0; i < c.count; ++i) {
        const auto& n = c.notes[i];
        juce::ValueTree note("Note");
        note.setProperty("start", n.start, nullptr);
        note.setProperty("duration", n.duration, nullptr);
        note.setProperty("pitch", n.pitch, nullptr);
        note.setProperty("velocity", n.velocity, nullptr);
        note.setProperty("locked", n.locked, nullptr);
        if (n.cents != 0)
            note.setProperty("cents", n.cents, nullptr);
        clip.addChild(note, -1, nullptr);
    }
    return clip;
}
void appendMatchedNotes(const juce::MidiMessageSequence& sequence, double ticksPerQuarter, composer::Clip& clip,
                        bool& truncated, double& endTime, std::array<int, composer::maxNotes>* channels) {
    if (ticksPerQuarter <= 0)
        return;
    for (int i = 0; i < sequence.getNumEvents(); ++i) {
        auto* event = sequence.getEventPointer(i);
        if (!event->message.isNoteOn() || event->noteOffObject == nullptr)
            continue;
        const double start = event->message.getTimeStamp() / ticksPerQuarter;
        const double finish = event->noteOffObject->message.getTimeStamp() / ticksPerQuarter;
        if (start >= 128.0 || clip.count >= composer::maxNotes) {
            truncated = true;
            continue;
        }
        if (channels != nullptr)
            (*channels)[size_t(clip.count)] = event->message.getChannel();
        clip.notes[clip.count++] = {start, finish - start, event->message.getNoteNumber(),
                                    event->message.getVelocity(), false};
        endTime = std::max(endTime, finish);
    }
}
bool readClipState(const juce::ValueTree& child, composer::Clip& c) {
    // One extra child is the clip's PitchSpace.
    if (!child.isValid() || child.getNumChildren() > composer::maxNotes + 1)
        return false;
    c = {};
    c.length = child.getProperty("length", 16.0);
    c.grid = child.getProperty("grid", 0.25);
    c.numerator = child.getProperty("numerator", 4);
    c.denominator = child.getProperty("denominator", 4);
    c.favourite = child.getProperty("favourite", false);
    c.seed = uint32_t(juce::int64(child.getProperty("seed", 0)));
    c.riffKey = int(child.getProperty("riffKey", -1));
    c.phraseBass = int(child.getProperty("phraseBass", -1));
    c.family = juce::jlimit(-1, 2, int(child.getProperty("family", -1)));
    if (child.hasProperty("groups")) {
        std::string error;
        int count = 0;
        if (!composer::parseGrouping(child.getProperty("groups").toString().toStdString(), c.groups, count, error))
            return false;
        c.groupCount = count;
        c.groupUnit = child.getProperty("groupUnit", c.denominator);
    }
    if (const auto space = child.getChildWithName("PitchSpace"); space.isValid()) {
        if (!readTuning(space, c.tuning))
            return false;
        c.baseHz = child.getProperty("baseHz", pitch::midiZeroHz);
        c.polyphonic = child.getProperty("polyphonic", false);
    }
    for (const auto& note : child) {
        if (!note.hasType("Note"))
            continue;
        if (c.count >= composer::maxNotes)
            return false;
        c.notes[c.count++] = {
                double(note.getProperty("start", 0.0)),  double(note.getProperty("duration", 0.25)),
                int(note.getProperty("pitch", 60)),      int(note.getProperty("velocity", 96)),
                bool(note.getProperty("locked", false)), int(note.getProperty("cents", 0))};
    }
    composer::sanitise(c);
    return true;
}
// Slot 0..11 belongs to the melody bank. The last slot is the captured A comparison.
bool appendLayers(juce::ValueTree& state, int slot,
                  const std::shared_ptr<const Processor::PhraseLayers>& layers) {
    if (!layers)
        return false;
    juce::ValueTree ensemble("PhraseLayers");
    int muteMask = 0;
    for (size_t i = 0; i < layers->muted.size(); ++i)
        if (layers->muted[i])
            muteMask |= 1 << i;
    for (size_t i = 0; i < layers->clips.size(); ++i) {
        const auto& part = layers->clips[i];
        if (!part.count)
            continue;
        auto child = clipState(part, "Part");
        child.setProperty("track", int(i + 1), nullptr);
        ensemble.appendChild(child, nullptr);
    }
    if (muteMask == 0 && !ensemble.getNumChildren())
        return false;
    ensemble.setProperty("slot", slot, nullptr);
    ensemble.setProperty("muteMask", muteMask, nullptr);
    state.appendChild(ensemble, nullptr);
    return true;
}

bool readLayers(const juce::ValueTree& ensemble, std::shared_ptr<const Processor::PhraseLayers>& result) {
    const int mask = ensemble.getProperty("muteMask", 0);
    if (mask < 0 || mask > 15 || ensemble.getNumChildren() > 3 || (!mask && !ensemble.getNumChildren()))
        return false;
    auto layers = std::make_shared<Processor::PhraseLayers>();
    for (size_t i = 0; i < layers->muted.size(); ++i)
        layers->muted[i] = (mask & (1 << i)) != 0;
    for (const auto& child : ensemble) {
        const int track = child.getProperty("track", 0);
        if (!child.hasType("Part") || track < 1 || track > int(layers->clips.size()))
            return false;
        auto& clip = layers->clips[size_t(track - 1)];
        if (clip.count || !readClipState(child, clip) || !clip.count || child.getNumChildren() != clip.count)
            return false;
    }
    result = std::move(layers);
    return true;
}
// A Western document nobody has touched: the initial bank, no chords, no layers. Migrating a session
// that only ever used the microtonal workspace archives nothing in that case.
bool sameSystem(const composer::Clip& a, const composer::Clip& b) {
    return a.baseHz == b.baseHz && pitch::sameTuning(a.tuning, b.tuning);
}
bool untouchedWesternDocument(const composer::Bank& bank, const composer::Harmony& harmony,
                              const composer::Clip& chords, bool hasLayers) {
    if (harmony.count > 0 || chords.count > 0 || hasLayers)
        return false;
    const auto initial = composer::makeInitialBank();
    for (int i = 0; i < composer::slotCount; ++i) {
        const auto& c = bank[size_t(i)];
        if (c.favourite || c.riffKey >= 0 || c.phraseBass >= 0 || c.family >= 0 ||
            !composer::samePlayback(c, initial[size_t(i)]))
            return false;
    }
    return true;
}
// Validate saved inversions against the harmonic timeline before changing any live state.
// Octaves may differ; every pitch class must occur exactly once per chord.
bool validChordVoicing(const composer::Harmony& harmony, const composer::Clip& clip) {
    const auto reference = composer::voiceHarmony(harmony, clip.numerator, clip.denominator, {});
    if (clip.count != reference.count || std::abs(clip.length - harmony.length) > 1e-8)
        return false;
    std::array<bool, composer::maxNotes> matched{};
    for (int i = 0; i < clip.count; ++i) {
        const auto& n = clip.notes[i];
        if (n.cents != 0)
            return false;
        int match = -1;
        for (int j = 0; j < reference.count; ++j) {
            const auto& expected = reference.notes[j];
            if (!matched[j] && n.pitch % 12 == expected.pitch % 12 &&
                std::abs(n.start - expected.start) < 1e-8 &&
                std::abs(n.duration - expected.duration) < 1e-8) {
                match = j;
                break;
            }
        }
        if (match < 0)
            return false;
        matched[match] = true;
    }
    return true;
}
} // namespace
juce::ValueTree Processor::compositionStateLocked() const {
    juce::ValueTree state("CompositionWorkspace");
    state.setProperty("enabled", composition.enabled, nullptr);
    state.setProperty("selected", composition.selected, nullptr);
    state.setProperty("role", composition.role, nullptr);
    state.setProperty("preserveHook", composition.preserveHook, nullptr);
    state.setProperty("identity", composition.identity, nullptr);
    state.setProperty("context", composition.contextAmount, nullptr);
    state.setProperty("aiPython", composition.aiPython, nullptr);
    state.addChild(clipState(composition.hook, "Hook"), -1, nullptr);
    state.addChild(clipState(composition.drums, "Drums"), -1, nullptr);
    state.addChild(clipState(composition.bass, "Bass"), -1, nullptr);
    juce::ValueTree preferences("PreferenceModel");
    preferences.setProperty("comparisons", juce::int64(composition.preference.comparisons), nullptr);
    for (size_t i = 0; i < composition.preference.weights.size(); ++i)
        preferences.setProperty(juce::Identifier("w" + juce::String(int(i))), composition.preference.weights[i], nullptr);
    state.addChild(preferences, -1, nullptr);
    juce::ValueTree roles("RolePreferences");
    for (int role = 0; role < 4; ++role) {
        const auto& model = composition.rolePreferences[size_t(role)];
        juce::ValueTree item("Role");
        item.setProperty("role", role, nullptr);
        item.setProperty("comparisons", juce::int64(model.comparisons), nullptr);
        for (size_t i = 0; i < model.weights.size(); ++i)
            item.setProperty(juce::Identifier("w" + juce::String(int(i))), model.weights[i], nullptr);
        roles.addChild(item, -1, nullptr);
    }
    state.addChild(roles, -1, nullptr);
    for (const auto& section : composition.sections) {
        juce::ValueTree item("Section");
        item.setProperty("name", section.name, nullptr);
        item.setProperty("energy", section.energy, nullptr);
        item.setProperty("contrast", section.contrast, nullptr);
        item.setProperty("harmony", juce::String(composer::harmonyText(section.harmony)), nullptr);
        item.addChild(clipState(section.melody, "Melody"), -1, nullptr);
        item.addChild(clipState(section.chords, "Chords"), -1, nullptr);
        state.addChild(item, -1, nullptr);
    }
    return state;
}
bool Processor::readCompositionState(const juce::ValueTree& state, CompositionWorkspace& workspace) {
    workspace = {};
    if (!state.isValid())
        return true;
    if (state.getNumChildren() > 13)
        return false;
    workspace.enabled = bool(state.getProperty("enabled", false));
    workspace.role = state.getProperty("role", 0);
    workspace.selected = state.getProperty("selected", 0);
    workspace.preserveHook = state.getProperty("preserveHook", false);
    workspace.identity = state.getProperty("identity", 0.75f);
    workspace.contextAmount = state.getProperty("context", 0.6f);
    workspace.aiPython = state.getProperty("aiPython").toString();
    if (workspace.role < 0 || workspace.role > 3 || !std::isfinite(workspace.identity) ||
        workspace.identity < 0 || workspace.identity > 1 || !std::isfinite(workspace.contextAmount) ||
        workspace.contextAmount < 0 || workspace.contextAmount > 1 || workspace.aiPython.length() > 4096 ||
        (workspace.aiPython.isNotEmpty() && !juce::File::isAbsolutePath(workspace.aiPython)))
        return false;
    for (auto pair : {std::make_pair("Hook", &workspace.hook), std::make_pair("Drums", &workspace.drums),
                      std::make_pair("Bass", &workspace.bass)}) {
        const auto child = state.getChildWithName(pair.first);
        if (child.isValid() && !readClipState(child, *pair.second))
            return false;
    }
    const auto model = state.getChildWithName("PreferenceModel");
    const auto comparisons = juce::int64(model.getProperty("comparisons", 0));
    if (comparisons < 0 || comparisons > 1000000000)
        return false;
    workspace.preference.comparisons = uint32_t(comparisons);
    for (size_t i = 0; i < workspace.preference.weights.size(); ++i) {
        const double weight = model.getProperty(juce::Identifier("w" + juce::String(int(i))), 0.0);
        if (!std::isfinite(weight) || std::abs(weight) > 100)
            return false;
        workspace.preference.weights[i] = weight;
    }
    workspace.rolePreferences[size_t(workspace.role)] = workspace.preference;
    const auto roles = state.getChildWithName("RolePreferences");
    if (roles.getNumChildren() > 4)
        return false;
    std::array<bool, 4> seen{};
    for (const auto& item : roles) {
        const int role = item.getProperty("role", -1);
        const auto count = juce::int64(item.getProperty("comparisons", 0));
        if (!item.hasType("Role") || role < 0 || role > 3 || seen[size_t(role)] || count < 0 || count > 1000000000)
            return false;
        seen[size_t(role)] = true;
        auto& stored = workspace.rolePreferences[size_t(role)];
        stored.comparisons = uint32_t(count);
        for (size_t i = 0; i < stored.weights.size(); ++i) {
            const double weight = item.getProperty(juce::Identifier("w" + juce::String(int(i))), 0.0);
            if (!std::isfinite(weight) || std::abs(weight) > 100)
                return false;
            stored.weights[i] = weight;
        }
    }
    if (seen[size_t(workspace.role)])
        workspace.preference = workspace.rolePreferences[size_t(workspace.role)];
    for (const auto& child : state) {
        if (!child.hasType("Section"))
            continue;
        if (workspace.sections.size() >= 8)
            return false;
        CompositionSection section;
        section.name = child.getProperty("name").toString();
        section.energy = child.getProperty("energy", 0.5f);
        section.contrast = child.getProperty("contrast", 0.0f);
        if (section.name.trim().isEmpty() || section.name.length() > 80 || !std::isfinite(section.energy) ||
            section.energy < 0 || section.energy > 1 || !std::isfinite(section.contrast) ||
            section.contrast < 0 || section.contrast > 1 ||
            !readClipState(child.getChildWithName("Melody"), section.melody) ||
            !readClipState(child.getChildWithName("Chords"), section.chords))
            return false;
        const auto text = child.getProperty("harmony").toString();
        std::string error;
        if (text.isNotEmpty() && !composer::parseHarmony(text.toStdString(), section.harmony, error))
            return false;
        if (section.harmony.count && (std::abs(section.harmony.length - section.melody.length) > 1e-8 ||
                                     !validChordVoicing(section.harmony, section.chords)))
            return false;
        if (!section.harmony.count && section.chords.count)
            return false;
        workspace.sections.push_back(std::move(section));
    }
    if (workspace.selected < 0 || workspace.selected >= std::max(1, int(workspace.sections.size())))
        return false;
    workspace.preserveHook &= workspace.hook.count > 0;
    return true;
}
void Processor::getStateInformation(juce::MemoryBlock& dest) {
    juce::ValueTree state("GeneticComposer");
    // Version 9: one bank whose clips carry their tuning, and the archived bank of a migration.
    state.setProperty("version", 9, nullptr);
    state.addChild(parameters.copyState(), -1, nullptr);
    {
        std::lock_guard<std::mutex> lock(documentMutex);
        // A pad pressed on the audio thread is already the selection.
        applyMicroPadSelectionLocked();
        state.setProperty("presetName", currentBankPreset, nullptr);
        state.addChild(microtonalStateLocked(), -1, nullptr);
        state.addChild(compositionStateLocked(), -1, nullptr);
        if (compositionSourceSelected.load() && compositionArmed() && cached.follow->load() > 0.5f)
            state.setProperty("followComposition", pendingComposition->loop ? pendingComposition->sectionIds[0] : -1,
                              nullptr);
        state.setProperty("selected", selected.load(), nullptr);
        state.setProperty("harmony", juce::String(composer::harmonyText(customHarmony)), nullptr);
        state.setProperty("arrangementForm", arrangementForm, nullptr);
        {
            const auto meter = timeSignature();
            std::array<int, 16> stored = groups;
            int count = groupCount, unit = groupUnit > 0 ? groupUnit : meter.denominator;
            if (count <= 0)
                composer::defaultGrouping(meter.numerator, meter.denominator, stored, count, unit);
            auto text = juce::String(composer::groupingText(stored, count));
            if (unit != meter.denominator)
                text += "@" + juce::String(unit);
            state.setProperty("grouping", text, nullptr);
        }
        for (const auto& c : bank)
            state.addChild(clipState(c, "Clip"), -1, nullptr);
        if (chordClip.count > 0)
            state.addChild(clipState(chordClip, "ChordVoicing"), -1, nullptr);
        if (grooveLoaded)
            state.addChild(clipState(grooveReference, "Groove"), -1, nullptr);
        if (comparisonAvailable.load())
            state.addChild(clipState(comparison, "Comparison"), -1, nullptr);
        for (size_t i = 0; i < layers.size(); ++i)
            appendLayers(state, int(i), layers[i]);
        if (comparisonAvailable.load())
            appendLayers(state, composer::slotCount, comparisonLayers);
        if (archive) {
            juce::ValueTree archived("ArchivedBank");
            archived.setProperty("harmony", juce::String(composer::harmonyText(archive->harmony)), nullptr);
            for (const auto& c : archive->bank)
                archived.addChild(clipState(c, "Clip"), -1, nullptr);
            if (archive->chords.count > 0)
                archived.addChild(clipState(archive->chords, "ChordVoicing"), -1, nullptr);
            for (size_t i = 0; i < archive->layers.size(); ++i)
                appendLayers(archived, int(i), archive->layers[i]);
            state.addChild(archived, -1, nullptr);
        }
        // Unapplied previews are deliberately excluded from the saved document.
    }
    if (auto xml = state.createXml())
        copyXmlToBinary(*xml, dest);
}
bool Processor::restore(const void* data, int size) {
    if (data == nullptr || size <= 0 || size > maxBankBytes)
        return false;
    const auto xml = getXmlFromBinary(data, size);
    if (!xml || !xml->hasTagName("GeneticComposer"))
        return false;
    const auto state = juce::ValueTree::fromXml(*xml);
    const int version = state.getProperty("version", 0);
    if ((version < 2 || version > 9) || !state.getChildWithName("Parameters").isValid())
        return false;
    // AU hosts may restore on a 512 KiB worker. These workspaces together exceed
    // that entire stack before the nested state readers have even been called.
    auto restoredStorage = std::make_unique<Document>();
    auto& restored = *restoredStorage;
    if (version >= 7 && !readCompositionState(state.getChildWithName("CompositionWorkspace"), restored.composition))
        return false;
    const bool hasCompositionRoute = state.hasProperty("followComposition");
    const int route = state.getProperty("followComposition", -1);
    if (hasCompositionRoute && (route < -1 || restored.composition.sections.empty() ||
                                route >= int(restored.composition.sections.size())))
        return false;
    auto restoredMicroStorage = std::make_unique<MicrotonalModuleState>();
    auto& restoredMicro = *restoredMicroStorage;
    auto legacyStorage = std::make_unique<LegacyMicrotonalDocument>();
    auto& legacy = *legacyStorage;
    const auto microState = state.getChildWithName("MicrotonalWorkspace");
    const int microSource = microState.getProperty("playbackSource", 0);
    if (microSource < 0 || microSource > 2 || !readMicrotonalState(microState, restoredMicro, legacy) ||
        (legacy.present && version >= 9))
        return false;
    int index = 0;
    for (const auto& child : state)
        if (child.hasType("Clip")) {
            if (index >= composer::slotCount || !readClipState(child, restored.bank[index++]))
                return false;
        }
    if (index != composer::slotCount)
        return false;
    composer::Clip restoredComparison;
    bool hasA = false;
    if (version >= 3) {
        const auto harmony = state.getProperty("harmony").toString();
        std::string error;
        if (harmony.isNotEmpty() && !composer::parseHarmony(harmony.toStdString(), restored.harmony, error))
            return false;
        const auto groove = state.getChildWithName("Groove");
        restored.grooveLoaded = groove.isValid();
        if (restored.grooveLoaded && !readClipState(groove, restored.groove))
            return false;
        const auto a = state.getChildWithName("Comparison");
        hasA = a.isValid();
        if (hasA && !readClipState(a, restoredComparison))
            return false;
    }
    LayerSet restoredComparisonLayers;
    for (const auto& child : state) {
        if (!child.hasType("PhraseLayers"))
            continue;
        const int slot = child.getProperty("slot", -1);
        if (version < 8 || slot < 0 || slot > composer::slotCount || (slot == composer::slotCount && !hasA))
            return false;
        auto& destination = slot == composer::slotCount ? restoredComparisonLayers : restored.layers[size_t(slot)];
        if (destination || !readLayers(child, destination))
            return false;
    }
    // Chords in 12-TET carry their symbols. Chords in another tuning (version 9) carry none.
    const auto readChords = [version](const juce::ValueTree& chords, const composer::Harmony& harmony,
                                      composer::Clip& result) {
        if (harmony.count > 0)
            return readClipState(chords, result) && validChordVoicing(harmony, result);
        if (!chords.isValid())
            return true;
        return version >= 9 && readClipState(chords, result) && !result.standardTuning() && result.polyphonic &&
               result.count > 0;
    };
    if (version >= 4) {
        if (!readChords(state.getChildWithName("ChordVoicing"), restored.harmony, restored.chords))
            return false;
    } else if (restored.harmony.count > 0) {
        // Older sessions have chord names but no saved inversions. Reconstruct once, deterministically.
        const int slot = juce::jlimit(0, 11, int(state.getProperty("selected", 0)));
        const auto& clip = restored.bank[slot];
        restored.chords = composer::voiceHarmony(restored.harmony, clip.numerator, clip.denominator, {});
    }
    std::shared_ptr<ArchivedBank> restoredArchive;
    if (const auto archived = state.getChildWithName("ArchivedBank"); archived.isValid()) {
        if (version < 9)
            return false;
        restoredArchive = std::make_shared<ArchivedBank>();
        auto& a = *restoredArchive;
        int count = 0;
        for (const auto& child : archived)
            if (child.hasType("Clip") && (count >= composer::slotCount || !readClipState(child, a.bank[size_t(count++)])))
                return false;
        std::string error;
        const auto harmony = archived.getProperty("harmony").toString();
        if (count != composer::slotCount ||
            (harmony.isNotEmpty() && !composer::parseHarmony(harmony.toStdString(), a.harmony, error)) ||
            !readChords(archived.getChildWithName("ChordVoicing"), a.harmony, a.chords))
            return false;
        for (const auto& child : archived) {
            if (!child.hasType("PhraseLayers"))
                continue;
            const int slot = child.getProperty("slot", -1);
            if (slot < 0 || slot >= composer::slotCount || a.layers[size_t(slot)] ||
                !readLayers(child, a.layers[size_t(slot)]))
                return false;
        }
    }
    // Sessions from before the single bank had two (D3). The bank of the mode in use when the
    // session was saved stays; the other is archived unless nothing was ever made in it.
    int restoredSelected = juce::jlimit(0, 11, int(state.getProperty("selected", 0)));
    if (legacy.present) {
        auto other = std::make_shared<ArchivedBank>();
        if (bool(microState.getProperty("active", false))) {
            other->bank = restored.bank;
            other->harmony = restored.harmony;
            other->chords = restored.chords;
            other->layers = restored.layers;
            const bool hasLayers = std::any_of(other->layers.begin(), other->layers.end(),
                                               [](const auto& set) { return set != nullptr; });
            if (!untouchedWesternDocument(other->bank, other->harmony, other->chords, hasLayers))
                restoredArchive = other;
            restored.bank = legacy.variations;
            restored.harmony = {};
            restored.chords = legacy.chords;
            restored.layers = {};
            restoredSelected = legacy.selected;
        } else {
            other->bank = legacy.variations;
            other->chords = legacy.chords;
            if (other->chords.count > 0 ||
                std::any_of(other->bank.begin(), other->bank.end(), [](const auto& c) { return c.count > 0; }))
                restoredArchive = other;
        }
    }
    restored.archive = restoredArchive;
    cancelled.store(true);
    panic();
    // A parameter missing from an older session takes its default, not the current value, so
    // earlier projects open with the microtonal tuning off.
    auto parameterState = state.getChildWithName("Parameters").createCopy();
    if (version < 5 && !parameterState.getChildWithProperty("id", "microEnabled").isValid()) {
        const auto legacyTuning = parameterState.getChildWithProperty("id", "tuning");
        parameterState.appendChild(
            juce::ValueTree("PARAM", {{"id", "microEnabled"},
                                      {"value", float(int(legacyTuning.getProperty("value", 0)) > 0)}}),
            nullptr);
    }
    if (version < 5 && restored.harmony.count > 0) {
        // Old sessions bypassed scale fit silently whenever custom harmony was present.
        // Make that previous audible behavior explicit in the restored switch.
        auto fit = parameterState.getChildWithProperty("id", "snap");
        if (fit.isValid())
            fit.setProperty("value", 0.0f, nullptr);
    }
    // Sessions written before these switches existed used a local clock and manual meter.
    for (const auto* id : {"follow", "hostMeter"})
        if (!parameterState.getChildWithProperty("id", id).isValid())
            parameterState.appendChild(juce::ValueTree("PARAM", {{"id", id}, {"value", 0.0f}}), nullptr);
    if (!parameterState.getChildWithProperty("id", "auditionReverb").isValid())
        parameterState.appendChild(juce::ValueTree("PARAM", {{"id", "auditionReverb"}, {"value", 0.0f}}), nullptr);
    for (auto* parameter : getParameters())
        if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*>(parameter);
            ranged && !parameterState.getChildWithProperty("id", ranged->paramID).isValid())
            parameterState.appendChild(juce::ValueTree("PARAM", {{"id", ranged->paramID}}), nullptr);
    // Do not let a damaged session publish NaN or infinity to the audio thread.
    for (auto* parameter : getParameters())
        if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*>(parameter)) {
            auto child = parameterState.getChildWithProperty("id", ranged->paramID);
            const auto fallback = ranged->convertFrom0to1(ranged->getDefaultValue());
            if (child.isValid() && !std::isfinite(float(child.getProperty("value", fallback))))
                child.setProperty("value", fallback, nullptr);
        }
    parameters.replaceState(parameterState);
    {
        std::lock_guard<std::mutex> lock(documentMutex);
        restoreDocumentLocked(restored);
        currentBankPreset = state.getProperty("presetName").toString().substring(0, 80);
        microModule = restoredMicro;
        microModule.chordStats.best =
            microtonal::evaluateChords(microChordsLocked(), microSettingsLocked(), microModule.chordSettings);
        microPlaybackSource.store(microSource);
        microHostMuted.store(false);
        // "active" is the System selection. A restored session starts on the main player, which
        // plays phrases in every tuning; the microtonal player waits for a duet.
        tunedSystem.store(bool(microState.getProperty("active", false)));
        microtonalMode.store(false);
        const bool armForm = hasCompositionRoute && !tunedSystem.load() && cached.follow->load() > 0.5f;
        if (armForm)
            rebuildCompositionScheduleLocked(route, true);
        compositionRequested.store(armForm);
        compositionSourceSelected.store(armForm);
        comparison = restoredComparison;
        comparisonLayers = std::move(restoredComparisonLayers);
        soloLayer.store(-1);
        comparisonAvailable.store(hasA);
        compareRequested.store(false);
        soloBassSlot.store(-1);
        selected.store(restoredSelected);
        audibleSlot.store(selected.load());
        publishMicrotonalLocked();
        arrangementForm = juce::jlimit(0, 3, int(state.getProperty("arrangementForm", 0)));
        groupCount = 0;
        groupUnit = timeSignature().denominator;
        const auto grouping = state.getProperty("grouping").toString();
        if (version >= 6 && grouping.isNotEmpty()) {
            auto body = grouping;
            int unit = groupUnit;
            if (body.containsChar('@')) {
                unit = body.fromLastOccurrenceOf("@", false, false).getIntValue();
                body = body.upToLastOccurrenceOf("@", false, false);
            }
            std::string error;
            int count = 0;
            std::array<int, 16> parsed{};
            if (composer::parseGrouping(body.toStdString(), parsed, count, error)) {
                groups = parsed;
                groupCount = count;
                groupUnit = unit;
            }
        }
        undoStack.clear();
        redoStack.clear();
        contentRevision.fetch_add(1);
        publishLocked();
        assignStatusLocked("Session restored.");
    }
    return true;
}
void Processor::setStateInformation(const void* data, int size) {
    restore(data, size);
}
bool Processor::hasArchivedBank() const {
    std::lock_guard<std::mutex> lock(documentMutex);
    return archive != nullptr;
}
composer::Bank Processor::archivedBankSnapshot() const {
    std::lock_guard<std::mutex> lock(documentMutex);
    return archive ? archive->bank : composer::Bank{};
}
juce::Result Processor::swapArchivedBank() {
    cancelled.store(true);
    std::lock_guard<std::mutex> lock(documentMutex);
    if (!archive)
        return juce::Result::fail("This session has no archived variations.");
    if (draftActive)
        return juce::Result::fail("Apply or discard the preview first.");
    pushHistoryLocked();
    auto previous = std::make_shared<ArchivedBank>();
    previous->bank = bank;
    previous->harmony = customHarmony;
    previous->chords = chordClip;
    previous->layers = layers;
    const auto next = archive;
    bank = next->bank;
    customHarmony = next->harmony;
    chordClip = next->chords;
    layers = next->layers;
    customHarmonyEnabled.store(customHarmony.count > 0);
    if (chordClip.count == 0 && chordPreview.exchange(false))
        preview.store(false);
    archive = std::move(previous);
    publishLocked();
    assignStatusLocked("The archived variations are in the bank. The previous ones are archived.");
    return juce::Result::ok();
}
void Processor::discardArchivedBank() {
    std::lock_guard<std::mutex> lock(documentMutex);
    if (!archive)
        return;
    pushHistoryLocked(false);
    archive.reset();
    assignStatusLocked("Archived variations removed.");
}
juce::String Processor::bankPresetName() const {
    std::lock_guard<std::mutex> lock(documentMutex);
    return currentBankPreset;
}
void Processor::setBankPresetName(const juce::String& name) {
    std::lock_guard<std::mutex> lock(documentMutex);
    currentBankPreset = name;
}
juce::Result Processor::saveBank(const juce::File& file, const juce::String& presetName) {
    juce::MemoryBlock data;
    getStateInformation(data);
    if (presetName.isNotEmpty()) {
        auto xml = getXmlFromBinary(data.getData(), int(data.getSize()));
        if (!xml)
            return juce::Result::fail("Could not save this bank.");
        xml->setAttribute("presetName", presetName);
        copyXmlToBinary(*xml, data);
    }
    // Write beside the destination and replace only once the complete snapshot is on disk.
    juce::TemporaryFile temporary(file, juce::TemporaryFile::useHiddenFile);
    {
        juce::FileOutputStream output(temporary.getFile());
        if (output.failedToOpen() || !output.write(data.getData(), data.getSize()))
            return juce::Result::fail("Could not save this bank.");
        output.flush();
        if (output.getStatus().failed())
            return juce::Result::fail("Could not save this bank.");
    }
    return temporary.overwriteTargetFileWithTemporary()
               ? juce::Result::ok()
               : juce::Result::fail("Could not save this bank.");
}
juce::Result Processor::loadBank(const juce::File& file) {
    if (file.getSize() > maxBankBytes)
        return juce::Result::fail("Bank is too large.");
    juce::MemoryBlock data;
    if (!file.loadFileAsData(data) || !restore(data.getData(), int(data.getSize())))
        return juce::Result::fail("Not a valid Genetic Composer 2 bank.");
    if (bankPresetName().isEmpty())
        setBankPresetName(file.getFileNameWithoutExtension().substring(0, 80));
    return juce::Result::ok();
}
juce::MidiMessage Processor::midiTempo(bool follow, double localBpm) const {
    const double host = hostBpm.load();
    const double bpm = follow && host > 0 ? host : localBpm;
    // SMF stores microseconds per quarter in three bytes. Playback follows host BPM directly.
    return juce::MidiMessage::tempoMetaEvent(int(std::clamp(60000000.0 / bpm, 1.0, 16777215.0)));
}
Processor::PhraseSnapshot Processor::phraseSnapshot() const {
    std::lock_guard<std::mutex> lock(documentMutex);
    const auto slot = selected.load();
    return {draftActive && draftSlot == slot ? draft : bank[slot], layers[slot]};
}
juce::Result Processor::exportMidi(const juce::File& file, bool includeParts) const {
    const auto snapshot = phraseSnapshot();
    return exportClip(snapshot.melody, file, false, false, includeParts ? &snapshot.melody : nullptr,
                      0, snapshot.layers.get());
}
juce::Result Processor::exportBassMidi(const juce::File& file) const {
    return exportPhraseLayer(1, file);
}
juce::Result Processor::exportPhraseLayer(int track, const juce::File& file) const {
    if (track == 0)
        return exportMidi(file, false);
    if (track < 1 || track > 3)
        return juce::Result::fail("Invalid part.");
    const auto snapshot = phraseSnapshot();
    const auto& clip = snapshot.melody;
    const auto* part = snapshot.layers ? &snapshot.layers->clips[track - 1] : nullptr;
    if ((!part || !part->count) && (track != 1 || !clip.bassMode(int(cached.familyBass->load()))))
        return juce::Result::fail("This part is empty.");
    juce::MidiMessageSequence sequence;
    sequence.addEvent(midiTempo(cached.follow->load() > 0.5f, cached.tempo->load()));
    sequence.addEvent(juce::MidiMessage::timeSignatureMetaEvent(clip.numerator, clip.denominator));
    addMusicalMeta(sequence, clip);
    if (part && part->count)
        appendLayerNotes(sequence, *part, track - 1, 0, clip.length);
    else
        appendRiffBassMidi(sequence, clip, 0, clip.length);
    sequence.addEvent(juce::MidiMessage::endOfTrack(), clip.length * 960);
    return writeMidiFile(file, sequence, nullptr);
}
void Processor::appendLayerNotes(juce::MidiMessageSequence& sequence, const composer::Clip& part,
                                 int index, double start, double end) const {
    const int channel = 15 - index;
    const int output = microtonalOutput();
    const int range = output == 2 ? mpeBendRange : int(param("bendRange"));
    if (output)
        addRpn([&](const auto& event) { sequence.addEvent(event); }, channel, 0, range);
    for (int i = 0; i < part.count; ++i) {
        const auto n = renderedNote(part.notes[i], part, 0, i);
        const double a = std::max(n.start, start), b = std::min(n.start + n.duration, end);
        if (b <= a)
            continue;
        const double ticks = (a - start) * 960;
        if (output)
            sequence.addEvent(juce::MidiMessage::pitchWheel(channel, bendPosition(n.cents, range)), ticks);
        sequence.addEvent(juce::MidiMessage::noteOn(channel, n.pitch, juce::uint8(n.velocity)), ticks);
        sequence.addEvent(juce::MidiMessage::noteOff(channel, n.pitch), (b - start) * 960);
    }
}
void Processor::appendPhraseMidi(juce::MidiMessageSequence& seq, const composer::Clip& clip, bool rendered,
                                 bool plain, const composer::Clip* fullPhrase, double start,
                                 const PhraseLayers* parts) const {
    int reserved = clip.hasBassArrangement() ? (1 << 15) : 0;
    for (int i = 0; parts && i < 3; ++i)
        if (parts->clips[i].count)
            reserved |= 1 << (15 - i);
    if (!fullPhrase || !parts || !parts->muted[0])
        appendClipMidi(seq, clip, rendered, plain, reserved);
    if (!fullPhrase)
        return;
    for (int i = 0; i < 3; ++i) {
        if (parts && parts->muted[i + 1])
            continue;
        if (parts && parts->clips[i].count)
            appendLayerNotes(seq, parts->clips[i], i, start, start + clip.length);
        else if (i == 0)
            appendRiffBassMidi(seq, *fullPhrase, start, start + clip.length);
    }
}
juce::Result Processor::exportChordMidi(const juce::File& file) const {
    return exportClip(chordClipSnapshot(), file, true, true);
}
juce::Result Processor::exportMelodyAndChords(const juce::File& file) const {
    const auto snapshot = phraseSnapshot();
    const auto& melody = snapshot.melody;
    const auto chords = chordClipSnapshot();
    if (melody.count == 0)
        return juce::Result::fail("This variation is empty.");
    if (chords.count == 0)
        return juce::Result::fail("Create a chord sequence before exporting melody and chords.");
    if (!sameSystem(melody, chords))
        return juce::Result::fail("The melody and the chords use different tuning systems.");
    auto track = [&](const composer::Clip& clip, bool alreadyRendered, bool plain) {
        juce::MidiMessageSequence sequence;
        sequence.addEvent(midiTempo(cached.follow->load() > 0.5f, cached.tempo->load()));
        sequence.addEvent(juce::MidiMessage::timeSignatureMetaEvent(clip.numerator, clip.denominator));
        addMusicalMeta(sequence, clip);
        appendPhraseMidi(sequence, clip, alreadyRendered, plain, alreadyRendered ? nullptr : &clip, 0,
                        alreadyRendered ? nullptr : snapshot.layers.get());
        auto end = juce::MidiMessage::endOfTrack();
        end.setTimeStamp(clip.length * 960);
        sequence.addEvent(end);
        sequence.updateMatchedPairs();
        return sequence;
    };
    const auto melodyTrack = track(melody, false, false);
    const auto chordTrack = track(chords, true, true);
    return writeMidiFile(file, melodyTrack, &chordTrack);
}
juce::Result Processor::exportMidiRange(const juce::File& file, double start, double end) const {
    const auto snapshot = phraseSnapshot();
    const auto& source = snapshot.melody;
    if (!std::isfinite(start) || !std::isfinite(end) || start < 0 || end <= start || end > source.length)
        return juce::Result::fail("Select a time range inside the phrase before exporting.");
    composer::Clip result = source;
    result.count = 0;
    result.length = end - start;
    for (int i = 0; i < source.count; ++i) {
        auto n = renderedNote(source.notes[i], source, 0, i);
        const double finish = std::min(end, n.start + n.duration);
        const double begin = std::max(start, n.start);
        if (finish <= begin)
            continue;
        n.start = begin - start;
        n.duration = finish - begin;
        result.notes[result.count++] = n;
    }
    return exportClip(result, file, true, false, &source, start, snapshot.layers.get());
}
void Processor::appendRiffBassMidi(juce::MidiMessageSequence& seq, const composer::Clip& clip, double start,
                                   double end) const {
    const int mode = clip.bassMode(int(cached.familyBass->load()));
    if (!mode)
        return;
    composer::Settings s;
    {
        std::lock_guard<std::mutex> lock(documentMutex);
        s = bassSettingsLocked();
    }
    const auto part = composer::riffBass(clip, s, mode == 1);
    for (int i = 0; i < part.count; ++i) {
        const auto n = renderedNote(part.notes[i], part, 0, i);
        const double a = std::max(start, n.start), b = std::min(end, n.start + n.duration);
        if (b <= a)
            continue;
        seq.addEvent(juce::MidiMessage::noteOn(15, n.pitch, juce::uint8(n.velocity)), (a - start) * 960);
        seq.addEvent(juce::MidiMessage::noteOff(15, n.pitch), (b - start) * 960);
    }
}
void Processor::appendClipMidi(juce::MidiMessageSequence& sequence, const composer::Clip& clip,
                               bool alreadyRendered, bool plainMidi, int reservedChannels) const {
    // Microtonal files carry the same setup and bends as live output. Sorted notes let an MPE
    // note take the member channel whose last note ended first. Plain tracks stay on channel 1.
    // Another tuning always needs bends: one channel at +-2 semitones, or MPE for chords.
    const bool tuned = !clip.standardTuning();
    const int output = tuned ? (clip.polyphonic || cached.microOutput->load() > 0.5f ? 2 : 1) : plainMidi ? 0 : microtonalOutput();
    const int range = output == 2 ? mpeBendRange : tuned ? 2 : int(param("bendRange"));
    microtonalSetup(output, range, [&](const juce::MidiMessage& m) { sequence.addEvent(m); });
    // Fit to scale shapes exported melodies of another tuning as it shapes playback; chords keep
    // their pitches.
    TunedScaleFit fit;
    if (tuned && !plainMidi && cached.snap->load() > 0.5f) {
        std::lock_guard<std::mutex> lock(documentMutex);
        fit = tunedScaleFit(microSettingsLocked());
    }
    std::array<double, 17> channelEnd;
    channelEnd.fill(-1.0);
    for (int i = 0; i < clip.count; ++i) {
        const auto n = alreadyRendered ? clip.notes[i] : renderedNote(clip.notes[i], clip, 0, i);
        int channel = 1;
        if (output == 2) {
            channel = 2;
            for (int candidate = 3; candidate <= 16; ++candidate)
                if (!(reservedChannels & (1 << candidate)) &&
                    channelEnd[size_t(candidate)] < channelEnd[size_t(channel)])
                    channel = candidate;
            channelEnd[size_t(channel)] = n.start + n.duration;
        }
        // The sounding pitch as a key and offset: a degree's frequency in other tunings.
        const auto sounding = tuned ? pitch::midiPitch(fit.apply(clip, pitch::frequency(clip.tuning, clip.baseHz, n.pitch)))
                                    : pitch::MidiPitch{n.pitch, double(n.cents)};
        if (output != 0) {
            auto bend = juce::MidiMessage::pitchWheel(channel, bendPosition(sounding.cents, range));
            bend.setTimeStamp(n.start * 960);
            sequence.addEvent(bend);
        }
        auto on = juce::MidiMessage::noteOn(channel, sounding.key, juce::uint8(n.velocity));
        on.setTimeStamp(n.start * 960);
        sequence.addEvent(on);
        auto off = juce::MidiMessage::noteOff(channel, sounding.key);
        off.setTimeStamp((n.start + n.duration) * 960);
        sequence.addEvent(off);
    }
}
juce::Result Processor::writeMidiFile(const juce::File& file, const juce::MidiMessageSequence& first,
                                      const juce::MidiMessageSequence* second) const {
    juce::MidiFile midi;
    midi.setTicksPerQuarterNote(960);
    midi.addTrack(first);
    if (second != nullptr)
        midi.addTrack(*second);
    juce::MemoryOutputStream stream;
    if (!midi.writeTo(stream, second != nullptr ? 1 : 0))
        return juce::Result::fail("Could not encode MIDI.");
    return file.replaceWithData(stream.getData(), stream.getDataSize())
               ? juce::Result::ok()
               : juce::Result::fail("Could not write MIDI file.");
}
juce::Result Processor::exportClip(const composer::Clip& clip, const juce::File& file, bool alreadyRendered,
                                   bool plainMidi, const composer::Clip* bassSource,
                                   double rangeStart, const PhraseLayers* parts) const {
    if (clip.count == 0 && !parts)
        return juce::Result::fail("This variation is empty.");
    juce::MidiMessageSequence sequence;
    sequence.addEvent(midiTempo(cached.follow->load() > 0.5f, cached.tempo->load()));
    sequence.addEvent(juce::MidiMessage::timeSignatureMetaEvent(clip.numerator, clip.denominator));
    addMusicalMeta(sequence, clip);
    appendPhraseMidi(sequence, clip, alreadyRendered, plainMidi, bassSource, rangeStart, parts);
    auto end = juce::MidiMessage::endOfTrack();
    end.setTimeStamp(clip.length * 960);
    sequence.addEvent(end);
    sequence.updateMatchedPairs();
    return writeMidiFile(file, sequence, nullptr);
}
void Processor::addMusicalMeta(juce::MidiMessageSequence& sequence, const composer::Clip& clip) const {
    std::array<int, 16> stored{};
    int count = 0;
    int unit = clip.denominator;
    if (clip.groupCount > 0) {
        stored = clip.groups;
        count = clip.groupCount;
        unit = clip.groupUnit > 0 ? clip.groupUnit : clip.denominator;
    } else
        composer::defaultGrouping(clip.numerator, clip.denominator, stored, count, unit);
    std::string text = "RHYTHMS_GROUPS:" + composer::groupingText(stored, count) + "/" +
                       std::to_string(std::max(1, clip.denominator));
    if (unit != clip.denominator)
        text += "@" + std::to_string(unit);
    auto meta = juce::MidiMessage::textMetaEvent(1, text);
    meta.setTimeStamp(0.0);
    sequence.addEvent(meta);
    if (!clip.standardTuning()) {
        // The same description as the microtonal workspace's export. Chord names are 12-TET only.
        auto tuning = juce::MidiMessage::textMetaEvent(
            1, "MICROTONAL: " +
                   (clip.tuning.rational ? juce::String(pitch::ratioText(clip.tuning))
                                         : juce::String(clip.tuning.divisions) + "-EDO") +
                   " baseHz=" + juce::String(clip.baseHz, 10));
        tuning.setTimeStamp(0.0);
        sequence.addEvent(tuning);
        return;
    }
    const auto harmony = harmonySnapshot();
    const auto voiced = chordClipSnapshot();
    for (int i = 0; i < harmony.count; ++i) {
        auto marker = juce::MidiMessage::textMetaEvent(6, composer::voicedChordName(harmony.chords[size_t(i)], voiced));
        marker.setTimeStamp(harmony.chords[size_t(i)].start * 960.0);
        sequence.addEvent(marker);
    }
}
juce::Result Processor::readMidi(const juce::File& file, composer::Clip& clip, bool& truncated,
                                 composer::Harmony* markers) const {
    if (file.getSize() > 4 * 1024 * 1024)
        return juce::Result::fail("Choose a MIDI file smaller than 4 MB.");
    juce::FileInputStream stream(file);
    juce::MidiFile midi;
    if (!stream.openedOk() || !midi.readFrom(stream) || midi.getTimeFormat() <= 0)
        return juce::Result::fail("Choose a standard MIDI file with a musical timebase.");
    clip = {};
    clip.count = 0;
    clip.grid = 4.0 / (8 << int(param("grid")));
    double endTime = 0.0;
    truncated = false;
    std::array<int, composer::maxNotes> channels{};
    struct Marker {
        double start;
        juce::String text;
    };
    std::vector<Marker> markerEvents;
    for (int track = 0; track < midi.getNumTracks(); ++track) {
        auto sequence = *midi.getTrack(track);
        sequence.updateMatchedPairs();
        for (int i = 0; i < sequence.getNumEvents(); ++i) {
            auto* event = sequence.getEventPointer(i);
            if (event->message.isTimeSignatureMetaEvent())
                event->message.getTimeSignatureInfo(clip.numerator, clip.denominator);
            if (event->message.isMetaEvent() && event->message.getMetaEventType() == 1) {
                const auto text = event->message.getTextFromTextMetaEvent();
                if (text.startsWith("RHYTHMS_GROUPS:")) {
                    auto body = text.fromFirstOccurrenceOf("RHYTHMS_GROUPS:", false, false);
                    int unit = clip.denominator;
                    if (body.containsChar('@')) {
                        unit = body.fromLastOccurrenceOf("@", false, false).getIntValue();
                        body = body.upToLastOccurrenceOf("@", false, false);
                    }
                    const auto slash = body.indexOfChar('/');
                    const auto groupsText = slash >= 0 ? body.substring(0, slash) : body;
                    std::string error;
                    int count = 0;
                    std::array<int, 16> parsed{};
                    if (composer::parseGrouping(groupsText.toStdString(), parsed, count, error)) {
                        clip.groups = parsed;
                        clip.groupCount = count;
                        clip.groupUnit = unit > 0 ? unit : clip.denominator;
                    }
                }
            }
            if (markers != nullptr && event->message.isMetaEvent() && event->message.getMetaEventType() == 6)
                markerEvents.push_back({event->message.getTimeStamp() / midi.getTimeFormat(),
                                        event->message.getTextFromTextMetaEvent()});
            if (event->message.isEndOfTrackMetaEvent())
                endTime = std::max(endTime, event->message.getTimeStamp() / midi.getTimeFormat());
        }
        appendMatchedNotes(sequence, midi.getTimeFormat(), clip, truncated, endTime, &channels);
    }
    if (clip.count == 0)
        return juce::Result::fail("No complete notes were found in this MIDI file.");
    if (tuningIndex() > 0) {
        // The bend on a note's channel at its onset becomes its offset. Ranges follow RPN 0, and
        // an MPE zone message sets ±48 on its member channels; otherwise ±2 is assumed.
        juce::MidiMessageSequence merged;
        for (int track = 0; track < midi.getNumTracks(); ++track)
            merged.addSequence(*midi.getTrack(track), 0);
        std::array<double, 17> range;
        range.fill(2.0);
        juce::MidiRPNDetector rpn;
        struct Bend {
            double start, cents;
            int channel;
        };
        std::vector<Bend> bends;
        for (const auto* event : merged) {
            const auto& message = event->message;
            const int channel = message.getChannel();
            if (message.isController())
                if (const auto parsed =
                        rpn.tryParse(channel, message.getControllerNumber(), message.getControllerValue());
                    parsed && !parsed->isNRPN) {
                    const int value = parsed->is14BitValue ? parsed->value >> 7 : parsed->value;
                    if (parsed->parameterNumber == 0)
                        range[size_t(channel)] =
                            value + (parsed->is14BitValue ? (parsed->value & 127) / 100.0 : 0);
                    if (parsed->parameterNumber == 6 && (channel == 1 || channel == 16)) {
                        range[size_t(channel)] = 2;
                        for (int member = 1; member <= std::min(value, 15); ++member)
                            range[size_t(channel == 1 ? 1 + member : 16 - member)] = mpeBendRange;
                    }
                }
            if (message.isPitchWheel())
                bends.push_back(
                    {message.getTimeStamp() / midi.getTimeFormat(),
                     (message.getPitchWheelValue() - 8192) / 8192.0 * range[size_t(channel)] * 100, channel});
        }
        for (int i = 0; i < clip.count; ++i) {
            auto& note = clip.notes[i];
            double cents = 0;
            for (const auto& bend : bends) {
                if (bend.start > note.start + 1e-9)
                    break;
                if (bend.channel == channels[size_t(i)])
                    cents = bend.cents;
            }
            // Nearest key, so a +60 bend on E becomes F-40.
            const int total = note.pitch * 100 + int(std::lround(cents));
            note.pitch = int(std::floor((total + 50) / 100.0));
            note.cents = total - note.pitch * 100;
        }
    }
    const double bar = std::max(0.125, clip.numerator * 4.0 / std::max(1, clip.denominator));
    clip.length = std::clamp(std::ceil(endTime / bar - 0.0001) * bar, bar, 128.0);
    composer::sanitise(clip);
    if (clip.count == 0)
        return juce::Result::fail("No valid note events were found in this MIDI file.");
    if (markers != nullptr && !markerEvents.empty()) {
        *markers = {};
        for (const auto& marker : markerEvents) {
            if (markers->count >= int(markers->chords.size()))
                break;
            std::string error;
            composer::Harmony parsed;
            if (!composer::parseHarmony(marker.text.toStdString() + ":1", parsed, error) || parsed.count <= 0)
                continue;
            auto chord = parsed.chords[0];
            chord.start = marker.start;
            markers->chords[size_t(markers->count++)] = chord;
        }
        markers->length = std::max(clip.length, markers->count ? markers->chords[size_t(markers->count - 1)].start : 0.0);
        for (int i = 0; i < markers->count; ++i) {
            const auto next = i + 1 < markers->count ? markers->chords[size_t(i + 1)].start : markers->length;
            markers->chords[size_t(i)].duration = std::max(0.25, next - markers->chords[size_t(i)].start);
        }
    }
    return juce::Result::ok();
}
juce::Result Processor::clipFromSequence(const juce::MidiMessageSequence& source, double ticksPerQuarter,
                                         composer::Clip& clip, bool& truncated) const {
    if (!(ticksPerQuarter > 0))
        return juce::Result::fail("The captured phrase has no timing.");
    auto sequence = source;
    sequence.updateMatchedPairs();
    const int numerator = clip.numerator > 0 ? clip.numerator : 4;
    const int denominator = clip.denominator > 0 ? clip.denominator : 4;
    const auto storedGroups = clip.groups;
    const int storedCount = clip.groupCount;
    const int storedUnit = clip.groupUnit;
    const double grid = clip.grid > 0 ? clip.grid : 0.25;
    clip = {};
    clip.numerator = numerator;
    clip.denominator = denominator;
    clip.groups = storedGroups;
    clip.groupCount = storedCount;
    clip.groupUnit = storedUnit;
    clip.grid = grid;
    truncated = false;
    double endTime = 0;
    appendMatchedNotes(sequence, ticksPerQuarter, clip, truncated, endTime, nullptr);
    if (clip.count == 0)
        return juce::Result::fail("The captured phrase has no notes.");
    const double bar = std::max(0.125, clip.numerator * 4.0 / std::max(1, clip.denominator));
    clip.length = std::clamp(std::ceil(std::max(endTime, 0.0) / bar - 0.0001) * bar, bar, 128.0);
    composer::sanitise(clip);
    if (clip.count == 0)
        return juce::Result::fail("The captured phrase has no notes.");
    return juce::Result::ok();
}
juce::Result Processor::importMidi(const juce::File& file) {
    if (hasDraft())
        return juce::Result::fail("Apply or discard the preview before importing a melody.");
    composer::Clip clip;
    bool truncated = false;
    if (auto result = readMidi(file, clip, truncated); result.failed())
        return result;
    setClip(selected.load(), clip);
    if (clip.groupCount > 0) {
        std::lock_guard<std::mutex> lock(documentMutex);
        groups = clip.groups;
        groupCount = clip.groupCount;
        groupUnit = clip.groupUnit;
    }
    setStatus(truncated ? "MIDI imported; limited to 512 notes and 128 beats."
                        : "MIDI imported. Evolve it or keep its rhythm for new melodies.");
    return juce::Result::ok();
}
