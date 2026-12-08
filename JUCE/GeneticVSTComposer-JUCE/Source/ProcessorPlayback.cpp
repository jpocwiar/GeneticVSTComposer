#include "PluginProcessor.h"
#include "PlaybackHelpers.h"
#include "PitchTheory.h"
#include <cmath>

using Processor = GeneticVSTComposerJUCEAudioProcessor;

composer::Note Processor::renderedNote(composer::Note n, const composer::Clip& clip, int transposition,
                                       int index) const {
    const double swing = cached.swing->load();
    // Transform both edges through the same time mapping used for note onsets.
    const double swungLength =
        swingTime(n.start + n.duration, clip.grid, swing) - swingTime(n.start, clip.grid, swing);
    n.start = swingTime(n.start, clip.grid, swing);
    const float humanize = cached.humanize->load();
    if (humanize > 0.0001f && index >= 0) {
        uint32_t hash = clip.seed * 2246822519u ^ uint32_t(index) * 3266489917u ^ uint32_t(n.pitch) * 668265263u;
        auto unit = [&] {
            hash = hash * 1664525u + 1013904223u;
            return (hash >> 8) / 16777216.0;
        };
        const double shift = (unit() * 2.0 - 1.0) * humanize * clip.grid * 0.45;
        const double previous = index > 0 ? swingTime(clip.notes[index - 1].start, clip.grid, swing) + 0.001 : 0.0;
        const double following = index + 1 < clip.count
                                     ? swingTime(clip.notes[index + 1].start, clip.grid, swing) - 0.001
                                     : clip.length - 0.001;
        if (!(clip.riffKey >= 0 && index == 0 && n.start == 0))
            n.start = following > previous ? std::clamp(n.start + shift, previous, following) : n.start;
        n.velocity = std::clamp(n.velocity + int(std::lround((unit() * 2.0 - 1.0) * humanize * 24.0)), 1, 127);
    }
    n.start = std::min(n.start, clip.length - 0.001);
    n.duration = std::max(0.001, std::min(swungLength * cached.gate->load(), clip.length - n.start));
    if (!clip.standardTuning()) {
        // The pitch stays a degree of the phrase's tuning. startClipNote moves it by steps of that
        // tuning (D7). Scale fit and the 12-TET inflections are Western tools.
        n.cents = 0;
        return n;
    }
    n.pitch = juce::jlimit(0, 127, n.pitch + transposition);
    // With the tuning off, stored offsets are kept but the output is plain 12-TET.
    const int tuning = tuningIndex();
    if (tuning == 0)
        n.cents = 0;
    // Fit to scale is an explicit performance projection, including live transposition.
    // It never invents offsets after the search; optimized passing-note cents are retained.
    if (cached.snap->load() > 0.5f)
        n.pitch = composer::snapPitch(n.pitch, int(cached.root->load()), scaleIndex());

    return n;
}
void Processor::releaseVoice(int pitch, int sample, juce::MidiBuffer& midi) {
    auto& v = voices[size_t(pitch)];
    midi.addEvent(juce::MidiMessage::noteOff(v.channel, pitch), sample);
    channelNotes[size_t(v.channel)] = std::max(0, channelNotes[size_t(v.channel)] - 1);
    channelUse[size_t(v.channel)] = ++channelClock;
    v.on = false;
    v.sourceIndex = -1;
    v.target = 0;
}
void Processor::stopBass(int sample, juce::MidiBuffer& midi) {
    if (bassMidiNote >= 0)
        midi.addEvent(juce::MidiMessage::noteOff(15, bassMidiNote), sample);
    bassMidiNote = -1;
    bassVoice.on = false;
    bassVoice.target = 0;
}
std::array<bool, 3> Processor::acceptLayerChanges() noexcept {
    const int soundingSlot = audioCompare ? composer::slotCount : audioSelection;
    std::array<bool, 3> changed{};
    for (size_t slot = 0; slot < pendingLayers.size(); ++slot) {
        if (pendingLayerVersions[slot] == audioLayerVersions[slot])
            continue;
        audioLayerVersions[slot] = pendingLayerVersions[slot];
        auto& current = (*renderedLayers)[slot];
        const auto* incoming = pendingLayers[slot].get();
        for (size_t i = 0; i < current.clips.size(); ++i) {
            auto& clip = current.clips[i];
            const auto* next = incoming ? &incoming->clips[i] : nullptr;
            if (int(slot) == soundingSlot)
                changed[i] = next ? !samePlayback(clip, *next) || clip.seed != next->seed
                                  : clip.count != 0;
            if (next && next->count > 0) {
                clip = *next;
            } else {
                clip.count = 0;
            }
        }
        current.muted = incoming ? incoming->muted : decltype(current.muted){};
    }
    return changed;
}

void Processor::stopLayer(int index, int sample, juce::MidiBuffer& midi) noexcept {
    auto& player = layerPlayers[size_t(index)];
    for (int j = 0; j < player.count; ++j) {
        const int pitch = player.sounding[size_t(j)];
        auto& voice = player.voices[size_t(pitch)];
        if (voice.on) {
            midi.addEvent(juce::MidiMessage::noteOff(15 - index, pitch), sample);
            voice.on = false;
            voice.target = 0;
        }
    }
    if (player.enabled && outputMode != 0)
        midi.addEvent(juce::MidiMessage::pitchWheel(15 - index, 8192), sample);
    player.enabled = false;
    player.next = 0;
    player.bendRange = 0;
}

