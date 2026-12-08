#pragma once
#include "ChordGenerator.h"
#include "ComposerEngine.h"
#include "CompositionTools.h"
#include "MicrotonalEngine.h"
#include "RiffFamily.h"
#include "reverbcore/Fdn.hpp"
#include <JuceHeader.h>
#include <deque>
#include <memory>
#include <mutex>

class GeneticVSTComposerJUCEAudioProcessor : public juce::AudioProcessor, private juce::Timer {
  public:
    GeneticVSTComposerJUCEAudioProcessor();
    ~GeneticVSTComposerJUCEAudioProcessor() override;
    void prepareToPlay(double, int) override;
    void releaseResources() override;
    bool isBusesLayoutSupported(const BusesLayout&) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlockBypassed(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return true; }
    bool isMidiEffect() const override { return false; }
    // The audition FDN has a 1.6 s decay. Allow five decay periods plus
    // the voice release so hosts can finish offline renders without truncation.
    double getTailLengthSeconds() const override { return 8.5; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return ""; }
    void changeProgramName(int, const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock&) override;
    void setStateInformation(const void*, int) override;

    juce::AudioProcessorValueTreeState parameters;
    composer::Bank bankSnapshot() const;
    composer::Clip selectedClip() const;
    composer::Clip displayedClip() const;
    struct PhraseLayers {
        std::array<composer::Clip, 3> clips{};
        std::array<bool, 4> muted{};
    };
    PhraseLayers phraseLayers() const;
    void generatePhraseLayer(int track);
    bool isGeneratingLayer() const { return layerSearchActive.load(); }
    void removePhraseLayer(int track);
    void editPhraseLayer(int track, composer::Clip);
    void setLayerMuted(int track, bool muted);
    void soloPhraseLayer(int track);
    int soloedPhraseLayer() const { return soloLayer.load(); }
    juce::Result exportPhraseLayer(int track, const juce::File&) const;
    juce::Result importPhraseLayer(int track, const juce::File&);
    composer::Clip displayedBassClip() const;
    void setPhraseBass(int mode);
    void soloPhraseBass(bool enable) { soloBassSlot.store(enable ? selected.load() : -1); }
    bool isBassSolo() const { return soloBassSlot.load() == selected.load(); }
    int selectedIndex() const { return selected.load(); }
    int audibleIndex() const { return audibleSlot.load(); }
    int queuedIndex() const {
        return isPlaying() && selected.load() != audibleSlot.load() ? selected.load() : -1;
    }
    void selectClip(int index);
    void setClip(int index, composer::Clip clip);
    void toggleFavourite(int index);
    void undo();
    void redo();
    bool canUndo() const;
    bool canRedo() const;
    void generate(bool evolve, bool overHarmony = false);
    struct CompositionSection {
        juce::String name;
        composer::Clip melody;
        composer::Harmony harmony;
        composer::Clip chords;
        float energy = 0.5f, contrast = 0;
    };
    struct CompositionWorkspace {
        std::vector<CompositionSection> sections;
        int selected = 0, role = 0;
        bool enabled = false;
        bool preserveHook = false;
        float identity = 0.75f, contextAmount = 0.6f;
        composer::Clip hook, drums, bass;
        composer::PreferenceModel preference;
        std::array<composer::PreferenceModel, 4> rolePreferences{};
        juce::String aiPython;
    };
    CompositionWorkspace compositionSnapshot() const;
    void generateCreativeBank(bool evolve = false);
    void buildRiffFamily(bool selectedRoleOnly = false);
    juce::Result setCompositionRole(int);
    juce::Result setMotifIdentity(float);
    juce::Result setContextAmount(float);
    juce::Result captureMotif(double start, double end);
    void clearMotif();
    juce::Result developSelectedMotif(int action);
    juce::Result preferVariation(int preferred, int other);
    void resetPreferences();
    juce::Result importCompositionReference(const juce::File&, bool bass);
    void clearCompositionReference(bool bass);
    juce::Result createComposition();
    juce::Result addCompositionSection();
    juce::Result removeCompositionSection(int);
    juce::Result moveCompositionSection(int index, int direction);
    juce::Result selectCompositionSection(int);
    juce::Result updateCompositionSection(int, const juce::String&, int bars, float energy, float contrast);
    juce::Result setCompositionSectionHarmony(int, const juce::String&);
    juce::Result setCompositionSectionClip(int, composer::Clip);
    juce::Result developCompositionSection(int action);
    void auditionComposition(bool allSections);
    void stopComposition();
    bool compositionArmed() const { return compositionRequested.load(); }
    bool isCompositionPlaying() const { return compositionPlaying.load(); }
    int audibleCompositionSection() const { return heardCompositionSection.load(); }
    juce::Result exportCompositionMidi(const juce::File&) const;
    juce::Result exportCompositionSectionMidi(int, const juce::File&) const;
    juce::Result generateAiIdeas();
    juce::String aiAvailability() const;
    void setAiPythonExecutable(const juce::File&);
    // The microtonal module's view of the one document: its settings, the shared bank and selection,
    // and the chord sequence when it is in another tuning than 12-TET.
    struct MicrotonalWorkspace {
        microtonal::Settings settings;
        microtonal::Clip clip;
        microtonal::Stats stats;
        microtonal::Bank variations;
        int selected = 0;
        microtonal::ChordSettings chordSettings;
        microtonal::Clip chords;
        microtonal::Stats chordStats;
        // The catalog scale of the palette (pitch::Scale id), or empty when not chosen.
        std::string scale;
    };
    MicrotonalWorkspace microtonalSnapshot() const;
    // Chooses a scale of the current tuning (D9) on a tonic (D10). "custom" keeps the palette and
    // moves it to the new tonic.
    juce::Result setMicrotonalScale(const std::string& scaleId, int tonic);
    // Sessions from before the single bank kept a second bank. It stays here until the user swaps
    // it in or discards it (docs/TUNING_SYSTEMS_PLAN_PL.md, D3).
    bool hasArchivedBank() const;
    composer::Bank archivedBankSnapshot() const;
    juce::Result swapArchivedBank();
    void discardArchivedBank();
    microtonal::Stats microtonalSearchStats(bool chords) const;
    juce::Result copyMelodyToMicrotonal();
    // The module's pitch settings stay in the module. Character, rhythm, timing, search budget and
    // transport fields go to the shared parameters (D5), the same ones the 12-TET module reads.
    juce::Result setMicrotonalSettings(const microtonal::Settings&);
    template <typename T>
    juce::Result setMicrotonalSetting(T microtonal::Settings::* field, T value) {
        auto next = microtonalSettings();
        next.*field = value;
        return setMicrotonalSettings(next);
    }
    // The settings the module composes with: its pitch settings over the shared parameters.
    // The live transposition from keys 60 and up (D7): steps of the playing phrase's tuning.
    int liveTransposition() const noexcept { return shownTranspose.load(std::memory_order_relaxed); }
    microtonal::Settings microtonalSettings() const {
        std::lock_guard<std::mutex> lock(documentMutex);
        return microSettingsLocked();
    }
    void generateMicrotonal(bool evolve);
    void generateMicrotonalChords(bool withMelody = false);
    // Every search draws its seed from one random source, seeded from the clock. A fixed seed
    // makes the following searches repeatable (listening set, tests). Message thread only.
    void setSearchSeed(juce::int64 seed) { seedGenerator.setSeed(seed); }
    void generateMicrotonalFromChords();
    juce::Result setMicrotonalChordSettings(const microtonal::ChordSettings&);
    juce::Result revoiceMicrotonalChords();
    juce::Result selectMicrotonalVariation(int, bool performancePad = false);
    juce::Result microtonalPairAvailability() const;
    int audibleMicrotonalVariation() const {
        return isMicrotonalMode() && isPlaying() ? heardMicroSlot.load() : -1;
    }
    int queuedMicrotonalVariation() const {
        return isMicrotonalMode() && isPlaying() ? queuedMicroSlot.load() : -1;
    }
    float microtonalLoopProgress() const { return microLoopProgress.load(std::memory_order_relaxed); }
    void pinMicrotonalVariation(int);
    void undoMicrotonal();
    void redoMicrotonal();
    bool canUndoMicrotonal() const;
    bool canRedoMicrotonal() const;
    void setMicrotonalClip(microtonal::Clip);
    // The microtonal player. It plays the duet of a melody and chords in another tuning; the main
    // player plays single phrases in every tuning. Engaging it also selects the module's tuning.
    void setMicrotonalMode(bool);
    bool isMicrotonalMode() const { return microtonalMode.load(); }
    // The System selector (D3): true when the next generation uses the module's tuning, false for
    // 12-TET. Existing phrases keep their own systems either way. Choosing 12-TET stops the duet.
    void setTunedSystem(bool);
    bool isTunedSystem() const { return tunedSystem.load(); }
    // The tuning the microtonal module composes in next; cheap enough for the editor's timer.
    pitch::Tuning microtonalTuning() const {
        std::lock_guard<std::mutex> lock(documentMutex);
        return microModule.settings.tuning;
    }
    // The catalog id of the chosen scale, or empty when only the palette is known.
    std::string microtonalScale() const {
        std::lock_guard<std::mutex> lock(documentMutex);
        return microModule.scale;
    }
    int microtonalPlaybackSource() const { return microPlaybackSource.load(); }
    void startMicrotonalAudition(int source = 0);
    void stopMicrotonalAudition();
    juce::Result exportMicrotonalMidi(const juce::File&, int source = 0) const;
    uint64_t microtonalRevision() const { return microRevision.load(); }
    void evolveRegion(double start, double end);
    struct PlaybackRegion {
        double start = 0, end = 0;
        int slot = -1;
        bool enabled = false;
    };
    void setPlaybackRegion(double start, double end, bool enabled);
    PlaybackRegion playbackRegion() const;
    juce::String searchSummary() const;
    uint64_t searchSerial() const { return searchSerialValue.load(std::memory_order_relaxed); }
    uint64_t statusSerial() const { return statusSerialValue.load(std::memory_order_relaxed); }
    void cancelGeneration() { cancelled.store(true); }
    void setPreview(bool enabled);
    void startAudition();
    void startChordAudition();
    bool isAuditioningChords() const { return chordPreview.load(); }
    bool audibleChords() const { return heardChordPreview.load(); }
    bool audibleChordLayer() const { return heardChordPreview.load() || heardChordLayer.load(); }
    double chordPlayPosition() const { return chordBeat.load(); }
    juce::Result generateChords();
    // Chords fitted to the selected melody, which stays unchanged.
    juce::Result harmonizeMelody();
    juce::Result revoiceChords();
    juce::Result adaptMelodyToChords();
    bool canAdaptMelodyToChords() const;
    composer::Clip chordClipSnapshot() const;
    juce::Result exportChordMidi(const juce::File&) const;
    juce::Result setTimeSignature(const juce::String&);
    composer::TimeSignature timeSignature() const;
    juce::String groupingText() const;
    juce::Result setGroupingText(const juce::String&);
    void finishCapture();
    // Applies capture, evolve-each-loop and host-meter requests; message thread only.
    void serviceMessageThread();
    void setArrangementForm(int form);
    int arrangementFormIndex() const { return arrangementForm; }
    void setProgressionPreset(int index);
    int progressionIndex() const;
    int scaleIndex() const;
    int phraseBarCount() const;
    int chordBarCount() const;
    void setScaleChoice(int engineScale);
    void setPhraseBarCount(int bars);
    void setChordLengthMenu(int id);
    int phraseLengthMenuId() const;
    int chordLengthMenuId() const;
    // Phrase type menu: 1-3 Riff with a half-, one- or two-bar cell, 4 Motif, 5 Melody, 6 Arpeggio.
    int phraseMenuId() const;
    void setPhraseMenu(int id);
    // 0 Riff, 1 Motif, 2 Melody, 3 Arpeggio. Arpeggio is a separate parameter, so automation of
    // the original Phrase type keeps its normalized values.
    int phraseTypeSetting() const;
    // Fitness terms of the displayed phrase under the current settings.
    std::vector<composer::FitnessTerm> fitnessBreakdown() const;
    static juce::StringArray extendedScaleNames();
    composer::SearchBudget configuredSearchBudget() const;
    juce::String searchDescription() const;
    bool previewRequested() const { return preview.load() || familyLatch.load(); }
    bool isPlaying() const { return playing.load(); }
    double playPosition() const { return playBeat.load(); }
    double tempo() const { return displayTempo.load(); }
    double reportedHostTempo() const { return hostBpm.load(std::memory_order_relaxed); }
    struct VisualState {
        std::array<float, 128> notes{};
        // Emitted MIDI pitch -> note index in the audible clip, or -1 after note-off.
        std::array<int, 128> sourceNotes;
        float outputPeak = 0;
        uint64_t noteOnSerial = 0;
        VisualState() { sourceNotes.fill(-1); }
    };
    // MIDI activity is independent of the internal monitor; peak includes its audible release tail.
    VisualState visualState() const noexcept;
    VisualState chordVisualState() const noexcept;
    bool isGenerating() const { return busy.load(); }
    float generationProgress() const { return progress.load(); }
    uint64_t documentRevision() const { return revision.load(); }
    juce::String statusText() const;
    void setStatus(const juce::String&);
    void setInterfaceLanguage(int language);
    int interfaceLanguageIndex() const { return interfaceLanguage.load(); }
    void applyPreset(int index);
    juce::Result applyRegion(double start, double end, composer::RegionAction);
    juce::Result previewAdjustment(double start, double end, composer::PhraseAdjustment);
    bool microtonesEnabled() const { return cached.microEnabled->load() > 0.5f; }
    int tuningIndex() const { return microtonesEnabled() ? std::max(1, int(cached.tuning->load())) : 0; }
    // MIDI encoding of microtonal pitches: 0 is plain 12-TET (tuning off), 1 pitch bend on
    // channel 1, 2 MPE with one member channel per note.
    int microtonalOutput() const {
        return tuningIndex() > 0 ? 1 + int(cached.microOutput->load()) : 0;
    }
    juce::Result setCustomHarmony(const juce::String&);
    void clearCustomHarmony();
    juce::String customHarmonyText() const;
    composer::Harmony harmonySnapshot() const;
    juce::Result importHarmonyMidi(const juce::File&);
    juce::Result importGrooveMidi(const juce::File&);
    void useSelectedAsGroove();
    bool hasGrooveReference() const;
    juce::Result applyGroove(float timing, float velocity);
    juce::Result previewCombination(int rhythm, int pitches, int accents);
    juce::Result previewArrangement();
    bool hasDraft() const;
    void applyDraft();
    void discardDraft();
    juce::String draftDescription() const;
    void captureComparison();
    void toggleComparison();
    void clearComparison();
    bool hasComparison() const { return comparisonAvailable.load(); }
    bool isComparing() const { return compareRequested.load(); }
    bool audibleComparison() const { return heardComparison.load(); }
    composer::Clip comparisonClip() const;
    juce::Result exportBassMidi(const juce::File&) const;
    juce::Result exportMidi(const juce::File&, bool includeParts = true) const;
    juce::Result exportMelodyAndChords(const juce::File&) const;
    juce::Result exportMidiRange(const juce::File&, double start, double end) const;
    juce::Result importMidi(const juce::File&);
    juce::Result saveBank(const juce::File&, const juce::String& presetName = {});
    juce::Result loadBank(const juce::File&);
    juce::String bankPresetName() const;
    void setBankPresetName(const juce::String&);
    void panic() {
        familyLatch.store(false);
        panicRequested.store(true);
        compositionRequested.store(false);
        preview.store(false);
        chordPreview.store(false);
    }
    static juce::StringArray scaleNames();
    static juce::StringArray rootNames();
    static juce::StringArray tuningNames();

