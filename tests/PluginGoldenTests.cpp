// Plugin-level golden fingerprints: restored sessions, MIDI exports and audio-thread MIDI output.
//
// Step 0 of docs/TUNING_SYSTEMS_PLAN_PL.md. Session fixtures in tests/fixtures/sessions were saved
// once by the plugin before the tuning-system refactor; they are data and load identically
// everywhere. Their exports and playback depend on the engine build, so references are stored
// per toolchain in tests/golden/plugin-<platform>.txt.
//   plugin_tests golden-fixtures <fixture-dir>           save the session fixtures (once)
//   plugin_tests golden-plugin <golden-dir> [--write]    compare with / record the reference
#include "GoldenHash.h"
#include "PluginProcessor.h"
#include <chrono>
#include <fstream>
#include <iostream>
#include <map>
#include <memory>
#include <stdexcept>
#include <thread>

namespace {
using Processor = GeneticVSTComposerJUCEAudioProcessor;
using golden::add;
using golden::Hash;

constexpr double sampleRate = 48000;
constexpr int blockSize = 512;
const char* const fixtureNames[]{"default", "tet12-full", "tet12-micro", "composition", "micro-19edo",
                                 "micro-ratios"};

void check(bool ok, const std::string& message) {
    if (!ok)
        throw std::runtime_error("golden-plugin: " + message);
}
void await(Processor& p) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(60);
    while ((p.isGenerating() || p.isGeneratingLayer()) && std::chrono::steady_clock::now() < deadline)
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    check(!p.isGenerating() && !p.isGeneratingLayer(), "worker timeout");
}
void parameter(Processor& p, const char* id, float value) {
    auto* x = p.parameters.getParameter(id);
    check(x != nullptr, std::string("unknown parameter ") + id);
    x->setValueNotifyingHost(x->convertTo0to1(value));
}
struct Head : juce::AudioPlayHead {
    double ppq = 0;
    bool playing = true;
    juce::Optional<PositionInfo> getPosition() const override {
        PositionInfo p;
        p.setPpqPosition(ppq);
        p.setBpm(120);
        p.setIsPlaying(playing);
        p.setTimeSignature(juce::AudioPlayHead::TimeSignature{4, 4});
        return p;
    }
};

composer::Clip engineClip(int seed, bool micro) {
    composer::Settings s;
    s.quality = 0;
    s.seed = uint32_t(seed);
    s.root = 9;
    s.scale = 1;
    s.phraseType = seed % 3;
    s.microEnabled = micro;
    s.tuning = micro ? 2 : 0;
    std::atomic<bool> cancelled{false};
    return composer::generate(s, nullptr, cancelled).front();
}

