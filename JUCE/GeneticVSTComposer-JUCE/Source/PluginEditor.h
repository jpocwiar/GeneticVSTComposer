#pragma once
#include "PluginProcessor.h"

#include "ActivityDisplay.h"
#include "BankPresetLibrary.h"
#include "ComposerTheme.h"

#include "PianoRoll.h"
class VariationButton : public juce::Button {
  public:
    explicit VariationButton(int index);
    void setClip(const composer::Clip&, bool selected, bool microtonal = false);
    void setPlaybackState(bool audible, bool queued);
    void advanceAnimation(double beat, float pulse, bool animate, float elapsed);
    void paintButton(juce::Graphics&, bool, bool) override;
    void resized() override;
    void mouseDoubleClick(const juce::MouseEvent&) override;
    std::function<void()> onPin, onAudition;
    void setInterfaceLanguage(int language) { interfaceLanguage = language; repaint(); }

  private:
    int slot;
    int interfaceLanguage = 0;
    bool selected = false, microtonal = false;
    juce::String system;
    bool audible = false, queued = false;
    float hoverMix = 0, selectMix = 0, energy = 0;
    double beatPosition = 0;
    composer::Clip clip;
    juce::TextButton pin{"+"};
};
class ComposerGuide;
class ChordComposerPanel;
class MicrotonalChordPanel;
class CompositionPanel;
class TransportButton : public juce::TextButton {
  public:
    TransportButton() : TextButton("Play") {}
    void setPlaying(bool);
    void paintButton(juce::Graphics&, bool, bool) override;