double Processor::renderLayer(int index, const composer::Clip& part, bool enabled, bool refresh,
                              double loopStart, double loopEnd, double step, bool monitor,
                              int sound, int sample, juce::MidiBuffer& midi) noexcept {
    auto& player = layerPlayers[size_t(index)];
    const int channel = 15 - index;
    if (player.enabled && (!enabled || refresh))
        stopLayer(index, sample, midi);
    const bool chase = enabled && !player.enabled;
    player.enabled = enabled;
    if (!enabled && player.count == 0)
        return 0;

    // Release before starting another occurrence of the same pitch on this sample.
    for (int j = 0; j < player.count; ++j) {
        const int pitch = player.sounding[size_t(j)];
        auto& voice = player.voices[size_t(pitch)];
        if (voice.on && voice.remaining <= 1e-9) {
            midi.addEvent(juce::MidiMessage::noteOff(channel, pitch), sample);
            voice.on = false;
            voice.target = 0;
        }
    }
    while (enabled && player.next < part.count) {
        const int i = player.next;
        const auto note = renderedNote(part.notes[i], part, transpose, i);
        if (note.start > phase + step * 0.5)
            break;
        ++player.next;
        if (part.notes[i].start < loopStart || part.notes[i].start >= loopEnd)
            continue;
        const double remaining = std::min(note.start + note.duration, loopEnd) - phase;
        if (remaining <= 0 || (!chase && note.start < phase - step * 1.5))
            continue;

        auto& voice = player.voices[size_t(note.pitch)];
        if (voice.on)
            midi.addEvent(juce::MidiMessage::noteOff(channel, note.pitch), sample);
        if (voice.sourceIndex < 0)
            player.sounding[size_t(player.count++)] = note.pitch;
        voice.on = true;
        voice.sourceIndex = i;
        voice.remaining = remaining;
        voice.target = note.velocity / 127.0;
        voice.increment = phaseIncrements[size_t(note.pitch)] * std::exp2(note.cents / 1200.);
        if (outputMode != 0) {
            const int range = outputMode == 2 ? mpeBendRange : outputBendRange;
            if (player.bendRange != range) {
                addRpn([&](const juce::MidiMessage& message) { midi.addEvent(message, sample); }, channel, 0, range);
                player.bendRange = range;
            }
            midi.addEvent(juce::MidiMessage::pitchWheel(channel, bendPosition(note.cents, range)), sample);
        }
        midi.addEvent(juce::MidiMessage::noteOn(channel, note.pitch, juce::uint8(note.velocity)), sample);
    }
    double signal = 0;
    for (int j = 0; j < player.count;) {
        auto& voice = player.voices[size_t(player.sounding[size_t(j)])];
        signal += renderVoice(voice, monitor, sound, step);
        if (!voice.on && voice.gain <= 0.00005) {
            voice.sourceIndex = -1;
            player.sounding[size_t(j)] = player.sounding[size_t(--player.count)];
        } else {
            ++j;
        }
    }
    return signal * 0.82;
}