// ---------------------------------------------------------------- fixtures (saved once)
void saveFixture(Processor& p, const juce::File& directory, const char* name) {
    juce::MemoryBlock state;
    p.getStateInformation(state);
    const auto file = directory.getChildFile(juce::String(name) + ".state");
    check(file.replaceWithData(state.getData(), state.getSize()), std::string("cannot write fixture ") + name);
    std::cout << "fixture " << name << ": " << state.getSize() << " bytes\n";
}
void makeFixtures(const juce::File& directory) {
    check(directory.createDirectory().wasOk(), "cannot create fixture directory");
    {
        auto owner = std::make_unique<Processor>();
        auto& p = *owner;
        saveFixture(p, directory, "default");
    }
    {
        auto owner = std::make_unique<Processor>();
        auto& p = *owner;
        p.prepareToPlay(sampleRate, blockSize);
        parameter(p, "root", 9);
        parameter(p, "scale", 1);
        for (int slot = 0; slot < composer::slotCount; ++slot) {
            auto clip = engineClip(100 + slot, false);
            if (slot == 1)
                clip.notes[0].locked = clip.notes[2].locked = true;
            clip.favourite = slot == 4;
            p.setClip(slot, clip);
        }
        check(p.setCustomHarmony("Am:4 F:4 C:4 G7:4").wasOk(), "custom harmony");
        p.selectClip(0);
        p.captureComparison();
        p.useSelectedAsGroove();
        // Layers and bass belong to the slot that stays selected in the saved session.
        p.selectClip(2);
        p.setPhraseBass(1);
        p.generatePhraseLayer(1);
        await(p);
        p.generatePhraseLayer(3);
        await(p);
        const auto layers = p.phraseLayers();
        check(layers.clips[0].count > 0 && layers.clips[2].count > 0, "phrase layers were not generated");
        parameter(p, "swing", 0.15f);
        parameter(p, "gate", 0.85f);
        parameter(p, "humanize", 0.2f);
        saveFixture(p, directory, "tet12-full");
    }
    {
        auto owner = std::make_unique<Processor>();
        auto& p = *owner;
        p.prepareToPlay(sampleRate, blockSize);
        parameter(p, "microEnabled", 1);
        parameter(p, "tuning", 2);
        parameter(p, "microOutput", 1);
        for (int slot = 0; slot < composer::slotCount; ++slot)
            p.setClip(slot, engineClip(200 + slot, true));
        p.selectClip(1);
        saveFixture(p, directory, "tet12-micro");
    }
    {
        auto owner = std::make_unique<Processor>();
        auto& p = *owner;
        p.prepareToPlay(sampleRate, blockSize);
        p.setClip(0, engineClip(300, false));
        check(p.setCustomHarmony("C:4 G:4 Am:4 F:4").wasOk(), "composition harmony");
        p.selectClip(0);
        check(p.createComposition().wasOk(), "create composition");
        check(p.addCompositionSection().wasOk(), "add composition section");
        check(p.selectCompositionSection(1).wasOk(), "select composition section");
        saveFixture(p, directory, "composition");
    }
    {
        auto owner = std::make_unique<Processor>();
        auto& p = *owner;
        p.prepareToPlay(sampleRate, blockSize);
        auto s = p.microtonalSnapshot().settings;
        std::string error;
        s.tuning.divisions = 19;
        s.population = 24;
        s.generations = 20;
        s.bars = 2;
        s.grammar = microtonal::PitchGrammar::scaleSteps;
        check(microtonal::setGeneratedPalette(s, 7, error), error);
        check(p.setMicrotonalSettings(s).wasOk(), "19-EDO settings");
        p.setMicrotonalMode(true);
        p.generateMicrotonal(false);
        await(p);
        p.generateMicrotonalChords(false);
        await(p);
        {
            const auto work = p.microtonalSnapshot();
            check(work.chords.count > 0 && work.variations[2].count > 0 && work.variations[3].count > 0,
                  "19-EDO melodies or chords were not generated");
        }
        check(p.selectMicrotonalVariation(2).wasOk(), "select micro variation");
        p.pinMicrotonalVariation(3);
        check(p.setMicrotonalSetting(&microtonal::Settings::midiPads, true).wasOk(), "arm MIDI pads");
        saveFixture(p, directory, "micro-19edo");
    }
    {
        auto owner = std::make_unique<Processor>();
        auto& p = *owner;
        p.prepareToPlay(sampleRate, blockSize);
        auto s = p.microtonalSnapshot().settings;
        std::string error;
        check(microtonal::parseRatios("1/1 9/8 5/4 4/3 3/2 5/3 15/8", s.tuning, error), error);
        // The rule of sessions before stage 1; new sessions start with "Scale and tonic".
        s.grammar = microtonal::PitchGrammar::ratioAffinity;
        s.population = 24;
        s.generations = 20;
        s.bars = 2;
        s.mpe = true;
        s.baseHz = 220;
        check(p.setMicrotonalSettings(s).wasOk(), "ratio settings");
        p.setMicrotonalMode(true);
        p.generateMicrotonalChords(true);
        await(p);
        check(p.microtonalSnapshot().chords.count > 0 && p.microtonalSnapshot().variations[0].count > 0,
              "ratio melody and chords were not generated");
        check(p.selectMicrotonalVariation(0).wasOk(), "select ratio variation");
        saveFixture(p, directory, "micro-ratios");
    }
}

// ---------------------------------------------------------------- golden run
std::unique_ptr<Processor> load(const juce::File& fixture) {
    juce::MemoryBlock data;
    check(fixture.loadFileAsData(data), "cannot read " + fixture.getFullPathName().toStdString());
    auto p = std::make_unique<Processor>();
    p->prepareToPlay(sampleRate, blockSize);
    p->setStateInformation(data.getData(), int(data.getSize()));
    return p;
}

