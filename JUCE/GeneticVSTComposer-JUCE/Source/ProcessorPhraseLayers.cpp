#include "PluginProcessor.h"

using Processor = GeneticVSTComposerJUCEAudioProcessor;

namespace {
void fitLayerToMelody(composer::Clip& clip, const composer::Clip& melody) {
    clip.length = melody.length;
    clip.numerator = melody.numerator;
    clip.denominator = melody.denominator;
    clip.groups = melody.groups;
    clip.groupCount = melody.groupCount;
    clip.groupUnit = melody.groupUnit;
    clip.riffKey = -1;
    clip.phraseBass = -1;
    composer::sanitise(clip);
}
}

void Processor::alignLayerLengthsLocked() {
    for (int slot = 0; slot < composer::slotCount; ++slot) {
        const auto& set = layers[slot];
        if (!set)
            continue;
        const auto& melody = bank[slot];
        const bool changed = std::any_of(set->clips.begin(), set->clips.end(), [&](const auto& clip) {
            return clip.count && (clip.length != melody.length || clip.numerator != melody.numerator ||
                   clip.denominator != melody.denominator || clip.groups != melody.groups ||
                   clip.groupCount != melody.groupCount || clip.groupUnit != melody.groupUnit);
        });
        if (changed) {
            auto updated = editableLayersLocked(slot);
            for (auto& clip : updated->clips)
                if (clip.count)
                    fitLayerToMelody(clip, melody);
            layers[slot] = std::move(updated);
        }
    }
}

Processor::PhraseLayers Processor::phraseLayers() const {
    std::lock_guard<std::mutex> lock(documentMutex);
    const auto& set = layers[selected.load()];
    return set ? *set : PhraseLayers{};
}

std::shared_ptr<Processor::PhraseLayers> Processor::editableLayersLocked(int slot) const {
    return layers[slot] ? std::make_shared<PhraseLayers>(*layers[slot]) : std::make_shared<PhraseLayers>();
}

void Processor::generatePhraseLayer(int track) {
    if (track < 1 || track > 3)
        return;
    SearchJob job;
    job.settings = settings();
    {
        std::lock_guard<std::mutex> lock(documentMutex);
        const int slot = selected.load();
        if (draftActive || isComparing() || !bank[slot].count) {
            assignStatusLocked("Choose a saved melody variation first.");
            return;
        }
        if (!bank[slot].standardTuning()) {
            assignStatusLocked(otherTuningMessage);
            return;
        }
        if (busy.exchange(true))
            return;
        job.parent = bank[slot];
        job.layerSlot = slot;
        job.layerTrack = track;
        job.settings.seed = uint32_t(seedGenerator.nextInt());
        job.startContent = contentRevision.load();
        auto context = job.settings.creative ? std::make_shared<composer::CreativeContext>(*job.settings.creative)
                                             : std::make_shared<composer::CreativeContext>();
        context->preference = composition.rolePreferences[size_t(track)];
        job.settings.creative = context;
        const auto& set = layers[slot];
        if (set)
            job.call = set->clips[track - 1];
        for (int other = 1; other <= 3; ++other) {
            if (other == track)
                continue;
            if (set && set->clips[other - 1].count)
                job.mates.push_back(set->clips[other - 1]);
            else if (other == 1) {
                const int mode = job.parent.bassMode(int(cached.familyBass->load()));
                if (mode)
                    job.mates.push_back(composer::riffBass(job.parent, bassSettingsLocked(), mode == 1));
            }
        }
        if (chordClip.count)
            job.mates.push_back(chordClip);
        cancelled.store(false);
        progress.store(0);
        layerSearchActive.store(true);
        assignStatusLocked("Generating a part for this phrase...");
    }
    submitSearch(std::move(job));
}

