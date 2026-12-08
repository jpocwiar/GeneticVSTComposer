#include "AllocationGuard.h"
#include "PluginProcessor.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <memory>
#include <iostream>
#include <set>
#include <stdexcept>
#include <thread>
#include <utility>
#include <vector>

namespace {
using Processor = GeneticVSTComposerJUCEAudioProcessor;
void check(bool condition, const char* message) {
    if (!condition)
        throw std::runtime_error(message);
}
void parameter(Processor& processor, const char* id, float value) {
    auto* p = processor.parameters.getParameter(id);
    p->setValueNotifyingHost(p->convertTo0to1(value));
}
composer::Clip phrase(int count = 8) {
    composer::Clip clip;
    clip.length = 4;
    clip.seed = 45;
    clip.count = count;
    for (int i = 0; i < count; ++i)
        clip.notes[size_t(i)] = {i * 4.0 / count, 3.0 / count, 60 + i % 7, 80 + i % 25, i == 0, 0};
    return clip;
}
bool sameNote(const composer::Note& a, const composer::Note& b) {
    return a.start == b.start && a.duration == b.duration && a.pitch == b.pitch && a.cents == b.cents &&
           a.velocity == b.velocity && a.locked == b.locked;
}
bool samePhrase(const composer::Clip& a, const composer::Clip& b) {
    if (a.count != b.count || a.length != b.length)
        return false;
    for (int i = 0; i < a.count; ++i)
        if (!sameNote(a.notes[size_t(i)], b.notes[size_t(i)]))
            return false;
    return true;
}
void testRiffFamily() {
    auto p = std::make_unique<Processor>();
    auto source = phrase(12);
    source.numerator = 5;
    source.length = 5;
    source.notes[0].locked = false;
    source.groups = {3, 2};
    source.groupCount = 2;
    source.groupUnit = 4;
    p->setClip(3, source);
    p->selectClip(3);
    p->toggleFavourite(10);
    const auto pinned = p->bankSnapshot()[10];
    parameter(*p, "quality", 0);
    const auto wait = [&] {
        const auto limit = std::chrono::steady_clock::now() + std::chrono::seconds(20);
        while (p->isGenerating() && std::chrono::steady_clock::now() < limit)
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        check(!p->isGenerating(), "family search timed out");
    };
    p->buildRiffFamily();
    wait();
    auto bank = std::make_unique<composer::Bank>(p->bankSnapshot());
    check(p->selectedIndex() == 0 && samePhrase((*bank)[0], source), "accepted theme was changed");
    check(samePhrase((*bank)[10], pinned) && (*bank)[10].favourite, "pinned key overwritten");
    for (int i = 0; i < 12; ++i)
        if (i != 10)
            check((*bank)[i].riffKey == i && (*bank)[i].count && (*bank)[i].notes[0].start == 0,
                  "missing role or downbeat");
    for (int i = 0; i < source.count && source.notes[i].start < 3; ++i)
        check(sameNote((*bank)[1].notes[i], source.notes[i]), "ending changed the first group");
    check((*bank)[3].groups[0] == 2 && (*bank)[3].groups[1] == 3, "5/4 did not change from 3+2 to 2+3");
    check((*bank)[3].count == source.count, "regroup lost attacks");
    for (int i = 0; i < source.count; ++i)
        check((*bank)[3].notes[i].pitch == source.notes[i].pitch, "regroup changed the tune");
    check((*bank)[2].count < source.count && (*bank)[9].count < source.count,
          "sparse roles kept all attacks");
    const auto& call = (*bank)[5];
    const auto& answer = (*bank)[7];
    if (call.count >= 3 && answer.count >= 3)
        for (int i = 0; i < 3; ++i)
            check(std::abs(answer.notes[i].start -
                           (call.notes[call.count - 3 + i].start - call.notes[call.count - 3].start)) < 1.e-9,
                  "the answer lost the rhythm at the end of the call");
    composer::Settings harmony;
    std::string error;
    check(composer::parseHarmony("Cm:3 Fm:2", harmony.harmony, error), "bass harmony setup");
    const auto roots = composer::riffBass((*bank)[0], harmony, true);
    check(roots.count == 2 && roots.notes[0].pitch % 12 == 0 && roots.notes[1].pitch % 12 == 5 &&
              roots.notes[1].start == 3,
          "root bass missed the 3+2 chord change");
    p->selectClip(7);
    p->buildRiffFamily(true);
    p->cancelGeneration();
    wait();
    check(samePhrase((*bank)[7], p->selectedClip()), "cancel changed the answer");
    p->selectClip(7);
    p->buildRiffFamily(true);
    wait();
    const auto revised = std::make_unique<composer::Bank>(p->bankSnapshot());
    for (int i = 0; i < 12; ++i)
        if (i != 7)
            check(samePhrase((*bank)[i], (*revised)[i]), "new answer changed another key");
    check(!samePhrase((*bank)[7], (*revised)[7]), "answer was not regenerated");
    p->undo();
    check(samePhrase(p->selectedClip(), (*bank)[7]), "undo lost the previous answer");
    p->redo();
    check(samePhrase(p->selectedClip(), (*revised)[7]), "redo lost the new answer");
    auto lockedAnswer = p->selectedClip();
    auto& kept = lockedAnswer.notes[lockedAnswer.count - 1];
    kept.pitch = 77;
    kept.velocity = 72;
    kept.locked = true;
    p->setClip(7, lockedAnswer);
    p->buildRiffFamily(true);
    wait();
    const auto withEdit = p->selectedClip();
    check(std::any_of(withEdit.notes.begin(), withEdit.notes.begin() + withEdit.count,
                      [&](const auto& note) { return sameNote(note, kept); }),
          "regenerating a role lost its hand-edited locked note");
    juce::MemoryBlock state;
    p->getStateInformation(state);
    p = std::make_unique<Processor>();
    p->setStateInformation(state.getData(), int(state.getSize()));
    const auto loaded = p->selectedClip();
    const auto& saved = withEdit;
    check(loaded.riffKey == 7 && p->selectedIndex() == 7 && loaded.count == saved.count,
          "family key restore");
    for (int i = 0; i < loaded.count; ++i) {
        const auto& a = loaded.notes[i];
        const auto& b = saved.notes[i];
        check(std::abs(a.start - b.start) < 1.e-9 && std::abs(a.duration - b.duration) < 1.e-9 &&
                  a.pitch == b.pitch && a.velocity == b.velocity && a.locked == b.locked &&
                  a.cents == b.cents,
              "family note restore");
    }
    parameter(*p, "follow", 0);
    parameter(*p, "quantiseSwitch", 0);
    parameter(*p, "snap", 0);
    p->prepareToPlay(48000, 128);
    juce::AudioBuffer<float> audio(2, 128);
    juce::MidiBuffer midi;
    midi.ensureSize(16384);
    p->processBlock(audio, midi);
    midi.clear(); // consume restore panic
    midi.addEvent(juce::MidiMessage::noteOn(1, 55, juce::uint8(95)), 0);
    midi.addEvent(juce::MidiMessage::noteOff(1, 55), 4);
    int bass = -1, melody = -1;
    {
        composertest::AllocationGuard guard;
        p->processBlock(audio, midi);
        check(guard.count() == 0, "family playback allocated in audio callback");
    }
    for (const auto e : midi) {
        const auto m = e.getMessage();
        if (m.isNoteOn() && m.getChannel() == 15)
            bass = m.getNoteNumber();
        if (m.isNoteOn() && m.getChannel() == 1)
            melody = m.getNoteNumber();
    }
    check(p->isPlaying() && p->audibleIndex() == 7 && bass >= 0 && melody >= 0,
          "latched answer did not play with bass");
    midi.clear();
    midi.addEvent(juce::MidiMessage::noteOn(1, 62, juce::uint8(90)), 0);
    p->processBlock(audio, midi);
    bool movedBass = false, movedMelody = false;
    for (const auto e : midi) {
        const auto m = e.getMessage();
        movedBass |= m.isNoteOn() && m.getChannel() == 15 && m.getNoteNumber() == bass + 2;
        movedMelody |= m.isNoteOn() && m.getChannel() == 1 && m.getNoteNumber() == melody + 2;
    }
    check(movedBass && movedMelody, "live transpose did not move both sounding parts");
    midi.clear();
    midi.addEvent(juce::MidiMessage::noteOn(1, 48, juce::uint8(90)), 0);
    p->processBlock(audio, midi);
    check(p->audibleIndex() == 0, "C did not return to theme");
    p->setPreview(false);
    midi.clear();
    p->processBlock(audio, midi);
    check(!p->isPlaying(), "latched family did not stop");
    juce::TemporaryFile exported(".mid");
    check(p->exportMidi(exported.getFile()).wasOk(), "family MIDI export");
    juce::FileInputStream input(exported.getFile());
    juce::MidiFile file;
    check(file.readFrom(input), "family MIDI read");
    bool exportedBass = false;
    for (int i = 0; i < file.getTrack(0)->getNumEvents(); ++i) {
        const auto& m = file.getTrack(0)->getEventPointer(i)->message;
        exportedBass |= m.isNoteOn() && m.getChannel() == 15;
    }
    check(exportedBass, "family bass missing in MIDI file");
}
void testDocument() {
    auto p = std::make_unique<Processor>();
    const auto source = phrase();
    p->setClip(0, source);
    p->selectClip(0);
    check(p->captureMotif(0, 1).wasOk(), "capture composition motif");
    check(p->compositionSnapshot().hook.count == 2, "motif range was not cropped");
    check(p->setCompositionRole(2).wasOk() && p->setMotifIdentity(0.8f).wasOk(), "composition role/identity");
    check(p->developSelectedMotif(2).wasOk(), "develop motif");
    check(sameNote(p->selectedClip().notes[0], source.notes[0]), "development changed an exact lock");
    p->undo();
    check(samePhrase(p->selectedClip(), source), "motif development undo");
    auto other = source;
    for (int i = 1; i < other.count; ++i)
        other.notes[size_t(i)].pitch += i % 2 ? 9 : -9;
    p->setClip(1, other);
    check(p->preferVariation(0, 1).wasOk(), "explicit pairwise preference");
    check(p->compositionSnapshot().preference.comparisons == 1, "preference was not learned");
    p->setCompositionRole(1);
    check(p->compositionSnapshot().preference.comparisons == 0, "riff preferences leaked into the bass role");
    p->setCompositionRole(2);
    check(p->compositionSnapshot().preference.comparisons == 1, "role switch lost learned riff preferences");
    check(p->setCustomHarmony("C:4").wasOk() && p->createComposition().wasOk(),
          "create independent sections");
    const auto before = p->compositionSnapshot();
    check(before.sections.size() == 4, "composition must have four related sections");
    check(p->updateCompositionSection(1, "Bridge", 3, 0.8f, 0.9f).wasOk(), "edit section metadata");
    check(p->compositionSnapshot().sections[1].melody.length == 12, "independent section duration");
    check(samePhrase(p->compositionSnapshot().sections[0].melody, before.sections[0].melody),
          "section resize changed another section");
    check(p->setCompositionSectionHarmony(1, "Am:4 F:4 G7:4").wasOk(), "independent section harmony");
    check(p->developCompositionSection(1).wasOk(), "develop selected section in harmony");
    check(p->moveCompositionSection(1, 1).wasOk() && p->compositionSnapshot().sections[2].name == "Bridge",
          "section reorder");
    p->undo();
    check(p->compositionSnapshot().sections[1].name == "Bridge", "section reorder undo");
    juce::MemoryBlock state;
    p->getStateInformation(state);
    auto restored = std::make_unique<Processor>();
    restored->setStateInformation(state.getData(), int(state.getSize()));
    const auto workspace = restored->compositionSnapshot();
    check(workspace.sections.size() == 4 && workspace.sections[1].name == "Bridge" &&
              workspace.sections[1].harmony.count == 3 && workspace.preference.comparisons == 1 &&
              workspace.preserveHook && workspace.role == 2 && workspace.hook.count == 2,
          "composition state round trip lost its musical context");
    check(samePhrase(workspace.sections[1].melody, p->compositionSnapshot().sections[1].melody),
          "section notes changed on restore");
    // An invalid workspace must reject the whole state atomically.
    const auto xml = juce::AudioProcessor::getXmlFromBinary(state.getData(), int(state.getSize()));
    auto tree = juce::ValueTree::fromXml(*xml);
    tree.getChildWithName("CompositionWorkspace").setProperty("identity", "nan", nullptr);
    juce::MemoryBlock invalid;
    juce::AudioProcessor::copyXmlToBinary(*tree.createXml(), invalid);
    restored->setStateInformation(invalid.getData(), int(invalid.getSize()));
    check(restored->compositionSnapshot().identity == workspace.identity &&
              restored->compositionSnapshot().sections[1].name == "Bridge",
          "invalid workspace partially committed");
    // Old schemas restore the old musical behavior without carrying new composition state.
    tree = juce::ValueTree::fromXml(*xml);
    tree.setProperty("version", 6, nullptr);
    juce::AudioProcessor::copyXmlToBinary(*tree.createXml(), invalid);
    restored->setStateInformation(invalid.getData(), int(invalid.getSize()));
    check(!restored->compositionSnapshot().enabled && restored->compositionSnapshot().sections.empty(),
          "legacy session activated composition mode");
    p->resetPreferences();
    check(p->compositionSnapshot().preference.comparisons == 0, "reset learned preferences");
}
void testLongExportAndPlayback() {
    auto p = std::make_unique<Processor>();
    p->setClip(0, phrase(200));
    p->selectClip(0);
    check(p->createComposition().wasOk(), "long composition fixture");
    const auto workspace = p->compositionSnapshot();
    int expected = 0;
    double length = 0;
    for (const auto& section : workspace.sections) {
        expected += section.melody.count;
        length += section.melody.length;
    }
    check(expected > composer::maxNotes, "fixture must exceed a single clip capacity");
    const auto file = juce::File::createTempFile(".mid");
    check(p->exportCompositionMidi(file).wasOk(), "whole composition export");
    juce::FileInputStream input(file);
    juce::MidiFile midi;
    check(midi.readFrom(input) && midi.getNumTracks() == 2, "composition must export type 1 MIDI");
    int actual = 0, markers = 0;
    for (int i = 0; i < midi.getTrack(0)->getNumEvents(); ++i) {
        const auto& message = midi.getTrack(0)->getEventPointer(i)->message;
        actual += message.isNoteOn();
        markers += message.isTextMetaEvent() && message.getMetaEventType() == 6;
    }
    check(actual == expected && markers >= 4 && std::abs(midi.getLastTimestamp() / 960 - length) < 1e-6,
          "composition export truncated sections or lost section markers");
    file.deleteFile();

    // A fresh sparse composition makes timing and lifetime assertions unambiguous.
    p->setClip(0, phrase(2));
    check(p->createComposition().wasOk(), "playback composition fixture");
    auto second = p->compositionSnapshot().sections[1].melody;
    second.count = 1;
    second.notes[0] = {0, 1, 79, 100, false, 0};
    check(p->setCompositionSectionClip(1, second).wasOk(), "distinct section onset");
    p->prepareToPlay(8000, 128);
    parameter(*p, "tempo", 120);
    parameter(*p, "auditionReverb", 0);
    p->auditionComposition(true);
    juce::AudioBuffer<float> audio(2, 128);
    juce::MidiBuffer events;
    events.ensureSize(65536);
    std::set<std::pair<int, int>> sounding;
    bool heardSecond = false;
    long allocations = 0;
    for (int block = 0; block < 530; ++block) {
        events.clear();
        {
            composertest::AllocationGuard guard;
            p->processBlock(audio, events);
            allocations += guard.count();
        }
        for (const auto metadata : events) {
            const auto message = metadata.getMessage();
            if (message.isNoteOn()) {
                sounding.insert({message.getChannel(), message.getNoteNumber()});
                if (message.getNoteNumber() == 79 &&
                    std::abs(block * 128 + metadata.samplePosition - 16000) <= 1)
                    heardSecond = true;
            } else if (message.isNoteOff())
                sounding.erase({message.getChannel(), message.getNoteNumber()});
        }
        for (int channel = 0; channel < 2; ++channel)
            for (int sample = 0; sample < 128; ++sample)
                check(std::isfinite(audio.getSample(channel, sample)),
                      "composition emitted non-finite audio");
    }
    check(heardSecond, "section transition was not scheduled at its musical boundary");
    check(sounding.empty() && !p->isCompositionPlaying(), "finished composition left hanging notes");
    check(allocations == 0, "composition playback allocated on the audio thread");
    p->selectCompositionSection(1);
    p->auditionComposition(false);
    events.clear();
    p->processBlock(audio, events);
    check(p->audibleCompositionSection() == 1, "section preview used the wrong section");
    p->panic();
    events.clear();
    p->processBlock(audio, events);
    check(!p->isCompositionPlaying(), "panic did not stop composition preview");
}
void testPhraseLayerDocument() {
    auto processor = std::make_unique<Processor>();
    const auto getTree = [](Processor& p) {
        juce::MemoryBlock data;
        p.getStateInformation(data);
        auto xml = juce::AudioProcessor::getXmlFromBinary(data.getData(), int(data.getSize()));
        check(xml != nullptr, "session XML is missing");
        return juce::ValueTree::fromXml(*xml);
    };
    check(int(getTree(*processor).getProperty("version")) == 9, "a session must use the single-bank schema");
    processor->setClip(1, phrase());
    processor->selectClip(1);
    auto bass = phrase(4);
    bass.notes[0].pitch = 41;
    bass.notes[0].cents = 23;
    processor->editPhraseLayer(1, bass);
    processor->setLayerMuted(0, true);
    processor->captureComparison();
    const auto arp = phrase(16);
    processor->editPhraseLayer(3, arp);
    processor->removePhraseLayer(1);
    processor->undo();
    check(samePhrase(bass, processor->phraseLayers().clips[0]), "undo lost an ensemble part");
    juce::TemporaryFile file(".genetic");
    check(processor->saveBank(file.getFile(), "layered").wasOk(), "layered bank save failed");
    auto restored = std::make_unique<Processor>();
    restored->soloPhraseLayer(2);
    check(restored->loadBank(file.getFile()).wasOk(), "layered bank restore failed");
    const auto parts = restored->phraseLayers();
    check(restored->selectedIndex() == 1 && parts.muted[0] && !parts.muted[1] && !parts.clips[1].count &&
              restored->soloedPhraseLayer() == -1 && samePhrase(bass, parts.clips[0]) && samePhrase(arp, parts.clips[2]),
          "project roundtrip lost a companion, mute setting or stored a transient solo");
    auto tree = getTree(*restored);
    check(int(tree.getProperty("version")) == 9, "ensemble was saved under an old schema");
    const auto comparison = tree.getChildWithProperty("slot", composer::slotCount);
    check(restored->hasComparison() && comparison.isValid() && comparison.getNumChildren() == 1 &&
              int(comparison.getProperty("muteMask")) == 1 && int(comparison.getChild(0).getProperty("track")) == 1,
          "captured A did not retain its separate ensemble");
    auto ensemble = tree.getChildWithProperty("slot", 1);
    ensemble.appendChild(ensemble.getChild(0).createCopy(), nullptr);
    tree.setProperty("selected", 2, nullptr);
    juce::MemoryBlock invalid;
    juce::AudioProcessor::copyXmlToBinary(*tree.createXml(), invalid);
    restored->setStateInformation(invalid.getData(), int(invalid.getSize()));
    check(restored->selectedIndex() == 1 && samePhrase(arp, restored->phraseLayers().clips[2]),
          "malformed ensemble partially replaced the project");
    restored->selectClip(0);
    check(!restored->phraseLayers().clips[0].count && !restored->phraseLayers().muted[0],
          "restoring one variation affected another");
}
// The Arpeggio role of Compose proposes arpeggio patterns, while the Phrase type menu still shows Melody.
void testArpeggioRole() {
    auto p = std::make_unique<Processor>();
    parameter(*p, "quality", 0);
    p->setPhraseMenu(5);
    check(p->setCustomHarmony("C:4").wasOk() && p->setCompositionRole(3).wasOk(), "arpeggio role setup");
    const auto before = p->documentRevision();
    p->generateCreativeBank();
    const auto limit = std::chrono::steady_clock::now() + std::chrono::seconds(20);
    while (p->isGenerating() && std::chrono::steady_clock::now() < limit)
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    check(!p->isGenerating() && p->documentRevision() > before, "arpeggio role search timed out");
    check(p->phraseMenuId() == 5, "the Arpeggio role changed the Phrase type menu");
    const auto meter = p->timeSignature();
    const double bar = meter.numerator * 4.0 / meter.denominator;
    const auto bank = std::make_unique<composer::Bank>(p->bankSnapshot());
    int arpeggios = 0;
    for (const auto& clip : *bank) {
        if (!clip.count || clip.length < 2 * bar)
            continue;
        // One chord sounds throughout, and the pattern starts again at every bar line, so every
        // complete bar holds the same notes as the first.
        std::vector<std::vector<std::pair<double, int>>> bars(size_t(std::floor(clip.length / bar + 1e-9)));
        for (int i = 0; i < clip.count; ++i) {
            const auto& note = clip.notes[size_t(i)];
            const auto index = size_t(std::floor(note.start / bar + 1e-9));
            if (index < bars.size())
                bars[index].emplace_back(std::round((note.start - index * bar) * 64.0) / 64.0, note.pitch);
        }
        bool repeats = bars[0].size() > 2;
        for (const auto& other : bars)
            repeats = repeats && other == bars[0];
        arpeggios += repeats;
        check(repeats, "the Arpeggio role proposed a phrase that is not an arpeggio pattern");
    }
    check(arpeggios >= 6, "the Arpeggio role filled too few variations");
}
} // namespace
void runCompositionWorkflowTests() {
    testPhraseLayerDocument();
    testRiffFamily();
    testDocument();
    testLongExportAndPlayback();
    testArpeggioRole();
}
void runAiCompositionSmoke() {
    auto p = std::make_unique<GeneticVSTComposerJUCEAudioProcessor>();
    const auto source = phrase();
    p->setClip(0, source);
    p->selectClip(0);
    check(p->captureMotif(0, 1).wasOk(), "AI motif capture");
    p->toggleFavourite(1);
    const auto pinned = p->bankSnapshot()[1];
    p->setPhraseBarCount(2);
    parameter(*p, "customSearch", 1);
    parameter(*p, "searchPopulation", 16);
    parameter(*p, "searchGenerations", 2);
    check(p->generateAiIdeas().wasOk(), "start integrated AI idea generation");
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(180);
    while (p->isGenerating() && std::chrono::steady_clock::now() < deadline)
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    check(!p->isGenerating() && p->statusText().startsWith("AI ideas developed"),
          "integrated native AI and genetic search did not complete");
    const auto bank = p->bankSnapshot();
    check(bank[1].favourite && samePhrase(bank[1], pinned), "AI replaced a pinned variation");
    for (int slot = 0; slot < composer::slotCount; ++slot) {
        if (slot == 1)
            continue;
        const auto& clip = bank[size_t(slot)];
        check(std::any_of(clip.notes.begin(), clip.notes.begin() + clip.count,
                          [&](const composer::Note& note) { return sameNote(note, source.notes[0]); }),
              "AI MIDI handoff lost an exact source note lock");
    }
    std::cout << "Real local AI + genetic search: bank publication, pinned variation and exact source locks passed.\n";
}