void documentFingerprints(Processor& p, const std::string& prefix, std::map<std::string, std::string>& out) {
    Hash bank, chords, composition, layers, micro, params;
    for (const auto& clip : p.bankSnapshot())
        add(bank, clip);
    bank.i(p.selectedIndex()).b(p.hasComparison());
    if (p.hasComparison())
        add(bank, p.comparisonClip());
    bank.b(p.hasGrooveReference());
    add(chords, p.chordClipSnapshot());
    add(chords, p.harmonySnapshot());
    chords.s(p.customHarmonyText().toStdString());
    const auto layerSet = p.phraseLayers();
    for (const auto& clip : layerSet.clips)
        add(layers, clip);
    for (bool muted : layerSet.muted)
        layers.b(muted);
    add(layers, p.displayedBassClip());
    const auto work = p.compositionSnapshot();
    composition.u(work.sections.size()).i(work.selected).i(work.role).b(work.enabled).b(work.preserveHook);
    composition.d(work.identity).d(work.contextAmount);
    for (const auto& section : work.sections) {
        composition.s(section.name.toStdString()).d(section.energy).d(section.contrast);
        add(composition, section.melody);
        add(composition, section.harmony);
        add(composition, section.chords);
    }
    add(composition, work.hook);
    add(composition, work.drums);
    add(composition, work.bass);
    const auto workspace = p.microtonalSnapshot();
    add(micro, workspace.settings);
    add(micro, workspace.clip);
    for (const auto& clip : workspace.variations)
        add(micro, clip);
    micro.i(workspace.selected);
    add(micro, workspace.chordSettings);
    add(micro, workspace.chords);
    micro.b(p.isTunedSystem()).i(p.microtonalPlaybackSource());
    for (auto* parameter : p.getParameters())
        if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*>(parameter))
            params.s(ranged->paramID.toStdString()).d(ranged->getValue());
    out[prefix + "doc/bank"] = bank.hex();
    out[prefix + "doc/chords"] = chords.hex();
    out[prefix + "doc/layers"] = layers.hex();
    out[prefix + "doc/composition"] = composition.hex();
    out[prefix + "doc/micro"] = micro.hex();
    out[prefix + "doc/params"] = params.hex();
}

void exportFingerprints(Processor& p, const std::string& prefix, std::map<std::string, std::string>& out) {
    const auto file = juce::File::getSpecialLocation(juce::File::tempDirectory)
                          .getNonexistentChildFile("golden-export", ".mid", false);
    auto record = [&](const std::string& name, const juce::Result& result) {
        Hash h;
        h.b(result.wasOk()).s(result.getErrorMessage().toStdString());
        if (result.wasOk()) {
            juce::MemoryBlock data;
            check(file.loadFileAsData(data), "cannot read export " + name);
            h.bytes(data.getData(), data.getSize());
        }
        file.deleteFile();
        out[prefix + "export/" + name] = h.hex();
    };
    record("melody-parts", p.exportMidi(file, true));
    record("melody-plain", p.exportMidi(file, false));
    record("melody-chords", p.exportMelodyAndChords(file));
    record("range", p.exportMidiRange(file, 2, 10));
    record("chords", p.exportChordMidi(file));
    record("bass", p.exportBassMidi(file));
    for (int track = 1; track <= 3; ++track)
        record("layer" + std::to_string(track), p.exportPhraseLayer(track, file));
    record("composition", p.exportCompositionMidi(file));
    record("composition-section", p.exportCompositionSectionMidi(0, file));
    for (int source = 0; source < 3; ++source)
        record("micro" + std::to_string(source), p.exportMicrotonalMidi(file, source));
}

// Scenario 0: DAW playback with pad (48-59) and transposition (60+) input.
// 1: local preview, 2: chord audition, 3: melody together with chords, 4: composition.
std::string playbackFingerprint(const juce::File& fixture, int scenario) {
    auto p = load(fixture);
    Head head;
    head.playing = scenario == 0;
    p->setPlayHead(&head);
    // The same paths as the interface: the main player plays a phrase in every tuning, and the
    // microtonal player plays chords and the duet in another tuning.
    const bool micro = p->isTunedSystem();
    // The internal accompaniment is audio-only unless chord MIDI is enabled.
    parameter(*p, "chordMidiOut", 1);
    switch (scenario) {
    case 1:
        p->setPreview(true);
        break;
    case 2:
        if (micro)
            p->startMicrotonalAudition(1);
        else
            p->startChordAudition();
        break;
    case 3:
        if (micro)
            p->startMicrotonalAudition(2);
        else {
            parameter(*p, "auditionChords", 1);
            p->setPreview(true);
        }
        break;
    case 4:
        p->auditionComposition(true);
        break;
    default:
        break;
    }
    juce::AudioBuffer<float> audio(2, blockSize);
    juce::MidiBuffer midi;
    midi.ensureSize(65536);
    Hash h;
    for (int block = 0; block < 360; ++block) {
        midi.clear();
        auto input = [&](int number, bool on, int sample) {
            midi.addEvent(on ? juce::MidiMessage::noteOn(1, number, juce::uint8(100))
                             : juce::MidiMessage::noteOff(1, number),
                          sample);
        };
        if (block == 40)
            input(50, true, 17);
        if (block == 41)
            input(50, false, 3);
        if (block == 100)
            input(64, true, 101);
        if (block == 150)
            input(64, false, 0);
        if (block == 200)
            input(48, true, 255);
        if (block == 201)
            input(48, false, 7);
        audio.clear();
        p->processBlock(audio, midi);
        for (const auto event : midi) {
            h.i(block).i(event.samplePosition);
            h.bytes(event.data, size_t(event.numBytes));
        }
        head.ppq += blockSize / sampleRate * 2.0;
    }
    p->setPlayHead(nullptr);
    return h.hex();
}