void Processor::allOff(int sample, juce::MidiBuffer& midi) {
    for (int i = 0; i < 3; ++i)
        stopLayer(i, sample, midi);
    stopBass(sample, midi);
    for (int p = 0; p < 128; ++p)
        if (voices[p].on)
            releaseVoice(p, sample, midi);
    allMicroOff(sample, midi);
}
// Centres the bends the current output used; leaving MPE also clears its zone, so a receiver
// returns to ordinary channel-1 playback.
void Processor::resetOutput(int sample, juce::MidiBuffer& midi) {
    if (outputMode == 1)
        midi.addEvent(juce::MidiMessage::pitchWheel(1, 8192), sample);
    if (outputMode == 2) {
        for (int channel = 2; channel <= 16; ++channel)
            midi.addEvent(juce::MidiMessage::pitchWheel(channel, 8192), sample);
        addRpn([&](const juce::MidiMessage& m) { midi.addEvent(m, sample); }, 1, 6, 0);
    }
}
void Processor::processBlockBypassed(juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi) {
    audio.clear();
    if (audio.getNumSamples() > 0) {
        allOff(0, midi);
        stopChordLayer(0, midi);
    } else
        chordMidiSounding = {};
    layerPlayers = {};
    reservedLayerChannels = 0;
    voices = {};
    microVoices = {};
    chordVoices = {};
    chordLayerPlaying = false;
    channelNotes = {};
    outputConfigured = false;
    familyLatch.store(false);
    heldTriggers = {};
    heldTranspose = {};
    trigger = -1;
    transpose = 0;
    wasPlaying = false;
    wasHostPlaying = hadHostPpq = false;
    microWasRunning = microWasHostPlaying = false;
    preview.store(false);
    chordPreview.store(false);
    heardChordPreview.store(false);
    audioChordPreview = false;
    if (cached.follow->load() <= 0.5f) {
        compositionRequested.store(false);
        compositionSourceSelected.store(false);
    }
    compositionPlaying.store(false);
    audioCompositionMode = false;
    heardCompositionSection.store(-1);
    playing.store(false);
    playBeat.store(-1);
    clearVisualState();
}
void Processor::noteOn(const composer::Note& n, int sourceIndex, int sample, juce::MidiBuffer& midi) {
    noteOnTuned(n, n.cents, sourceIndex, sample, midi);
}
void Processor::startClipNote(composer::Note n, const composer::Clip& clip, int steps, int sourceIndex, int sample,
                              juce::MidiBuffer& midi) {
    if (clip.standardTuning()) {
        noteOn(n, sourceIndex, sample, midi);
        return;
    }
    // A degree of another tuning sounds as the nearest key plus a bend; keys 60 and up move it by
    // steps of the phrase's own tuning (D7). Fit to scale then pulls it to the tuned scale.
    double hz = pitch::transposedFrequency(clip.tuning, clip.baseHz, n.pitch, steps);
    if (!audioChordPreview && cached.snap->load() > 0.5f)
        hz = audioScaleFit.apply(clip, hz);
    const auto encoded = pitch::midiPitch(hz);
    n.pitch = encoded.key;
    noteOnTuned(n, encoded.cents, sourceIndex, sample, midi);
}
Processor::TunedScaleFit Processor::tunedScaleFit(const microtonal::Settings& s) noexcept {
    TunedScaleFit fit;
    fit.enabled = true;
    fit.tuning = s.tuning;
    fit.count = juce::jlimit(0, pitch::maxDegrees, s.paletteCount);
    for (int i = 0; i < fit.count; ++i)
        fit.degrees[size_t(i)] = s.palette[size_t(i)] + s.tonic;
    return fit;
}
double Processor::TunedScaleFit::apply(const composer::Clip& clip, double hz) const noexcept {
    if (!enabled || clip.standardTuning() || !pitch::sameTuning(clip.tuning, tuning))
        return hz;
    return pitch::fitFrequency(clip.tuning, clip.baseHz, degrees.data(), count, hz);
}
void Processor::noteOnTuned(const composer::Note& n, double cents, int sourceIndex, int sample,
                            juce::MidiBuffer& midi) {
    auto& v = voices[n.pitch];
    if (v.on)
        releaseVoice(n.pitch, sample, midi);
    int channel = 1;
    if (outputMode == 2) {
        // An idle member channel with the oldest release tail; shared only when all are busy.
        channel = 2;
        for (int candidate = 3; candidate <= 16; ++candidate)
            if (((reservedLayerChannels & (1 << candidate)) == 0 || audioCompositionMode || audioMicrotonalMode) &&
                std::make_pair(channelNotes[size_t(candidate)] > 0, channelUse[size_t(candidate)]) <
                    std::make_pair(channelNotes[size_t(channel)] > 0, channelUse[size_t(channel)]))
                channel = candidate;
    }
    ++channelNotes[size_t(channel)];
    channelUse[size_t(channel)] = ++channelClock;
    if (outputMode != 0)
        midi.addEvent(juce::MidiMessage::pitchWheel(
                          channel, bendPosition(cents, outputMode == 2 ? mpeBendRange : outputBendRange)),
                      sample);
    v.on = true;
    v.channel = channel;
    v.sourceIndex = sourceIndex;
    v.remaining = n.duration;
    v.target = n.velocity / 127.0;
    v.increment = phaseIncrements[size_t(n.pitch)] * std::exp2(cents / 1200.0);
    midi.addEvent(juce::MidiMessage::noteOn(channel, n.pitch, juce::uint8(n.velocity)), sample);
    ++audioNoteOnSerial;
}
void Processor::releaseChordMidi(int sample, juce::MidiBuffer& midi) noexcept {
    for (int pitch = 0; pitch < 128; ++pitch)
        if (chordMidiSounding[size_t(pitch)]) {
            midi.addEvent(juce::MidiMessage::noteOff(16, pitch), sample);
            chordMidiSounding[size_t(pitch)] = false;
        }
}
void Processor::stopChordLayer(int sample, juce::MidiBuffer& midi) noexcept {
    for (auto& voice : chordVoices) {
        voice.on = false;
        voice.target = 0;
        voice.sourceIndex = -1;
    }
    releaseChordMidi(sample, midi);
    chordLayerPlaying = false;
    lastChordPhase = -1;
}
void Processor::scheduleChordLayer(bool run, bool restart, double beat, double step, int sample,
                                   juce::MidiBuffer& midi) noexcept {
    const bool sendChordMidi = cached.chordMidiOut->load() > 0.5f && outputMode != 2;
    if (!sendChordMidi)
        releaseChordMidi(sample, midi);
    if (!run || audioChords.count == 0) {
        if (chordLayerPlaying)
            stopChordLayer(sample, midi);
        return;
    }
    const double position = loopPosition(beat, audioChords.length);
    const bool chase = restart || !chordLayerPlaying || position + step * 0.5 < lastChordPhase;
    if (chase) {
        stopChordLayer(sample, midi);
        nextChordNote = 0;
    }
    chordLayerPlaying = true;
    for (int pitch = 0; pitch < 128; ++pitch) {
        auto& voice = chordVoices[size_t(pitch)];
        if (voice.on && voice.remaining <= 1e-9) {
            voice.on = false;
            voice.target = 0;
            voice.sourceIndex = -1;
            if (chordMidiSounding[size_t(pitch)]) {
                midi.addEvent(juce::MidiMessage::noteOff(16, pitch), sample);
                chordMidiSounding[size_t(pitch)] = false;
            }
        }
    }
    while (nextChordNote < audioChords.count) {
        const auto& n = audioChords.notes[nextChordNote];
        if (n.start > position + step * 0.5)
            break;
        const double remaining = n.start + n.duration - position;
        if (remaining > step * 0.5 && (chase || n.start >= position - step * 1.5)) {
            auto& voice = chordVoices[size_t(n.pitch)];
            voice.on = true;
            voice.target = n.velocity / 127.0;
            voice.remaining = remaining;
            voice.increment = phaseIncrements[size_t(n.pitch)];
            voice.sourceIndex = nextChordNote;
            ++chordNoteOnSerial;
            if (sendChordMidi) {
                if (chordMidiSounding[size_t(n.pitch)])
                    midi.addEvent(juce::MidiMessage::noteOff(16, n.pitch), sample);
                midi.addEvent(juce::MidiMessage::noteOn(16, n.pitch, juce::uint8(n.velocity)), sample);
                chordMidiSounding[size_t(n.pitch)] = true;
            }
        }
        ++nextChordNote;
    }
    if (sendChordMidi)
        for (int pitch = 0; pitch < 128; ++pitch) {
            const auto& voice = chordVoices[size_t(pitch)];
            if (!voice.on || chordMidiSounding[size_t(pitch)])
                continue;
            const int velocity = voice.sourceIndex >= 0 && voice.sourceIndex < audioChords.count
                                     ? audioChords.notes[voice.sourceIndex].velocity
                                     : juce::jlimit(1, 127, int(std::lround(voice.target * 127.0)));
            midi.addEvent(juce::MidiMessage::noteOn(16, pitch, juce::uint8(velocity)), sample);
            chordMidiSounding[size_t(pitch)] = true;
        }
    lastChordPhase = position;
}
double Processor::renderVoice(Voice& v, bool monitor, int sound, double step) noexcept {
    if (v.on)
        v.remaining -= step;
    const double target = monitor ? v.target : 0.0;
    v.gain += (target - v.gain) * (target > v.gain ? 0.004 : 0.0015);
    if (v.gain <= 0.00005)
        return 0;
    v.phase += v.increment;
    v.phase -= std::floor(v.phase);
    const double angle = juce::MathConstants<double>::twoPi * v.phase;
    const double fundamental = std::sin(angle);
    const double tone = sound == 1 ? fundamental
                        : sound == 2
                            ? (fundamental + 0.28 * std::sin(angle * 2) + 0.12 * std::sin(angle * 3)) / 1.12
                            : fundamental + 0.22 * std::sin(angle * 2.0);
    return v.gain * tone * 0.1;
}
Processor::HostTransport Processor::readHostTransport() noexcept {
    HostTransport clock;
    int signature = 0;
    if (auto* head = getPlayHead()) {
        if (const auto position = head->getPosition()) {
            clock.playing = position->getIsPlaying();
            if (const auto bpm = position->getBpm(); bpm && std::isfinite(*bpm) && *bpm > 0)
                clock.bpm = *bpm;
            if (const auto ppq = position->getPpqPosition(); ppq && std::isfinite(*ppq)) {
                clock.hasPpq = true;
                clock.ppq = clock.barAlignedPpq = *ppq;
            }
            if (const auto meter = position->getTimeSignature(); meter &&
                meter->numerator >= 1 && meter->numerator <= 32 && meter->denominator >= 1 &&
                meter->denominator <= 32 && (meter->denominator & (meter->denominator - 1)) == 0) {
                signature = (meter->numerator << 8) | meter->denominator;
                const double bar = meter->numerator * 4.0 / meter->denominator;
                if (const auto start = position->getPpqPositionOfLastBarStart();
                    clock.hasPpq && start && std::isfinite(*start) &&
                    clock.ppq >= *start && clock.ppq - *start < bar) {
                    // A time-signature change or project pickup can put the bar line off PPQ modulo bar.
                    const auto count = position->getBarCount();
                    const double barIndex = count ? double(*count) : std::round(*start / bar);
                    const double aligned = barIndex * bar + (clock.ppq - *start);
                    if (std::isfinite(aligned))
                        clock.barAlignedPpq = aligned;
                }
            }
            // JUCE standalone supplies a synthetic playhead with only sample/second timestamps.
            // A host that only publishes play/stop remains identifiable after its first Play.
            clock.available = hostHadTransport || clock.playing || clock.hasPpq || clock.bpm > 0 || signature > 0;
        }
    }
    if (clock.available && clock.bpm<=0)
        clock.bpm = hostBpm.load(std::memory_order_relaxed);
    hostHadTransport = clock.available;
    hostBpm.store(clock.bpm, std::memory_order_relaxed);
    hostMeterSignature.store(signature, std::memory_order_relaxed);
    return clock;
}
void Processor::processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi) {
    juce::ScopedNoDenormals noDenormals;
    audio.clear();
    outputMidi.clear();
    const int samples = audio.getNumSamples();
    if (samples <= 0)
        return;
    const auto host = readHostTransport();
    if (compositionSourceSelected.load() || audioCompositionMode) {
        const bool entering = !audioCompositionMode;
        processCompositionBlock(audio, midi, host);
        if (entering) {
            layerPlayers = {};
            reservedLayerChannels = 0;
        }
        return;
    }
    if (microtonalMode.load()) {
        const bool entering = !audioMicrotonalMode;
        processMicrotonalBlock(audio, midi, host);
        if (entering) {
            layerPlayers = {};
            reservedLayerChannels = 0;
        }
        return;
    }
    if (audioMicrotonalMode) {
        allOff(0, outputMidi);
        resetOutput(0, outputMidi);
        voices = {};
        microVoices = {};
        channelNotes = {};
        outputMode = 0;
        outputConfigured = false;
        wasPlaying = false;
        audioSelection = -1;
        audioMicrotonalMode = false;
        microWasRunning = false;
    }
    std::array<bool, 3> layersChanged{};
    bool bankChanged = false, chordsChanged = false, regionChanged = false, bassChanged = false;
    {
        juce::SpinLock::ScopedTryLockType lock(exchangeLock);
        if (lock.isLocked() && pendingMicroRevision != audioScaleFitRevision) {
            audioScaleFit = tunedScaleFit(pendingMicro.settings);
            audioScaleFitRevision = pendingMicroRevision;
        }
        if (lock.isLocked() && pendingRegionSerial != audioRegionSerial) {
            audioRequestedRegion = pendingRegion;
            const bool switchingLater = !audioChordPreview && wasPlaying &&
                                        cached.quantiseSwitch->load() > 0.5f &&
                                        selected.load() != audioSelection;
            if (!switchingLater) {
                regionChanged = (audioRegion.enabled && audioRegion.slot == audioSelection) ||
                                (audioRequestedRegion.enabled && audioRequestedRegion.slot == selected.load());
                audioRegion = audioRequestedRegion;
            }
            audioRegionSerial = pendingRegionSerial;
        }
        if (lock.isLocked() && pendingRevision != audioRevision) {
            const int slot = juce::jlimit(0, 11, audioSelection);
            const bool nextHasDraft = pendingHasDraft && pendingDraftSlot == slot;
            const auto& nextClip = audioChordPreview ? pendingChords
                                   : audioCompare    ? pendingComparison
                                   : nextHasDraft    ? pendingDraft
                                                     : pendingBank[slot];
            const bool switchingLater = !audioChordPreview && wasPlaying &&
                                        cached.quantiseSwitch->load() > 0.5f &&
                                        selected.load() != audioSelection;
            bankChanged = audioSelection >= 0 && !switchingLater && !samePlayback(activeClip, nextClip);
            const int bassIndex = audioCompare   ? composer::slotCount
                                  : nextHasDraft ? composer::slotCount + 1
                                                 : slot;
            // Bass edits have their own cursor. Joining or removing this layer must not
            // restart the melody even when auditioning with the transport stopped.
            if (audioSelection >= 0 && !switchingLater && !audioChordPreview) {
                bassChanged = activeClip.phraseBass != nextClip.phraseBass;
                activeClip.phraseBass = nextClip.phraseBass;
                if (nextClip.hasBassArrangement()) {
                    for (int k = 0; k < 2; ++k)
                        bassChanged |= !samePlayback(activeBass[k], (*pendingBass)[bassIndex][k]);
                    if (bassChanged)
                        activeBass = (*pendingBass)[bassIndex];
                }
            }
            layersChanged = acceptLayerChanges();
            if (pendingBassAudio)
                *audioBass = *pendingBass;
            audioBank = pendingBank;
            audioComparison = pendingComparison;
            audioDraft = pendingDraft;
            chordsChanged = !samePlayback(audioChords, pendingChords);
            audioChords = pendingChords;
            audioHasDraft = pendingHasDraft;
            audioDraftSlot = pendingDraftSlot;
            audioRevision = pendingRevision;
        }
    }
    const bool follow = cached.follow->load() > 0.5f && host.available;
    const bool hostPlaying = follow && host.playing;
    const double bpm = follow && host.bpm > 0 ? host.bpm : cached.tempo->load();
    displayTempo.store(bpm);
    const double step = bpm / (60.0 * rate);
    const bool hasPosition = host.hasPpq;
    const double ppq = cached.hostMeter->load() > 0.5f ? host.barAlignedPpq : host.ppq;
    const bool hostJump = follow && hostPlaying && hasPosition &&
                          (!wasHostPlaying || !hadHostPpq || std::abs(ppq - expectedPpq) > step * 2.0);
    // While stopped, audition and MIDI keys run from beat one at the DAW tempo.
    // Once transport owns the clock, its Stop must also end a latched riff.
    if (follow && hostPlaying != wasHostPlaying) {
        preview.store(false);
        chordPreview.store(false);
        familyLatch.store(false);
        trigger = -1;
        heldTriggers = {};
    }
    const int melodyOutput = microtonalOutput(), bendRange = int(cached.bendRange->load());
    if (bendRange != outputBendRange) {
        outputBendRange = bendRange;
        outputConfigured = outputMode != 1 && outputConfigured;
    }
    const bool panicNow = panicRequested.exchange(false);
    if (panicNow) {
        familyLatch.store(false);
        allOff(0, outputMidi);
        stopChordLayer(0, outputMidi);
        for (int channel = 1; channel <= (outputMode == 2 ? 16 : 1); ++channel) {
            outputMidi.addEvent(juce::MidiMessage::controllerEvent(channel, 64, 0), 0);
            outputMidi.addEvent(juce::MidiMessage::allNotesOff(channel), 0);
        }
        heldTriggers = {};
        heldTranspose = {};
        trigger = -1;
        transpose = 0;
    }
    bool chaseMelody = false;
    bool restart = bankChanged || hostJump || follow != lastFollow || (regionChanged && !audioChordPreview);
    auto loopBounds = [this] {
        if (!audioChordPreview && audioRegion.enabled && audioRegion.slot == audioSelection) {
            const double end = std::min(activeClip.length, audioRegion.end);
            if (audioRegion.start < end)
                return std::make_pair(audioRegion.start, end);
        }
        return std::make_pair(0.0, activeClip.length);
    };
    auto incoming = midi.cbegin();
    const auto end = midi.cend();
    const bool monitor = cached.monitor->load() > 0.5f;
    const float volume = cached.volume->load();
    const int auditionSound = int(cached.auditionSound->load());
    const bool quantise = cached.quantiseSwitch->load() > 0.5f;
    const bool accompany = cached.auditionChords->load() > 0.5f;
    const bool chordMidiRequested = cached.chordMidiOut->load() > 0.5f;
    float blockPeak = 0;
    const bool captureArmed = cached.capturePhrase->load() > 0.5f;
    if (captureArmed && !captureAudioArmed) {
        captureOrigin.store(captureWrite.load(std::memory_order_relaxed), std::memory_order_relaxed);
        captureAudioArmed = true;
    } else if (!captureArmed)
        captureAudioArmed = false;
    for (int sample = 0; sample < samples; ++sample) {
        bool restartLayer = (sample == 0 && chordsChanged) ||
                            (loopBoundary && !audioChordPreview && audioRegion.enabled &&
                             audioRegion.slot == audioSelection);
        const int priorTranspose = transpose;
        while (incoming != end && (*incoming).samplePosition <= sample) {
            const auto event = *incoming;
            ++incoming;
            // Long messages (notably SysEx) own heap storage in MidiMessage.
            // Forward their bytes without constructing that owning copy on audio.
            if (event.numBytes > 3) {
                outputMidi.addEvent(event.data, event.numBytes, sample);
                continue;
            }
            const auto message = event.getMessage();
            const int pitch = message.isNoteOnOrOff() ? message.getNoteNumber() : -1;
            if (cached.capturePhrase->load() > 0.5f && message.isNoteOnOrOff() && captureEvents != nullptr) {
                const auto index = captureWrite.load(std::memory_order_relaxed);
                auto& event = (*captureEvents)[index % uint32_t(captureCapacity)];
                const double clock = hasPosition ? host.ppq : captureClock;
                event.ppq = clock + sample * step;
                event.pitch = pitch;
                event.velocity = message.isNoteOn() ? message.getVelocity() : 0;
                captureWrite.store(index + 1, std::memory_order_release);
            } else if (pitch >= 48 && pitch < 60) {
                const int slot = pitch - 48;
                heldTriggers[slot] = audioBank[slot].riffKey < 0 && message.isNoteOn();
                if (message.isNoteOn()) {
                    const bool family = audioBank[slot].riffKey >= 0;
                    familyLatch.store(family);
                    trigger = family ? -1 : slot;
                    selectSlot(slot);
                    compareRequested.store(false);
                    chordPreview.store(false);
                    if (!family || !quantise || !wasPlaying || slot == audioSelection)
                        restart = true;
                } else if (trigger == slot) {
                    trigger = -1;
                    for (int i = 11; i >= 0; --i)
                        if (heldTriggers[i]) {
                            trigger = i;
                            selectSlot(i);
                            restart = true;
                            break;
                        }
                }
            } else if (pitch >= 60) {
                heldTranspose[pitch] = message.isNoteOn();
                if (message.isNoteOn())
                    transpose = pitch - 60;
                else {
                    transpose = 0;
                    for (int i = 127; i >= 60; --i)
                        if (heldTranspose[i]) {
                            transpose = i - 60;
                            break;
                        }
                }
            } else if (message.isAllNotesOff() || message.isAllSoundOff()) {
                allOff(sample, outputMidi);
                stopChordLayer(sample, outputMidi);
                familyLatch.store(false);
                trigger = -1;
                heldTriggers = {};
                heldTranspose = {};
                transpose = 0;
                preview.store(false);
                chordPreview.store(false);
                outputMidi.addEvent(message, sample);
            } else {
                outputMidi.addEvent(message, sample);
            }
        }
        const int slot = selected.load();
        const bool requestedA = compareRequested.load() && comparisonAvailable.load();
        const bool requestedDraft = audioHasDraft && audioDraftSlot == slot;
        const bool wantsChords = chordPreview.load();
        const bool previewOn = preview.load();
        // A UI request may arrive after the bank exchange or while its lock is busy.
        // Wait for the first published chord clip rather than briefly playing the melody.
        const bool run = !panicNow && (!wantsChords || audioChords.count > 0) &&
                         (hostPlaying || previewOn || trigger >= 0 || familyLatch.load());
        const bool requestedChords = wantsChords && previewOn && audioChords.count > 0;
        const bool sourceChanged = requestedChords != audioChordPreview;
        const bool requestChanged =
            !requestedChords &&
            (slot != audioSelection || requestedA != audioCompare || requestedDraft != audioDraftActive);
        const bool adopt = restart || sourceChanged || run != wasPlaying || audioSelection < 0 ||
                           (requestChanged && (!quantise || !wasPlaying || loopBoundary));
        const auto& upcoming = !adopt            ? activeClip
                               : requestedChords ? audioChords
                               : requestedA      ? audioComparison
                               : requestedDraft  ? audioDraft
                                                 : audioBank[slot];
        // Another tuning needs bends: one channel for a melody, MPE for chords or when chosen.
        const int requestedOutput = !upcoming.standardTuning() ? (upcoming.polyphonic || cached.microOutput->load() > 0.5f ? 2 : 1)
                                    : requestedChords          ? 0
                                                               : melodyOutput;
        if (requestedOutput != outputMode) {
            // Sounding notes end on the channels on which they began, before resetting bends/MPE.
            allOff(sample, outputMidi);
            releaseChordMidi(sample, outputMidi);
            resetOutput(sample, outputMidi);
            outputMode = requestedOutput;
            outputConfigured = false;
        }
        const bool boundarySwitch = loopBoundary && requestChanged;
        if (adopt) {
            allOff(sample, outputMidi);
            restartLayer = true;
            audioSelection = slot;
            audioRegion = audioRequestedRegion;
            audioChordPreview = requestedChords;
            audioCompare = requestedA;
            audioDraftActive = requestedDraft;
            audibleSlot.store(slot);
            heardComparison.store(!audioChordPreview && requestedA);
            activeClip = audioChordPreview ? audioChords
                         : audioCompare    ? audioComparison
                         : requestedDraft  ? audioDraft
                                           : audioBank[slot];
            if (activeClip.hasBassArrangement() && !audioChordPreview) {
                const int index = audioCompare     ? composer::slotCount
                                  : requestedDraft ? composer::slotCount + 1
                                                   : slot;
                activeBass = (*audioBass)[index];
            }
            nextBass = 0;
            const auto bounds = loopBounds();
            phase = bounds.first + (!boundarySwitch && hostPlaying && hasPosition
                                        ? loopPosition(ppq + sample * step, bounds.second - bounds.first)
                                        : 0.0);
            const bool scoped = !audioChordPreview && audioRegion.enabled && audioRegion.slot == audioSelection &&
                                audioRegion.start < bounds.second;
            accompanimentBeat = scoped ? phase
                                : hostPlaying && hasPosition ? ppq + sample * step : 0.0;
            nextNote = 0;
            chaseMelody = run && hostPlaying && hasPosition && !boundarySwitch;
            restart = false;
        }
        loopBoundary = false;
        const auto& clip = activeClip;
        // Phrase layers and the accompaniment are 12-TET material; a phrase in another tuning plays alone.
        const bool tunedClip = !clip.standardTuning();
        const auto bounds = loopBounds();
        const double loopStart = bounds.first, loopEnd = bounds.second;
        const bool regionLoop = !audioChordPreview && audioRegion.enabled && audioRegion.slot == audioSelection &&
                                audioRegion.start < loopEnd;
        wasPlaying = run;
        heardChordPreview.store(run && audioChordPreview);
        for (int p = 0; p < 128; ++p)
            if (voices[p].on && voices[p].remaining <= 1.0e-9)
                releaseVoice(p, sample, outputMidi);
        // Each start of playback repeats the setup, in case the receiver was reset meanwhile.
        if (!run)
            outputConfigured = false;
        else if (outputMode != 0 && !outputConfigured) {
            microtonalSetup(outputMode, outputBendRange,
                            [&](const juce::MidiMessage& m) { outputMidi.addEvent(m, sample); });
            outputConfigured = true;
        }
        const auto& layers = (*renderedLayers)[audioCompare ? composer::slotCount : audioSelection];
        int channels = 0;
        if (!audioChordPreview && !tunedClip) {
            if (clip.hasBassArrangement())
                channels |= 1 << 15;
            for (int i = 0; i < 3; ++i)
                if (layers.clips[size_t(i)].count > 0)
                    channels |= 1 << (15 - i);
        }
        // Release removed notes before handing their MIDI channel back to MPE or
        // to the legacy family bass, including same-pitch attacks on this sample.
        if (sample == 0)
            for (int i = 0; i < 3; ++i)
                if (layersChanged[size_t(i)] && layerPlayers[size_t(i)].enabled && layers.clips[size_t(i)].count == 0)
                    stopLayer(i, sample, outputMidi);
        const int addedChannels = channels & ~reservedLayerChannels;
        reservedLayerChannels = channels;
        const bool retune = run && (clip.riffKey >= 0 || channels != 0) && priorTranspose != transpose;
        shownTranspose.store(transpose, std::memory_order_relaxed);
        if (retune) {
            allOff(sample, outputMidi);
            nextNote = 0;
            nextBass = 0;
            chaseMelody = true;
        }
        const int soloTrack = audioChordPreview ? -1 : soloLayer.load(std::memory_order_relaxed);
        const bool legacyBassSolo = !audioChordPreview && soloBassSlot.load() == audioSelection &&
                                    clip.bassMode(int(cached.familyBass->load())) > 0;
        const int effectiveSolo = soloTrack >= 0 ? soloTrack : (legacyBassSolo ? 1 : -1);
        const auto audible = [&](int track) {
            return audioChordPreview || (effectiveSolo >= 0 ? effectiveSolo == track : !layers.muted[size_t(track)]);
        };
        const int bassMode = run && !audioChordPreview && audible(1) && layers.clips[0].count == 0
                                 ? clip.bassMode(int(cached.familyBass->load())) : 0;
        const bool melodyMuted = !audible(0);
        const bool unmuteMelody = audioBassSolo && !melodyMuted;
        if (melodyMuted && !audioBassSolo) {
            for (int p = 0; p < 128; ++p)
                if (voices[p].on)
                    releaseVoice(p, sample, outputMidi);
        } else if (addedChannels != 0 && outputMode == 2 && !melodyMuted) {
            // Evacuate only MPE member channels now hosting an independent part.
            for (int p = 0; p < 128; ++p) {
                const auto& voice = voices[p];
                if (!voice.on || (addedChannels & (1 << voice.channel)) == 0)
                    continue;
                const int index = voice.sourceIndex;
                auto note = renderedNote(clip.notes[index], clip, transpose, index);
                note.pitch = p;
                note.duration = voice.remaining;
                noteOn(note, index, sample, outputMidi);
            }
        }
        const bool chaseNotes = chaseMelody || unmuteMelody;
        if (unmuteMelody)
            nextNote = 0;
        audioBassSolo = melodyMuted;
        if (run && !melodyMuted) {
            while (nextNote < clip.count) {
                const auto& raw = clip.notes[nextNote];
                if (regionLoop && (raw.start < loopStart || raw.start >= loopEnd)) {
                    ++nextNote;
                    continue;
                }
                auto n = audioChordPreview ? raw : renderedNote(raw, clip, transpose, nextNote);
                if (regionLoop) {
                    n.start = juce::jlimit(loopStart, loopEnd - 1.0e-9, n.start);
                    n.duration = std::min(n.duration, loopEnd - n.start);
                }
                if (n.start > phase + step * 0.5)
                    break;
                if (chaseNotes && n.start < phase)
                    n.duration -= phase - n.start;
                if (n.duration > 0 && (chaseNotes || n.start >= phase - step * 1.5))
                    startClipNote(n, clip, audioChordPreview ? 0 : transpose, nextNote, sample, outputMidi);
                ++nextNote;
            }
        }
        const bool refreshBass = sample == 0 && bassChanged;
        const bool chaseBass = chaseMelody || lastBassMode != bassMode || restartLayer || refreshBass;
        if (refreshBass || lastBassMode != bassMode || (bassVoice.on && bassVoice.remaining <= 1e-9))
            stopBass(sample, outputMidi);
        if (chaseBass)
            nextBass = 0;
        lastBassMode = bassMode;
        if (bassMode > 0) {
            const auto& part = activeBass[bassMode - 1];
            while (nextBass < part.count) {
                auto n = renderedNote(part.notes[nextBass], part, transpose, nextBass);
                if (n.start > phase + step * .5)
                    break;
                ++nextBass;
                const double remaining = std::min(n.start + n.duration, loopEnd) - phase;
                if (remaining <= 0 || (!chaseBass && n.start < phase - step * 1.5))
                    continue;
                stopBass(sample, outputMidi);
                bassMidiNote = n.pitch;
                bassVoice.on = true;
                bassVoice.remaining = remaining;
                bassVoice.target = n.velocity / 127.;
                bassVoice.increment = phaseIncrements[n.pitch];
                if (outputMode == 2)
                    outputMidi.addEvent(juce::MidiMessage::pitchWheel(15, 8192), sample);
                outputMidi.addEvent(juce::MidiMessage::noteOn(15, n.pitch, juce::uint8(n.velocity)), sample);
            }
        }
        chaseMelody = false;
        const bool chordOutput = monitor || (chordMidiRequested && outputMode != 2);
        scheduleChordLayer(run && effectiveSolo < 0 && chordOutput && accompany && !audioChordPreview && !tunedClip &&
                               audioChords.standardTuning(),
                           restartLayer, accompanimentBeat, step, sample, outputMidi);
        double signal =
            (bassVoice.on || bassVoice.gain > .00005) ? .82 * renderVoice(bassVoice, monitor, 0, step) : 0.;
        for (int i = 0; i < 3; ++i) {
            const auto& part = layers.clips[size_t(i)];
            const bool enabled = run && !audioChordPreview && !tunedClip && part.count > 0 && audible(i + 1);
            signal += renderLayer(i, part, enabled, sample == 0 && layersChanged[size_t(i)],
                                  loopStart, loopEnd, step, monitor, i == 0 ? 0 : auditionSound, sample, outputMidi);
        }
        for (int p = 0; p < 128; ++p) {
            // A released voice below the tail threshold no longer changes the mix.
            if (voices[p].on || voices[p].gain > 0.00005)
                signal += renderVoice(voices[p], monitor, auditionSound, step);
            if (chordVoices[p].on || chordVoices[p].gain > 0.00005)
                signal += renderVoice(chordVoices[p], monitor, auditionSound, step) * 0.65;
        }
        reverbMix.setTargetValue(cached.auditionReverb->load());
        const float mix = reverbMix.getNextValue();
        float leftOut = 0.0f, rightOut = 0.0f;
        if (mix <= 0.0f) {
            leftOut = rightOut = float(std::tanh(signal * volume));
        } else {
            const float dry = float(signal * volume);
            float wetLeft = 0.0f, wetRight = 0.0f;
            auditionReverbFx.process(dry, dry, wetLeft, wetRight);
            leftOut = float(std::tanh(dry * (1.0f - mix) + wetLeft * mix));
            rightOut = float(std::tanh(dry * (1.0f - mix) + wetRight * mix));
        }
        if (audio.getNumChannels() > 0)
            audio.setSample(0, sample, leftOut);
        for (int ch = 1; ch < audio.getNumChannels(); ++ch)
            audio.setSample(ch, sample, audio.getNumChannels() == 2 ? rightOut : leftOut);
        if (audio.getNumChannels() > 0)
            blockPeak = std::max(blockPeak, std::abs(leftOut));
        if (audio.getNumChannels() > 1)
            blockPeak = std::max(blockPeak, std::abs(rightOut));
        if (run) {
            accompanimentBeat += step;
            phase += step;
            if (phase >= loopEnd - step * 0.0001) {
                phase = loopStart + std::fmod(std::max(0.0, phase - loopEnd), loopEnd - loopStart);
                if (regionLoop) {
                    allOff(sample, outputMidi);
                    accompanimentBeat = phase;
                }
                nextNote = 0;
                nextBass = 0;
                for (auto& player : layerPlayers)
                    player.next = 0;
                loopBoundary = true;
                if (cached.evolveEachLoop->load() > 0.5f)
                    evolveLoopRequested.store(true, std::memory_order_release);
            }
        }
    }
    heardChordLayer.store(chordLayerPlaying);
    chordBeat.store(wasPlaying && (audioChordPreview || chordLayerPlaying)
                        ? loopPosition(audioChordPreview ? phase : accompanimentBeat, audioChords.length)
                        : -1.0);
    playing.store(wasPlaying);
    playBeat.store(wasPlaying ? phase : -1.0);
    expectedPpq = ppq + samples * step;
    captureClock = (hasPosition ? host.ppq : captureClock) + samples * step;
    hadHostPpq = hasPosition;
    wasHostPlaying = hostPlaying;
    lastFollow = follow;
    // Keep our preallocated work buffer. swapWith would donate its capacity
    // to the host and make the next large message allocate here. Appending
    // reuses the host's current input capacity; as with any JUCE MIDI producer,
    // the host must provide room for additional generated output events.
    midi.clear();
    midi.addEvents(outputMidi, 0, -1, 0);
    publishVisualState(blockPeak);
}
