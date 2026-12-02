#include "PluginProcessor.h"
#include <memory>
#include <stdexcept>

namespace {
using Processor = GeneticVSTComposerJUCEAudioProcessor;
void check(bool value, const char* message) {
    if (!value)
        throw std::runtime_error(message);
}
void parameter(Processor& processor, const char* id, float value) {
    auto* p = processor.parameters.getParameter(id);
    p->setValueNotifyingHost(p->convertTo0to1(value));
}
composer::Clip held(int pitch) {
    composer::Clip clip;
    clip.numerator = 5;
    clip.length = 5;
    clip.count = 1;
    clip.notes[0] = {0, 3, pitch, 102};
    return clip;
}
struct Clock final : juce::AudioPlayHead {
    double beat = 0;
    juce::Optional<PositionInfo> getPosition() const override {
        PositionInfo info;
        info.setIsPlaying(true);
        info.setPpqPosition(beat);
        info.setBpm(120);
        info.setTimeSignature(TimeSignature{5, 4});
        return info;
    }
};
}

void runPhraseLayerPlaybackTests() {
    auto p = std::make_unique<Processor>();
    p->prepareToPlay(48000, 256);
    parameter(*p, "quantiseSwitch", 0);
    parameter(*p, "gate", 1);
    parameter(*p, "snap", 0);
    p->setClip(0, held(64));
    p->selectClip(0);
    p->editPhraseLayer(1, held(40));
    // Both figures and the melody have the same pitch, and must release independently.
    p->editPhraseLayer(2, held(64));
    p->editPhraseLayer(3, held(64));
    p->startAudition();
    juce::AudioBuffer<float> audio(2, 256);
    juce::MidiBuffer midi;
    const auto block = [&] { midi.clear(); p->processBlock(audio, midi); };
    const auto played = [&](int channel, int pitch, bool on = true) {
        for (const auto event : midi) {
            const auto m = event.getMessage();
            if ((on ? m.isNoteOn() : m.isNoteOff()) && m.getChannel() == channel && m.getNoteNumber() == pitch)
                return true;
        }
        return false;
    };

    block();
    check(played(1, 64) && played(13, 64) && played(14, 64) && played(15, 40),
          "arrangement failed to start melody, bass, riff and motif on their own channels");
    const auto beat = p->playPosition();
    p->setLayerMuted(2, true);
    block();
    check(played(14, 64, false) && !played(1, 64, false) && !played(13, 64, false) &&
          !played(15, 40, false) && p->playPosition() > beat, "muting riff affected another part or the clock");
    p->soloPhraseLayer(2);
    block();
    check(played(14, 64) && played(13, 64, false) && played(1, 64, false) && played(15, 40, false),
          "solo did not audition a muted riff on its own");
    p->soloPhraseLayer(-1);
    block();
    check(played(14, 64, false) && played(13, 64) && played(1, 64) && played(15, 40),
          "leaving solo failed to restore the previous mute state");
    p->soloPhraseLayer(1);
    block();
    check(played(1, 64, false) && played(13, 64, false) && !played(15, 40, false),
          "solo bass failed to isolate the bass without a retrigger");
    p->soloPhraseLayer(-1);
    block();
    check(played(1, 64) && played(13, 64) && !played(14, 64) && !played(15, 40),
          "leaving solo failed to chase melody/motif or forgot the muted riff");
    p->setLayerMuted(2, false);
    block();
    check(played(14, 64) && !played(1, 64) && !played(13, 64) && !played(15, 40),
          "unmuting a sustained part did not rejoin at the current beat");

    midi.clear();
    midi.addEvent(juce::MidiMessage::noteOn(1, 62, juce::uint8(99)), 64);
    p->processBlock(audio, midi);
    check(played(1, 66) && played(13, 66) && played(14, 66) && played(15, 42),
          "live transposition failed to retune the whole arrangement");
    p->removePhraseLayer(3);
    block();
    check(played(13, 66, false) && !played(14, 66, false) && !played(1, 66),
          "removing a playing part changed its neighbours or left a hanging note");

    p->setClip(1, held(60));
    p->selectClip(1);
    p->editPhraseLayer(2, held(55));
    block();
    check(played(14, 66, false) && played(15, 42, false) && played(14, 57) && played(1, 62),
          "switching variations retained the previous arrangement");
    midi.clear();
    midi.addEvent(juce::MidiMessage::noteOff(1, 62), 0);
    p->processBlock(audio, midi);
    p->selectClip(0);
    Clock host;
    host.beat = 2;
    p->setPlayHead(&host);
    parameter(*p, "follow", 1);
    block();
    check(played(1, 64) && played(15, 40) && played(14, 64) && p->playPosition() > 2,
          "host transport seek failed to chase polyphonic part arrangement");
    host.beat = 4;
    block();
    check(played(15, 40, false) && played(14, 64, false) && !played(14, 64),
          "host seek to a rest failed to release arrangement");
    p->setPlayHead(nullptr);
}