std::map<std::string, std::string> readReference(const juce::File& file) {
    std::map<std::string, std::string> reference;
    std::ifstream in(file.getFullPathName().toStdString());
    std::string name, hash;
    while (in >> name >> hash)
        reference[name] = hash;
    return reference;
}
} // namespace

void makeGoldenFixtures(const juce::File& directory) { makeFixtures(directory); }

// Returns 0 when identical, 1 on differences, 77 when no reference exists for this toolchain.
int runPluginGolden(const juce::File& goldenDirectory, bool write) {
    const auto fixtures = goldenDirectory.getParentDirectory().getChildFile("fixtures").getChildFile("sessions");
    std::map<std::string, std::string> results;
    for (const char* name : fixtureNames) {
        const auto fixture = fixtures.getChildFile(juce::String(name) + ".state");
        check(fixture.existsAsFile(), "missing fixture " + fixture.getFullPathName().toStdString());
        const std::string prefix = std::string(name) + "/";
        {
            auto p = load(fixture);
            documentFingerprints(*p, prefix, results);
            exportFingerprints(*p, prefix, results);
        }
        for (int scenario = 0; scenario < 5; ++scenario)
            if (scenario < 4 || std::string(name) == "composition")
                results[prefix + "play/" + std::to_string(scenario)] = playbackFingerprint(fixture, scenario);
    }
    const auto reference = goldenDirectory.getChildFile(juce::String("plugin-") + golden::platform() + ".txt");
    if (write) {
        std::ofstream out(reference.getFullPathName().toStdString());
        for (const auto& [name, hash] : results)
            out << name << ' ' << hash << '\n';
        check(bool(out), "cannot write " + reference.getFullPathName().toStdString());
        std::cout << "Plugin golden: recorded " << results.size() << " cases in "
                  << reference.getFullPathName() << "\n";
        return 0;
    }
    const auto expected = readReference(reference);
    if (expected.empty()) {
        std::cout << "Plugin golden: no reference for " << golden::platform() << "; record with --write.\n";
        return 77;
    }
    int failures = 0;
    for (const auto& [name, hash] : results) {
        const auto found = expected.find(name);
        if (found == expected.end() || found->second != hash) {
            std::cerr << (found == expected.end() ? "NEW " : "CHANGED ") << name << "\n";
            ++failures;
        }
    }
    for (const auto& [name, hash] : expected)
        if (!results.count(name)) {
            std::cerr << "MISSING " << name << "\n";
            ++failures;
        }
    // Fixtures predate the single bank (state v9). Migrated once, a session saves back byte for byte.
    for (const char* name : fixtureNames) {
        const auto fixture = fixtures.getChildFile(juce::String(name) + ".state");
        juce::MemoryBlock migrated, resaved;
        load(fixture)->getStateInformation(migrated);
        auto again = std::make_unique<Processor>();
        again->prepareToPlay(sampleRate, blockSize);
        again->setStateInformation(migrated.getData(), int(migrated.getSize()));
        again->getStateInformation(resaved);
        if (resaved != migrated) {
            std::cerr << "RESAVE " << name << " (" << migrated.getSize() << " -> " << resaved.getSize()
                      << " bytes)\n";
            ++failures;
        }
    }
    if (failures) {
        std::cerr << failures << " plugin golden case(s) differ\n";
        return 1;
    }
    std::cout << "Plugin golden: " << results.size() << " cases identical to " << golden::platform()
              << " reference.\n";
    return 0;
}