void Processor::performLayerSearch(const SearchJob& job) {
    try {
        auto result = composer::generateLayer(job.parent, job.mates, static_cast<composer::InstrumentRole>(job.layerTrack),
                                              job.settings, &cancelled, &job.call, [this](float value) { progress.store(value); });
        std::lock_guard<std::mutex> lock(documentMutex);
        if (!result.count || cancelled.load() || job.startContent != contentRevision.load() ||
            job.settings.root != int(cached.root->load()) || job.settings.scale != scaleIndex() ||
            job.settings.progression != progressionIndex()) {
            assignStatusLocked("Generation cancelled. Your previous phrases are safe.");
        } else {
            auto set = editableLayersLocked(job.layerSlot);
            set->clips[job.layerTrack - 1] = result;
            pushHistoryLocked();
            if (job.layerTrack == 1)
                bank[job.layerSlot].phraseBass = 0;
            layers[job.layerSlot] = std::move(set);
            publishLocked();
            assignStatusLocked("Part ready.");
        }
    } catch (const std::exception& e) {
        setStatus(juce::String("Layer generation failed: ") + e.what());
    }
    progress.store(1);
    layerSearchActive.store(false);
    busy.store(false);
}

void Processor::soloPhraseLayer(int track) {
    soloBassSlot.store(-1);
    soloLayer.store(juce::jlimit(-1, 3, track));
}

void Processor::setLayerMuted(int track, bool muted) {
    if (track < 0 || track > 3)
        return;
    std::lock_guard<std::mutex> lock(documentMutex);
    const auto slot = selected.load();
    if ((layers[slot] && layers[slot]->muted[track]) == muted)
        return;
    auto set = editableLayersLocked(slot);
    set->muted[track] = muted;
    pushHistoryLocked(false);
    layers[slot] = std::move(set);
    publishLocked();
}

void Processor::removePhraseLayer(int track) {
    if (track < 1 || track > 3)
        return;
    std::lock_guard<std::mutex> lock(documentMutex);
    const auto slot = selected.load();
    if ((!layers[slot] || !layers[slot]->clips[track - 1].count) &&
        !(track == 1 && bank[slot].bassMode(int(cached.familyBass->load()))))
        return;
    auto set = editableLayersLocked(slot);
    set->clips[track - 1] = {};
    set->muted[track] = false;
    pushHistoryLocked();
    if (track == 1)
        bank[slot].phraseBass = 0;
    if (soloLayer.load() == track)
        soloLayer.store(-1);
    layers[slot] = std::move(set);
    publishLocked();
}

void Processor::editPhraseLayer(int track, composer::Clip clip) {
    if (track < 1 || track > 3)
        return;
    std::lock_guard<std::mutex> lock(documentMutex);
    const int slot = selected.load();
    if (draftActive || isComparing())
        return;
    storeLayerLocked(slot, track, clip);
}
void Processor::storeLayerLocked(int slot, int track, composer::Clip& clip) {
    const auto& melody = bank[slot];
    fitLayerToMelody(clip, melody);
    auto set = editableLayersLocked(slot);
    set->clips[track - 1] = clip;
    pushHistoryLocked();
    if (track == 1)
        bank[slot].phraseBass = 0;
    if (!clip.count && soloLayer.load() == track)
        soloLayer.store(-1);
    layers[slot] = std::move(set);
    publishLocked();
}

juce::Result Processor::importPhraseLayer(int track, const juce::File& file) {
    if (track == 0)
        return importMidi(file);
    if (track < 1 || track > 3 || hasDraft() || isComparing())
        return juce::Result::fail("Choose a saved melody variation first.");
    composer::Clip clip;
    bool truncated = false;
    const int slot = selected.load();
    const auto result = readMidi(file, clip, truncated);
    if (result.failed())
        return result;
    std::lock_guard<std::mutex> lock(documentMutex);
    if (slot != selected.load() || draftActive || isComparing())
        return juce::Result::fail("Select the original variation to import this file.");
    if (!std::any_of(clip.notes.begin(), clip.notes.begin() + clip.count,
                     [&](const auto& note) { return note.start < bank[slot].length; }))
        return juce::Result::fail("No notes fall inside this phrase.");
    storeLayerLocked(slot, track, clip);
    return juce::Result::ok();
}
