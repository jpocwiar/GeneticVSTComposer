#include "PlaybackHelpers.h"
#include "PluginProcessor.h"
#include <cmath>
#include <tuple>

using Processor = GeneticVSTComposerJUCEAudioProcessor;
namespace {
bool sameSearchSettings(const microtonal::Settings& a, const microtonal::Settings& b) {
    const auto inputs = [](const microtonal::Settings& s) {
        return std::tie(s.baseHz, s.beats, s.consonance, s.diversity, s.motion, s.density, s.mutation,
                        s.octaves, s.population, s.generations, s.seed, s.bars, s.numerator, s.denominator,
                        s.division, s.groups, s.groupCount, s.groupUnit, s.phraseType, s.mode, s.dynamics,
                        s.syncopation, s.space, s.arousal, s.weirdness, s.crossover, s.lockRhythm,
                        s.palette, s.paletteCount, s.grammar);
    };
    return microtonal::sameTuning(a.tuning, b.tuning) && inputs(a) == inputs(b);
}
microtonal::Clip performedPair(const microtonal::Clip& melody, const microtonal::Clip& chords,
                               const microtonal::Settings& settings, std::string* error = nullptr) {
    auto rendered = melody;
    for (int i = 0; i < rendered.count; ++i)
        rendered.notes[size_t(i)] = microtonal::performedEvent(melody, i, settings);
    return microtonal::combine(rendered, chords, error);
}
microtonal::Score evaluateWorkspaceMelody(const Processor::MicrotonalWorkspace& workspace) {
    const auto& c = workspace.clip;
    const auto& h = workspace.chords;
    const bool compatible = h.count > 0 && c.baseHz == h.baseHz && microtonal::sameTuning(c.tuning, h.tuning);
    return microtonal::evaluate(c, workspace.settings, compatible ? &h : nullptr);
}
bool sameSoundingClip(const microtonal::Clip& a, const microtonal::Clip& b) {
    if (a.count != b.count || a.length != b.length || a.baseHz != b.baseHz || a.grid != b.grid ||
        a.seed != b.seed || a.polyphonic != b.polyphonic || !microtonal::sameTuning(a.tuning, b.tuning))
        return false;
    for (int i = 0; i < a.count; ++i) {
        const auto& x = a.notes[size_t(i)];
        const auto& y = b.notes[size_t(i)];
        if (x.start != y.start || x.duration != y.duration || x.degree != y.degree || x.velocity != y.velocity)
            return false;
    }
    return true;
}
// MIDI is an output encoding only. Pitches remain degrees / double-precision Hz in the document.
std::pair<int, double> midiPitch(const microtonal::Clip& clip, int degree) {
    const double pitch = 69.0 + 12.0 * std::log2(microtonal::frequency(clip, degree) / 440.0);
    const int key = std::clamp(int(std::lround(pitch)), 0, 127);
    return {key, (pitch - key) * 100.0};
}
juce::ValueTree tuningState(const microtonal::Tuning& t) {
    return juce::ValueTree(
        "PitchSpace", {{"rational", t.rational},
                       {"divisions", t.divisions},
                       {"ratios", t.rational ? juce::String(microtonal::ratioText(t)) : juce::String()}});
}
bool readTuning(const juce::ValueTree& state, microtonal::Tuning& t) {
    if (!state.isValid())
        return false;
    t.rational = state.getProperty("rational", false);
    const double divisions = state.getProperty("divisions", 0);
    if (!std::isfinite(divisions) || divisions < 2 || divisions > microtonal::maxDegrees ||
        std::floor(divisions) != divisions)
        return false;
    t.divisions = int(divisions);
    if (t.rational) {
        const int expected = t.divisions;
        std::string error;
        if (!microtonal::parseRatios(state.getProperty("ratios").toString().toStdString(), t, error) ||
            t.divisions != expected)
            return false;
    }
    return microtonal::valid(t);
}
juce::ValueTree microClipState(const microtonal::Clip& c, const char* type) {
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
    clip.addChild(tuningState(c.tuning), -1, nullptr);
    for (int i = 0; i < c.count; ++i) {
        const auto& n = c.notes[size_t(i)];
        clip.addChild(juce::ValueTree("Degree", {{"start", n.start},
                                                 {"duration", n.duration},
                                                 {"degree", n.degree},
                                                 {"velocity", n.velocity},
                                                 {"locked", n.locked}}),
                      -1, nullptr);
    }
    return clip;
}
bool readMicroClip(const juce::ValueTree& state, microtonal::Clip& c) {
    if (!state.isValid() || !readTuning(state.getChildWithName("PitchSpace"), c.tuning))
        return false;
    c.baseHz = state.getProperty("baseHz", c.baseHz);
    c.length = state.getProperty("length", c.length);
    c.seed = uint32_t(juce::int64(state.getProperty("seed", 0)));
    c.numerator = state.getProperty("numerator", 4);
    c.denominator = state.getProperty("denominator", 4);
    c.grid = state.getProperty("grid", 0.5);
    c.groupUnit = state.getProperty("groupUnit", 4);
    c.polyphonic = state.getProperty("polyphonic", false);
    c.favourite = state.getProperty("favourite", false);
    const auto grouping = state.getProperty("groups").toString();
    if (grouping.isNotEmpty()) {
        std::string error;
        if (!composer::parseGrouping(grouping.toStdString(), c.groups, c.groupCount, error))
            return false;
    }
    for (const auto& child : state) {
        if (child.hasType("PitchSpace"))
            continue;
        if (!child.hasType("Degree") || c.count >= microtonal::maxEvents)
            return false;
        const double degree = child.getProperty("degree", -1), velocity = child.getProperty("velocity", 0);
        if (!std::isfinite(degree) || degree < 0 || degree > microtonal::maxDegrees * 3 ||
            std::floor(degree) != degree || !std::isfinite(velocity) || velocity < 1 || velocity > 127 ||
            std::floor(velocity) != velocity)
            return false;
        c.notes[size_t(c.count++)] = {double(child.getProperty("start", -1)),
                                      double(child.getProperty("duration", -1)), int(degree), int(velocity),
                                      bool(child.getProperty("locked", false))};
    }
    return microtonal::valid(c);
}
} // namespace
Processor::MicrotonalWorkspace Processor::microtonalSnapshot() const {
    std::lock_guard<std::mutex> lock(documentMutex);
    auto copy = microWorkspace;
    const int requested = requestedMicroSlot();
    if (copy.selected != requested) {
        copy.selected = requested;
        copy.clip = copy.variations[size_t(requested)];
        copy.stats.best = evaluateWorkspaceMelody(copy);
    }
    return copy;
}
void Processor::applyMicroPadSelectionLocked() {
    const int selectedSlot = requestedMicroSlot();
    if (microWorkspace.selected == selectedSlot)
        return;
    microWorkspace.selected = selectedSlot;
    microWorkspace.clip = microWorkspace.variations[size_t(selectedSlot)];
    microWorkspace.stats.best = evaluateWorkspaceMelody(microWorkspace);
    // The callback has already scheduled the choice. Only the editor needs a revision here.
    microRevision.fetch_add(1);
}
microtonal::Stats Processor::microtonalSearchStats(bool chords) const {
    std::lock_guard<std::mutex> lock(documentMutex);
    return chords ? microWorkspace.chordStats : microWorkspace.stats;
}
juce::Result Processor::copyMelodyToMicrotonal() {
    std::lock_guard<std::mutex> lock(documentMutex);
    applyMicroPadSelectionLocked();
    const auto& source = bank[size_t(selected.load())];
    if (source.count == 0)
        return juce::Result::fail("Choose a Melody variation containing notes.");
    if (microWorkspace.clip.favourite)
        return juce::Result::fail("Choose an unpinned destination variation.");
    const auto& destination = microWorkspace.clip;
    if (std::any_of(destination.notes.begin(), destination.notes.begin() + destination.count,
                    [](const auto& n) { return n.locked; }))
        return juce::Result::fail("Choose a destination variation without locked notes.");

    const auto& s = microWorkspace.settings;
    microtonal::Clip copy;
    copy.tuning = s.tuning;
    copy.baseHz = s.baseHz;
    copy.length = source.length;
    copy.grid = source.grid;
    copy.numerator = source.numerator;
    copy.denominator = source.denominator;
    copy.groups = source.groups;
    copy.groupCount = source.groupCount;
    copy.groupUnit = source.groupUnit;
    copy.seed = source.seed;
    // Both axes are in cents relative to the chosen base, including for unequal ratio scales.
    std::vector<std::pair<double, int>> pitches;
    for (int d = 0; d <= s.octaves * s.tuning.divisions; ++d) {
        if (!s.paletteCount || std::binary_search(s.palette.begin(), s.palette.begin() + s.paletteCount,
                                                  d % s.tuning.divisions))
            pitches.emplace_back(microtonal::cents(s.tuning, d), d);
    }
    const double concertA = 1200.0 * std::log2(440.0 / s.baseHz);
    for (int i = 0; i < source.count; ++i) {
        const auto& n = source.notes[size_t(i)];
        const double target = concertA + (n.pitch - 69) * 100.0 + n.cents;
        const auto nearest = std::min_element(pitches.begin(), pitches.end(), [target](auto a, auto b) {
            return std::abs(a.first - target) < std::abs(b.first - target);
        });
        copy.notes[size_t(copy.count++)] = {n.start, n.duration, nearest->second, n.velocity, n.locked};
    }
    if (!microtonal::valid(copy))
        return juce::Result::fail("Choose a single-voice melody with non-overlapping notes of at least 0.001 beats.");
    if (microSearchActive.load())
        cancelled.store(true);
    pushMicrotonalHistoryLocked();
    microWorkspace.clip = copy;
    microWorkspace.variations[size_t(microWorkspace.selected)] = copy;
    microWorkspace.stats = {};
    microWorkspace.stats.best = evaluateWorkspaceMelody(microWorkspace);
    publishMicrotonalLocked();
    return juce::Result::ok();
}
void Processor::publishMicrotonalLocked(bool searchInputsChanged, bool padClipsChanged) {
    if (searchInputsChanged)
        ++microSearchRevision;
    const auto clip = microtonalPlaybackClipLocked(microPlaybackSource);
    std::unique_ptr<microtonal::Bank> pads;
    if (padClipsChanged && microWorkspace.settings.midiPads) {
        pads = std::make_unique<microtonal::Bank>();
        if (microPlaybackSource != 2) {
            *pads = microWorkspace.variations;
        } else {
            for (int i = 0; i < microtonal::slotCount; ++i) {
                const auto& melody = microWorkspace.variations[size_t(i)];
                if (melody.count)
                    (*pads)[size_t(i)] = microtonalPlaybackClipLocked(2, &melody);
            }
        }
    }
    juce::SpinLock::ScopedLockType lock(exchangeLock);
    if (pads) {
        pendingMicroPads.swap(pads);
        newMicroPads = true;
    }
    pendingMicro.settings = microWorkspace.settings;
    pendingMicro.clip = clip;
    pendingMicro.source = microPlaybackSource;
    pendingMicro.slot = microPlaybackSource == 1 ? -1 : microWorkspace.selected;
    pendingMicroRevision = microRevision.fetch_add(1) + 1;
    microPadSelection.store((pendingMicroRevision << 4) | uint64_t(microWorkspace.selected));
}
microtonal::Clip Processor::microtonalPlaybackClipLocked(int source, const microtonal::Clip* variation,
                                                         std::string* error) const {
    if (source == 1)
        return microWorkspace.chords;
    const auto& melody = variation ? *variation : microWorkspace.clip;
    if (source == 2)
        return performedPair(melody, microWorkspace.chords, microWorkspace.settings, error);
    return melody;
}
juce::Result Processor::microtonalPairAvailability() const {
    std::lock_guard<std::mutex> lock(documentMutex);
    std::string error;
    microtonalPlaybackClipLocked(2, &microWorkspace.variations[size_t(requestedMicroSlot())], &error);
    return error.empty() ? juce::Result::ok() : juce::Result::fail(juce::String(error));
}
void Processor::pushMicrotonalHistoryLocked() {
    microUndo.push_back(microWorkspace);
    if (microUndo.size() > 24)
        microUndo.pop_front();
    microRedo.clear();
}
bool Processor::canUndoMicrotonal() const {
    std::lock_guard<std::mutex> lock(documentMutex);
    return !microUndo.empty();
}
bool Processor::canRedoMicrotonal() const {
    std::lock_guard<std::mutex> lock(documentMutex);
    return !microRedo.empty();
}
void Processor::undoMicrotonal() {
    cancelled.store(true);
    std::lock_guard<std::mutex> lock(documentMutex);
    if (microUndo.empty())
        return;
    applyMicroPadSelectionLocked();
    microRedo.push_back(microWorkspace);
    microWorkspace = microUndo.back();
    microUndo.pop_back();
    publishMicrotonalLocked();
}
void Processor::redoMicrotonal() {
    cancelled.store(true);
    std::lock_guard<std::mutex> lock(documentMutex);
    if (microRedo.empty())
        return;
    applyMicroPadSelectionLocked();
    microUndo.push_back(microWorkspace);
    microWorkspace = microRedo.back();
    microRedo.pop_back();
    publishMicrotonalLocked();
}
juce::Result Processor::selectMicrotonalVariation(int index, bool performancePad) {
    std::lock_guard<std::mutex> lock(documentMutex);
    applyMicroPadSelectionLocked();
    index = std::clamp(index, 0, microtonal::slotCount - 1);
    if (index == microWorkspace.selected)
        return juce::Result::ok();
    const auto& target = microWorkspace.variations[size_t(index)];
    if (microtonalMode.load() && (performancePad || previewRequested() || (isPlaying() && !panicRequested.load())) &&
        microPlaybackSource != 1) {
        std::string error;
        if (microPlaybackSource == 2)
            microtonalPlaybackClipLocked(2, &target, &error);
        else if (target.count == 0)
            error = "Choose a variation containing a melody.";
        if (!error.empty()) {
            const juce::String message(error);
            assignStatusLocked(message);
            return juce::Result::fail(message);
        }
    }
    microWorkspace.selected = index;
    microWorkspace.clip = target;
    microWorkspace.stats.best = evaluateWorkspaceMelody(microWorkspace);
    publishMicrotonalLocked(false, false);
    return juce::Result::ok();
}
void Processor::pinMicrotonalVariation(int index) {
    std::lock_guard<std::mutex> lock(documentMutex);
    applyMicroPadSelectionLocked();
    index = std::clamp(index, 0, microtonal::slotCount - 1);
    pushMicrotonalHistoryLocked();
    auto& clip = microWorkspace.variations[size_t(index)];
    clip.favourite = !clip.favourite;
    if (index == microWorkspace.selected)
        microWorkspace.clip = clip;
    publishMicrotonalLocked(false, false);
}
void Processor::setMicrotonalClip(microtonal::Clip clip) {
    if (!microtonal::valid(clip) || clip.polyphonic)
        return;
    cancelled.store(true);
    std::lock_guard<std::mutex> lock(documentMutex);
    applyMicroPadSelectionLocked();
    pushMicrotonalHistoryLocked();
    microWorkspace.clip = clip;
    microWorkspace.variations[size_t(microWorkspace.selected)] = clip;
    microWorkspace.stats.best = evaluateWorkspaceMelody(microWorkspace);
    publishMicrotonalLocked();
}
juce::Result Processor::setMicrotonalChordSettings(const microtonal::ChordSettings& settings) {
    if (!microtonal::valid(settings))
        return juce::Result::fail("Invalid microtonal chord settings.");
    if (microSearchActive.load())
        cancelled.store(true);
    std::lock_guard<std::mutex> lock(documentMutex);
    applyMicroPadSelectionLocked();
    microWorkspace.chordSettings = settings;
    publishMicrotonalLocked(true, false);
    return juce::Result::ok();
}
juce::Result Processor::revoiceMicrotonalChords() {
    cancelled.store(true);
    std::lock_guard<std::mutex> lock(documentMutex);
    applyMicroPadSelectionLocked();
    const auto result = microtonal::revoiceChords(microWorkspace.chords, microWorkspace.settings,
                                                  microWorkspace.chordSettings);
    if (result.count == 0)
        return juce::Result::fail("Generate chords first, or choose a wider register.");
    pushMicrotonalHistoryLocked();
    microWorkspace.chords = result;
    microWorkspace.stats.best = evaluateWorkspaceMelody(microWorkspace);
    microWorkspace.chordStats.best =
        microtonal::evaluateChords(result, microWorkspace.settings, microWorkspace.chordSettings);
    publishMicrotonalLocked();
    return juce::Result::ok();
}
juce::Result Processor::setMicrotonalSettings(const microtonal::Settings& s) {
    std::lock_guard<std::mutex> lock(documentMutex);
    return setMicrotonalSettingsLocked(s);
}
juce::Result Processor::setMicrotonalSettingsLocked(const microtonal::Settings& s) {
    if (!microtonal::valid(s))
        return juce::Result::fail("Invalid microtonal settings.");
    // A new pitch space applies to the next search; the existing clip retains its exact tuning.
    applyMicroPadSelectionLocked();
    const auto& old = microWorkspace.settings;
    const bool pairTimingChanged = microPlaybackSource == 2 &&
        (s.swing != old.swing || s.gate != old.gate || s.humanize != old.humanize);
    if (pairTimingChanged && isMicrotonalMode() && (previewRequested() || (isPlaying() && !panicRequested.load()))) {
        std::string error;
        if (performedPair(microWorkspace.clip, microWorkspace.chords, s, &error).count == 0) {
            const juce::String reason(error);
            assignStatusLocked(reason);
            return juce::Result::fail(reason);
        }
    }
    const bool searchInputsChanged = !sameSearchSettings(s, old);
    if (searchInputsChanged && microSearchActive.load())
        cancelled.store(true);
    const bool padClipsChanged = s.midiPads != old.midiPads || pairTimingChanged;
    microWorkspace.settings = s;
    publishMicrotonalLocked(searchInputsChanged, padClipsChanged);
    return juce::Result::ok();
}
void Processor::setMicrotonalMode(bool enabled) {
    if (enabled) {
        compositionSourceSelected.store(false);
        compositionRequested.store(false);
    }
    if (microtonalMode.load() == enabled)
        return;
    panic();
    microHostMuted.store(false);
    microtonalMode.store(enabled);
}
void Processor::startMicrotonalAudition(int source) {
    setMicrotonalMode(true);
    {
        std::lock_guard<std::mutex> lock(documentMutex);
        applyMicroPadSelectionLocked();
        std::string error;
        const auto clip = microtonalPlaybackClipLocked(source, nullptr, &error);
        if (clip.count == 0) {
            assignStatusLocked(error.empty() ? juce::String("Generate compatible microtonal material before playback.")
                                             : juce::String(error));
            return;
        }
        if (microPlaybackSource != source) {
            microPlaybackSource = source;
            publishMicrotonalLocked(false);
        }
    }
    microHostMuted.store(false);
    setPreview(true);
}
void Processor::stopMicrotonalAudition() {
    microHostMuted.store(true);
    panic();
}
void Processor::performMicrotonalSearch(const SearchJob& job) {
    try {
        auto settings = job.microSettings;
        auto chords = job.microHarmony;
        const bool createChords = job.microAction == 1 || job.microAction == 2;
        auto report = [&](const microtonal::Stats& stats, bool harmony) {
            float value = float(stats.generation) / settings.generations;
            if (!harmony && stats.rhythmGenerations > 0)
                value = stats.evaluations == 0
                            ? 0.5f * float(stats.rhythmGeneration) / stats.rhythmGenerations
                            : 0.5f + value * 0.5f;
            progress.store(job.microAction == 2 ? (harmony ? value * 0.5f : 0.5f + value * 0.5f) : value);
            std::lock_guard<std::mutex> lock(documentMutex);
            if (microSearchRevision == job.startRevision) {
                if (harmony)
                    microWorkspace.chordStats = stats;
                else
                    microWorkspace.stats = stats;
            }
        };
        if (createChords)
            chords = microtonal::generateChords(settings, job.microChords, cancelled,
                                                [&](const microtonal::Stats& stat) { report(stat, true); });
        if ((createChords || job.microAction == 3) && chords.count == 0) {
            setStatus(
                "Generate a valid microtonal chord sequence. Use fewer bars or a slower harmonic rhythm.");
            microSearchActive.store(false);
            busy.store(false);
            return;
        }
        if (job.microAction == 2 || job.microAction == 3) {
            if (!microtonal::sameTuning(settings.tuning, chords.tuning))
                settings.paletteCount = 0;
            settings.tuning = chords.tuning;
            settings.baseHz = chords.baseHz;
            settings.bars = 0;
            settings.beats = chords.length;
            settings.numerator = chords.numerator;
            settings.denominator = chords.denominator;
            settings.groups = chords.groups;
            settings.groupCount = chords.groupCount;
            settings.groupUnit = chords.groupUnit;
            settings.mode = 0;
            const double bars = chords.length / (chords.numerator * 4.0 / chords.denominator);
            for (int count : {1, 2, 3, 4, 6, 8, 12, 16})
                if (std::abs(bars - count) < 1e-8)
                    settings.bars = count;
        }
        std::vector<microtonal::Clip> results;
        microtonal::Clip clip;
        const bool compatible = chords.count > 0 && microtonal::sameTuning(settings.tuning, chords.tuning) &&
                                settings.baseHz == chords.baseHz;
        if (job.microAction != 1)
            clip = microtonal::generate(
                settings, job.evolve || settings.mode == 2 ? &job.microParent : nullptr, cancelled,
                [&](const microtonal::Stats& stat) { report(stat, false); }, &results,
                compatible ? &chords : nullptr);
        std::lock_guard<std::mutex> lock(documentMutex);
        applyMicroPadSelectionLocked();
        if (!cancelled.load() && (job.microAction == 1 || clip.count > 0) &&
            microSearchRevision == job.startRevision) {
            commitMicrotonalSearchLocked(job, settings, chords, results);
        }
    } catch (const std::exception& e) {
        setStatus("Generation failed: " + juce::String(e.what()));
    }
    microSearchActive.store(false);
    busy.store(false);
}
void Processor::commitMicrotonalSearchLocked(const SearchJob& job, const microtonal::Settings& settings,
                                            const microtonal::Clip& chords, std::vector<microtonal::Clip>& melodies) {
    auto& bank = microWorkspace.variations;
    const bool writesMelody = job.microAction != 1;
    const bool writesChords = job.microAction == 1 || job.microAction == 2;
    const bool pairedAction = job.microAction == 2 || job.microAction == 3;
    const bool playingPair = microtonalMode.load() && microPlaybackSource == 2 &&
                             (isPlaying() || previewRequested());
    const auto firstEditable = std::find_if(bank.begin(), bank.end(), [](const auto& c) { return !c.favourite; });
    if (writesMelody && firstEditable == bank.end()) {
        assignStatusLocked("Unpin a variation to receive the new melody.");
        return;
    }
    const int current = microWorkspace.selected;
    const int destination = !writesMelody || job.microStartSlot != current ? current
                                                                           : int(firstEditable - bank.begin());
    if (pairedAction || playingPair) {
        // The performer may have changed selection, pins, or gate while this job ran.
        std::string error;
        if ((!writesMelody || bank[size_t(destination)].favourite) &&
            performedPair(bank[size_t(destination)], chords, microWorkspace.settings, &error).count == 0) {
            assignStatusLocked(juce::String(error));
            return;
        }
        if (writesMelody) {
            melodies.erase(std::remove_if(melodies.begin(), melodies.end(), [&](const auto& c) {
                return performedPair(c, chords, microWorkspace.settings, &error).count == 0;
            }), melodies.end());
            if (melodies.empty()) {
                assignStatusLocked(juce::String(error));
                return;
            }
        }
    }

    pushMicrotonalHistoryLocked();
    if (writesChords)
        microWorkspace.chords = chords;
    if (pairedAction) {
        auto& active = microWorkspace.settings;
        active.tuning = settings.tuning;
        active.baseHz = settings.baseHz;
        active.palette = settings.palette;
        active.paletteCount = settings.paletteCount;
        active.bars = settings.bars;
        active.beats = settings.beats;
        active.numerator = settings.numerator;
        active.denominator = settings.denominator;
        active.groups = settings.groups;
        active.groupCount = settings.groupCount;
        active.groupUnit = settings.groupUnit;
        active.mode = settings.mode;
    }
    if (writesMelody) {
        size_t next = 0;
        bool filledDestination = false;
        for (int i = 0; i < microtonal::slotCount && next < melodies.size(); ++i)
            if (!bank[size_t(i)].favourite) {
                bank[size_t(i)] = melodies[next++];
                filledDestination |= i == destination;
            }
        if (!filledDestination && !bank[size_t(destination)].favourite)
            bank[size_t(destination)] = melodies.front();
        microWorkspace.selected = destination;
        microWorkspace.clip = bank[size_t(destination)];
    }
    microWorkspace.stats.best = evaluateWorkspaceMelody(microWorkspace);
    assignStatusLocked(writesChords ? "Microtonal chords ready." : "Microtonal melody bank ready.");
    publishMicrotonalLocked();
}
void Processor::releaseMicroVoice(int index, int sample, juce::MidiBuffer& midi) {
    auto& v = microVoices[size_t(index)];
    if (v.sound.on)
        midi.addEvent(juce::MidiMessage::noteOff(v.sound.channel, v.key), sample);
    v.sound.on = false;
    v.sound.target = 0;
    v.sound.sourceIndex = -1;
}
void Processor::allMicroOff(int sample, juce::MidiBuffer& midi) {
    for (int i = 0; i < 15; ++i)
        releaseMicroVoice(i, sample, midi);
}
void Processor::startMicroVoice(const microtonal::Clip& clip, const microtonal::Event& n, int sourceIndex,
                                int sample, juce::MidiBuffer& midi) {
    int index = 0;
    if (outputMode == 2) {
        index = microChannel;
        for (int i = 0; i < 15; ++i) {
            const int candidate = (microChannel + i) % 15;
            if (!microVoices[size_t(candidate)].sound.on) {
                index = candidate;
                break;
            }
        }
        microChannel = (index + 1) % 15;
    }
    releaseMicroVoice(index, sample, midi);
    auto& v = microVoices[size_t(index)];
    const auto encoded = midiPitch(clip, n.degree);
    v.key = encoded.first;
    v.sound.channel = outputMode == 2 ? index + 2 : 1;
    midi.addEvent(juce::MidiMessage::pitchWheel(
                      v.sound.channel, bendPosition(encoded.second, outputMode == 2 ? mpeBendRange : 2)),
                  sample);
    midi.addEvent(juce::MidiMessage::noteOn(v.sound.channel, v.key, juce::uint8(n.velocity)), sample);
    v.sound.on = true;
    v.sound.sourceIndex = sourceIndex;
    v.sound.remaining = n.duration;
    v.sound.target = n.velocity / 127.0;
    v.sound.increment = microtonal::frequency(clip, n.degree) / rate;
    ++audioNoteOnSerial;
}
bool Processor::requestMicroPad(int key, bool transportRunning) {
    const int slot = key - 48;
    if (!audioMicro.settings.midiPads || (audioMicro.source == 1 && transportRunning) || !audioMicroPads ||
        slot < 0 || slot >= microtonal::slotCount || slot == audioMicro.slot)
        return false;
    const auto& target = (*audioMicroPads)[size_t(slot)];
    auto choice = microPadSelection.load();
    // A concurrent restore or UI publication supersedes input for the older bank.
    if (!target.count || (choice >> 4) != audioMicroRevision ||
        !microPadSelection.compare_exchange_strong(choice, (audioMicroRevision << 4) | uint64_t(slot)))
        return false;
    // While chords are stopped a pad can still prepare a melody for the next
    // solo or duet. Space and DAW Play continue to resume the chosen source.
    if (audioMicro.source == 1)
        return false;
    audioMicro.slot = slot;
    audioMicro.clip = target;
    microClipPending = slot != soundingMicroSlot;
    return microClipPending;
}
void Processor::processMicrotonalBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi,
                                       const HostTransport& host) {
    {
        juce::SpinLock::ScopedTryLockType lock(exchangeLock);
        if (lock.isLocked() && pendingMicroRevision != audioMicroRevision) {
            audioMicro = pendingMicro;
            audioMicroRevision = pendingMicroRevision;
            microClipPending = true;
            if (newMicroPads) {
                pendingMicroPads.swap(audioMicroPads);
                newMicroPads = false;
            }
        }
    }
    const bool entering = !audioMicrotonalMode;
    if (entering) {
        allOff(0, outputMidi);
        stopChordLayer(0, outputMidi);
        resetOutput(0, outputMidi);
        voices = {};
        microVoices = {};
        microChannel = 0;
        chordVoices = {};
        channelNotes = {};
        heldTriggers = {};
        heldTranspose = {};
        trigger = -1;
        transpose = 0;
        outputConfigured = false;
        microWasRunning = false;
        microLoopBoundary = false;
        microClipPending = true;
        audioMicrotonalMode = true;
        clearVisualState();
    }
    const auto& s = audioMicro.settings;
    const auto& clip = soundingMicroClip;
    const bool follow = s.followHost && host.available;
    const bool hostPlaying = follow && host.playing, hasPpq = host.hasPpq;
    const double ppq = s.hostMeter ? host.barAlignedPpq : host.ppq;
    const double bpm = follow && host.bpm > 0 ? host.bpm : s.tempo;
    displayTempo.store(bpm);
    const double step = bpm / (60.0 * rate);
    const bool panicNow = panicRequested.exchange(false);
    // An explicit preview may play while the DAW is stopped. Once it rolls, the host owns
    // play/stop and phase again. A local Stop mutes the current run without changing the preset.
    const bool manualPlay = hostPlaying ? preview.exchange(false) : preview.load();
    if (!hostPlaying)
        microHostMuted.store(false);
    // Stop and Play can arrive between the same two callbacks. Send the pending
    // cleanup first, then honour the newer Play at sample zero of this block.
    bool transportRunning = (!panicNow || manualPlay) && (hostPlaying ? !microHostMuted.load() : manualPlay);
    bool run = transportRunning;
    const bool jump = hostPlaying && hasPpq &&
                      (!microWasHostPlaying || !microHadHostPpq || std::abs(ppq - microExpectedPpq) > 2 * step);
    // A selection is immediately editable in the document. The audio thread holds the last
    // sounding clip until its own loop ends. Further selections overwrite the single request.
    const bool defer = run && microWasRunning && !jump && cached.quantiseSwitch->load() > 0.5f &&
                       soundingMicroSource == audioMicro.source && soundingMicroSlot >= 0 &&
                       soundingMicroSlot != audioMicro.slot;
    auto useRequestedClip = [this] {
        soundingMicroClip = audioMicro.clip;
        soundingMicroSlot = audioMicro.slot;
        soundingMicroSource = audioMicro.source;
        microClipPending = false;
    };
    const bool sourceChanged = soundingMicroSource != audioMicro.source;
    const bool samePart = !sourceChanged && soundingMicroSlot == audioMicro.slot;
    bool changed = false;
    if (microClipPending && !defer) {
        changed = !samePart || !sameSoundingClip(clip, audioMicro.clip);
        if (changed)
            useRequestedClip();
        else
            microClipPending = false;
    }
    run = run && clip.count > 0;
    const int mode = s.mpe || audioMicro.source != 0 ? 2 : 1;
    if (entering || changed || jump || run != microWasRunning || mode != outputMode || panicNow) {
        allOff(0, outputMidi);
        if (mode != outputMode)
            resetOutput(0, outputMidi);
        outputMode = mode;
        outputBendRange = 2;
        outputConfigured = false;
        const bool continuing = (samePart || defer || sourceChanged) &&
                                !entering && !panicNow && microWasRunning && run && !jump;
        if (!continuing)
            microElapsed = hostPlaying && hasPpq ? ppq : 0.0;
        else if (sourceChanged)
            microElapsed = microPhase;
        microPhase = loopPosition(microElapsed, clip.length);
        nextMicroNote = 0;
        microLoopBoundary = false;
        microChannel = 0;
        while (nextMicroNote < clip.count &&
               microtonal::performedEvent(clip, nextMicroNote, s).start < microPhase - step * 0.5 &&
               microtonal::performedEvent(clip, nextMicroNote, s).start +
                       microtonal::performedEvent(clip, nextMicroNote, s).duration <=
                   microPhase)
            ++nextMicroNote;
    }
    if (panicNow) {
        for (int channel = 1; channel <= (mode == 2 ? 16 : 1); ++channel) {
            outputMidi.addEvent(juce::MidiMessage::controllerEvent(channel, 64, 0), 0);
            outputMidi.addEvent(juce::MidiMessage::allNotesOff(channel), 0);
        }
        resetOutput(0, outputMidi);
    }
    auto configureIfRunning = [&](int sample) {
        if (run && !outputConfigured) {
            microtonalSetup(mode, 2, [&](const juce::MidiMessage& m) { outputMidi.addEvent(m, sample); });
            outputConfigured = true;
        }
    };
    configureIfRunning(0);
    auto incoming = midi.cbegin();
    const auto end = midi.cend();
    float peak = 0;
    for (int sample = 0; sample < audio.getNumSamples(); ++sample) {
        while (incoming != end && (*incoming).samplePosition <= sample) {
            const auto event = *incoming;
            // Read short messages in place. A pad selects a slot and leaves the transport alone.
            if (event.numBytes == 3 && (event.data[0] & 0xf0) == 0xb0 &&
                (event.data[1] == 120 || event.data[1] == 123)) {
                allOff(sample, outputMidi);
                resetOutput(sample, outputMidi);
                preview.store(false);
                transportRunning = false;
                run = false;
            } else if (event.numBytes == 3 && (event.data[0] & 0xf0) == 0x90 &&
                       event.data[2] != 0 && requestMicroPad(event.data[1], transportRunning)) {
                const bool waitForLoop = run && cached.quantiseSwitch->load() > 0.5f &&
                                         (sample > 0 || microWasRunning);
                if (!waitForLoop) {
                    allMicroOff(sample, outputMidi);
                    useRequestedClip();
                    nextMicroNote = 0;
                    microElapsed = hostPlaying && hasPpq ? ppq + sample * step : 0.0;
                    microPhase = loopPosition(microElapsed, clip.length);
                    microChannel = 0;
                    run = transportRunning;
                    configureIfRunning(sample);
                }
            }
            ++incoming;
        }
        if (microLoopBoundary) {
            microLoopBoundary = false;
            if (microClipPending) {
                allMicroOff(sample, outputMidi);
                useRequestedClip();
                run = transportRunning && clip.count > 0;
                microElapsed = microPhase;
            }
        }
        for (int voice = 0; voice < 15; ++voice)
            if (microVoices[size_t(voice)].sound.on && microVoices[size_t(voice)].sound.remaining <= 1e-9)
                releaseMicroVoice(voice, sample, outputMidi);
        if (run)
            while (nextMicroNote < clip.count &&
                   microtonal::performedEvent(clip, nextMicroNote, s).start <= microPhase + step * 0.5) {
                auto n = microtonal::performedEvent(clip, nextMicroNote, s);
                if (n.start + n.duration > microPhase) {
                    n.duration = std::min(n.duration, n.start + n.duration - microPhase);
                    startMicroVoice(clip, n, nextMicroNote, sample, outputMidi);
                }
                ++nextMicroNote;
            }
        double signal = 0;
        for (auto& voice : microVoices)
            if (voice.sound.on || voice.sound.gain > 0.00005)
                signal += renderVoice(voice.sound, s.monitor, 2, step);
        const float value = float(std::tanh(signal * 0.65));
        for (int channel = 0; channel < audio.getNumChannels(); ++channel)
            audio.setSample(channel, sample, value);
        peak = std::max(peak, std::abs(value));
        if (run) {
            microPhase += step;
            microElapsed += step;
            if (microPhase >= clip.length - step * 0.0001) {
                microPhase = std::max(0.0, microPhase - clip.length);
                nextMicroNote = 0;
                microLoopBoundary = true;
                if (s.evolveEachLoop && !clip.polyphonic)
                    microEvolveRequested.store(true);
            }
        }
    }
    microWasRunning = run;
    microLoopProgress.store(run ? float(microPhase / clip.length) : 0.0f, std::memory_order_relaxed);
    heardMicroSlot.store(run ? soundingMicroSlot : -1);
    queuedMicroSlot.store(run && microClipPending ? audioMicro.slot : -1);
    microWasHostPlaying = hostPlaying;
    microHadHostPpq = hasPpq;
    microExpectedPpq = ppq + audio.getNumSamples() * step;
    playing.store(run);
    playBeat.store(run ? microPhase : -1);
    heardChordPreview.store(false);
    heardChordLayer.store(false);
    heardComparison.store(false);
    chordBeat.store(-1);
    midi.clear();
    midi.addEvents(outputMidi, 0, -1, 0);
    publishVisualState(peak);
    for (const auto& voice : microVoices)
        if (voice.sound.on) {
            visualNotes[size_t(voice.key)].store(float(voice.sound.target), std::memory_order_relaxed);
            visualSourceNotes[size_t(voice.key)].store(voice.sound.sourceIndex, std::memory_order_relaxed);
        }
}
juce::Result Processor::exportMicrotonalMidi(const juce::File& file, int source) const {
    MicroPlaybackSnapshot workspace;
    {
        std::lock_guard<std::mutex> lock(documentMutex);
        workspace.settings = microWorkspace.settings;
        std::string error;
        workspace.clip = microtonalPlaybackClipLocked(source, &microWorkspace.variations[size_t(requestedMicroSlot())],
                                                     &error);
        if (!error.empty())
            return juce::Result::fail(juce::String(error));
    }
    const auto& clip = workspace.clip;
    if (clip.count == 0)
        return juce::Result::fail("Generate a microtonal sequence first.");
    juce::MidiMessageSequence sequence;
    auto add = [&](juce::MidiMessage m, double beat) {
        m.setTimeStamp(beat * 960);
        sequence.addEvent(m);
    };
    add(midiTempo(workspace.settings.followHost, workspace.settings.tempo), 0);
    add(juce::MidiMessage::timeSignatureMetaEvent(clip.numerator, clip.denominator), 0);
    std::array<int, 16> groups = clip.groups;
    int count = clip.groupCount, unit = clip.groupUnit;
    if (count == 0)
        composer::defaultGrouping(clip.numerator, clip.denominator, groups, count, unit);
    add(juce::MidiMessage::textMetaEvent(
            1, "RHYTHMS_GROUPS:" + juce::String(composer::groupingText(groups, count)) + "@" +
                   juce::String(unit)),
        0);
    add(juce::MidiMessage::textMetaEvent(1, "MICROTONAL: " +
                                                (clip.tuning.rational
                                                     ? juce::String(microtonal::ratioText(clip.tuning))
                                                     : juce::String(clip.tuning.divisions) + "-EDO") +
                                                " baseHz=" + juce::String(clip.baseHz, 10)),
        0);
    const int mode = workspace.settings.mpe || clip.polyphonic ? 2 : 1;
    microtonalSetup(mode, 2, [&](const juce::MidiMessage& m) { add(m, 0); });
    std::array<double, 15> freeAt{};
    int cursor = 0;
    for (int i = 0; i < clip.count; ++i) {
        const auto n = microtonal::performedEvent(clip, i, workspace.settings);
        const auto encoded = midiPitch(clip, n.degree);
        int member = 0;
        if (mode == 2) {
            bool found = false;
            for (int k = 0; k < 15; ++k) {
                const int candidate = (cursor + k) % 15;
                if (freeAt[size_t(candidate)] <= n.start + 1e-9) {
                    member = candidate;
                    found = true;
                    break;
                }
            }
            if (!found)
                return juce::Result::fail("This sequence needs more than 15 MPE member channels.");
            freeAt[size_t(member)] = n.start + n.duration;
            cursor = (member + 1) % 15;
        }
        const int channel = mode == 2 ? member + 2 : 1;
        add(juce::MidiMessage::pitchWheel(channel,
                                          bendPosition(encoded.second, mode == 2 ? mpeBendRange : 2)),
            n.start);
        add(juce::MidiMessage::noteOn(channel, encoded.first, juce::uint8(n.velocity)), n.start);
        add(juce::MidiMessage::noteOff(channel, encoded.first), n.start + n.duration);
    }
    // Receiver cleanup follows the last note-off, including clips ending exactly at the boundary.
    const double finish = clip.length + 1.0 / 960;
    if (mode == 2) {
        for (int channel = 2; channel <= 16; ++channel)
            add(juce::MidiMessage::pitchWheel(channel, 8192), finish);
        addRpn([&](const juce::MidiMessage& m) { add(m, finish); }, 1, 6, 0);
    } else
        add(juce::MidiMessage::pitchWheel(1, 8192), finish);
    add(juce::MidiMessage::endOfTrack(), finish);
    sequence.updateMatchedPairs();
    return writeMidiFile(file, sequence, nullptr);
}
juce::ValueTree Processor::microtonalStateLocked() const {
    const auto& s = microWorkspace.settings;
    const int slot = requestedMicroSlot();
    juce::ValueTree root(
        "MicrotonalWorkspace",
        {{"version", 2}, {"active", microtonalMode.load()}, {"selected", slot}});
    if (s.followHost && microPlaybackSource.load() != 0)
        root.setProperty("playbackSource", microPlaybackSource.load(), nullptr);
    juce::ValueTree settings("Settings", {{"baseHz", s.baseHz},
                                          {"beats", s.beats},
                                          {"tempo", s.tempo},
                                          {"consonance", s.consonance},
                                          {"diversity", s.diversity},
                                          {"motion", s.motion},
                                          {"density", s.density},
                                          {"mutation", s.mutation},
                                          {"octaves", s.octaves},
                                          {"population", s.population},
                                          {"generations", s.generations},
                                          {"seed", juce::int64(s.seed)},
                                          {"monitor", s.monitor},
                                          {"followHost", s.followHost},
                                          {"mpe", s.mpe}});
    settings.setProperty("bars", s.bars, nullptr);
    settings.setProperty("numerator", s.numerator, nullptr);
    settings.setProperty("denominator", s.denominator, nullptr);
    settings.setProperty("division", s.division, nullptr);
    settings.setProperty("groups", juce::String(composer::groupingText(s.groups, s.groupCount)), nullptr);
    settings.setProperty("groupUnit", s.groupUnit, nullptr);
    settings.setProperty("phraseType", s.phraseType, nullptr);
    settings.setProperty("mode", s.mode, nullptr);
    settings.setProperty("lockRhythm", s.lockRhythm, nullptr);
    settings.setProperty("dynamics", s.dynamics, nullptr);
    settings.setProperty("syncopation", s.syncopation, nullptr);
    settings.setProperty("space", s.space, nullptr);
    settings.setProperty("arousal", s.arousal, nullptr);
    settings.setProperty("weirdness", s.weirdness, nullptr);
    settings.setProperty("swing", s.swing, nullptr);
    settings.setProperty("gate", s.gate, nullptr);
    settings.setProperty("humanize", s.humanize, nullptr);
    settings.setProperty("crossover", s.crossover, nullptr);
    settings.setProperty("hostMeter", s.hostMeter, nullptr);
    settings.setProperty("midiPads", s.midiPads, nullptr);
    settings.setProperty("evolveEachLoop", s.evolveEachLoop, nullptr);
    settings.setProperty("degrees", juce::String(microtonal::degreePaletteText(s)), nullptr);
    settings.setProperty("pitchGrammar", static_cast<int>(s.grammar), nullptr);
    settings.addChild(tuningState(s.tuning), -1, nullptr);
    root.addChild(settings, -1, nullptr);
    root.addChild(microClipState(microWorkspace.variations[size_t(slot)], "Sequence"), -1, nullptr);
    root.addChild(microClipState(microWorkspace.chords, "Chords"), -1, nullptr);
    juce::ValueTree bank("Variations");
    for (const auto& c : microWorkspace.variations)
        bank.addChild(microClipState(c, "Variation"), -1, nullptr);
    root.addChild(bank, -1, nullptr);
    const auto& cs = microWorkspace.chordSettings;
    root.addChild(juce::ValueTree("ChordSettings", {{"bars", cs.bars},
                                                    {"rhythm", cs.rhythm},
                                                    {"rhythmShape", cs.rhythmShape},
                                                    {"voices", cs.voices},
                                                    {"voicing", cs.voicing},
                                                    {"originality", cs.originality},
                                                    {"colour", cs.colour},
                                                    {"brightness", cs.brightness},
                                                    {"resolve", cs.resolve}}),
                  -1, nullptr);
    return root;
}
bool Processor::readMicrotonalState(const juce::ValueTree& root, MicrotonalWorkspace& workspace) {
    if (!root.isValid()) {
        workspace = {};
        return true;
    } // Pre-workspace sessions.
    const int version = root.getProperty("version", 0);
    if (version != 1 && version != 2)
        return false;
    const auto state = root.getChildWithName("Settings");
    auto& s = workspace.settings;
    if (!state.isValid() || !readTuning(state.getChildWithName("PitchSpace"), s.tuning))
        return false;
    for (const char* id : {"octaves", "population", "generations"}) {
        const double value = state.getProperty(id, 0);
        if (!std::isfinite(value) || value < 1 || value > 2000 || std::floor(value) != value)
            return false;
    }
    s.baseHz = state.getProperty("baseHz", s.baseHz);
    s.beats = state.getProperty("beats", s.beats);
    s.tempo = state.getProperty("tempo", s.tempo);
    s.consonance = state.getProperty("consonance", s.consonance);
    s.diversity = state.getProperty("diversity", s.diversity);
    s.motion = state.getProperty("motion", s.motion);
    s.density = state.getProperty("density", s.density);
    s.mutation = state.getProperty("mutation", s.mutation);
    s.octaves = state.getProperty("octaves", s.octaves);
    s.population = state.getProperty("population", s.population);
    s.generations = state.getProperty("generations", s.generations);
    s.seed = uint32_t(juce::int64(state.getProperty("seed", 1)));
    s.monitor = state.getProperty("monitor", true);
    s.followHost = state.getProperty("followHost", false);
    s.mpe = state.getProperty("mpe", false);
    s.bars = state.getProperty("bars", 0);
    s.numerator = state.getProperty("numerator", 4);
    s.denominator = state.getProperty("denominator", 4);
    s.division = state.getProperty("division", 8);
    s.groupUnit = state.getProperty("groupUnit", 4);
    s.phraseType = state.getProperty("phraseType", 2);
    s.mode = state.getProperty("mode", 0);
    s.lockRhythm = state.getProperty("lockRhythm", false);
    s.dynamics = state.getProperty("dynamics", 0.5);
    s.syncopation = state.getProperty("syncopation", 0.25);
    s.space = state.getProperty("space", 0.15);
    s.arousal = state.getProperty("arousal", 0.5);
    s.weirdness = state.getProperty("weirdness", 0.1);
    s.swing = state.getProperty("swing", 0.0);
    s.gate = state.getProperty("gate", 1.0);
    s.humanize = state.getProperty("humanize", 0.0);
    s.crossover = state.getProperty("crossover", 0.9);
    s.hostMeter = state.getProperty("hostMeter", false);
    s.midiPads = state.getProperty("midiPads", false);
    s.evolveEachLoop = state.getProperty("evolveEachLoop", false);
    const juce::var grammar = state.getProperty("pitchGrammar", 0);
    // XML restores numeric ValueTree properties as strings. Accept only the canonical enum IDs.
    const auto grammarId = grammar.toString();
    if (grammarId != "0" && grammarId != "1" && grammarId != "2")
        return false;
    s.grammar = static_cast<microtonal::PitchGrammar>(grammarId.getIntValue());
    {
        std::string error;
        if (!microtonal::setDegreePalette(s, state.getProperty("degrees", "").toString().toStdString(), error))
            return false;
    }
    if (state.getProperty("groups").toString().isNotEmpty()) {
        std::string error;
        if (!composer::parseGrouping(state.getProperty("groups").toString().toStdString(), s.groups,
                                     s.groupCount, error))
            return false;
    }
    if (!microtonal::valid(s))
        return false;
    if (!readMicroClip(root.getChildWithName("Sequence"), workspace.clip) || workspace.clip.polyphonic)
        return false;
    if (version >= 2) {
        const int selected = root.getProperty("selected", -1);
        if (selected < 0 || selected >= microtonal::slotCount)
            return false;
        workspace.selected = selected;
        const auto bank = root.getChildWithName("Variations");
        if (bank.getNumChildren() != microtonal::slotCount)
            return false;
        for (int i = 0; i < microtonal::slotCount; ++i)
            if (!readMicroClip(bank.getChild(i), workspace.variations[size_t(i)]) ||
                workspace.variations[size_t(i)].polyphonic)
                return false;
        if (!readMicroClip(root.getChildWithName("Chords"), workspace.chords) ||
            (workspace.chords.count > 0 && !workspace.chords.polyphonic))
            return false;
        const auto saved = root.getChildWithName("ChordSettings");
        if (!saved.isValid())
            return false;
        auto& cs = workspace.chordSettings;
        cs.bars = saved.getProperty("bars", 0);
        cs.rhythm = saved.getProperty("rhythm", 0);
        cs.rhythmShape = saved.getProperty("rhythmShape", 0);
        cs.voices = saved.getProperty("voices", 3);
        cs.voicing = saved.getProperty("voicing", 0);
        cs.originality = saved.getProperty("originality", 0.5);
        cs.colour = saved.getProperty("colour", 0.45);
        cs.brightness = saved.getProperty("brightness", 0.5);
        cs.resolve = saved.getProperty("resolve", true);
        if (!microtonal::valid(cs))
            return false;
    }
    workspace.variations[size_t(workspace.selected)] = workspace.clip;
    workspace.stats.best = evaluateWorkspaceMelody(workspace);
    workspace.chordStats.best = microtonal::evaluateChords(workspace.chords, s, workspace.chordSettings);
    return true;
}