  private:
    bool playing = false;
};
class GeneticVSTComposerJUCEAudioProcessorEditor : public juce::AudioProcessorEditor,
                                                   private juce::Timer,
                                                   public juce::FileDragAndDropTarget {
  public:
    explicit GeneticVSTComposerJUCEAudioProcessorEditor(GeneticVSTComposerJUCEAudioProcessor&,
        BankPresetLibrary library = BankPresetLibrary{});
    ~GeneticVSTComposerJUCEAudioProcessorEditor() override;
    void paint(juce::Graphics&) override;
    void resized() override;
    bool keyPressed(const juce::KeyPress&) override;
    bool isInterestedInFileDrag(const juce::StringArray&) override;
    void filesDropped(const juce::StringArray&, int, int) override;
    void showGuide();
    void showChordComposer();
    void showMelodyComposer();
    // The Chords page of the microtonal module, shown by the Chords tab in another system.
    void showMicrotonalChords();
    void showCompositionWorkspace();
    void refreshDisplay();
    void showWorkflowPage(int page);
    void setInterfaceZoom(float);

  private:
    using SliderAttachment = juce::AudioProcessorValueTreeState::SliderAttachment;
    using ComboAttachment = juce::AudioProcessorValueTreeState::ComboBoxAttachment;
    using ButtonAttachment = juce::AudioProcessorValueTreeState::ButtonAttachment;
    GeneticVSTComposerJUCEAudioProcessor& processor;
    ComposerLookAndFeel look;
    juce::TooltipWindow tooltips{this, 650};
    PianoRoll roll;
    ActivityDisplay activity;
    juce::ToggleButton motion{"Motion"};
    juce::TextButton interfaceLanguageButton{"EN"};
    juce::TextButton interfaceSizeButton{"UI 100%"};
    float preferredZoom = 1.0f;
    std::unique_ptr<juce::PropertiesFile> preferences;
    int shownLanguage = -1;
    std::array<std::unique_ptr<VariationButton>, 12> variants;
    juce::TextButton preset{"Bank presets..."};
    BankPresetLibrary presetLibrary;
    std::unique_ptr<juce::Component> presetDialog;
    juce::ComboBox root, scale, bars, grid, meter, grouping, mode, phraseType, harmony, quality,
        auditionSound, arrangementForm;
    juce::TextButton melodyTab{"Melody"}, chordsTab{"Chords"}, composeTab{"Compose"};
    // The tuning system of the next generation (docs/TUNING_SYSTEMS_PLAN_PL.md, D3). Existing
    // phrases keep their own system; 12-TET shows the Western pages, any other the module's page.
    juce::ComboBox systemSelector;
    // Variations of the other bank of a migrated session: Swap brings them in, Delete drops them.
    juce::Label archiveNotice;
    juce::TextButton archiveSwap{"Swap"}, archiveDelete{"Delete"};
    // The Melody page in another system shows the module's pitch settings where 12-TET shows its
    // own (D5): Tonic and Scale of the tuning replace Root and Scale, the rule replaces harmony,
    // consonance replaces tension, octaves and base pitch replace the note range, and Copy
    // replaces Build family. The tuning button takes the place of Microtones and opens the
    // Tuning / MIDI page: starting points, a custom EDO, exact ratios and custom degrees.
    bool tunedPage = false, tunedRational = false;
    juce::TextButton tuningButton, copyMelody{"Copy into this tuning"};
    juce::ComboBox pitchRule, tuningPreset, tonicBox, scaleBox;
    // Item i + 1 of scaleBox is shownScaleIds[i]. Both lists are rebuilt only when the tuning, its
    // base or the language changes.
    std::vector<std::string> shownScaleIds;
    pitch::Tuning shownScaleTuning;
    double shownScaleBase = -1;
    int shownScaleLanguage = -1;
    void syncScaleControls(const microtonal::Settings&);
    void chooseScale(const std::string& id, int tonic);
    std::string scaleIdOf(const microtonal::Settings&) const;
    void retune(microtonal::Settings&, const pitch::Tuning&) const;
    juce::Slider consonance, octaves, baseHz, divisions;
    juce::TextEditor ratiosEntry, degreeEntry;
    juce::TextButton applyRatios{"Apply"}, applyDegrees{"Use degrees"};
    uint64_t shownTuningRevision = ~uint64_t{0};
    int shownTuningLanguage = -1;
    void syncTuningControls();
    void commitTuning(const microtonal::Settings&);
    void chooseTuningPreset();
    void applyRatioText();
    void applyDegreeText();
    void updatePitchControls();
    juce::String tuningDescription(const microtonal::Settings&) const;
    bool chordPage = false, microPage = false, compositionPage = false;
    juce::ToggleButton editNotes{"Edit notes"}, customSearch{"Custom budget"};
    juce::Slider searchPopulation, searchGenerations, crossover;
    juce::TextButton searchDetails{"Search settings..."}, explainScore{"Explain score"};
    juce::Label searchInfo;
    bool explainingScore = false;
    std::array<juce::Slider, 11> knobs;
    bool advancedCharacter = false;
    juce::TextButton characterControls{"More controls"};
    juce::Label characterHint;
    juce::ComboBox phraseAdjustment, familyBass;
    juce::TextButton buildFamily{"Build family"}, newRole{"New version"};
    int shownRiffKey = -1;
    juce::TextButton previewAdjustment{"Preview change"};
    juce::Slider low, high, swing, gate, humanize, tempo, volume;
    juce::ToggleButton snap{"Fit to scale"}, lockRhythm{"Keep rhythm"}, follow{"Follow DAW"},
        monitor{"Internal sound"}, withChords{"With chords"}, chordMidi{"Chord MIDI"}, microEnabled{"Microtones"};
    juce::ToggleButton quantiseSwitch{"Switch at loop"};
    juce::ToggleButton hostMeter{"Host"}, capturePhrase{"Capture phrase"}, evolveEachLoop{"Each loop"};
    juce::TextButton finishCapture{"Finish capture"};
    juce::TextEditor groupingEntry;
    juce::Slider auditionReverb;
    juce::TextButton generate{"Generate melody bank"}, evolve{"Evolve selected"}, panic{"Stop all"};
    TransportButton play;
    juce::TextButton undo{"Undo"}, redo{"Redo"}, save{"Save as..."}, load{"Open..."};
    juce::TextButton import{"Import MIDI"}, exportBoth{"Melody + chords"}, exportFile{"Export..."}, help{"?"};
    juce::Label hostTempoReadout, status, phraseTitle, phraseInfo, tempoInfo;
    juce::TextButton captureA{"Capture A"}, compare{"Hear A"}, clearA{"Clear A"};
    juce::Label playbackInfo, workflowInfo, regionInfo;
    juce::ComboBox workflowMenu, bassStyle, addLayer;
    std::array<juce::TextButton, 4> trackButtons, trackMutes, trackSolos;
    juce::TextButton regenerateLayer, removeLayer;
    std::array<bool, 4> tracksPresent{true, false, false, false}, trackMuted{};
    bool generatedBass = false, bassFamily = false, bassMenuFamily = false, melodyHasNotes = false;
    bool westernPhrase = true; // The displayed phrase is in 12-TET, so the Western tools apply.
    int selectedTrack = 0, shownTrack = -1, pendingTrack = 0, pendingSlot = -1;
    int workflowPage = -1, shownFamilyMode = -1, legacyBassMode = 0;
    juce::String inheritedMeter, inheritedGrouping, inheritedBars, inheritedGrid;
    bool searchOpen = false;
    void showSearch(bool);
    void updateBassMenu();
    void updateLayerControls();
    void selectTrack(int track);
    void requestLayer(int track);
    juce::TextButton allTime{"Whole phrase"}, exportRange{"Export range..."}, simplify{"Simplify"},
        movement{"More movement"}, answer{"Answer"}, resolve{"Resolve"};
    juce::TextEditor chordText;
    juce::TextButton applyHarmony{"Apply chords"}, clearHarmony{"Clear"},
        importHarmony{"Import harmony MIDI"}, chordComposer{"Chord composer..."}, adaptMelody{"Adapt melody"};
    juce::TextButton importGroove{"Import groove MIDI"}, captureGroove{"Use selected"},
        applyGroove{"Apply groove"};
    juce::Slider grooveTiming, grooveVelocity;
    juce::TextButton arrange{"Preview arrangement"}, combine{"Preview combination"},
        applyDraft{"Keep preview"}, discardDraft{"Discard"};
    juce::ComboBox rhythmSource, pitchSource, accentSource;
    juce::ComboBox tuning, microOutput;
    juce::TextButton openFullTuning;
    juce::Slider bendRange;
    juce::Label microInfo;
    std::unique_ptr<ComposerGuide> guide;
    std::unique_ptr<ChordComposerPanel> chordPanel;
    std::unique_ptr<MicrotonalChordPanel> microPanel;
    std::unique_ptr<CompositionPanel> compositionPanel;
    std::vector<std::unique_ptr<SliderAttachment>> sliderAttachments;
    std::vector<std::unique_ptr<ComboAttachment>> comboAttachments;
    std::vector<std::unique_ptr<ButtonAttachment>> buttonAttachments;
    std::unique_ptr<juce::FileChooser> chooser;
    std::vector<juce::File> dragFiles;
    uint64_t shownRevision = 0;
    int shownSlot = -1, shownTuning = -1, shownOutput = -1, shownBend = -1;
    bool shownBusy = false;
    int shownMeterNumerator = -1, shownMeterDenominator = -1;
    int shownGroupNumerator = -1, shownGroupDenominator = -1;
    int shownProgression = -2;
    bool shownCustomHarmony = false;
    uint64_t shownSearchSerial = ~uint64_t{0};
    uint64_t shownStatusSerial = 0;
    int shownBudgetPopulation = -1, shownBudgetGenerations = -1;
    bool shownSearchBusy = false;
    int shownSearchPage = -1;
    juce::String shownSearchDescription;
    double lastFrame = 0, motionPhase = 0, lastReportedBeat = -1, beatReceivedAt = 0;
    float onsetPulse = 0;
    uint64_t seenNoteSerial = 0;
    int timerRate = 60;
    void advanceVisuals();
    juce::String shownHarmony;
    void timerCallback() override;
    void chooseFile(int action);
    void showPresetMenu();
    void savePresetAs();
    void saveNamedPreset(const juce::String&, bool overwrite);
    void bankLoaded();
    void applyInterfaceLanguage();
    void chooseSystem();
    void updateSystemControls();
    void storeInterfaceLanguage(int language);
    float layoutZoom() const noexcept;
    void showInterfaceSizeMenu();
    juce::String tr(const juce::String&) const;
    void startMidiDrag();
    void refresh();
    void updateWorkflow();
    void updateMainPage();
    void updateCharacterControls();
    void updateSelectionControls();
    juce::String microDescription() const;
    void report(const juce::Result&);
    void applyGroupingText(const juce::String&);
    void label(juce::Graphics&, const juce::String&, juce::Rectangle<int>, bool heading = false);
    void attach(juce::ComboBox&, const char*);
    void attach(juce::Slider&, const char*, bool rotary = false);
    void attach(juce::ToggleButton&, const char*);
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(GeneticVSTComposerJUCEAudioProcessorEditor)
};