  private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createParameters();
    float param(const char* id) const { return parameters.getRawParameterValue(id)->load(); }
    // Audio-thread reads use pointers taken once. APVTS lookup walks a string map.
    struct CachedParameters {
        std::atomic<float>* familyBass = nullptr;
        std::atomic<float>* swing = nullptr;
        std::atomic<float>* gate = nullptr;
        std::atomic<float>* snap = nullptr;
        std::atomic<float>* root = nullptr;
        std::atomic<float>* scale = nullptr;
        std::atomic<float>* microEnabled = nullptr;
        std::atomic<float>* tuning = nullptr;
        std::atomic<float>* microOutput = nullptr;
        std::atomic<float>* tempo = nullptr;
        std::atomic<float>* follow = nullptr;
        std::atomic<float>* bendRange = nullptr;
        std::atomic<float>* monitor = nullptr;
        std::atomic<float>* volume = nullptr;
        std::atomic<float>* auditionSound = nullptr;
        std::atomic<float>* quantiseSwitch = nullptr;
        std::atomic<float>* auditionChords = nullptr;
        std::atomic<float>* chordMidiOut = nullptr;
        std::atomic<float>* humanize = nullptr;
        std::atomic<float>* extendedScale = nullptr;
        std::atomic<float>* hostMeter = nullptr;
        std::atomic<float>* capturePhrase = nullptr;
        std::atomic<float>* evolveEachLoop = nullptr;
        std::atomic<float>* auditionReverb = nullptr;
    };
    CachedParameters cached;
    void cacheAudioParameters();
    struct SearchJob {
        bool independentMicrotonal = false;
        microtonal::Settings microSettings;
        microtonal::Clip microParent;
        microtonal::Clip microHarmony;
        microtonal::ChordSettings microChords;
        int microAction = 0;
        composer::Settings settings;
        composer::Clip parent;
        std::vector<composer::Clip> mates;
        uint64_t startContent = 0;
        uint64_t startRevision = 0; // Changes to the microtonal search inputs.
        int microStartSlot = 0;
        bool useParent = false;
        bool evolve = false;
        bool selectBest = false;
        int regionSlot = -1;
        int layerTrack = 0, layerSlot = -1;
        bool aiIdeas = false;
        int familyTarget = -2; // -2 ordinary search, -1 whole family, otherwise a single key.
        int familySource = 0;
        composer::Clip call;
        std::array<bool, composer::slotCount> familyPinned{};
    };
    void beginSearch(bool evolve, bool overHarmony, bool regionOnly, double start = 0, double end = 0);
    void performSearch(SearchJob);
    void submitSearch(SearchJob);
    void performLayerSearch(const SearchJob&);
    void performRiffSearch(const SearchJob&);
    void performAiSearch(const SearchJob&);
    void performMicrotonalSearch(const SearchJob&);
    void commitMicrotonalSearchLocked(const SearchJob&, const microtonal::Settings&, const microtonal::Clip& chords,
                                      std::vector<microtonal::Clip>& melodies);
    void publishMicrotonalLocked(bool searchInputsChanged = true, bool padClipsChanged = true);
    juce::Result setMicrotonalSettingsLocked(const microtonal::Settings&, const microtonal::Settings& before);
    microtonal::Settings microSettingsLocked() const;
    void writeSharedSettings(const microtonal::Settings&, const microtonal::Settings& current);
    juce::ValueTree microtonalStateLocked() const;
    // Bank and chords of a session written before the single bank (MicrotonalWorkspace v1/v2).
    struct LegacyMicrotonalDocument {
        bool present = false;
        int selected = 0;
        composer::Bank variations;
        composer::Clip chords;
    };
    struct MicrotonalModuleState {
        // New phrases span the shared bar count. A length in beats (bars == 0) stays for older
        // workspaces and for chords that end inside a bar.
        // A new session composes with "Scale and tonic" in the diatonic scale (D13). In the
        // default 7-EDO that is every degree; another tuning chosen later keeps the major scale.
        microtonal::Settings settings = [] {
            microtonal::Settings s;
            s.bars = 4;
            s.grammar = microtonal::PitchGrammar::scaleTonic;
            return s;
        }();
        microtonal::ChordSettings chordSettings;
        microtonal::Stats stats, chordStats;
        // UI identity of the palette; the engine reads only the palette and the tonic.
        std::string scale = "western:0";
    };
    static bool readMicrotonalState(const juce::ValueTree&, MicrotonalModuleState&, LegacyMicrotonalDocument&);
    // The selected phrase and the chords as the microtonal engine sees them.
    microtonal::Clip microMelodyLocked(int slot = -1) const;
    microtonal::Clip microChordsLocked() const;
    void refreshMicrotonalScoresLocked();
    struct HostTransport {
        bool available = false, playing = false, hasPpq = false;
        double bpm = 0, ppq = 0, barAlignedPpq = 0;
    };
    HostTransport readHostTransport() noexcept;
    std::atomic<bool> hostHadTransport{false};
    void processMicrotonalBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&, const HostTransport&);
    void beginMicrotonalSearch(bool evolve, int action);
    microtonal::Clip microtonalPlaybackClipLocked(int source, const microtonal::Clip* variation = nullptr,
                                                  std::string* error = nullptr) const;
    void assignStatusLocked(const juce::String&);
    // Western-only tools refuse a phrase in another tuning system instead of misreading its degrees.
    static constexpr const char* otherTuningMessage = "Available in 12-TET. This phrase uses another tuning system.";
    composer::Settings settings() const;
    std::shared_ptr<const composer::CreativeContext> creativeContextLocked() const;
    juce::ValueTree compositionStateLocked() const;
    static bool readCompositionState(const juce::ValueTree&, CompositionWorkspace&);
    void processCompositionBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&, const HostTransport&);
    void rebuildCompositionScheduleLocked(int sectionToLoop, bool waitForHost = false);
    void publishLocked();
    // contentChange is false for edits a running search cannot conflict with, such as pinning.
    void pushHistoryLocked(bool contentChange = true);
    bool restore(const void*, int);
    composer::Note renderedNote(composer::Note, const composer::Clip&, int transpose = 0,
                                int index = -1) const;
    void setParameter(const char*, float);
    juce::Result readMidi(const juce::File&, composer::Clip&, bool& truncated,
                          composer::Harmony* markers = nullptr) const;
    juce::Result clipFromSequence(const juce::MidiMessageSequence&, double ticksPerQuarter, composer::Clip&,
                                  bool& truncated) const;
    void addMusicalMeta(juce::MidiMessageSequence&, const composer::Clip&) const;
    void timerCallback() override;
    void applyHostMeter();
    void setPhraseBarParameters(int bars);
    juce::MidiMessage midiTempo(bool follow, double localBpm) const;
    bool selectBestOnFinish = false;
    struct PhraseSnapshot {
        composer::Clip melody;
        std::shared_ptr<const PhraseLayers> layers;
    };
    PhraseSnapshot phraseSnapshot() const;
    void appendPhraseMidi(juce::MidiMessageSequence&, const composer::Clip&, bool rendered, bool plain,
                          const composer::Clip* fullPhrase, double start, const PhraseLayers*) const;
    void appendRiffBassMidi(juce::MidiMessageSequence&, const composer::Clip&, double start,
                            double end) const;
    void appendClipMidi(juce::MidiMessageSequence&, const composer::Clip&, bool alreadyRendered,
                        bool plainMidi, int reservedChannels = 0) const;
    juce::Result writeMidiFile(const juce::File&, const juce::MidiMessageSequence&,
                               const juce::MidiMessageSequence*) const;
    juce::Result exportClip(const composer::Clip&, const juce::File&, bool alreadyRendered = false,
                            bool plainMidi = false, const composer::Clip* bassSource = nullptr,
                            double rangeStart = 0, const PhraseLayers* = nullptr) const;
    composer::VoicingSettings voicingSettings() const;
    mutable std::mutex documentMutex;
    CompositionWorkspace composition;
    juce::File aiPythonExecutable;
    struct ScheduledNote {
        composer::Note note;
        int section = 0, sourceIndex = -1;
    };
    struct CompositionSchedule {
        std::array<ScheduledNote, composer::maxNotes * 8> melody{}, chords{};
        std::array<double, 8> starts{}, ends{};
        std::array<int, 8> sectionIds{};
        std::array<composer::Clip, 8> sources{};
        std::array<double, 8> origins{};
        int melodyCount = 0, chordCount = 0, sections = 0;
        double length = 0;
        bool loop = false, waitForHost = false;
    };
    // Allocated during construction; publication never allocates in the audio callback.
    std::unique_ptr<CompositionSchedule> pendingComposition, audioComposition;
    uint64_t pendingCompositionRevision = 0, audioCompositionRevision = 0;
    std::atomic<bool> compositionRequested{false}, compositionPlaying{false};
    std::atomic<bool> compositionSourceSelected{false};
    std::atomic<int> heardCompositionSection{-1};
    bool audioCompositionMode = false;
    double compositionPhase = 0;
    int nextCompositionNote = 0, nextCompositionChord = 0;
    MicrotonalModuleState microModule;
    std::atomic<bool> microtonalMode{false}, tunedSystem{false};
    std::atomic<bool> microSearchActive{false};
    std::atomic<bool> microEvolveRequested{false};
    std::atomic<uint64_t> microRevision{1};
    uint64_t microSearchRevision = 0; // Protected by documentMutex.
    struct MicroPlaybackSnapshot {
        microtonal::Settings settings;
        microtonal::Clip clip;
        int source = 0, slot = 0;
    };
    MicroPlaybackSnapshot pendingMicro, audioMicro;
    // Fit to scale for a phrase in another tuning: the tuned workspace's scale as degrees above
    // degree 0. It applies only to phrases in that tuning; the main player keeps its own copy.
    struct TunedScaleFit {
        bool enabled = false;
        pitch::Tuning tuning;
        std::array<int, pitch::maxDegrees> degrees{};
        int count = 0;
        double apply(const composer::Clip&, double hz) const noexcept;
    };
    static TunedScaleFit tunedScaleFit(const microtonal::Settings&) noexcept;
    TunedScaleFit audioScaleFit;
    uint64_t audioScaleFitRevision = 0;
    // When pads are armed, prepare playable solo/combined variations outside the callback.
    std::unique_ptr<microtonal::Bank> pendingMicroPads, audioMicroPads;
    bool newMicroPads = false;
    // High bits identify the published playback snapshot. Low four bits are its latest selected slot.
    std::atomic<uint64_t> microPadSelection{0};
    int requestedMicroSlot() const { return int(microPadSelection.load() & 15); }
    void applyMicroPadSelectionLocked();
    bool requestMicroPad(int key, bool transportRunning);
    microtonal::Clip soundingMicroClip;
    int soundingMicroSource = 0, soundingMicroSlot = -1;
    bool microClipPending = false, microLoopBoundary = false;
    std::atomic<int> heardMicroSlot{-1}, queuedMicroSlot{-1};
    std::atomic<float> microLoopProgress{0};
    std::atomic<int> microPlaybackSource{0};
    // The pad choice last published or applied; a different value is a pad the audio thread pressed.
    uint64_t appliedMicroPadChoice = 0;
    uint64_t pendingMicroRevision = 0, audioMicroRevision = 0;
    bool audioMicrotonalMode = false;
    double microPhase = 0, microElapsed = 0, microExpectedPpq = 0;
    int nextMicroNote = 0;
    bool microWasRunning = false, microWasHostPlaying = false, microHadHostPpq = false;
    std::atomic<bool> microHostMuted{false};
    // Swing, gate and humanize of the last published microtonal playback, under documentMutex.
    // The duet and the pads bake them into their clips, so a change republishes them.
    std::array<float, 3> publishedMicroTiming{};
    composer::Bank bank;
    composer::Harmony customHarmony;
    composer::Clip grooveReference, comparison, draft, chordClip;
    bool grooveLoaded = false, draftActive = false;
    int draftSlot = -1;
    juce::String draftLabel;
    using LayerSet = std::shared_ptr<const PhraseLayers>;
    using LayerBank = std::array<LayerSet, composer::slotCount>;
    struct ArchivedBank {
        composer::Bank bank;
        composer::Harmony harmony;
        composer::Clip chords;
        LayerBank layers{};
    };
    std::shared_ptr<const ArchivedBank> archive;
    LayerBank layers{};
    LayerSet comparisonLayers;
    std::array<LayerSet, composer::slotCount + 1> pendingLayers{};
    std::array<uint64_t, composer::slotCount + 1> pendingLayerVersions{}, audioLayerVersions{};
    std::atomic<int> soloLayer{-1};
    std::atomic<bool> layerSearchActive{false};
    void alignLayerLengthsLocked();
    void storeLayerLocked(int slot, int track, composer::Clip&);
    std::shared_ptr<PhraseLayers> editableLayersLocked(int slot) const;
    void appendLayerNotes(juce::MidiMessageSequence&, const composer::Clip&, int index, double start, double end) const;
    struct Document {
        composer::Bank bank;
        composer::Harmony harmony;
        composer::Clip groove;
        bool grooveLoaded = false;
        composer::Clip chords;
        CompositionWorkspace composition;
        LayerBank layers{};
        std::shared_ptr<const ArchivedBank> archive;
    };
    void pushDocumentLocked(std::deque<Document>&) const;
    void restoreDocumentLocked(const Document&);
    std::deque<Document> undoStack, redoStack;
    juce::String status{"Choose a variation, or generate something new."};
    juce::String currentBankPreset;
    std::atomic<int> selected{0};
    std::atomic<int> audibleSlot{0};
    std::atomic<bool> comparisonAvailable{false}, compareRequested{false}, heardComparison{false};
    std::atomic<bool> customHarmonyEnabled{false};
    std::atomic<bool> chordPreview{false}, heardChordPreview{false};
    std::atomic<uint64_t> revision{1};
    // Counts edits a finished search must not overwrite. Pinning and A/B captures do not count.
    std::atomic<uint64_t> contentRevision{1};
    std::atomic<bool> busy{false}, cancelled{false}, preview{false}, playing{false}, panicRequested{false};
    std::atomic<float> progress{0};
    mutable std::mutex searchMutex;
    composer::SearchStats lastSearch;
    double searchSeconds = 0;
    std::atomic<uint64_t> searchSerialValue{0};
    std::atomic<uint64_t> statusSerialValue{1};
    std::atomic<int> interfaceLanguage{0};
    std::array<int, 16> groups{};
    int groupCount = 0, groupUnit = 4;
    int arrangementForm = 0;
    std::atomic<int> hostMeterSignature{0};
    std::atomic<double> hostBpm{0};
    std::atomic<bool> evolveLoopRequested{false};
    static constexpr int captureCapacity = 65536;
    struct CaptureEvent {
        double ppq = 0;
        int pitch = 0;
        int velocity = 0;
    };
    std::unique_ptr<std::array<CaptureEvent, captureCapacity>> captureEvents;
    std::atomic<uint32_t> captureWrite{0}, captureOrigin{0};
    bool captureWasOn = false;
    bool captureAudioArmed = false;
    reverbcore::Fdn8 auditionReverbFx;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> reverbMix;
    std::atomic<double> playBeat{0}, displayTempo{120};
    class SearchThread;
    friend class SearchThread;
    std::unique_ptr<SearchThread> searchThread;
    juce::Random seedGenerator;
    // The audio thread only tries this lock, retaining the last bank if busy.
    juce::SpinLock exchangeLock;
    PlaybackRegion pendingRegion, audioRequestedRegion, audioRegion;
    uint64_t pendingRegionSerial = 0, audioRegionSerial = 0;
    using BassPair = std::array<composer::Clip, 2>;
    using BassBank = std::array<BassPair, composer::slotCount + 2>; // plus comparison A and draft
    // Build into scratch under documentMutex; audio never waits for the bass arranger.
    std::unique_ptr<BassBank> bassScratch = std::make_unique<BassBank>(),
                              pendingBass = std::make_unique<BassBank>(),
                              audioBass = std::make_unique<BassBank>();
    bool pendingBassAudio = false, audioBassSolo = false;
    std::atomic<int> soloBassSlot{-1};
    bool selectSlot(int slot) noexcept;
    BassPair activeBass;
    composer::Settings bassSettingsLocked() const;
    int bassRoot = -1, bassScale = -1, bassProgression = -1;
    composer::Bank pendingBank, audioBank;
    composer::Clip pendingComparison, pendingDraft, audioComparison, audioDraft, activeClip;
    composer::Clip pendingChords, audioChords;
    bool pendingHasDraft = false, audioHasDraft = false;
    int pendingDraftSlot = -1, audioDraftSlot = -1;
    uint64_t pendingRevision = 1, audioRevision = 0;
    int audioSelection = -1, nextNote = 0, trigger = -1, transpose = 0;
    std::atomic<int> shownTranspose{0};
    bool audioCompare = false, audioDraftActive = false, loopBoundary = false;
    bool audioChordPreview = false;
    bool wasPlaying = false, wasHostPlaying = false, hadHostPpq = false, lastFollow = false;
    double phase = 0, expectedPpq = 0, captureClock = 0, rate = 44100;
    std::array<bool, 12> heldTriggers{};
    std::array<bool, 128> heldTranspose{};
    struct Voice {
        bool on = false;
        int sourceIndex = -1, channel = 1;
        double remaining = 0, phase = 0, gain = 0, target = 0, increment = 0;
    };
    // Fixed storage owned exclusively by the audio callback. Published document pointers
    // never cross onto the audio thread, including during a variation or A/B switch.
    using LayerRenderBank = std::array<PhraseLayers, composer::slotCount + 1>;
    std::unique_ptr<LayerRenderBank> renderedLayers = std::make_unique<LayerRenderBank>();
    struct LayerPlayer {
        std::array<Voice, 128> voices{};
        std::array<int, 128> sounding{};
        int count = 0, next = 0, bendRange = 0;
        bool enabled = false;
    };
    std::array<LayerPlayer, 3> layerPlayers{};
    int reservedLayerChannels = 0;
    std::array<bool, 3> acceptLayerChanges() noexcept;
    void stopLayer(int index, int sample, juce::MidiBuffer& midi) noexcept;
    double renderLayer(int index, const composer::Clip& part, bool enabled, bool refresh,
                       double loopStart, double loopEnd, double step, bool monitor,
                       int sound, int sample, juce::MidiBuffer& midi) noexcept;
    struct MicroVoice {
        Voice sound;
        int key = 0;
    };
    std::array<MicroVoice, 15> microVoices{};
    int microChannel = 0;
    void allMicroOff(int sample, juce::MidiBuffer&);
    void releaseMicroVoice(int index, int sample, juce::MidiBuffer&);
    void startMicroVoice(const microtonal::Clip&, const composer::Note&, int sourceIndex, int sample,
                         juce::MidiBuffer&);
    Voice bassVoice;
    int bassMidiNote = -1, nextBass = 0, lastBassMode = 0;
    std::atomic<bool> familyLatch{false};
    void stopBass(int, juce::MidiBuffer&);
    std::array<Voice, 128> voices{};
    // Internal accompaniment has independent voices: melody pitch bend/MPE can never detune it.
    std::array<Voice, 128> chordVoices{};
    // Channel 16 note state for optional chord MIDI. It never shares the melody channel table.
    std::array<bool, 128> chordMidiSounding{};
    bool chordLayerPlaying = false;
    int nextChordNote = 0;
    double lastChordPhase = -1, accompanimentBeat = 0;
    uint64_t chordNoteOnSerial = 0;
    void releaseChordMidi(int sample, juce::MidiBuffer&) noexcept;
    void stopChordLayer(int sample, juce::MidiBuffer&) noexcept;
    void scheduleChordLayer(bool run, bool restart, double beat, double step, int sample,
                            juce::MidiBuffer&) noexcept;
    double renderVoice(Voice&, bool monitor, int sound, double step) noexcept;
    std::array<double, 128> phaseIncrements{};
    // Notes and last use per MIDI channel, so an MPE note takes the longest-idle member channel.
    std::array<int, 17> channelNotes{};
    std::array<uint64_t, 17> channelUse{};
    uint64_t channelClock = 0;
    int outputMode = 0, outputBendRange = 2;
    bool outputConfigured = false;
    void resetOutput(int sample, juce::MidiBuffer&);
    // Bounded, lock-free publication once per callback; the UI never touches audio-thread voices.
    static_assert(std::atomic<float>::is_always_lock_free && std::atomic<int>::is_always_lock_free &&
                      std::atomic<uint64_t>::is_always_lock_free,
                  "Visual telemetry requires lock-free atomics");
    std::array<std::atomic<float>, 128> visualChordNotes;
    std::array<std::atomic<int>, 128> visualChordSourceNotes;
    std::atomic<uint64_t> visualChordSerial{0};
    std::atomic<bool> heardChordLayer{false};
    std::atomic<double> chordBeat{-1};
    std::array<std::atomic<float>, 128> visualNotes;
    std::array<std::atomic<int>, 128> visualSourceNotes;
    std::atomic<float> visualOutputPeak{0};
    std::atomic<uint64_t> visualNoteOnSerial{0};
    uint64_t audioNoteOnSerial = 0;
    void clearVisualState() noexcept;
    void publishVisualState(float peak) noexcept;
    juce::MidiBuffer outputMidi;
    void allOff(int sample, juce::MidiBuffer&);
    void releaseVoice(int pitch, int sample, juce::MidiBuffer&);
    void noteOn(const composer::Note&, int sourceIndex, int sample, juce::MidiBuffer&);
    void startClipNote(composer::Note, const composer::Clip&, int steps, int sourceIndex, int sample,
                       juce::MidiBuffer&);
    void noteOnTuned(const composer::Note&, double cents, int sourceIndex, int sample, juce::MidiBuffer&);
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(GeneticVSTComposerJUCEAudioProcessor)
};
