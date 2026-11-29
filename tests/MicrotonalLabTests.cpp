#include "AllocationGuard.h"
#include "MicrotonalComposerPanel.h"
#include "PluginEditor.h"
#include <chrono>
#include <cmath>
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
    p->selectMicrotonalVariation(6);
    auto settings = p->microtonalSnapshot().settings;
    settings.baseHz = 220;
    settings.octaves = 2;
    std::string error;
    check(microtonal::parseRatios("1/1 9/8 5/4 3/2 7/4", settings.tuning, error) &&
              microtonal::setDegreePalette(settings, "0 2 3", error) && p->setMicrotonalSettings(settings).wasOk(),
          "could not configure unequal tuning for Melody copy");

    microtonal::Clip target;
    target.count = 1;
    target.notes[0] = {0, 1, 4, 72};
    p->setMicrotonalClip(target);
    p->pinMicrotonalVariation(6);
    auto expectProtected = [&] {
        const auto before = state(*p);
        check(p->copyMelodyToMicrotonal().failed() && before.isEquivalentTo(state(*p)),
              "copy overwrote a protected microtonal destination");
    };
    expectProtected();
    p->pinMicrotonalVariation(6);
    target.notes[0].locked = true;
    p->setMicrotonalClip(target);
    expectProtected();
    target.notes[0].locked = false;
    p->setMicrotonalClip(target);
    const auto before = state(*p);
    check(p->copyMelodyToMicrotonal().wasOk(), "copy to an editable microtonal slot failed");
    const auto copy = p->microtonalSnapshot().clip;
    check(copy.count == source.count && copy.seed == source.seed && copy.length == source.length &&
              copy.grid == source.grid && copy.numerator == 7 && copy.denominator == 8 &&
              copy.groupUnit == 8 && copy.groupCount == 3 && copy.groups == source.groups,
          "Melody copy lost meter, grouping, length, seed or grid");
    // The 9/8 is excluded. At 220 Hz, B3 is +200 cents, above the midpoint between
    // 1/1 and 5/4 (~193.16 cents); the same key bent down 30 cents lands below it.
    const double expectedHz[]{275, 220, 330, 550};
    for (int i = 0; i < copy.count; ++i) {
        const auto& converted = copy.notes[size_t(i)];
        const auto& original = source.notes[size_t(i)];
        check(std::abs(microtonal::frequency(copy, converted.degree) - expectedHz[i]) < 1e-8,
              "Melody copy chose a wrong frequency in an unequal ratio palette");
        check(converted.start == original.start && converted.duration == original.duration &&
                  converted.velocity == original.velocity && converted.locked == original.locked,
              "Melody copy changed timing, accents or locks");
    }
    auto expected = before.createCopy();
    auto updated = state(*p);
    const auto workspace = updated.getChildWithName("MicrotonalWorkspace");
    const auto variations = workspace.getChildWithName("Variations");
    const auto previousVariations = before.getChildWithName("MicrotonalWorkspace").getChildWithName("Variations");
    check(int(workspace.getProperty("selected")) == 6 &&
              int(variations.getChild(6).getChildWithName("Degree").getProperty("degree")) == 2,
          "Melody copy missed the selected bank slot");
    for (int i = 0; i < microtonal::slotCount; ++i)
        if (i != 6)
            check(variations.getChild(i).isEquivalentTo(previousVariations.getChild(i)),
                  "Melody copy changed another microtonal slot");
    expected.removeChild(expected.getChildWithName("MicrotonalWorkspace"), nullptr);
    updated.removeChild(workspace, nullptr);
    check(expected.isEquivalentTo(updated), "Melody copy changed the conventional bank or parameters");
    p->undoMicrotonal();
    check(before.isEquivalentTo(state(*p)), "one Undo did not restore the complete microtonal destination");
}
void testMicrotonalLiveSwitching() {
    auto p = std::make_unique<Processor>();
    p->prepareToPlay(8000, 256);
    auto settings = p->microtonalSnapshot().settings;
    settings.tempo = 240;
    settings.followHost = false;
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
    clip.notes[0].degree = 5;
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
    p->setMicrotonalSettings(settings);
    p->setMicrotonalMode(true);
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
    const auto savedMicro = saved.getChildWithName("MicrotonalWorkspace");
    check(int(savedMicro.getProperty("selected")) == 1 &&
              int(savedMicro.getChildWithName("Sequence").getChildWithName("Degree").getProperty("degree")) == 2,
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
    auto withChords = saved.createCopy();
    auto ws = withChords.getChildWithName("MicrotonalWorkspace");
    auto chords = ws.getChildWithName("Chords");
    chords.copyPropertiesAndChildrenFrom(ws.getChildWithName("Variations").getChild(0), nullptr);
    chords.setProperty("length", 0.5, nullptr);
    chords.setProperty("polyphonic", true, nullptr);
    auto voice = chords.getChildWithName("Degree");
    voice.setProperty("degree", 7, nullptr);
    voice.setProperty("duration", 0.5, nullptr);
    restore(*p, withChords);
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
    check(current.selected == 6 && current.variations[7].favourite && current.variations[7].count == 0 &&
              current.clip.count > 0 && current.chords.count > 0 && p->microtonalPairAvailability().wasOk() &&
              current.settings.swing == 0.21 && !current.settings.monitor && current.settings.midiPads &&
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
    check(p->setMicrotonalSettings(settings).wasOk() && p->microtonalSnapshot().settings.swing == 0.1,
          "a playable live swing adjustment was rejected");
    MicrotonalComposerPanel panel(*p);
    panel.setSize(1140, 746);
    p->setInterfaceLanguage(1);
    panel.refreshDisplay();
    dynamic_cast<juce::Button*>(find(panel, "microtonalRhythmTab"))->onClick();
    auto* swing = dynamic_cast<juce::Slider*>(find(panel, "microtonalSwing"));
    auto* feedback = dynamic_cast<juce::Label*>(find(panel, "microtonalFeedback"));
    check(swing && swing->isVisible() && feedback, "missing swing control or feedback");
    swing->setValue(0.2, juce::sendNotificationSync);
    check(std::abs(swing->getValue() - 0.1) < 1e-8 && feedback->getText().contains("0,001") &&
              p->isPlaying(), "swing control failed to restore the playing value and explain the rejected change");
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
    const auto pinned = state(*p)
                            .getChildWithName("MicrotonalWorkspace")
                            .getChildWithName("Variations")
                            .getChild(4)
                            .createCopy();
    p->generateMicrotonal(false);
    await(*p);
    check(pinned.isEquivalentTo(
              state(*p).getChildWithName("MicrotonalWorkspace").getChildWithName("Variations").getChild(4)),
          "micro regeneration replaced a pinned variation");
    auto chordSettings = p->microtonalSnapshot().chordSettings;
    chordSettings.rhythm = 2;
    p->setMicrotonalChordSettings(chordSettings);
    const auto melodyBefore =
        state(*p).getChildWithName("MicrotonalWorkspace").getChildWithName("Variations").createCopy();
    p->generateMicrotonalChords();
    await(*p);
    auto snapshot = p->microtonalSnapshot();
    check(snapshot.chords.polyphonic && snapshot.chords.count == 18 && snapshot.chords.length == 7,
          "micro chord worker did not respect meter and grouping");
    check(melodyBefore.isEquivalentTo(
              state(*p).getChildWithName("MicrotonalWorkspace").getChildWithName("Variations")),
          "chord-only generation changed melody variations");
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
    check(saved.getChildWithName("Parameters").isEquivalentTo(conventional.getChildWithName("Parameters")),
          "micro harmony changed conventional parameters");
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
    for (int i = 0; i < conventional.getNumChildren(); ++i)
        if (conventional.getChild(i).hasType("Clip"))
            check(conventional.getChild(i).isEquivalentTo(saved.getChild(i)),
                  "micro harmony changed conventional melody bank");
    // Near pitches may share a MIDI key; each simultaneous voice still owns its channel.
    auto polyState = saved.createCopy();
    auto chords = polyState.getChildWithName("MicrotonalWorkspace").getChildWithName("Chords");
    chords.removeAllChildren(nullptr);
    chords.setProperty("baseHz", 440.0, nullptr);
    chords.setProperty("length", 4.0, nullptr);
    chords.setProperty("numerator", 4, nullptr);
    chords.setProperty("denominator", 4, nullptr);
    chords.setProperty("groups", "", nullptr);
    chords.setProperty("groupUnit", 4, nullptr);
    chords.addChild(juce::ValueTree("PitchSpace", {{"rational", false}, {"divisions", 72}, {"ratios", ""}}),
                    -1, nullptr);
    for (int degree = 0; degree < 3; ++degree)
        chords.addChild(
            juce::ValueTree("Degree",
                            {{"start", 0.0}, {"duration", 1.0}, {"degree", degree}, {"velocity", 100}}),
            -1, nullptr);
    restore(*p, polyState);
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
    // Own host-meter control must not change the conventional meter parameters.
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
          "own Host meter did not follow the DAW");
    check(p->parameters.getRawParameterValue("meter")->load() == 0,
          "own Host meter changed conventional meter");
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
    settings.tempo = 400;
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
    for (int i = 0; i < 10; ++i) {
        midi.clear();
        p->processBlock(audio, midi);
    }
    p->serviceMessageThread();
    await(*p);
    check(p->microtonalSnapshot().stats.generation == 1 &&
              p->microtonalSnapshot().stats.rhythmEvaluations > 0,
          "micro evolve-each-loop was not serviced outside the audio thread");
}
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
    auto* output = dynamic_cast<juce::ComboBox*>(find(editor, "microtonalOutputMode"));
    auto* status = dynamic_cast<juce::Label*>(find(editor, "microtonalLiveStatus"));
    check(output && status, "microtonal output or live status missing");
    const bool soloMpe = processor.microtonalSnapshot().settings.mpe;
    button("microtonalPlayTogether").onClick();
    advance();
    button("microtonalMelodyTab").onClick();
    check(button("microtonalPlayTogether").getButtonText() == "Zatrzymaj oba" &&
              processor.isPlaying() && processor.microtonalPlaybackSource() == 2 &&
              !output->isEnabled() && output->getSelectedId() == 2,
          "browsing back to melody hid the sounding duet or its MPE routing");
    button("microtonalLiveTab").onClick();
    auto& pads = button("microtonalMidiPads");
    pads.setToggleState(true, juce::dontSendNotification);
    pads.onClick();
    const int playing = processor.audibleMicrotonalVariation();
    const int next = (playing + 1) % microtonal::slotCount;
    midi.addEvent(juce::MidiMessage::noteOn(9, 48 + next, juce::uint8(96)), 45);
    advance();
    check(processor.audibleMicrotonalVariation() == playing && processor.queuedMicrotonalVariation() == next &&
              processor.microtonalSnapshot().selected == next && status->getText().contains("Gra ") &&
              status->getText().contains(juce::String::fromUTF8("Po pętli zagra")),
          "live view did not show the sounding and MIDI-queued duet");
    for (int language : {0, 1}) {
        processor.setInterfaceLanguage(language);
        for (const auto size : {juce::Point<int>{1180, 900}, juce::Point<int>{870, 630}}) {
            editor.setSize(size.x, size.y);
            editor.refreshDisplay();
            const auto name = juce::String("microtonal-live-") + (language ? "pl" : "en") +
                              (size.x == 870 ? "-compact.png" : ".png");
            for (int i = 0; i < microtonal::slotCount; ++i) {
                auto* pad = find(editor, "microtonalVariation" + juce::String(i));
                check(visibleInEditor(pad) && pad->getDescription().contains("MIDI " + juce::String(48 + i)),
                      "live pad missing or MIDI assignment inaccessible");
                const auto bounds = editor.getLocalArea(pad, pad->getLocalBounds());
                check(editor.getLocalBounds().contains(bounds) && bounds.getWidth() >= 100 && bounds.getHeight() >= 60,
                      "live pad clipped or too small at a supported editor size");
            }
            if (screenshots != juce::File()) {
                juce::FileOutputStream out(screenshots.getChildFile(name));
                out.setPosition(0);
                out.truncate();
                check(juce::PNGImageFormat().writeImageToStream(editor.createComponentSnapshot(editor.getLocalBounds()), out),
                      "could not save the live view snapshot");
            }
        }
    }
    button("microtonalLiveChords").onClick();
    advance();
    check(status->getText() == juce::String::fromUTF8("Grają akordy") &&
              !find(editor, "microtonalVariation0")->isEnabled(), "solo chord state or pad availability unclear");
    button("playMicrotonal").onClick();
    advance();
    check(processor.isPlaying() && processor.microtonalPlaybackSource() == 0 &&
              output->isEnabled() && output->getSelectedId() == (soloMpe ? 2 : 1),
          "returning to solo melody lost its independent output setting");
    button("playMicrotonal").onClick();
    advance();
    check(!processor.isPlaying(), "live transport did not stop the sounding source");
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

        microtonal::Settings micro;
        micro.population = budget.population;
        micro.generations = budget.generations;
        micro.bars = budget.bars;
        micro.seed = 742;
        micro.phraseType = 2;
        for (bool chords : {false, true}) {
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
            std::cout << (chords ? "micro-chords," : "micro-melody,") << budget.population << ','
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
void runMicrotonalLabTests(const juce::File& screenshots) {
    testCopyMelodyToUnequalTuning();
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
    check(before.getChildWithName("Parameters").isEquivalentTo(after.getChildWithName("Parameters")),
          "micro mode changed melody parameters");
    for (int i = 0; i < before.getNumChildren(); ++i)
        if (before.getChild(i).hasType("Clip"))
            check(before.getChild(i).isEquivalentTo(after.getChild(i)), "micro mode changed the melody bank");
    check(before.getChildWithName("ChordVoicing").isEquivalentTo(after.getChildWithName("ChordVoicing")) &&
              before.getProperty("harmony") == after.getProperty("harmony") &&
              revision == p->documentRevision(),
          "micro mode changed harmony or undo document");

    // Inject a known exact 7-EDO phrase into the independent state, not through MIDI-key storage.
    auto saved = after.createCopy();
    auto sequence = saved.getChildWithName("MicrotonalWorkspace").getChildWithName("Sequence");
    for (int i = sequence.getNumChildren() - 1; i >= 0; --i)
        if (sequence.getChild(i).hasType("Degree"))
            sequence.removeChild(i, nullptr);
    for (int i = 0; i < 4; ++i)
        sequence.addChild(
            juce::ValueTree("Degree",
                            {{"start", double(i)}, {"duration", 0.75}, {"degree", i}, {"velocity", 100}}),
            -1, nullptr);
    restore(*p, saved);
    const auto exact = p->microtonalSnapshot().clip;
    check(exact.count == 4 && exact.notes[1].degree == 1 && p->isMicrotonalMode(),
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
                const double expected = microtonal::frequency(exact, exact.notes[size_t(noteOns)].degree);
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
    p->setPreview(true);
    midi.clear();
    p->processBlock(audio, midi);
    for (const auto e : midi)
        if (e.getMessage().isNoteOn())
            check(e.getMessage().getChannel() == 1, "melody output stayed microtonal");

    restore(*p, saved);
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
    bad.getChildWithName("MicrotonalWorkspace")
        .getChildWithName("Sequence")
        .getChildWithName("Degree")
        .setProperty("degree", 9999, nullptr);
    restore(*p, bad);
    check(state(*p).isEquivalentTo(validState), "invalid micro state partially replaced the document");
    auto laboratory = validState.createCopy();
    auto workspaceV1 = laboratory.getChildWithName("MicrotonalWorkspace");
    workspaceV1.setProperty("version", 1, nullptr);
    for (const char* child : {"Variations", "Chords", "ChordSettings"})
        workspaceV1.removeChild(workspaceV1.getChildWithName(child), nullptr);
    workspaceV1.removeProperty("selected", nullptr);
    restore(*p, laboratory);
    check(p->microtonalSnapshot().selected == 0 &&
              p->microtonalSnapshot().variations[0].count == exact.count &&
              p->microtonalSnapshot().chords.count == 0,
          "version-1 laboratory did not migrate into the variation bank");
    auto legacy = validState.createCopy();
    legacy.removeChild(legacy.getChildWithName("MicrotonalWorkspace"), nullptr);
    restore(*p, legacy);
    check(!p->isMicrotonalMode() && p->microtonalSnapshot().clip.count == 0,
          "legacy session inherited micro workspace");

    // Exercise the embedded third tab, controls, translation and snapshots at both supported sizes.
    restore(*p, saved);
    std::unique_ptr<juce::AudioProcessorEditor> baseEditor(p->createEditor());
    auto* editor = dynamic_cast<GeneticVSTComposerJUCEAudioProcessorEditor*>(baseEditor.get());
    editor->setVisible(true);
    editor->showMicrotonalComposer();
    editor->refreshDisplay();
    auto* selector = dynamic_cast<juce::ComboBox*>(find(*editor, "microtonalSystem"));
    check(selector && selector->isVisible() && selector->getParentComponent()->isVisible(),
          "micro tab did not embed its own panel");
    p->setPlayHead(&head);
    p->processBlock(audio, midi);
    editor->refreshDisplay();
    check(find(*editor, "microtonalHostTempo")->isVisible() && !find(*editor, "microtonalTempo")->isVisible(),
          "following DAW exposed the local tempo control");
    p->setPlayHead(nullptr);
    p->processBlock(audio, midi);
    editor->refreshDisplay();
    dynamic_cast<juce::Slider*>(find(*editor, "microtonalDensity"))
        ->setValue(0.61, juce::sendNotificationSync);
    check(p->microtonalSnapshot().settings.baseHz == exact.baseHz,
          "an unrelated UI control rounded the exact base frequency");
    auto* grammar = dynamic_cast<juce::ComboBox*>(find(*editor, "microtonalGrammar"));
    auto* palette = dynamic_cast<juce::ComboBox*>(find(*editor, "microtonalPalettePreset"));
    selector->setSelectedId(201, juce::sendNotificationSync);
    check(grammar && palette && grammar->getSelectedId() == 2 && palette->getSelectedId() == 7 &&
              microtonal::degreePaletteText(p->microtonalSnapshot().settings) == "0 3 6 8 11 14 17",
          "19-EDO starting point did not connect scale steps and melody/chord palette");
    selector->setSelectedId(204, juce::sendNotificationSync);
    check(grammar->getSelectedId() == 3 && !palette->isVisible() &&
              microtonal::ratioText(p->microtonalSnapshot().settings.tuning) == "1/1 5/4 3/2 7/4",
          "harmonic seventh starting point lost its tuning or grammar");
    check(editor->keyPressed(juce::KeyPress('=', juce::ModifierKeys(), '=')) &&
              p->microtonalSnapshot().selected == 11, "number row did not select microtonal slot 12");
    check(editor->keyPressed(juce::KeyPress('1', juce::ModifierKeys(), '1')) &&
              p->microtonalSnapshot().selected == 0, "number row did not return to slot 1");
    auto* ratioEntry = dynamic_cast<juce::TextEditor*>(find(*editor, "microtonalRatios"));
    ratioEntry->setText("1/1 5/");
    selector->setSelectedId(8, juce::sendNotificationSync);
    editor->refreshDisplay();
    check(p->microtonalSnapshot().settings.tuning.divisions == 8 &&
              p->microtonalSnapshot().clip.tuning.divisions == 7,
          "tuning controls relabelled existing notes");
    selector->setSelectedId(102, juce::sendNotificationSync);
    check(ratioEntry->isVisible() && !palette->isVisible() && ratioEntry->getText() == "1/1 5/4 3/2 7/4",
          "returning to ratios lost the last applied tuning after an incomplete edit");
    ratioEntry->setText("1/1 9/8 5/4 4/3 3/2 5/3 15/8");
    dynamic_cast<juce::TextButton*>(find(*editor, "applyMicrotonalRatios"))->onClick();
    check(p->microtonalSnapshot().settings.tuning.rational, "ratio control did not apply independent tuning");
    for (const auto size : {juce::Point<int>{1180, 900}, juce::Point<int>{870, 630}}) {
        editor->setSize(size.x, size.y);
        editor->refreshDisplay();
        for (const char* id :
             {"microtonalSystem", "microtonalGrammar", "microtonalCopyMelody", "microtonalSwitchAtLoop",
              "generateMicrotonal", "playMicrotonal", "microtonalTempo"}) {
            auto* component = find(*editor, id);
            check(component && component->isVisible() &&
                      editor->getLocalBounds().contains(
                          editor->getLocalArea(component, component->getLocalBounds())),
                  "micro controls clipped at supported editor size");
        }
        if (screenshots != juce::File()) {
            screenshots.createDirectory();
            juce::FileOutputStream out(screenshots.getChildFile(
                size.x == 1180 ? "microtonal-lab.png" : "microtonal-lab-compact.png"));
            out.setPosition(0); out.truncate();
            juce::PNGImageFormat().writeImageToStream(
                editor->createComponentSnapshot(editor->getLocalBounds()), out);
        }
    }
    p->setInterfaceLanguage(1);
    editor->refreshDisplay();
    if (screenshots != juce::File()) {
        editor->setSize(1180, 900);
        juce::FileOutputStream out(screenshots.getChildFile("microtonal-lab-pl.png"));
        out.setPosition(0); out.truncate();
        juce::PNGImageFormat().writeImageToStream(editor->createComponentSnapshot(editor->getLocalBounds()),
                                                  out);
    }
    check(dynamic_cast<juce::TextButton*>(find(*editor, "generateMicrotonal"))
              ->getButtonText()
              .contains(juce::String::fromUTF8("Generuj")),
          "micro panel ignores Polish language");
    auto* meter = dynamic_cast<juce::ComboBox*>(find(*editor, "microtonalMeter"));
    meter->setText("7/8", juce::sendNotificationSync);
    editor->refreshDisplay();
    dynamic_cast<juce::ComboBox*>(find(*editor, "microtonalBars"))
        ->setSelectedId(3, juce::sendNotificationSync);
    editor->refreshDisplay();
    dynamic_cast<juce::ComboBox*>(find(*editor, "microtonalGrouping"))
        ->setText("3+2+2", juce::sendNotificationSync);
    editor->refreshDisplay();
    check(p->microtonalSnapshot().settings.numerator == 7 &&
              p->microtonalSnapshot().settings.denominator == 8 &&
              !p->microtonalSnapshot().settings.hostMeter && p->microtonalSnapshot().settings.bars == 2 &&
              p->microtonalSnapshot().settings.groupCount == 3,
          "micro UI did not commit meter, bars and grouping");
    const bool followedBeforeTabChange = p->microtonalSnapshot().settings.followHost;
    dynamic_cast<juce::TextButton*>(find(*editor, "microtonalChordsTab"))->onClick();
    editor->refreshDisplay();
    check(p->microtonalSnapshot().settings.followHost == followedBeforeTabChange &&
              !editor->keyPressed(juce::KeyPress('2', juce::ModifierKeys(), '2')),
          "browsing chords changed transport or kept hidden variation shortcuts active");
    dynamic_cast<juce::TextButton*>(find(*editor, "generateMicrotonalChords"))->onClick();
    await(*p);
    editor->refreshDisplay();
    check(p->microtonalSnapshot().chords.count > 0 && p->microtonalSnapshot().chords.length == 7,
          "micro Chords UI did not generate its own sequence");
    dynamic_cast<juce::TextButton*>(find(*editor, "microtonalMelodyFromChords"))->onClick();
    await(*p);
    editor->refreshDisplay();
    check(p->microtonalSnapshot().clip.length == 7 && p->microtonalSnapshot().clip.tuning.rational,
          "micro UI melody-from-chords action did not use the chord tuning and duration");
    for (const auto size : {juce::Point<int>{1180, 900}, juce::Point<int>{870, 630}}) {
        editor->setSize(size.x, size.y);
        editor->refreshDisplay();
        for (const char* id : {"generateMicrotonalChords", "microtonalChordRhythm", "microtonalPlayTogether",
                               "revoiceMicrotonalChords"}) {
            auto* c = find(*editor, id);
            check(c && c->isVisible() &&
                      editor->getLocalBounds().contains(editor->getLocalArea(c, c->getLocalBounds())),
                  "micro chord controls clipped");
        }
        if (screenshots != juce::File()) {
            juce::FileOutputStream out(screenshots.getChildFile(
                size.x == 1180 ? "microtonal-chords.png" : "microtonal-chords-compact.png"));
            out.setPosition(0); out.truncate();
            juce::PNGImageFormat().writeImageToStream(
                editor->createComponentSnapshot(editor->getLocalBounds()), out);
        }
    }
    testMicrotonalLiveView(*p, *editor, screenshots);
    editor->showChordComposer();
    check(!p->isMicrotonalMode() && !selector->getParentComponent()->isVisible(),
          "leaving micro tab did not hide it");
    std::cout << "Microtonal lab: isolation, worker, state/migration, precise MIDI/audio, MPE cleanup, no "
                 "audio allocations and embedded UI passed.\n";
}
