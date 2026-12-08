#include "AllocationGuard.h"
#include "MicrotonalChordPanel.h"
#include "PitchTheory.h"
#include "PluginEditor.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <functional>
#include <iomanip>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <thread>

namespace {
using Processor = GeneticVSTComposerJUCEAudioProcessor;
void check(bool b, const char* message) {
    if (!b)
        throw std::runtime_error(message);
}
// Character, rhythm and search parameters are shared by every system (D5). The 12-TET module's
// own settings are its pitch settings, which the microtonal module must never change.
bool samePitchParameters(const juce::ValueTree& before, const juce::ValueTree& after) {
    const auto a = before.getChildWithName("Parameters"), b = after.getChildWithName("Parameters");
    for (const char* id : {"root", "scale", "extendedScale", "progression", "extendedProgression", "tension",
                           "low", "high", "valence", "quality"})
        if (!a.getChildWithProperty("id", id).isValid() ||
            !a.getChildWithProperty("id", id).isEquivalentTo(b.getChildWithProperty("id", id)))
            return false;
    return true;
}
void await(Processor& p) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(15);
    while (p.isGenerating() && std::chrono::steady_clock::now() < deadline)
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    check(!p.isGenerating(), "micro worker timeout");
}
juce::Component* find(juce::Component& parent, const juce::String& id) {
    if (parent.getComponentID() == id)
        return &parent;
    for (auto* c : parent.getChildren())
        if (auto* result = find(*c, id))
            return result;
    return nullptr;
}
// The bank is shared with 12-TET and starts with its phrases. Tests written for an empty
// microtonal bank start from empty slots.
void clearBank(Processor& p) {
    for (int i = 0; i < composer::slotCount; ++i)
        p.setClip(i, composer::Clip{});
}
// The Clip node of a bank slot in a saved session.
juce::ValueTree clipNode(const juce::ValueTree& session, int slot) {
    for (int child = 0, index = 0; child < session.getNumChildren(); ++child)
        if (session.getChild(child).hasType("Clip") && index++ == slot)
            return session.getChild(child);
    return {};
}
// A phrase as the microtonal workspace stored it before the single bank (MicrotonalWorkspace v1/v2).
juce::ValueTree legacyMicroClip(const microtonal::Clip& c, const char* type) {
    juce::ValueTree clip(type, {{"baseHz", c.baseHz},
                                {"length", c.length},
                                {"seed", juce::int64(c.seed)},
                                {"numerator", c.numerator},
                                {"denominator", c.denominator},
                                {"grid", c.grid},
                                {"groups", juce::String(composer::groupingText(c.groups, c.groupCount))},
                                {"groupUnit", c.groupUnit},
                                {"polyphonic", c.polyphonic},
                                {"favourite", c.favourite}});
    clip.addChild(juce::ValueTree("PitchSpace", {{"rational", c.tuning.rational},
                                                 {"divisions", c.tuning.divisions},
                                                 {"ratios", c.tuning.rational ? juce::String(microtonal::ratioText(c.tuning))
                                                                              : juce::String()}}),
                  -1, nullptr);
    for (int i = 0; i < c.count; ++i) {
        const auto& n = c.notes[size_t(i)];
        clip.addChild(juce::ValueTree("Degree", {{"start", n.start},
                                                 {"duration", n.duration},
                                                 {"degree", n.pitch},
                                                 {"velocity", n.velocity},
                                                 {"locked", n.locked}}),
                      -1, nullptr);
    }
    return clip;
}
juce::ValueTree state(Processor& p) {
    juce::MemoryBlock data;
    p.getStateInformation(data);
    return juce::ValueTree::fromXml(
        *juce::AudioProcessor::getXmlFromBinary(data.getData(), int(data.getSize())));
}
void restore(Processor& p, const juce::ValueTree& tree) {
    juce::MemoryBlock data;
    juce::AudioProcessor::copyXmlToBinary(*tree.createXml(), data);
    p.setStateInformation(data.getData(), int(data.getSize()));
}
struct Head : juce::AudioPlayHead {
    double ppq = 0;
    bool playing = true;
    int numerator = 4, denominator = 4;
    juce::Optional<PositionInfo> getPosition() const override {
        PositionInfo p;
        p.setPpqPosition(ppq);
        p.setBpm(120);
        p.setIsPlaying(playing);
        p.setTimeSignature(juce::AudioPlayHead::TimeSignature{numerator, denominator});
        return p;
    }
};
void testCopyMelodyToUnequalTuning() {
    auto p = std::make_unique<Processor>();
    composer::Clip source;
    source.numerator = 7;
    source.denominator = source.groupUnit = 8;
    source.groups = {2, 2, 3};
    source.groupCount = 3;
    source.length = 3.5;
    source.grid = 0.125;
    source.seed = 217;
    source.count = 4;
    source.notes[0] = {0.125, 0.5, 59, 103, false, 0};
    source.notes[1] = {0.75, 0.25, 59, 79, true, -30};
    source.notes[2] = {1.5, 0.75, 64, 91};
    source.notes[3] = {2.625, 0.5, 73, 84};
    p->setClip(3, source);
    p->selectClip(3);
    auto settings = p->microtonalSnapshot().settings;
    settings.baseHz = 220;
    settings.octaves = 2;
    std::string error;
    check(microtonal::parseRatios("1/1 9/8 5/4 3/2 7/4", settings.tuning, error) &&
              microtonal::setDegreePalette(settings, "0 2 3", error) && p->setMicrotonalSettings(settings).wasOk(),
          "could not configure unequal tuning for Melody copy");

    // One bank: the copy keeps the original and takes the next unpinned slot without locked notes.
    auto sameBank = [](const composer::Bank& a, const composer::Bank& b) {
        for (int i = 0; i < composer::slotCount; ++i)
            if (!composer::samePlayback(a[size_t(i)], b[size_t(i)]) || a[size_t(i)].favourite != b[size_t(i)].favourite)
                return false;
        return true;
    };
    for (int i = 0; i < composer::slotCount; ++i)
        if (i != 3)
            p->toggleFavourite(i);
    auto expectProtected = [&] {
        const auto before = p->bankSnapshot();
        check(p->copyMelodyToMicrotonal().failed() && sameBank(before, p->bankSnapshot()) && p->selectedIndex() == 3,
              "copy overwrote a protected destination");
    };
    expectProtected();
    composer::Clip locked;
    locked.count = 1;
    locked.notes[0] = {0, 1, 60, 72, true};
    p->toggleFavourite(4);
    p->setClip(4, locked);
    expectProtected();
    p->toggleFavourite(5);
    const auto before = p->bankSnapshot();
    const auto parametersBefore = state(*p).getChildWithName("Parameters");
    check(p->copyMelodyToMicrotonal().wasOk(), "copy to an editable slot failed");
    check(p->selectedIndex() == 5, "the copy is not selected");
    const auto copy = p->microtonalSnapshot().clip;
    check(copy.count == source.count && copy.seed == source.seed && copy.length == source.length &&
              copy.grid == source.grid && copy.numerator == 7 && copy.denominator == 8 &&
              copy.groupUnit == 8 && copy.groupCount == 3 && copy.groups == source.groups,
          "Melody copy lost meter, grouping, length, seed or grid");
    check(copy.tuning.rational && copy.baseHz == 220 && !copy.standardTuning(), "the copy is not in the chosen system");
    // The 9/8 is excluded. At 220 Hz, B3 is +200 cents, above the midpoint between
    // 1/1 and 5/4 (~193.16 cents); the same key bent down 30 cents lands below it.
    const double expectedHz[]{275, 220, 330, 550};
    for (int i = 0; i < copy.count; ++i) {
        const auto& converted = copy.notes[size_t(i)];
        const auto& original = source.notes[size_t(i)];
        check(std::abs(microtonal::frequency(copy, converted.pitch) - expectedHz[i]) < 1e-8,
              "Melody copy chose a wrong frequency in an unequal ratio palette");
        check(converted.start == original.start && converted.duration == original.duration &&
                  converted.velocity == original.velocity && converted.locked == original.locked,
              "Melody copy changed timing, accents or locks");
    }
    const auto after = p->bankSnapshot();
    for (int i = 0; i < composer::slotCount; ++i)
        if (i != 5)
            check(composer::samePlayback(after[size_t(i)], before[size_t(i)]) &&
                      after[size_t(i)].favourite == before[size_t(i)].favourite,
                  "Melody copy changed another slot or the original");
    check(after[3].standardTuning() && composer::samePlayback(after[3], before[3]), "the original phrase changed");
    check(state(*p).getChildWithName("Parameters").isEquivalentTo(parametersBefore), "Melody copy changed parameters");
    p->undoMicrotonal();
    check(sameBank(before, p->bankSnapshot()), "one Undo did not restore the destination");
}
void testMicrotonalLiveSwitching() {
    auto p = std::make_unique<Processor>();
    p->prepareToPlay(8000, 256);
    auto settings = p->microtonalSnapshot().settings;
    settings.tempo = 240;
    settings.followHost = false;
    settings.gate = 1; // The shared gate (D5) defaults to 0.9. Notes here sound to the loop end.
    p->setMicrotonalSettings(settings);
    p->setMicrotonalMode(true);
    microtonal::Clip clip;
    clip.baseHz = 440;
    clip.tuning.divisions = 12;
    clip.count = 1;
    for (int i = 0; i < 3; ++i) {
        p->selectMicrotonalVariation(i);
        clip.length = (i + 1) * 0.125;
        clip.notes[0] = {0, clip.length, i * 2, 100};
        p->setMicrotonalClip(clip);
    }
    p->selectMicrotonalVariation(0);
    juce::AudioBuffer<float> audio(2, 256);
    juce::MidiBuffer midi;
    midi.ensureSize(65536);
    auto render = [&](int samples) {
        audio.setSize(2, samples, false, false, true);
        midi.clear();
        composertest::AllocationGuard guard;
        p->processBlock(audio, midi);
        check(guard.count() == 0, "microtonal live switch allocated in the audio callback");
    };
    auto notes = [&] {
        std::vector<std::pair<int, int>> result;
        for (const auto event : midi) {
            auto m = event.getMessage();
            if (m.isNoteOn() || m.isNoteOff())
                result.emplace_back(event.samplePosition, m.isNoteOn() ? m.getNoteNumber() : -m.getNoteNumber());
        }
        return result;
    };
    using Events = std::vector<std::pair<int, int>>;
    render(32);
    p->startMicrotonalAudition();
    render(32);
    check(notes() == Events{{0, 69}} && p->audibleMicrotonalVariation() == 0, "first micro live slot");
    p->selectMicrotonalVariation(1);
    render(32);
    check(notes().empty() && p->queuedMicrotonalVariation() == 1, "micro slot did not wait for the loop");
    p->selectMicrotonalVariation(2);
    render(16);
    check(notes().empty() && p->queuedMicrotonalVariation() == 2, "latest micro selection did not win");
    clip.notes[0].pitch = 5;
    p->setMicrotonalClip(clip);
    render(16);
    check(notes().empty() && p->audibleMicrotonalVariation() == 0, "editing a queued clip interrupted playback");
    p->selectMicrotonalVariation(0);
    render(16);
    check(notes().empty() && p->queuedMicrotonalVariation() == -1, "return to audible slot retriggered it");
    p->pinMicrotonalVariation(0);
    settings.density = 0.9;
    p->setMicrotonalSettings(settings);
    render(16);
    check(notes().empty(), "a search setting or pin interrupted a sustained microtonal note");
    p->selectMicrotonalVariation(2);
    render(160); // The old .125-beat loop ends 122 samples into this block.
    check(notes() == Events{{122, -69}, {122, 74}} && p->audibleMicrotonalVariation() == 2 &&
              p->queuedMicrotonalVariation() == -1, "micro slot did not launch at its sample-accurate boundary");
    p->selectMicrotonalVariation(1);
    render(16);
    auto* quantise = p->parameters.getParameter("quantiseSwitch");
    quantise->setValueNotifyingHost(0);
    render(16);
    check(notes() == Events{{0, -74}, {0, 71}} && p->audibleMicrotonalVariation() == 1,
          "disabling loop switching did not immediately launch the queued micro slot");
    clip.length = 0.25;
    clip.notes[0] = {0.05, 0.2, 2, 100};
    p->setMicrotonalClip(clip);
    render(100);
    check(notes() == Events{{0, -71}, {84, 71}}, "editing the audible micro slot restarted its clock");
    quantise->setValueNotifyingHost(1);
    p->stopMicrotonalAudition();
    render(16);
    clip.notes[0] = {0, clip.length, 2, 100};
    p->setMicrotonalClip(clip);

    Head host;
    host.ppq = 0.03;
    p->setPlayHead(&host);
    settings.followHost = true;
    p->setMicrotonalSettings(settings);
    render(16);
    p->selectMicrotonalVariation(0);
    host.ppq += 0.004;
    render(16);
    check(p->queuedMicrotonalVariation() == 0, "DAW micro live selection did not queue");
    host.ppq = 0.55;
    render(16);
    check(notes() == Events{{0, -71}, {0, 69}} && p->queuedMicrotonalVariation() == -1,
          "host seek failed to chase the requested slot");
    p->selectMicrotonalVariation(1);
    host.ppq += 0.004;
    render(16);
    host.playing = false;
    render(16);
    check(notes() == Events{{0, -69}} && p->queuedMicrotonalVariation() == -1 &&
              p->audibleMicrotonalVariation() == -1, "host stop left a sounding or queued micro slot");
    host.ppq = 0;
    host.playing = true;
    render(16);
    check(notes() == Events{{0, 71}} && p->audibleMicrotonalVariation() == 1,
          "host restart failed to play the last selected micro slot");
    p->setPlayHead(nullptr);
}
void testMicrotonalMidiPads() {
    auto p = std::make_unique<Processor>();
    p->prepareToPlay(8000, 256);
    auto settings = p->microtonalSnapshot().settings;
    settings.tempo = 240; // 2000 samples per beat; the initial .125-beat slot lasts 250 samples.
    settings.followHost = false;
    settings.gate = 1; // Notes sound to the loop end; the shared gate defaults to 0.9.
    p->setMicrotonalSettings(settings);
    p->setMicrotonalMode(true);
    clearBank(*p);
    microtonal::Clip clip;
    clip.count = 1;
    clip.baseHz = 440;
    clip.tuning.divisions = 12;
    for (int i = 0; i < 3; ++i) {
        p->selectMicrotonalVariation(i);
        clip.length = 0.125 * (i + 1);
        clip.notes[0] = {0, clip.length, i * 2, 100};
        if (i == 2)
            clip.baseHz = 330; // A valid solo variation, incompatible with the duet below.
        p->setMicrotonalClip(clip);
    }
    p->selectMicrotonalVariation(0);
    juce::AudioBuffer<float> audio(2, 256);
    juce::MidiBuffer midi;
    midi.ensureSize(65536);
    auto note = [&](int number, int sample, int velocity = 90) {
        midi.addEvent(juce::MidiMessage::noteOn(10, number, juce::uint8(velocity)), sample);
    };
    auto render = [&](int samples) {
        audio.setSize(2, samples, false, false, true);
        {
            composertest::AllocationGuard guard;
            p->processBlock(audio, midi);
            check(guard.count() == 0, "MIDI pad input allocated in the audio callback");
        }
        std::vector<std::pair<int, int>> notes;
        for (const auto event : midi) {
            const auto message = event.getMessage();
            if (message.isNoteOnOrOff())
                notes.emplace_back(event.samplePosition,
                                   message.isNoteOn() ? message.getNoteNumber() : -message.getNoteNumber());
        }
        midi.clear();
        return notes;
    };
    using Events = std::vector<std::pair<int, int>>;
    note(49, 2);
    render(32);
    check(!settings.midiPads && p->microtonalSnapshot().selected == 0, "pads must be opt-in");
    p->setMicrotonalSetting(&microtonal::Settings::midiPads, true);
    note(49, 3);
    check(render(32).empty() && !p->isPlaying() && p->microtonalSnapshot().selected == 1,
          "stopped pad should prepare the selected slot without starting playback");
    const auto saved = state(*p);
    juce::ValueTree savedClip;
    for (int child = 0, index = 0; child < saved.getNumChildren(); ++child)
        if (saved.getChild(child).hasType("Clip") && index++ == 1)
            savedClip = saved.getChild(child);
    check(int(saved.getProperty("selected")) == 1 &&
              int(savedClip.getChildWithName("Note").getProperty("pitch")) == 2,
          "saving immediately after a pad lost the selected variation");
    p->selectMicrotonalVariation(0);
    p->startMicrotonalAudition();
    check(render(64) == Events{{0, 69}}, "micro pad fixture did not start its initial note");
    note(49, 185); // One sample before the boundary; no editor or timer services the request.
    midi.addEvent(juce::MidiMessage::noteOff(10, 49), 187);
    check(render(200) == Events{{186, -69}, {186, 71}} && p->audibleMicrotonalVariation() == 1,
          "late pad missed its loop boundary or release stopped the new phrase");
    note(48, 10);
    check(render(32).empty() && p->queuedMicrotonalVariation() == 0, "pad failed to queue next slot");
    note(49, 2);
    check(render(32).empty() && p->queuedMicrotonalVariation() == -1, "pad failed to cancel a queued slot");
    p->parameters.getParameter("quantiseSwitch")->setValueNotifyingHost(0);
    note(60, 1);
    note(47, 2);
    note(48, 3, 0);
    note(59, 4); // empty
    note(48, 19);
    check(render(52) == Events{{19, -71}, {19, 69}} && p->audibleMicrotonalVariation() == 0,
          "immediate pad did not respect its timestamp, MIDI range or empty slots");
    // Chords in another tuning are a ChordVoicing with its own PitchSpace (state v9): here a
    // one-note chord in the system of variation 1.
    auto withChords = saved.createCopy();
    juce::ValueTree chords("ChordVoicing");
    for (int child = 0; child < withChords.getNumChildren(); ++child)
        if (withChords.getChild(child).hasType("Clip")) {
            chords.copyPropertiesAndChildrenFrom(withChords.getChild(child), nullptr);
            break;
        }
    chords.setProperty("length", 0.5, nullptr);
    chords.setProperty("polyphonic", true, nullptr);
    auto voice = chords.getChildWithName("Note");
    voice.setProperty("pitch", 7, nullptr);
    voice.setProperty("duration", 0.5, nullptr);
    withChords.removeChild(withChords.getChildWithName("ChordVoicing"), nullptr);
    withChords.appendChild(chords, nullptr);
    restore(*p, withChords);
    check(p->microtonalSnapshot().chords.count == 1, "chords in another tuning did not restore");
    check(p->microtonalSnapshot().settings.midiPads, "saved pad mode did not restore");
    render(32); // Consume the note cleanup requested by state restoration.
    p->selectMicrotonalVariation(0);
    p->startMicrotonalAudition();
    render(100);
    p->startMicrotonalAudition(2);
    render(32);
    check(std::abs(p->playPosition() - 132.0 / 2000) < 1e-8,
          "changing from solo to a longer local duet reset the phase");
    note(50, 2);
    check(render(32).empty() && p->microtonalSnapshot().selected == 0,
          "an incompatible duet pad interrupted the performance");
    note(49, 2);
    render(64);
    check(p->queuedMicrotonalVariation() == 1, "valid duet slot did not queue");
    p->startMicrotonalAudition(1);
    render(32);
    note(48, 2);
    render(32);
    check(p->microtonalSnapshot().selected == 1 && p->audibleMicrotonalVariation() == -1,
          "chords-only audition accepted melody pads");
    p->startMicrotonalAudition();
    render(32);
    check(std::abs(p->playPosition() - std::fmod(292.0 / 2000, 0.25) - 32.0 / 2000) < 1e-8,
          "changing from local chords to melody reset the phase");
    Head host;
    host.playing = false;
    p->setPlayHead(&host);
    settings = p->microtonalSnapshot().settings;
    settings.followHost = true;
    p->setMicrotonalSettings(settings);
    p->stopMicrotonalAudition();
    render(32);
    note(48, 4);
    check(render(32).empty() && !p->isPlaying(), "stopped DAW was overridden by a pad");
    host.playing = true;
    check(render(32) == Events{{0, 69}}, "DAW did not start the prepared pad variation");
    host.ppq = 0.31;
    render(32);
    const double phase = p->playPosition();
    host.ppq += 32.0 / 4000;
    p->startMicrotonalAudition(2);
    render(32);
    check(std::abs(p->playPosition() - phase - 32.0 / 4000) < 1e-8 &&
              std::abs(p->microtonalLoopProgress() - p->playPosition() / 0.5) < 1e-6,
          "adding chords to a running DAW loop jumped to a different part of the melody");
    p->startMicrotonalAudition(1);
    host.ppq += 32.0 / 4000;
    render(32);
    host.playing = false;
    render(32);
    note(49, 2);
    check(render(32).empty() && !p->isPlaying() && p->microtonalSnapshot().selected == 1 &&
              p->microtonalPlaybackSource() == 1, "stopped chord solo lost the prepared pad or started playing");
    p->setPlayHead(nullptr);
    auto legacy = saved.createCopy();
    legacy.getChildWithName("MicrotonalWorkspace").getChildWithName("Settings").removeProperty("midiPads", nullptr);
    restore(*p, legacy);
    check(!p->microtonalSnapshot().settings.midiPads, "an older session unexpectedly enabled pads");
}
void testLivePairEligibility() {
    auto p = std::make_unique<Processor>();
    p->prepareToPlay(48000, 128);
    auto settings = p->microtonalSnapshot().settings;
    settings.followHost = false;
    settings.bars = 2;
    settings.population = 64;
    settings.generations = 120;
    p->setMicrotonalSettings(settings);
    p->setMicrotonalMode(true);
    p->generateMicrotonalChords(true);
    p->selectMicrotonalVariation(6);
    p->pinMicrotonalVariation(7);
    settings.swing = 0.21;
    settings.monitor = false;
    settings.midiPads = true;
    settings.mpe = true;
    p->setMicrotonalSettings(settings);
    await(*p);
    const auto current = p->microtonalSnapshot();
    // The shared bank starts with 12-TET phrases; the pinned slot keeps its own.
    check(current.selected == 6 && current.variations[7].favourite && current.variations[7].standardTuning() &&
              current.clip.count > 0 && current.chords.count > 0 && p->microtonalPairAvailability().wasOk() &&
              std::abs(current.settings.swing - 0.21) < 1e-6 && !current.settings.monitor && current.settings.midiPads &&
              current.settings.mpe,
          "generating a pair lost live controls, selection, pins or the result");
    settings.generations = 8;
    p->setMicrotonalSettings(settings);
    p->selectMicrotonalVariation(1);
    auto other = current.clip;
    other.baseHz *= 2;
    p->setMicrotonalClip(other);
    p->selectMicrotonalVariation(2);
    auto dense = current.clip;
    dense.count = 32;
    dense.length = .125;
    for (int i = 0; i < dense.count; ++i)
        dense.notes[size_t(i)] = {i / 256., 1. / 256., i % 7, 90};
    p->setMicrotonalClip(dense);
    const auto sizedOut = p->microtonalPairAvailability();
    const auto file = juce::File::getSpecialLocation(juce::File::tempDirectory).getNonexistentChildFile("dense-pair", ".mid");
    check(sizedOut.failed() && sizedOut.getErrorMessage().contains("512") &&
              p->exportMicrotonalMidi(file, 2).getErrorMessage() == sizedOut.getErrorMessage() && !file.exists(),
          "pair availability and MIDI export disagreed about expansion capacity");
    p->selectMicrotonalVariation(6);
    p->startMicrotonalAudition(2);
    juce::AudioBuffer<float> audio(2, 128);
    juce::MidiBuffer midi;
    p->processBlock(audio, midi);
    check(p->isPlaying() && p->selectMicrotonalVariation(4).wasOk(), "ready pair did not launch");
    midi.clear();
    p->processBlock(audio, midi);
    for (int blocked : {1, 2, 7}) {
        check(p->selectMicrotonalVariation(blocked).failed() && p->microtonalSnapshot().selected == 4,
              "invalid pair displaced the performer's queued choice");
        midi.clear();
        p->processBlock(audio, midi);
        check(p->isPlaying() && p->audibleMicrotonalVariation() == 6 && p->queuedMicrotonalVariation() == 4,
              "invalid pair interrupted the sounding or queued source");
    }
    p->stopMicrotonalAudition();
    check(p->selectMicrotonalVariation(7).wasOk(), "a stopped editor could not select an empty destination");
    for (int slot = 0; slot < microtonal::slotCount; ++slot)
        if (slot != 7)
            p->pinMicrotonalVariation(slot);
    const auto pinned = state(*p);
    p->generateMicrotonalChords(true);
    check(!p->isGenerating() && pinned.isEquivalentTo(state(*p)),
          "new-pair generation replaced just the chords of a fully pinned bank");
}
void testLivePairRejectsUnplayableSwing() {
    auto p = std::make_unique<Processor>();
    p->prepareToPlay(48000, 128);
    auto settings = p->microtonalSnapshot().settings;
    settings.followHost = false;
    settings.bars = 1;
    settings.population = 8;
    settings.generations = 1;
    check(p->setMicrotonalSettings(settings).wasOk(), "could not configure live swing fixture");
    p->generateMicrotonalChords();
    await(*p);
    const auto chords = p->microtonalSnapshot().chords;
    check(chords.count > 0 && chords.length == 4, "expected a one-bar chord sequence");

    microtonal::Clip melody;
    melody.tuning = chords.tuning;
    melody.baseHz = chords.baseHz;
    melody.length = 3.3995;
    melody.count = 1;
    melody.notes[0] = {0.5, 0.25, 4, 90};
    p->setMicrotonalClip(melody);
    p->startMicrotonalAudition(2);
    juce::AudioBuffer<float> audio(2, 128);
    juce::MidiBuffer midi;
    p->processBlock(audio, midi);
    check(p->isPlaying() && p->microtonalPairAvailability().wasOk(), "expected a playing duet");

    // At 20% swing the repeated melody begins at beat 3.9995 of the four-beat pair.
    settings.swing = 0.2;
    auto rendered = melody;
    rendered.notes[0] = microtonal::performedEvent(melody, 0, settings);
    std::string cause;
    check(microtonal::combine(rendered, chords, &cause).count == 0 && cause.find("0.001") != std::string::npos,
          "swing fixture did not produce a too-short last repeat");
    const auto revision = p->microtonalRevision();
    const auto before = p->playPosition();
    const auto result = p->setMicrotonalSettings(settings);
    midi.clear();
    p->processBlock(audio, midi);
    check(result.failed() && result.getErrorMessage() == juce::String(cause) &&
              p->microtonalRevision() == revision && p->microtonalSnapshot().settings.swing == 0 &&
              p->isPlaying() && p->microtonalPlaybackSource() == 2 && p->playPosition() > before,
          "unplayable swing replaced the active duet or lost the original error");
    settings.swing = 0.1;
    check(p->setMicrotonalSettings(settings).wasOk() && std::abs(p->microtonalSnapshot().settings.swing - 0.1) < 1e-6,
          "a playable live swing adjustment was rejected");
    // Swing is the shared knob of the main editor: the duet keeps its playing value and explains.
    p->setInterfaceLanguage(1);
    auto* swing = p->parameters.getParameter("swing");
    swing->setValueNotifyingHost(swing->convertTo0to1(0.2f));
    p->serviceMessageThread();
    check(std::abs(p->parameters.getRawParameterValue("swing")->load() - 0.1f) < 0.006f &&
              p->statusText().contains("0,001") && p->isPlaying() && p->microtonalPlaybackSource() == 2,
          "shared swing failed to restore the playing value and explain the rejected change");
}
void testMicrotonalHarmonyWorkflow() {
    auto p = std::make_unique<Processor>();
    p->prepareToPlay(48000, 128);
    const auto conventional = state(*p);
    auto settings = p->microtonalSnapshot().settings;
    settings.population = 16;
    settings.generations = 8;
    settings.grammar = microtonal::PitchGrammar::harmonicSeries;
    settings.bars = 2;
    settings.numerator = 7;
    settings.denominator = 8;
    settings.division = 16;
    std::string error;
    check(microtonal::setGrouping(settings, "2+2+3", error), "workflow grouping");
    p->setMicrotonalSettings(settings);
    p->setMicrotonalMode(true);
    p->generateMicrotonal(false);
    await(*p);
    auto before = p->microtonalSnapshot();
    for (const auto& c : before.variations)
        check(c.count > 0 && c.length == 7 && c.numerator == 7, "micro bank was not filled");
    p->pinMicrotonalVariation(4);
    const auto pinned = clipNode(state(*p), 4).createCopy();
    p->generateMicrotonal(false);
    await(*p);
    check(pinned.isEquivalentTo(clipNode(state(*p), 4)), "micro regeneration replaced a pinned variation");
    auto chordSettings = p->microtonalSnapshot().chordSettings;
    chordSettings.rhythm = 2;
    p->setMicrotonalChordSettings(chordSettings);
    const auto melodyBefore = p->bankSnapshot();
    p->generateMicrotonalChords();
    await(*p);
    auto snapshot = p->microtonalSnapshot();
    check(snapshot.chords.polyphonic && snapshot.chords.count == 18 && snapshot.chords.length == 7,
          "micro chord worker did not respect meter and grouping");
    {
        const auto melodyAfter = p->bankSnapshot();
        for (int i = 0; i < composer::slotCount; ++i)
            check(composer::samePlayback(melodyBefore[size_t(i)], melodyAfter[size_t(i)]),
                  "chord-only generation changed melody variations");
    }
    p->undoMicrotonal();
    check(p->microtonalSnapshot().chords.count == 0, "micro chord undo missing");
    p->redoMicrotonal();
    check(p->microtonalSnapshot().chords.count == 18, "micro chord redo missing");
    chordSettings.bars = 3;
    p->setMicrotonalChordSettings(chordSettings);
    p->generateMicrotonalChords(true);
    await(*p);
    snapshot = p->microtonalSnapshot();
    check(snapshot.chords.length == 10.5 && snapshot.clip.length == 10.5 && snapshot.clip.numerator == 7 &&
              microtonal::sameTuning(snapshot.clip.tuning, snapshot.chords.tuning),
          "New chords + melody did not commit a compatible pair");
    p->generateMicrotonalFromChords();
    await(*p);
    check(p->microtonalSnapshot().clip.length == snapshot.chords.length,
          "melody from micro chords uses the wrong duration");
    const auto saved = state(*p);
    restore(*p, saved);
    check(state(*p).isEquivalentTo(saved), "micro bank/chords/settings state round trip");
    {
        const auto restored = p->microtonalSnapshot();
        const auto score = microtonal::evaluate(restored.clip, restored.settings, &restored.chords);
        check(std::abs(restored.stats.best.total - score.total) < 1e-9,
              "restoring a melody dropped its local chord context from the displayed score");
    }
    check(samePitchParameters(conventional, saved), "micro harmony changed the 12-TET module's pitch settings");
    check(p->timeSignature().numerator == 7 && p->timeSignature().denominator == 8 &&
              p->groupingText() == "2+2+3",
          "micro meter and grouping did not reach the shared parameters");
    const auto pairFile = juce::File::getSpecialLocation(juce::File::tempDirectory)
                              .getNonexistentChildFile("micro-pair-test", ".mid", false);
    check(p->exportMicrotonalMidi(pairFile, 2).wasOk(), "combined micro MIDI export");
    {
        juce::MidiFile exported;
        juce::FileInputStream stream(pairFile);
        check(exported.readFrom(stream), "combined micro export unreadable");
        bool meter = false, grouping = false;
        int count = 0;
        for (int i = 0; i < exported.getTrack(0)->getNumEvents(); ++i) {
            const auto m = exported.getTrack(0)->getEventPointer(i)->message;
            if (m.isTimeSignatureMetaEvent()) {
                int numerator = 0, denominator = 0;
                m.getTimeSignatureInfo(numerator, denominator);
                meter |= numerator == 7 && denominator == 8;
            }
            if (m.isTextMetaEvent())
                grouping |= m.getTextFromTextMetaEvent().contains("RHYTHMS_GROUPS:2+2+3@8");
            count += m.isNoteOn();
        }
        check(meter && grouping && count > p->microtonalSnapshot().clip.count,
              "combined export lost meter, grouping or chord voices");
    }
    pairFile.deleteFile();
    // One bank: the microtonal phrases are the bank, and no 12-TET chord symbols were created.
    check(p->customHarmonyText().isEmpty() && !p->bankSnapshot()[size_t(p->selectedIndex())].standardTuning(),
          "micro harmony left the bank in 12-TET or created chord symbols");
    // Near pitches may share a MIDI key; each simultaneous voice still owns its channel.
    auto polyState = saved.createCopy();
    polyState.removeChild(polyState.getChildWithName("ChordVoicing"), nullptr);
    juce::ValueTree chords("ChordVoicing", {{"length", 4.0},
                                            {"grid", 0.5},
                                            {"numerator", 4},
                                            {"denominator", 4},
                                            {"favourite", false},
                                            {"seed", 0},
                                            {"baseHz", 440.0},
                                            {"polyphonic", true}});
    chords.addChild(juce::ValueTree("PitchSpace", {{"rational", false}, {"divisions", 72}, {"ratios", ""}}),
                    -1, nullptr);
    for (int degree = 0; degree < 3; ++degree)
        chords.addChild(juce::ValueTree("Note", {{"start", 0.0},
                                                 {"duration", 1.0},
                                                 {"pitch", degree},
                                                 {"velocity", 100},
                                                 {"locked", false}}),
                        -1, nullptr);
    polyState.appendChild(chords, nullptr);
    restore(*p, polyState);
    check(p->microtonalSnapshot().chords.count == 3, "72-EDO chords did not restore");
    juce::AudioBuffer<float> audio(2, 128);
    juce::MidiBuffer midi;
    midi.ensureSize(65536);
    p->processBlock(audio, midi);
    p->startMicrotonalAudition(1);
    std::array<int, 17> bends{};
    bends.fill(8192);
    std::array<int, 17> active{};
    int ons = 0, offs = 0;
    for (int block = 0; block < 450; ++block) {
        midi.clear();
        long allocations;
        {
            composertest::AllocationGuard guard;
            p->processBlock(audio, midi);
            allocations = guard.count();
        }
        check(allocations == 0, "polyphonic micro playback allocates");
        for (const auto e : midi) {
            const auto m = e.getMessage();
            const int channel = m.getChannel();
            if (m.isPitchWheel())
                bends[size_t(channel)] = m.getPitchWheelValue();
            if (m.isNoteOn()) {
                check(m.getNoteNumber() == 69 && channel >= 2 && active[size_t(channel)] == 0,
                      "close microtonal voices collided on one MIDI key/channel");
                const double pitch = m.getNoteNumber() + (bends[size_t(channel)] - 8192) * 48.0 / 8192;
                check(std::abs((pitch - 69) * 100 - ons * 1200.0 / 72) < 0.59,
                      "polyphonic micro bend frequency");
                ++active[size_t(channel)];
                ++ons;
            }
            if (m.isNoteOff()) {
                check(active[size_t(channel)] == 1, "micro note-off lost voice ownership");
                --active[size_t(channel)];
                ++offs;
            }
        }
    }
    check(ons == 3 && offs == 3, "polyphonic micro lost close simultaneous voices");
    const auto midiFile = juce::File::getSpecialLocation(juce::File::tempDirectory)
                              .getNonexistentChildFile("micro-chord-test", ".mid", false);
    check(p->exportMicrotonalMidi(midiFile, 1).wasOk(), "polyphonic micro chord export failed");
    {
        juce::MidiFile file;
        juce::FileInputStream stream(midiFile);
        check(file.readFrom(stream), "micro chord export unreadable");
        int notes = 0;
        for (int i = 0; i < file.getTrack(0)->getNumEvents(); ++i) {
            const auto m = file.getTrack(0)->getEventPointer(i)->message;
            if (m.isNoteOn()) {
                ++notes;
                check(m.getChannel() >= 2, "poly chord export did not force MPE");
            }
        }
        check(notes == 3, "poly chord export lost voices");
    }
    midiFile.deleteFile();
    // Host meter is one shared setting (D5): following the DAW moves the meter of every system.
    Head head;
    head.playing = false;
    head.numerator = 5;
    head.denominator = 8;
    p->setPlayHead(&head);
    settings = p->microtonalSnapshot().settings;
    settings.hostMeter = true;
    p->setMicrotonalSettings(settings);
    midi.clear();
    p->processBlock(audio, midi);
    p->serviceMessageThread();
    check(p->microtonalSnapshot().settings.numerator == 5 &&
              p->microtonalSnapshot().settings.denominator == 8,
          "Host meter did not follow the DAW");
    check(p->timeSignature().numerator == 5 && p->timeSignature().denominator == 8,
          "Host meter did not reach the shared meter");
    p->setPlayHead(nullptr);
    settings = p->microtonalSnapshot().settings;
    settings.bars = 0;
    settings.beats = 0.125;
    settings.numerator = 1;
    settings.denominator = 32;
    settings.groupCount = 0;
    settings.groupUnit = 32;
    settings.hostMeter = false;
    settings.evolveEachLoop = true;
    settings.population = 8;
    settings.generations = 1;
    settings.tempo = 240;
    p->setMicrotonalSettings(settings);
    microtonal::Clip shortLoop;
    shortLoop.tuning = settings.tuning;
    shortLoop.baseHz = settings.baseHz;
    shortLoop.length = 0.125;
    shortLoop.numerator = 1;
    shortLoop.denominator = 32;
    shortLoop.grid = 0.125;
    shortLoop.groupUnit = 32;
    shortLoop.count = 1;
    shortLoop.notes[0] = {0, 0.1, 0, 96, false};
    p->setMicrotonalClip(shortLoop);
    p->stopMicrotonalAudition();
    midi.clear();
    p->processBlock(audio, midi);
    p->startMicrotonalAudition();
    for (int i = 0; i < 20; ++i) {
        midi.clear();
        p->processBlock(audio, midi);
    }
    p->serviceMessageThread();
    await(*p);
    check(p->microtonalSnapshot().stats.generation == 1 &&
              p->microtonalSnapshot().stats.rhythmEvaluations > 0,
          "micro evolve-each-loop was not serviced outside the audio thread");
}
// The duet starts on the Chords page and keeps playing on Melody: the bank shows its sounding and
// queued phrase, MIDI pads 48-59 queue the next one and the main Play button stops it.
void testMicrotonalLiveView(Processor& processor, GeneticVSTComposerJUCEAudioProcessorEditor& editor,
                            const juce::File& screenshots) {
    auto visibleInEditor = [&](const juce::Component* c) {
        while (c && c->isVisible()) {
            if (c == &editor)
                return true;
            c = c->getParentComponent();
        }
        return false;
    };
    auto button = [&](const char* id) -> juce::Button& {
        auto* b = dynamic_cast<juce::Button*>(find(editor, id));
        if (!visibleInEditor(b) || !b->isEnabled())
            throw std::runtime_error(std::string("live workflow control unavailable: ") + id);
        return *b;
    };
    juce::AudioBuffer<float> audio(2, 128);
    juce::MidiBuffer midi;
    Head host;
    host.ppq = 2.5;
    processor.setMicrotonalSetting(&microtonal::Settings::followHost, true);
    processor.setPlayHead(&host);
    auto advance = [&] {
        processor.processBlock(audio, midi);
        host.ppq += audio.getNumSamples() * 120.0 / (48000.0 * 60);
        midi.clear();
        processor.serviceMessageThread();
        editor.refreshDisplay();
    };
    editor.showMicrotonalChords();
    editor.refreshDisplay();
    button("microtonalPlayTogether").onClick();
    advance();
    editor.showMelodyComposer();
    advance();
    check(processor.isPlaying() && processor.isMicrotonalMode() && processor.microtonalPlaybackSource() == 2,
          "browsing back to Melody stopped the sounding duet");
    editor.showMicrotonalChords();
    editor.refreshDisplay();
    check(button("microtonalPlayTogether").getButtonText() == juce::String::fromUTF8("Zatrzymaj oba"),
          "the Chords page did not show the sounding duet");
    auto& pads = button("microtonalMidiPads");
    pads.setToggleState(true, juce::dontSendNotification);
    pads.onClick();
    check(processor.microtonalSnapshot().settings.midiPads, "the pad switch did not reach the duet");
    const int playing = processor.audibleMicrotonalVariation();
    int next = -1;
    const auto bank = processor.bankSnapshot();
    const auto chords = processor.microtonalSnapshot().chords;
    for (int step = 1; step < composer::slotCount && next < 0; ++step) {
        const auto& candidate = bank[size_t((playing + step) % composer::slotCount)];
        if (candidate.count > 0 && microtonal::sameTuning(candidate.tuning, chords.tuning))
            next = (playing + step) % composer::slotCount;
    }
    check(playing >= 0 && next >= 0, "the duet fixture needs a second phrase");
    midi.addEvent(juce::MidiMessage::noteOn(9, 48 + next, juce::uint8(96)), 45);
    advance();
    check(processor.audibleMicrotonalVariation() == playing && processor.queuedMicrotonalVariation() == next &&
              processor.selectedIndex() == next,
          "a MIDI pad did not queue the next phrase of the duet");
    editor.showMelodyComposer();
    for (int language : {0, 1}) {
        processor.setInterfaceLanguage(language);
        for (const auto size : {juce::Point<int>{1180, 900}, juce::Point<int>{870, 630}}) {
            editor.setSize(size.x, size.y);
            editor.refreshDisplay();
            int shown = 0;
            for (auto* child : editor.getChildren())
                if (auto* pad = dynamic_cast<VariationButton*>(child)) {
                    const auto bounds = pad->getBoundsInParent();
                    check(visibleInEditor(pad) && editor.getLocalBounds().contains(bounds) &&
                              pad->getTooltip().contains("MIDI note " + juce::String(48 + shown)),
                          "a bank pad is hidden, clipped or lost its MIDI assignment during the duet");
                    ++shown;
                }
            check(shown == composer::slotCount, "Melody did not show the twelve pads during the duet");
            if (screenshots != juce::File()) {
                const auto name = juce::String("microtonal-duet-") + (language ? "pl" : "en") +
                                  (size.x == 870 ? "-compact.png" : ".png");
                juce::FileOutputStream out(screenshots.getChildFile(name));
                out.setPosition(0);
                out.truncate();
                check(juce::PNGImageFormat().writeImageToStream(editor.createComponentSnapshot(editor.getLocalBounds()), out),
                      "could not save the duet snapshot");
            }
        }
    }
    // The main Play button stops the duet started on the Chords page.
    auto* mainPlay = dynamic_cast<juce::Button*>(find(editor, "main-play"));
    check(mainPlay && visibleInEditor(mainPlay), "main Play button missing");
    mainPlay->onClick();
    for (int i = 0; i < 3; ++i)
        advance();
    check(!processor.isPlaying(), "the main Play button did not stop the duet");
    editor.showMicrotonalChords();
    editor.refreshDisplay();
    button("playMicrotonal").onClick();
    advance();
    check(processor.isPlaying() && processor.microtonalPlaybackSource() == 1, "chords did not play solo");
    button("playMicrotonal").onClick();
    for (int i = 0; i < 3; ++i)
        advance();
    check(!processor.isPlaying(), "the Chords page did not stop its chords");
    processor.setPlayHead(nullptr);
}
} // namespace
// Opt-in diagnostic: measure actual engine work and the processor's parameter-to-worker path.
// Timing is reported, never asserted: a fast Release build must not be made artificially slower.
void runSearchBudgetAudit() {
    using Clock = std::chrono::steady_clock;
    std::atomic<bool> cancelled{false};
    struct Budget {
        int population, generations, bars;
    };
    std::cout << "engine,population,generations,bars,notes,evaluations,rhythm_evaluations,ms,initial,best\n";
    for (const auto budget :
         {Budget{128, 300, 4}, Budget{128, 600, 4}, Budget{512, 300, 4}, Budget{128, 300, 16}}) {
        composer::Settings normal;
        normal.population = budget.population;
        normal.generations = budget.generations;
        normal.bars = budget.bars;
        normal.phraseType = 2;
        normal.seed = 742;
        normal.crossover = 1;
        composer::SearchStats stat;
        int reports = 0;
        const auto start = Clock::now();
        const auto bank =
            composer::generate(normal, nullptr, cancelled, {}, [&](const composer::SearchStats& value) {
                check(value.generation == reports++, "normal audit skipped a generation report");
                stat = value;
            });
        const double milliseconds = std::chrono::duration<double, std::milli>(Clock::now() - start).count();
        const uint64_t expectedNormal = uint64_t(budget.population) * (budget.generations + 1);
        check(!bank.empty() && reports == budget.generations + 1 && stat.generation == budget.generations &&
                  stat.evaluations == expectedNormal,
              "normal audit did not execute the full budget");
        check(stat.crossovers == uint64_t(budget.population - 4) * budget.generations,
              "normal audit did not execute all island crossover generations");
        std::cout << "normal," << budget.population << ',' << budget.generations << ',' << budget.bars << ','
                  << bank.front().count << ',' << stat.evaluations << ",0," << std::fixed
                  << std::setprecision(3) << milliseconds << ',' << stat.initialBest << ','
                  << stat.bestFitness << std::endl;

        // Every pitch rule in 19-EDO on the Major scale, so rule 3 (D13) is timed against rules 0-2.
        struct Rule {
            const char* name;
            microtonal::PitchGrammar grammar;
        };
        for (const auto rule : {Rule{"ratio", microtonal::PitchGrammar::ratioAffinity},
                                Rule{"steps", microtonal::PitchGrammar::scaleSteps},
                                Rule{"harmonics", microtonal::PitchGrammar::harmonicSeries},
                                Rule{"tonic", microtonal::PitchGrammar::scaleTonic}})
        for (bool chords : {false, true}) {
            microtonal::Settings micro;
            micro.population = budget.population;
            micro.generations = budget.generations;
            micro.bars = budget.bars;
            micro.seed = 742;
            micro.phraseType = 2;
            micro.tuning = pitch::edo(19);
            micro.grammar = rule.grammar;
            if (const auto scale = pitch::findScale(micro.tuning, "western:0")) {
                for (int degree : scale->degrees)
                    micro.palette[size_t(micro.paletteCount++)] = degree;
            }
            microtonal::Stats final;
            int pitchReports = 0, rhythmReports = 0;
            const auto begin = Clock::now();
            auto callback = [&](const microtonal::Stats& value) {
                if (value.evaluations > 0) {
                    check(value.generation == pitchReports++, "micro audit skipped a pitch/chord generation");
                } else {
                    check(value.rhythmGeneration == rhythmReports++,
                          "micro audit skipped a rhythm generation");
                }
                final = value;
            };
            const auto clip = chords ? microtonal::generateChords(micro, {}, cancelled, callback)
                                     : microtonal::generate(micro, nullptr, cancelled, callback);
            const double ms = std::chrono::duration<double, std::milli>(Clock::now() - begin).count();
            const uint64_t expected =
                uint64_t(budget.population) + uint64_t(budget.population - 1) * budget.generations;
            check(clip.count > 0 && pitchReports == budget.generations + 1 &&
                      final.generation == budget.generations && final.evaluations == expected,
                  "micro audit did not execute the full pitch/chord budget");
            check(chords ? final.rhythmEvaluations == 0
                         : (final.rhythmEvaluations == expectedNormal &&
                            rhythmReports == budget.generations + 1),
                  "micro audit did not execute the full rhythm budget");
            std::cout << (chords ? "micro-chords-" : "micro-melody-") << rule.name << ','
                      << budget.population << ','
                      << budget.generations << ',' << budget.bars << ',' << clip.count << ','
                      << final.evaluations << ',' << final.rhythmEvaluations << ',' << ms << ','
                      << final.initialBest << ',' << final.best.total << std::endl;
        }
    }
    auto processor = std::make_unique<Processor>();
    auto parameter = [&](const char* id, float value) {
        auto* p = processor->parameters.getParameter(id);
        check(p != nullptr, "budget audit parameter missing");
        p->setValueNotifyingHost(p->convertTo0to1(value));
    };
    parameter("customSearch", 1);
    parameter("searchPopulation", 128);
    parameter("searchGenerations", 600);
    check(processor->configuredSearchBudget().generations == 600,
          "processor ignored custom generation budget");
    processor->generate(false);
    await(*processor);
    check(processor->searchSummary().startsWith("600/600 gen") &&
              processor->searchSummary().contains("76928 eval"),
          "processor submitted an incorrect budget to the conventional worker");
    std::cout << "processor-normal: " << processor->searchSummary() << std::endl;
    auto settings = processor->microtonalSnapshot().settings;
    settings.population = 128;
    settings.generations = 600;
    settings.bars = 4;
    processor->setMicrotonalSettings(settings);
    processor->generateMicrotonal(false);
    await(*processor);
    const auto micro = processor->microtonalSnapshot();
    check(micro.stats.generation == 600 && micro.stats.evaluations == 76328 &&
              micro.stats.rhythmEvaluations == 76928,
          "processor submitted an incorrect budget to the microtonal worker");
    std::cout << "processor-micro: " << micro.stats.generation << "/600 gen | " << micro.stats.evaluations
              << " pitch eval + " << micro.stats.rhythmEvaluations << " rhythm eval" << std::endl;
}
// Western tools read 12-TET scale degrees. A phrase in another tuning is refused, never misread,
// while tools that move only timing and accents keep working on it.
void testWesternToolsRefuseOtherTunings() {
    const juce::String refused = "Available in 12-TET. This phrase uses another tuning system.";
    auto p = std::make_unique<Processor>();
    clearBank(*p);
    composer::Clip phrase;
    phrase.tuning = pitch::edo(19);
    phrase.baseHz = 130.8127826503;
    phrase.length = 4;
    for (int i = 0; i < 8; ++i)
        phrase.notes[size_t(phrase.count++)] = {i * 0.5, 0.5, 19 + i * 3, 70 + i * 5};
    composer::Clip western;
    western.length = 4;
    for (int i = 0; i < 4; ++i)
        western.notes[size_t(western.count++)] = {double(i) + 0.125, 0.75, 60 + i * 2, 110 - i * 10};
    p->setClip(0, phrase);
    p->setClip(1, western);
    p->selectClip(0);
    check(p->setCustomHarmony("C:1 F:1 G:1 C:1").wasOk(), "custom harmony for the refusal test");
    const auto before = p->selectedClip();
    const juce::Result results[]{p->harmonizeMelody(),
                                 p->adaptMelodyToChords(),
                                 p->applyRegion(0, 2, composer::RegionAction::Simplify),
                                 p->previewAdjustment(0, 2, composer::PhraseAdjustment::Denser),
                                 p->previewArrangement(),
                                 p->captureMotif(0, 2),
                                 p->developSelectedMotif(0),
                                 p->createComposition(),
                                 p->addCompositionSection(),
                                 p->generateAiIdeas(),
                                 p->preferVariation(0, 1)};
    for (const auto& result : results)
        check(result.failed() && result.getErrorMessage() == refused, "a Western tool accepted a phrase in another tuning");
    check(!p->canAdaptMelodyToChords() && !p->hasDraft(), "adapting a phrase in another tuning was offered");
    for (const std::function<void()> action : {std::function<void()>([&] { p->setPhraseBass(1); }),
                                               std::function<void()>([&] { p->buildRiffFamily(); }),
                                               std::function<void()>([&] { p->generatePhraseLayer(1); })}) {
        p->setStatus({});
        action();
        check(!p->isGenerating() && p->statusText() == refused, "a Western generator accepted a phrase in another tuning");
    }
    const auto after = p->selectedClip();
    check(after.count == before.count && after.tuning.divisions == 19 && after.phraseBass == -1 &&
              std::equal(before.notes.begin(), before.notes.begin() + before.count, after.notes.begin(),
                         [](const composer::Note& a, const composer::Note& b) { return a.pitch == b.pitch; }),
          "a refused tool changed the phrase");
    // A new session explains with "Scale and tonic" (D13); a session's own rule keeps its terms.
    auto terms = p->fitnessBreakdown();
    check(terms.size() == 7 && juce::String(terms[0].name) == "Consonance" &&
              juce::String(terms[1].name) == "Hierarchy" && juce::String(terms[2].name) == "Scale motion" &&
              juce::String(terms.back().name) == "Repetition and accents",
          "the score of a phrase in another tuning was not explained by its own module");
    auto older = p->microtonalSettings();
    older.tuning = pitch::edo(19);
    older.grammar = microtonal::PitchGrammar::ratioAffinity;
    check(p->setMicrotonalSettings(older).wasOk(), "older rule");
    terms = p->fitnessBreakdown();
    check(terms.size() == 5 && juce::String(terms[0].name) == "Harmonicity",
          "an older rule lost its own score terms");
    // Degrees from one tuning are meaningless in another; rhythm and accents carry over.
    const auto mixed = p->previewCombination(1, 0, 1);
    check(mixed.failed() && !p->hasDraft(), "pitches were combined across tuning systems");
    check(p->previewCombination(0, 0, 1).wasOk() && p->displayedClip().tuning.divisions == 19 &&
              p->displayedClip().notes[0].velocity == 110,
          "rhythm and accents from another system did not combine with the phrase");
    p->discardDraft();
    p->selectClip(1);
    p->useSelectedAsGroove();
    p->selectClip(0);
    check(p->applyGroove(1.0f, 1.0f).wasOk(), "a groove could not shape a phrase in another tuning");
    const auto grooved = p->selectedClip();
    check(grooved.tuning.divisions == 19 && grooved.notes[0].pitch == phrase.notes[0].pitch &&
              grooved.notes[0].velocity != phrase.notes[0].velocity,
          "the groove changed the pitches or ignored the phrase");
}
// A phrase in another tuning plays in the main player as the nearest key plus a bend. Keys from 60
// move it by steps of its own tuning (D7); in a tuning from ratios they multiply by the step's ratio.
// Capture into such a phrase reads key 60 + k as degree k.
void testTunedPhraseInMainPlayer() {
    struct Sounded {
        int key;
        double cents;
    };
    const auto perform = [](const composer::Clip& phrase, int transposeKey, int notes,
                            const std::function<void(Processor&)>& setup = {}) {
        auto p = std::make_unique<Processor>();
        p->prepareToPlay(48000, 256);
        if (setup)
            setup(*p);
        p->setClip(2, phrase);
        p->selectClip(2);
        for (const char* id : {"swing", "humanize"})
            p->parameters.getParameter(id)->setValueNotifyingHost(0);
        p->setPreview(true);
        juce::AudioBuffer<float> audio(2, 256);
        juce::MidiBuffer midi;
        midi.ensureSize(65536);
        std::vector<Sounded> heard;
        int bend = 8192;
        for (int block = 0; block < 2000 && int(heard.size()) < notes; ++block) {
            midi.clear();
            if (block == 0 && transposeKey >= 60)
                midi.addEvent(juce::MidiMessage::noteOn(1, transposeKey, juce::uint8(100)), 0);
            long allocations;
            {
                composertest::AllocationGuard guard;
                p->processBlock(audio, midi);
                allocations = guard.count();
            }
            check(allocations == 0, "a phrase in another tuning allocates on the audio thread");
            for (const auto event : midi) {
                const auto m = event.getMessage();
                if (m.isPitchWheel())
                    bend = m.getPitchWheelValue();
                else if (m.isNoteOn() && int(heard.size()) < notes) {
                    check(m.getChannel() == 1, "a melody in another tuning left its bend channel");
                    heard.push_back({m.getNoteNumber(), (bend - 8192) * 200.0 / 8192.0});
                }
            }
        }
        check(int(heard.size()) == notes, "a phrase in another tuning did not play");
        return heard;
    };
    // Cents above C3 (MIDI 48), the base of both phrases, as the sounding key and bend.
    const auto sounds = [](const Sounded& heard, double cents) {
        const int key = 48 + int(std::lround(cents / 100.0));
        return heard.key == key && std::abs(heard.cents - (cents - 100.0 * (key - 48))) < 0.05;
    };
    const auto step19 = [](int degree) { return degree * 1200.0 / 19; };
    composer::Clip edo19;
    edo19.tuning = pitch::edo(19);
    edo19.baseHz = 130.8127826503;
    edo19.length = 4;
    const int degrees[]{0, 3, 19, 11};
    for (int i = 0; i < 4; ++i)
        edo19.notes[size_t(edo19.count++)] = {double(i), 0.5, degrees[i], 100};
    const auto plain = perform(edo19, -1, 4);
    for (int i = 0; i < 4; ++i)
        check(sounds(plain[size_t(i)], step19(degrees[i])), "a 19-EDO degree did not sound as its key plus bend");
    const auto moved = perform(edo19, 63, 4);
    for (int i = 0; i < 4; ++i)
        check(sounds(moved[size_t(i)], step19(degrees[i] + 3)), "key 63 did not move a 19-EDO phrase by three steps");
    composer::Clip just;
    std::string error;
    check(pitch::parseRatios("1/1 9/8 5/4 3/2", just.tuning, error), "ratio tuning");
    just.baseHz = 130.8127826503;
    just.length = 2;
    just.notes[size_t(just.count++)] = {0.0, 0.5, 0, 100};
    just.notes[size_t(just.count++)] = {1.0, 0.5, 1, 100};
    // Two steps multiply by 5/4. Shifting the index instead would turn 9/8 into 3/2.
    const auto ratio = perform(just, 62, 2);
    check(sounds(ratio[0], 1200 * std::log2(5.0 / 4)) && sounds(ratio[1], 1200 * std::log2(45.0 / 32)),
          "a ratio tuning was transposed by index instead of by the step's ratio");

    // Fit to scale pulls a phrase to the scale of its tuning, also after a key moved it (stage 1).
    const auto fitTo = [](const pitch::Tuning& tuning, const char* degrees, int tonic) {
        return [=](Processor& p) {
            auto s = p.microtonalSettings();
            s.tuning = tuning;
            s.baseHz = 130.8127826503;
            std::string message;
            check(microtonal::setDegreePalette(s, degrees, message), "fit palette");
            s.tonic = tonic;
            check(p.setMicrotonalSettings(s).wasOk(), "fit settings");
            p.parameters.getParameter("snap")->setValueNotifyingHost(1);
        };
    };
    const char* major19 = "0 3 6 8 11 14 17";
    const auto raised = perform(edo19, 61, 4, fitTo(pitch::edo(19), major19, 0));
    for (int i = 0; i < 4; ++i)
        check(sounds(raised[size_t(i)], step19(degrees[i])),
              "Fit to scale did not pull a 19-EDO phrase moved by one step back to its scale");
    const int onTonic[]{0, 2, 19, 10};
    const auto shifted = perform(edo19, -1, 4, fitTo(pitch::edo(19), major19, 2));
    for (int i = 0; i < 4; ++i)
        check(sounds(shifted[size_t(i)], step19(onTonic[i])), "Fit to scale ignored the tonic of the scale");
    const auto other = perform(edo19, 61, 4, fitTo(pitch::edo(31), "0 5 10 13 18 23 28", 0));
    for (int i = 0; i < 4; ++i)
        check(sounds(other[size_t(i)], step19(degrees[i] + 1)),
              "Fit to scale moved a phrase to the scale of another tuning");
    {
        // Export shapes the melody as playback does.
        auto p = std::make_unique<Processor>();
        fitTo(pitch::edo(19), major19, 0)(*p);
        auto off = edo19;
        for (int i = 0; i < off.count; ++i)
            ++off.notes[size_t(i)].pitch;
        p->setClip(2, off);
        p->selectClip(2);
        const auto file = juce::File::getSpecialLocation(juce::File::tempDirectory)
                              .getNonexistentChildFile("fit-to-scale-test", ".mid", false);
        check(p->exportMidi(file).wasOk(), "tuned export with Fit to scale failed");
        juce::MidiFile exported;
        juce::FileInputStream input(file);
        check(exported.readFrom(input), "tuned export unreadable");
        std::vector<Sounded> heard;
        int bend = 8192;
        for (int t = 0; t < exported.getNumTracks(); ++t)
            for (int i = 0; i < exported.getTrack(t)->getNumEvents(); ++i) {
                const auto& m = exported.getTrack(t)->getEventPointer(i)->message;
                if (m.isPitchWheel())
                    bend = m.getPitchWheelValue();
                else if (m.isNoteOn())
                    heard.push_back({m.getNoteNumber(), (bend - 8192) * 200.0 / 8192.0});
            }
        file.deleteFile();
        check(heard.size() == 4, "tuned export lost notes");
        for (int i = 0; i < 4 && i < int(heard.size()); ++i)
            check(sounds(heard[size_t(i)], step19(degrees[i])), "Fit to scale did not shape the tuned export");
    }

    auto p = std::make_unique<Processor>();
    p->prepareToPlay(48000, 32);
    p->setClip(0, edo19);
    p->selectClip(0);
    p->parameters.getParameter("capturePhrase")->setValueNotifyingHost(1);
    Head head;
    p->setPlayHead(&head);
    const auto play = [&](int key, int velocity, double beat) {
        head.ppq = beat;
        juce::AudioBuffer<float> audio(2, 32);
        juce::MidiBuffer midi;
        midi.addEvent(velocity ? juce::MidiMessage::noteOn(1, key, juce::uint8(velocity))
                               : juce::MidiMessage::noteOff(1, key),
                      0);
        p->processBlock(audio, midi);
    };
    play(60, 100, 4.0);
    play(60, 0, 4.5);
    play(50, 100, 5.0);
    play(50, 0, 5.5);
    play(79, 100, 6.0);
    play(79, 0, 6.5);
    p->finishCapture();
    const auto captured = p->selectedClip();
    check(captured.tuning.divisions == 19 && captured.baseHz == edo19.baseHz && captured.count == 2 &&
              captured.notes[0].pitch == 0 && captured.notes[1].pitch == 19 &&
              std::abs(captured.notes[1].start - 2.0) < 1e-3,
          "capture into a 19-EDO phrase did not read key 60 + k as degree k");
    p->parameters.getParameter("capturePhrase")->setValueNotifyingHost(0);
    p->setPlayHead(nullptr);
}
// The header's System selector replaces the Microtonal tab: 12-TET shows the Western pages and any
// other tuning the module's page. A migrated session offers its other bank through Swap and Delete.
void testSystemSelectorAndArchive() {
    auto p = std::make_unique<Processor>();
    std::unique_ptr<juce::AudioProcessorEditor> base(p->createEditor());
    auto* editor = dynamic_cast<GeneticVSTComposerJUCEAudioProcessorEditor*>(base.get());
    editor->setVisible(true);
    editor->refreshDisplay();
    auto* system = dynamic_cast<juce::ComboBox*>(find(*editor, "system-selector"));
    auto* compose = find(*editor, "compose-main-tab");
    auto* tuning = find(*editor, "tuning-details");
    auto* rule = find(*editor, "pitch-rule");
    auto* consonance = find(*editor, "character-consonance");
    check(system && compose && system->isVisible() && system->getSelectedId() == 1 && !p->isTunedSystem() &&
              compose->isEnabled() && !find(*editor, "archive-notice")->isVisible() && tuning && rule &&
              consonance && !tuning->isVisible() && !rule->isVisible() && !consonance->isVisible(),
          "the System selector did not start in 12-TET");
    system->setSelectedId(119, juce::sendNotificationSync);
    editor->refreshDisplay();
    // Melody stays the page: the module of 19-EDO supplies its pitch controls.
    check(p->isTunedSystem() && !p->isMicrotonalMode() && p->microtonalTuning().divisions == 19 &&
              !p->microtonalTuning().rational && system->isVisible() && system->getSelectedId() == 119 &&
              !compose->isEnabled() && tuning->isVisible() && rule->isVisible() && consonance->isVisible(),
          "choosing 19-EDO did not give Melody the pitch controls of 19-EDO");
    system->setSelectedId(1, juce::sendNotificationSync);
    editor->refreshDisplay();
    check(!p->isTunedSystem() && system->getSelectedId() == 1 && compose->isEnabled() && !tuning->isVisible(),
          "choosing 12-TET did not return to the Western pages");

    // A version-8 session saved in the microtonal workspace, with the user's own phrase in the
    // conventional bank too. An untouched factory bank would not be archived.
    composer::Clip own;
    own.length = 4;
    own.notes[size_t(own.count++)] = {0.0, 2.0, 64, 90};
    p->setClip(0, own);
    auto session = state(*p);
    session.setProperty("version", 8, nullptr);
    auto workspace = session.getChildWithName("MicrotonalWorkspace");
    workspace.setProperty("version", 1, nullptr);
    workspace.setProperty("active", true, nullptr);
    workspace.removeChild(workspace.getChildWithName("ChordSettings"), nullptr);
    microtonal::Clip phrase;
    phrase.length = 4;
    phrase.notes[size_t(phrase.count++)] = {0.0, 1.0, 3, 100};
    workspace.addChild(legacyMicroClip(phrase, "Sequence"), -1, nullptr);
    const auto western = p->bankSnapshot();
    restore(*p, session);
    editor->refreshDisplay();
    auto* notice = find(*editor, "archive-notice");
    auto* swap = dynamic_cast<juce::Button*>(find(*editor, "archive-swap"));
    auto* drop = dynamic_cast<juce::Button*>(find(*editor, "archive-delete"));
    check(p->hasArchivedBank() && !p->bankSnapshot()[0].standardTuning(), "the migration did not archive the other bank");
    check(notice->isVisible() && swap->isVisible() && drop->isVisible(), "a migrated session did not offer its other bank");
    // The selector shows the system of the next generation, the one the session's settings name.
    check(p->isTunedSystem() && system->getSelectedId() == 100 + p->microtonalTuning().divisions,
          "the System selector did not follow the restored session");
    swap->onClick();
    check(p->hasArchivedBank() && composer::samePlayback(p->bankSnapshot()[0], western[0]),
          "Swap did not bring the archived bank in");
    swap->onClick();
    check(!p->bankSnapshot()[0].standardTuning(), "a second Swap did not restore the migrated bank");
    drop->onClick();
    editor->refreshDisplay();
    check(!p->hasArchivedBank() && !notice->isVisible() && !swap->isVisible(), "Delete left the archived bank");
    p->undo();
    editor->refreshDisplay();
    check(p->hasArchivedBank() && notice->isVisible(), "Undo did not bring the archived bank back");
}
// Tonic and Scale on the Melody page of another tuning (stage 1, step 3).
void testTonicAndScale(Processor& p, GeneticVSTComposerJUCEAudioProcessorEditor& editor, juce::ComboBox& scaleBox,
                       juce::ComboBox& tonicBox, juce::ComboBox& systemSelector, const juce::File& screenshots) {
    const auto choose = [&](juce::ComboBox& box, const juce::String& text) {
        for (int i = 0; i < box.getNumItems(); ++i)
            if (box.getItemText(i) == text) {
                box.setSelectedId(box.getItemId(i), juce::sendNotificationSync);
                editor.refreshDisplay();
                return true;
            }
        return false;
    };
    const auto palette = [&] { return microtonal::degreePaletteText(p.microtonalSnapshot().settings); };
    check(choose(scaleBox, "Natural minor") && palette() == "0 3 5 8 11 13 16" &&
              p.microtonalScale() == "western:1" && scaleBox.getText() == "Natural minor",
          "choosing a scale did not set the palette of its tuning");
    check(choose(tonicBox, "D") && p.microtonalSnapshot().settings.tonic == 3 && palette() == "0 3 5 8 11 13 16" &&
              p.microtonalScale() == "western:1" && scaleBox.getText() == "Natural minor",
          "choosing a tonic changed the scale");
    // Saved and restored with the session.
    juce::MemoryBlock state;
    p.getStateInformation(state);
    {
        auto restored = std::make_unique<Processor>();
        restored->setStateInformation(state.getData(), int(state.getSize()));
        const auto s = restored->microtonalSnapshot().settings;
        check(s.tonic == 3 && restored->microtonalScale() == "western:1" &&
                  microtonal::degreePaletteText(s) == "0 3 5 8 11 13 16",
              "tonic or scale lost in the saved session");
    }
    // Another EDO keeps the scale and the tonic's pitch: D natural minor in 31-EDO.
    systemSelector.setSelectedId(131, juce::sendNotificationSync);
    editor.refreshDisplay();
    check(p.microtonalSnapshot().settings.tuning.divisions == 31 && p.microtonalSnapshot().settings.tonic == 5 &&
              palette() == "0 5 8 13 18 21 26" && p.microtonalScale() == "western:1" &&
              scaleBox.getText() == "Natural minor" && tonicBox.getText() == "D",
          "a new EDO lost the scale or the tonic");
    if (screenshots != juce::File()) {
        // Note names on the roll (D11): a bank in D natural minor of 31-EDO under Scale and tonic, in
        // both languages and sizes. Undo returns the bank, so later checks see the same document.
        auto s = p.microtonalSnapshot().settings;
        const auto rule = s.grammar;
        s.grammar = microtonal::PitchGrammar::scaleTonic;
        check(p.setMicrotonalSettings(s).wasOk(), "rule of the names snapshot");
        p.generateMicrotonal(false);
        await(p);
        const int language = p.interfaceLanguageIndex();
        const juce::Point<int> size{editor.getWidth(), editor.getHeight()};
        for (int shownLanguage : {0, 1}) {
            p.setInterfaceLanguage(shownLanguage);
            for (const auto shownSize : {juce::Point<int>{1180, 900}, juce::Point<int>{870, 630}}) {
                editor.setSize(shownSize.x, shownSize.y);
                editor.refreshDisplay();
                screenshots.createDirectory();
                juce::FileOutputStream out(screenshots.getChildFile(
                    juce::String("microtonal-names-") + (shownLanguage ? "pl" : "en") +
                    (shownSize.x == 870 ? "-compact.png" : ".png")));
                out.setPosition(0);
                out.truncate();
                check(juce::PNGImageFormat().writeImageToStream(
                          editor.createComponentSnapshot(editor.getLocalBounds()), out),
                      "could not save the names snapshot");
            }
        }
        p.setInterfaceLanguage(language);
        editor.setSize(size.x, size.y);
        p.undo();
        s.grammar = rule;
        check(p.setMicrotonalSettings(s).wasOk(), "restoring the rule after the names snapshot");
        editor.refreshDisplay();
    }
    // A scale with two step sizes that 12-TET does not have.
    bool mos = false;
    for (int i = 0; i < scaleBox.getNumItems() && !mos; ++i)
        if (scaleBox.getItemText(i).startsWith("Oneirotonic")) {
            const auto text = scaleBox.getItemText(i);
            scaleBox.setSelectedId(scaleBox.getItemId(i), juce::sendNotificationSync);
            editor.refreshDisplay();
            mos = p.microtonalScale().rfind("mos:", 0) == 0 && scaleBox.getText() == text &&
                  p.microtonalSnapshot().settings.paletteCount == 8;
        }
    check(mos, "31-EDO did not offer an oneirotonic scale");
    // Degrees typed on the Tuning / MIDI page are custom degrees on the same tonic.
    auto* degrees = dynamic_cast<juce::TextEditor*>(find(editor, "degree-palette"));
    degrees->setText("0 4 9 13", false);
    dynamic_cast<juce::Button*>(find(editor, "apply-degree-palette"))->onClick();
    editor.refreshDisplay();
    check(p.microtonalScale().empty() && scaleBox.getText() == "Custom degrees" &&
              p.microtonalSnapshot().settings.tonic == 5,
          "typed degrees did not become custom degrees");
    check(choose(scaleBox, "All degrees") && palette().empty() && p.microtonalScale() == "all",
          "All degrees did not clear the palette");
    systemSelector.setSelectedId(119, juce::sendNotificationSync);
    editor.refreshDisplay();
    check(choose(tonicBox, "C") && p.microtonalSnapshot().settings.tonic == 0, "tonic did not return to C");
}

void runMicrotonalLabTests(const juce::File& screenshots) {
    testCopyMelodyToUnequalTuning();
    testSystemSelectorAndArchive();
    testTunedPhraseInMainPlayer();
    testWesternToolsRefuseOtherTunings();
    testMicrotonalLiveSwitching();
    testLivePairEligibility();
    testLivePairRejectsUnplayableSwing();
    testMicrotonalMidiPads();
    {
        auto paletteProcessor = std::make_unique<Processor>();
        auto settings = paletteProcessor->microtonalSnapshot().settings;
        settings.tuning.divisions = 19;
        settings.grammar = microtonal::PitchGrammar::scaleSteps;
        std::string error;
        check(microtonal::setDegreePalette(settings, "0 3 6 8 11 14 17", error) &&
                  paletteProcessor->setMicrotonalSettings(settings).wasOk(), "degree palette settings");
        const auto savedPalette = state(*paletteProcessor);
        settings.paletteCount = 0;
        settings.grammar = microtonal::PitchGrammar::harmonicSeries;
        paletteProcessor->setMicrotonalSettings(settings);
        restore(*paletteProcessor, savedPalette);
        const auto restored = paletteProcessor->microtonalSnapshot().settings;
        check(microtonal::degreePaletteText(restored) == "0 3 6 8 11 14 17" &&
                  restored.grammar == microtonal::PitchGrammar::scaleSteps,
              "degree palette or pitch grammar was lost on host-state restore");
        auto invalidPalette = savedPalette.createCopy();
        invalidPalette.getChildWithName("MicrotonalWorkspace").getChildWithName("Settings")
            .setProperty("degrees", "0 19", nullptr);
        restore(*paletteProcessor, invalidPalette);
        check(state(*paletteProcessor).isEquivalentTo(savedPalette), "invalid degree palette partially changed the document");
        auto invalidGrammar = savedPalette.createCopy();
        invalidGrammar.getChildWithName("MicrotonalWorkspace").getChildWithName("Settings")
            .setProperty("pitchGrammar", "bogus", nullptr);
        restore(*paletteProcessor, invalidGrammar);
        check(state(*paletteProcessor).isEquivalentTo(savedPalette),
              "invalid pitch grammar partially changed the document");
        auto legacyPalette = savedPalette.createCopy();
        legacyPalette.getChildWithName("MicrotonalWorkspace").getChildWithName("Settings").removeProperty("degrees", nullptr);
        legacyPalette.getChildWithName("MicrotonalWorkspace").getChildWithName("Settings").removeProperty("pitchGrammar", nullptr);
        restore(*paletteProcessor, legacyPalette);
        check(paletteProcessor->microtonalSnapshot().settings.paletteCount == 0 &&
                  paletteProcessor->microtonalSnapshot().settings.grammar == microtonal::PitchGrammar::ratioAffinity,
              "older microtonal state did not restore the complete pitch space and ratio objective");
    }
    {
        auto hostDriven = std::make_unique<Processor>();
        auto s = hostDriven->microtonalSnapshot().settings;
        s.population = 16;
        s.generations = 1;
        hostDriven->setMicrotonalSettings(s);
        hostDriven->prepareToPlay(48000, 128);
        hostDriven->setMicrotonalMode(true);
        Head head;
        head.playing = false;
        head.numerator = 5;
        head.denominator = 8;
        hostDriven->setPlayHead(&head);
        juce::AudioBuffer<float> audio(2, 128);
        juce::MidiBuffer midi;
        hostDriven->processBlock(audio, midi);
        hostDriven->generateMicrotonal(false); // No message-thread meter update in between.
        await(*hostDriven);
        const auto clip = hostDriven->microtonalSnapshot().clip;
        check(clip.numerator == 5 && clip.denominator == 8 && clip.length == 10,
              "Generate did not use the latest host meter and four-bar default in the Lab");
        hostDriven->setPlayHead(nullptr);
    }
    testMicrotonalHarmonyWorkflow();
    auto p = std::make_unique<Processor>();
    p->prepareToPlay(48000, 128);
    check(p->setCustomHarmony("Cm:4 Fm:4").wasOk(), "micro isolation harmony setup");
    const auto before = state(*p);
    const auto revision = p->documentRevision();
    auto s = p->microtonalSnapshot().settings;
    s.population = 16;
    s.generations = 8;
    s.beats = 4;
    s.tuning.divisions = 7;
    check(p->setMicrotonalSettings(s).wasOk(), "micro settings rejected");
    p->setMicrotonalMode(true);
    p->generateMicrotonal(false);
    await(*p);
    const auto generated = p->microtonalSnapshot();
    check(generated.clip.count > 0 && generated.clip.tuning.divisions == 7,
          "independent worker generated no EDO clip");
    p->generateMicrotonal(true);
    await(*p);
    check(p->microtonalSnapshot().stats.best.total + 1e-10 >= microtonal::evaluate(generated.clip, s).total,
          "worker evolution lost parent elite");
    const auto after = state(*p);
    check(samePitchParameters(before, after), "micro mode changed the 12-TET module's pitch settings");
    // One bank: the new phrases are in 7-EDO. The 12-TET chord sequence stays untouched.
    for (const auto& clip : p->bankSnapshot())
        check(clip.favourite || clip.tuning.divisions == 7, "micro generation left a 12-TET phrase unpinned");
    check(before.getChildWithName("ChordVoicing").isEquivalentTo(after.getChildWithName("ChordVoicing")) &&
              before.getProperty("harmony") == after.getProperty("harmony") && revision != p->documentRevision(),
          "micro generation changed the 12-TET chords or skipped the document history");

    // Inject a known exact 7-EDO phrase into the selected slot, stored as degrees.
    auto saved = after.createCopy();
    auto sequence = clipNode(saved, int(saved.getProperty("selected")));
    for (int i = sequence.getNumChildren() - 1; i >= 0; --i)
        if (sequence.getChild(i).hasType("Note"))
            sequence.removeChild(i, nullptr);
    for (int i = 0; i < 4; ++i)
        sequence.addChild(juce::ValueTree("Note", {{"start", double(i)},
                                                   {"duration", 0.75},
                                                   {"pitch", i},
                                                   {"velocity", 100},
                                                   {"locked", false}}),
                          -1, nullptr);
    restore(*p, saved);
    const auto exact = p->microtonalSnapshot().clip;
    check(exact.count == 4 && exact.notes[1].pitch == 1 && p->isTunedSystem(),
          "micro host-state round trip");
    juce::AudioBuffer<float> audio(2, 128);
    juce::MidiBuffer midi;
    midi.ensureSize(65536);
    // Consume the restore's panic before starting playback.
    p->processBlock(audio, midi);
    midi.clear();
    p->startMicrotonalAudition();
    double signal = 0;
    float previousSample = 0;
    std::vector<double> crossings;
    int noteOns = 0, noteOffs = 0, lastBend = 8192;
    for (int block = 0; block < 740; ++block) {
        midi.clear();
        if (block == 20)
            midi.addEvent(juce::MidiMessage::noteOn(1, 72, juce::uint8(100)), 10);
        long allocations;
        {
            composertest::AllocationGuard guard;
            p->processBlock(audio, midi);
            allocations = guard.count();
        }
        check(allocations == 0, "micro playback allocates on the audio thread");
        for (const auto event : midi) {
            const auto m = event.getMessage();
            if (m.isPitchWheel())
                lastBend = m.getPitchWheelValue();
            if (m.isNoteOff())
                ++noteOffs;
            if (m.isNoteOn()) {
                check(noteOns < 4, "conventional MIDI trigger affected micro playback");
                const double actual =
                    440 * std::exp2((m.getNoteNumber() - 69 + (lastBend - 8192) * 2.0 / 8192) / 12.0);
                const double expected = microtonal::frequency(exact, exact.notes[size_t(noteOns)].pitch);
                check(std::abs(1200 * std::log2(actual / expected)) < 0.025,
                      "7-EDO output rounded to semitones or whole cents");
                ++noteOns;
            }
        }
        for (int i = 0; i < 128; ++i) {
            const float value = audio.getSample(0, i);
            const int elapsed = block * 128 + i;
            if (elapsed >= 30000 && elapsed <= 40000 && previousSample < 0 && value >= 0)
                crossings.push_back(elapsed - value / (value - previousSample));
            previousSample = value;
            signal += std::abs(value);
        }
    }
    check(noteOns == 4 && noteOffs == 4 && signal > 1, "micro playback notes, lifetimes or internal sound");
    check(crossings.size() >= 20 &&
              std::abs((crossings.size() - 1) * 48000.0 / (crossings.back() - crossings.front()) -
                       microtonal::frequency(exact, 1)) < 0.02,
          "internal monitor detuned an exact EDO frequency");
    check(p->selectedIndex() == int(before.getProperty("selected")), "micro input switched melody variation");
    const auto file = juce::File::getSpecialLocation(juce::File::tempDirectory)
                          .getNonexistentChildFile("micro-lab-test", ".mid", false);
    for (bool mpe : {false, true}) {
        s = p->microtonalSnapshot().settings;
        s.mpe = mpe;
        p->setMicrotonalSettings(s);
        check(p->exportMicrotonalMidi(file).wasOk(), "micro MIDI export failed");
        juce::MidiFile exported;
        juce::FileInputStream input(file);
        check(exported.readFrom(input) && exported.getNumTracks() == 1, "micro exported MIDI unreadable");
        int ons = 0;
        std::array<int, 17> bends{};
        bends.fill(8192);
        for (int i = 0; i < exported.getTrack(0)->getNumEvents(); ++i) {
            const auto& m = exported.getTrack(0)->getEventPointer(i)->message;
            if (m.isPitchWheel())
                bends[size_t(m.getChannel())] = m.getPitchWheelValue();
            if (m.isNoteOn()) {
                check(m.getChannel() == (mpe ? 2 + ons % 15 : 1), "micro export channel encoding");
                const double pitch =
                    m.getNoteNumber() + (bends[size_t(m.getChannel())] - 8192) * (mpe ? 48.0 : 2.0) / 8192;
                const double frequency = 440 * std::exp2((pitch - 69) / 12);
                check(std::abs(1200 * std::log2(frequency / microtonal::frequency(exact, ons))) <
                          (mpe ? 0.59 : 0.025),
                      "micro export frequency");
                ++ons;
            }
        }
        check(ons == 4, "micro export lost notes");
    }
    file.deleteFile();
    // Live MPE must release before returning to the ordinary, independent melody path.
    p->panic();
    midi.clear();
    p->processBlock(audio, midi);
    p->startMicrotonalAudition();
    midi.clear();
    p->processBlock(audio, midi);
    bool member = false;
    for (const auto e : midi)
        member |= e.getMessage().isNoteOn() && e.getMessage().getChannel() >= 2;
    check(member, "micro MPE did not use member channels");
    p->setMicrotonalMode(false);
    midi.clear();
    p->processBlock(audio, midi);
    bool released = false;
    for (const auto e : midi)
        released |= e.getMessage().isNoteOff() && e.getMessage().getChannel() >= 2;
    check(released, "leaving micro mode left MPE notes sounding");
    // One bank: the main player sounds the selected 7-EDO phrase on MPE member channels, as chosen,
    // and a 12-TET phrase on the plain melody channel.
    p->setPreview(true);
    midi.clear();
    p->processBlock(audio, midi);
    bool tunedMember = false;
    for (const auto e : midi)
        tunedMember |= e.getMessage().isNoteOn() && e.getMessage().getChannel() >= 2;
    check(tunedMember, "the main player ignored the MPE choice for a 7-EDO phrase");
    composer::Clip western;
    western.length = 4;
    western.notes[size_t(western.count++)] = {0.0, 1.0, 60, 100};
    p->setClip(p->selectedIndex(), western);
    midi.clear();
    p->processBlock(audio, midi);
    bool plain = false;
    for (const auto e : midi)
        if (e.getMessage().isNoteOn()) {
            plain = true;
            check(e.getMessage().getChannel() == 1, "melody output stayed microtonal");
        }
    check(plain, "the 12-TET phrase did not play after the 7-EDO phrase");

    restore(*p, saved);
    // The duet's player follows the DAW like the main player.
    p->setMicrotonalMode(true);
    midi.clear();
    p->processBlock(audio, midi);
    Head head;
    head.playing = false;
    p->setPlayHead(&head);
    s = p->microtonalSnapshot().settings;
    s.followHost = true;
    p->setMicrotonalSettings(s);
    midi.clear();
    p->processBlock(audio, midi);
    head.playing = true;
    head.ppq = 0;
    midi.clear();
    p->processBlock(audio, midi);
    check(p->isPlaying(), "micro Follow DAW did not start");
    head.ppq = 2;
    midi.clear();
    p->processBlock(audio, midi);
    bool chased = false;
    for (const auto e : midi)
        chased |= e.getMessage().isNoteOn();
    check(chased, "micro Follow DAW did not chase a seek to an onset");
    head.ppq = 1.25;
    midi.clear();
    p->processBlock(audio, midi);
    bool sustained = false;
    for (const auto e : midi)
        sustained |= e.getMessage().isNoteOn();
    check(sustained, "micro Follow DAW did not chase a seek inside a sounding note");
    head.playing = false;
    midi.clear();
    p->processBlock(audio, midi);
    check(!p->isPlaying(), "micro Follow DAW did not stop");
    head.playing = true;
    head.ppq = 0;
    midi.clear();
    p->processBlock(audio, midi);
    p->stopMicrotonalAudition();
    for (int i = 0; i < 3; ++i) {
        midi.clear();
        p->processBlock(audio, midi);
    }
    check(!p->isPlaying() && p->microtonalSnapshot().settings.followHost,
          "micro Stop resumed during the same host run or changed the saved Follow DAW setting");
    head.playing = false;
    midi.clear();
    p->processBlock(audio, midi);
    head.playing = true;
    midi.clear();
    p->processBlock(audio, midi);
    check(p->isPlaying(), "a new host start did not re-arm micro playback after local Stop");
    p->setPlayHead(nullptr);
    p->processBlock(audio, midi);
    restore(*p, saved);
    const auto validState = state(*p);
    auto bad = validState.createCopy();
    clipNode(bad, int(bad.getProperty("selected"))).getChildWithName("PitchSpace").setProperty("divisions", 9999, nullptr);
    restore(*p, bad);
    check(state(*p).isEquivalentTo(validState), "invalid micro state partially replaced the document");
    // A version-1 workspace (one sequence, no bank) from before the single bank migrates into slot 0.
    auto laboratory = validState.createCopy();
    laboratory.setProperty("version", 8, nullptr);
    auto workspaceV1 = laboratory.getChildWithName("MicrotonalWorkspace");
    workspaceV1.setProperty("version", 1, nullptr);
    workspaceV1.setProperty("active", true, nullptr);
    workspaceV1.removeChild(workspaceV1.getChildWithName("ChordSettings"), nullptr);
    workspaceV1.addChild(legacyMicroClip(exact, "Sequence"), -1, nullptr);
    restore(*p, laboratory);
    // The conventional bank of that session held phrases and chords, so it is archived (D3).
    check(p->microtonalSnapshot().selected == 0 &&
              p->microtonalSnapshot().variations[0].count == exact.count &&
              p->microtonalSnapshot().chords.count == 0 && p->hasArchivedBank() && p->customHarmonyText().isEmpty(),
          "version-1 laboratory did not migrate into the variation bank");
    auto legacy = validState.createCopy();
    legacy.removeChild(legacy.getChildWithName("MicrotonalWorkspace"), nullptr);
    restore(*p, legacy);
    // The module's own settings return to their defaults; the shared ones are parameters (D5).
    check(!p->isTunedSystem() && p->microtonalSnapshot().settings.octaves == microtonal::Settings{}.octaves &&
              p->microtonalSnapshot().settings.consonance == microtonal::Settings{}.consonance &&
              p->microtonalSnapshot().settings.bars != 0,
          "legacy session inherited micro workspace settings");

    // Melody in the session's tuning, its Tuning page and the Chords page, at both supported sizes.
    restore(*p, saved);
    std::unique_ptr<juce::AudioProcessorEditor> baseEditor(p->createEditor());
    auto* editor = dynamic_cast<GeneticVSTComposerJUCEAudioProcessorEditor*>(baseEditor.get());
    editor->setVisible(true);
    editor->refreshDisplay();
    auto* systemSelector = dynamic_cast<juce::ComboBox*>(find(*editor, "system-selector"));
    auto* rule = dynamic_cast<juce::ComboBox*>(find(*editor, "pitch-rule"));
    check(p->isTunedSystem() && !p->isMicrotonalMode() && systemSelector && systemSelector->getSelectedId() != 1 &&
              rule && rule->isVisible() && find(*editor, "tuning-details")->isVisible() &&
              find(*editor, "character-consonance")->isVisible(),
          "the restored 7-EDO session did not open Melody with the pitch controls of its tuning");
    // Shared controls leave the exact base frequency alone.
    dynamic_cast<juce::Slider*>(find(*editor, "character-density"))->setValue(0.61, juce::sendNotificationSync);
    editor->refreshDisplay();
    dynamic_cast<juce::Slider*>(find(*editor, "tuning-octaves"))->setValue(2, juce::sendNotificationSync);
    editor->refreshDisplay();
    check(p->microtonalSnapshot().settings.baseHz == exact.baseHz && p->microtonalSnapshot().settings.octaves == 2,
          "a tuning control rounded the exact base frequency or ignored the octave range");
    check(editor->keyPressed(juce::KeyPress('=', juce::ModifierKeys(), '=')) && p->selectedIndex() == 11,
          "number row did not select slot 12 in another tuning");
    check(editor->keyPressed(juce::KeyPress('1', juce::ModifierKeys(), '1')) && p->selectedIndex() == 0,
          "number row did not return to slot 1");
    const auto phrases = p->bankSnapshot();
    dynamic_cast<juce::Button*>(find(*editor, "tuning-details"))->onClick();
    editor->refreshDisplay();
    auto* preset = dynamic_cast<juce::ComboBox*>(find(*editor, "tuning-preset"));
    auto* scaleBox = dynamic_cast<juce::ComboBox*>(find(*editor, "tuned-scale"));
    auto* tonicBox = dynamic_cast<juce::ComboBox*>(find(*editor, "tuned-tonic"));
    auto* ratioEntry = dynamic_cast<juce::TextEditor*>(find(*editor, "tuning-ratios"));
    check(preset && scaleBox && tonicBox && ratioEntry && preset->isVisible() && scaleBox->isVisible() &&
              tonicBox->isVisible() && !ratioEntry->isVisible() && find(*editor, "tuning-divisions")->isVisible() &&
              find(*editor, "degree-palette")->isVisible(),
          "the Tuning page did not show the controls of an EDO");
    preset->setSelectedId(201, juce::sendNotificationSync);
    editor->refreshDisplay();
    check(rule->getSelectedId() == 2 && scaleBox->getText() == "Major" && tonicBox->getText() == "C" &&
              systemSelector->getSelectedId() == 119 &&
              microtonal::degreePaletteText(p->microtonalSnapshot().settings) == "0 3 6 8 11 14 17",
          "19-EDO starting point did not connect scale steps, the scale and the System selector");
    testTonicAndScale(*p, *editor, *scaleBox, *tonicBox, *systemSelector, screenshots);
    preset->setSelectedId(201, juce::sendNotificationSync);
    editor->refreshDisplay();
    preset->setSelectedId(204, juce::sendNotificationSync);
    editor->refreshDisplay();
    check(rule->getSelectedId() == 3 && ratioEntry->isVisible() && !find(*editor, "tuning-divisions")->isVisible() &&
              microtonal::ratioText(p->microtonalSnapshot().settings.tuning) == "1/1 5/4 3/2 7/4",
          "harmonic seventh starting point lost its tuning or rule");
    ratioEntry->setText("1/1 5/");
    preset->setSelectedId(8, juce::sendNotificationSync);
    editor->refreshDisplay();
    check(p->microtonalSnapshot().settings.tuning.divisions == 8 && !p->microtonalSnapshot().settings.tuning.rational,
          "choosing 8-EDO did not reach the next search");
    for (int i = 0; i < composer::slotCount; ++i)
        check(composer::samePlayback(phrases[size_t(i)], p->bankSnapshot()[size_t(i)]),
              "tuning controls relabelled existing notes");
    preset->setSelectedId(102, juce::sendNotificationSync);
    editor->refreshDisplay();
    check(ratioEntry->isVisible() && ratioEntry->getText() == "1/1 5/4 3/2 7/4" &&
              p->microtonalSnapshot().settings.tuning.rational,
          "returning to ratios lost the last applied tuning after an incomplete edit");
    ratioEntry->setText("1/1 9/8 5/4 4/3 3/2 5/3 15/8");
    dynamic_cast<juce::Button*>(find(*editor, "apply-tuning-ratios"))->onClick();
    editor->refreshDisplay();
    check(p->microtonalSnapshot().settings.tuning.rational && p->microtonalSnapshot().settings.tuning.divisions == 7,
          "ratio control did not apply exact ratios");
    auto shoot = [&](const juce::String& name) {
        if (screenshots == juce::File())
            return;
        screenshots.createDirectory();
        juce::FileOutputStream out(screenshots.getChildFile(name));
        out.setPosition(0);
        out.truncate();
        juce::PNGImageFormat().writeImageToStream(editor->createComponentSnapshot(editor->getLocalBounds()), out);
    };
    auto inside = [&](const char* id) {
        auto* component = find(*editor, id);
        return component && component->isVisible() &&
               editor->getLocalBounds().contains(editor->getLocalArea(component, component->getLocalBounds()));
    };
    for (const auto size : {juce::Point<int>{1180, 900}, juce::Point<int>{870, 630}}) {
        editor->setSize(size.x, size.y);
        editor->showWorkflowPage(5);
        editor->refreshDisplay();
        for (const char* id : {"tuning-preset", "tuning-ratios", "apply-tuning-ratios", "degree-palette"})
            check(inside(id), "Tuning page controls clipped at a supported editor size");
        shoot(size.x == 1180 ? "microtonal-tuning.png" : "microtonal-tuning-compact.png");
        editor->showWorkflowPage(-1);
        editor->refreshDisplay();
        for (const char* id : {"system-selector", "tuning-details", "tuned-tonic", "tuned-scale", "pitch-rule",
                               "character-consonance", "tuning-octaves", "tuning-base", "copy-melody", "main-play"})
            check(inside(id), "Melody controls of another tuning clipped at a supported editor size");
        shoot(size.x == 1180 ? "microtonal-melody.png" : "microtonal-melody-compact.png");
    }
    // A click on a note of a phrase in another tuning names its degree, cents, Hz and nearest ratio.
    PianoRoll* roll = nullptr;
    for (auto* child : editor->getChildren())
        if (auto* candidate = dynamic_cast<PianoRoll*>(child))
            roll = candidate;
    check(roll && p->selectedClip().count > 0 && !p->selectedClip().standardTuning(), "tuned roll fixture");
    for (int y = 30; roll->chosenNote() < 0 && y < roll->getHeight() - 30; y += 3)
        for (int x = 48; roll->chosenNote() < 0 && x < roll->getWidth(); x += 5) {
            const juce::Point<float> point{float(x), float(y)};
            const auto now = juce::Time::getCurrentTime();
            const juce::MouseEvent click(juce::Desktop::getInstance().getMainMouseSource(), point,
                                         juce::ModifierKeys::leftButtonModifier, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                                         static_cast<juce::Component*>(roll), static_cast<juce::Component*>(roll),
                                         now, point, now, 1, false);
            roll->mouseDown(click);
            roll->mouseUp(click);
        }
    check(roll->chosenNote() >= 0, "a note of a phrase in another tuning could not be selected");
    shoot("microtonal-note.png");
    p->setInterfaceLanguage(1);
    editor->setSize(1180, 900);
    editor->refreshDisplay();
    shoot("microtonal-melody-pl.png");
    check(dynamic_cast<juce::Button*>(find(*editor, "copy-melody"))->getButtonText() !=
              juce::String("Copy into this tuning"),
          "Melody in another tuning ignores Polish language");
    editor->showMicrotonalChords();
    editor->refreshDisplay();
    auto* selector = dynamic_cast<juce::ComboBox*>(find(*editor, "microtonalSystem"));
    check(selector && selector->isVisible() && selector->getParentComponent()->isVisible() &&
              dynamic_cast<juce::Button*>(find(*editor, "generateMicrotonalChords"))
                  ->getButtonText()
                  .contains(juce::String::fromUTF8("akordy")),
          "the Chords page of another tuning is missing or ignores Polish language");
    shoot("microtonal-chords-pl.png");
    auto* meter = dynamic_cast<juce::ComboBox*>(find(*editor, "microtonalMeter"));
    meter->setText("7/8", juce::sendNotificationSync);
    editor->refreshDisplay();
    dynamic_cast<juce::ComboBox*>(find(*editor, "microtonalBars"))
        ->setSelectedId(3, juce::sendNotificationSync);
    editor->refreshDisplay();
    dynamic_cast<juce::ComboBox*>(find(*editor, "microtonalGrouping"))
        ->setText("3+2+2", juce::sendNotificationSync);
    editor->refreshDisplay();
    // Meter, bars and grouping are shared with the Melody page (D5).
    check(p->microtonalSnapshot().settings.numerator == 7 &&
              p->microtonalSnapshot().settings.denominator == 8 &&
              !p->microtonalSnapshot().settings.hostMeter && p->microtonalSnapshot().settings.bars == 2 &&
              p->microtonalSnapshot().settings.groupCount == 3 && p->timeSignature().numerator == 7 &&
              p->phraseBarCount() == 2,
          "Chords UI did not commit the shared meter, bars and grouping");
    const bool followedBeforeTabChange = p->microtonalSnapshot().settings.followHost;
    check(p->microtonalSnapshot().settings.followHost == followedBeforeTabChange &&
              !editor->keyPressed(juce::KeyPress('2', juce::ModifierKeys(), '2')),
          "browsing chords changed transport or kept hidden variation shortcuts active");
    dynamic_cast<juce::TextButton*>(find(*editor, "generateMicrotonalChords"))->onClick();
    await(*p);
    editor->refreshDisplay();
    check(p->microtonalSnapshot().chords.count > 0 && p->microtonalSnapshot().chords.length == 7,
          "the Chords page did not generate its own sequence");
    dynamic_cast<juce::TextButton*>(find(*editor, "microtonalMelodyFromChords"))->onClick();
    await(*p);
    editor->refreshDisplay();
    check(p->microtonalSnapshot().clip.length == 7 && p->microtonalSnapshot().clip.tuning.rational,
          "melody-from-chords did not use the chord tuning and duration");
    p->setInterfaceLanguage(0);
    for (const auto size : {juce::Point<int>{1180, 900}, juce::Point<int>{870, 630}}) {
        editor->setSize(size.x, size.y);
        editor->refreshDisplay();
        for (const char* id : {"microtonalSystem", "microtonalGrammar", "generateMicrotonalChords",
                               "microtonalChordRhythm", "microtonalPlayTogether", "revoiceMicrotonalChords",
                               "playMicrotonal", "microtonalMidiPads", "system-selector", "microtonalTonic",
                               "microtonalScale", "microtonalRatios", "applyMicrotonalRatios"})
            check(inside(id), "chord controls clipped at a supported editor size");
        shoot(size.x == 1180 ? "microtonal-chords.png" : "microtonal-chords-compact.png");
    }
    {
        // D14 reserve: rule 3 in 13-EDO oneirotonic has no template chords and says so.
        const auto before = p->microtonalSnapshot().settings;
        auto reserve = before;
        reserve.tuning = pitch::edo(13);
        reserve.tonic = 0;
        reserve.grammar = microtonal::PitchGrammar::scaleTonic;
        std::string error;
        check(microtonal::setDegreePalette(reserve, "0 2 4 5 7 9 10 12", error) &&
                  p->setMicrotonalSettings(reserve).wasOk(),
              "reserve settings rejected");
        editor->refreshDisplay();
        const auto* hint = dynamic_cast<juce::Label*>(find(*editor, "microtonalPairHint"));
        check(hint && hint->getText().contains("too few template chords"),
              "the Chords page did not say that the chords stack every other degree");
        shoot("microtonal-chords-reserve.png");
        check(p->setMicrotonalSettings(before).wasOk(), "restoring settings after the reserve check");
        editor->refreshDisplay();
        check(!hint->getText().contains("template"), "the reserve note stayed for an older rule");
    }
    {
        // D9, D10 on the Chords page: Tonic and Scale lists in an EDO, the chord types of the tuning,
        // and a tuning change that keeps the scale and moves the tonic to the nearest degree.
        const auto before = p->microtonalSnapshot().settings;
        selector->setSelectedId(31, juce::sendNotificationSync);
        editor->refreshDisplay();
        auto* tonicList = dynamic_cast<juce::ComboBox*>(find(*editor, "microtonalTonic"));
        auto* scaleList = dynamic_cast<juce::ComboBox*>(find(*editor, "microtonalScale"));
        check(tonicList && scaleList && tonicList->isVisible() && scaleList->isVisible() &&
                  p->microtonalSnapshot().settings.tuning.divisions == 31 &&
                  !p->microtonalSnapshot().settings.tuning.rational,
              "the Chords page has no Tonic and Scale lists in 31-EDO");
        scaleList->setSelectedId(1, juce::sendNotificationSync);
        tonicList->setSelectedId(6, juce::sendNotificationSync);
        editor->refreshDisplay();
        auto s = p->microtonalSnapshot().settings;
        check(s.tonic == 5 && s.paletteCount == 7 && s.palette[2] == 10 && p->microtonalScale() == "western:0" &&
                  scaleList->getText() == "Major" && tonicList->getText() == "D",
              "the Chords page did not choose D major in 31-EDO");
        auto* types = dynamic_cast<juce::Label*>(find(*editor, "microtonalChordTypes"));
        check(types && types->getText().contains("maj ") && types->getText().contains("h7 ") &&
                  types->getTooltip().contains("harmonic seventh"),
              "the Chords page does not list the chord types of 31-EDO");
        const auto rule = s.grammar;
        if (screenshots != juce::File()) {
            // Named chords of Scale and tonic for the documentation; Undo below returns the chords.
            s.grammar = microtonal::PitchGrammar::scaleTonic;
            check(p->setMicrotonalSettings(s).wasOk(), "rule of the chords snapshot");
            dynamic_cast<juce::TextButton*>(find(*editor, "generateMicrotonalChords"))->onClick();
            await(*p);
        }
        for (const auto size : {juce::Point<int>{1180, 900}, juce::Point<int>{870, 630}}) {
            editor->setSize(size.x, size.y);
            editor->refreshDisplay();
            for (const char* id : {"microtonalTonic", "microtonalScale", "microtonalChordTypes"})
                check(inside(id), "Tonic, Scale or chord types clipped at a supported editor size");
            shoot(size.x == 1180 ? "microtonal-chords-scale.png" : "microtonal-chords-scale-compact.png");
        }
        if (screenshots != juce::File()) {
            p->undo();
            s.grammar = rule;
            check(p->setMicrotonalSettings(s).wasOk(), "restoring the rule after the chords snapshot");
            editor->refreshDisplay();
        }
        selector->setSelectedId(19, juce::sendNotificationSync);
        editor->refreshDisplay();
        s = p->microtonalSnapshot().settings;
        check(s.tuning.divisions == 19 && s.tonic == 3 && s.paletteCount == 7 && s.palette[2] == 6 &&
                  p->microtonalScale() == "western:0" && scaleList->getText() == "Major" &&
                  tonicList->getText() == "D",
              "a tuning change on the Chords page lost the scale or the tonic");
        check(p->setMicrotonalSettings(before).wasOk(), "restoring settings after the scale check");
        editor->refreshDisplay();
        // Exact ratios keep Tonic and Scale, as on Melody: the tonic of rule 3 is a ratio.
        check(tonicList->isVisible() && tonicList->getText() == "1/1" && scaleList->isVisible() &&
                  p->microtonalScale().empty(),
              "Tonic and Scale lists missing for exact ratios");
    }
    p->setInterfaceLanguage(1);
    testMicrotonalLiveView(*p, *editor, screenshots);
    systemSelector->setSelectedId(1, juce::sendNotificationSync);
    editor->refreshDisplay();
    check(!p->isTunedSystem() && !p->isMicrotonalMode() && !selector->getParentComponent()->isVisible() &&
              find(*editor, "compose-main-tab")->isEnabled(),
          "choosing 12-TET on the Chords page did not return to the Western Chords page");
    std::cout << "Microtonal lab: isolation, worker, state/migration, precise MIDI/audio, MPE cleanup, no "
                 "audio allocations and embedded UI passed.\n";
}
