#include "MicrotonalComposerPanel.h"
#include "ComposerTheme.h"
#include "EditorFormat.h"
#include "InterfaceText.h"
#include "MicrotonalVariationPad.h"
#include "PluginEditor.h"
#include <cmath>

using namespace palette;

namespace {
constexpr int customEdo = 101, customRatios = 102;
constexpr int diatonic19 = 201, overtone31 = 202, justDiatonic = 203, harmonicSeventh = 204;
}

struct MicrotonalComposerPanel::Impl {
    MicrotonalComposerPanel& owner;
    GeneticVSTComposerJUCEAudioProcessor& processor;
    microtonal::Settings settings;
    microtonal::Clip clip;
    GeneticVSTComposerJUCEAudioProcessor::MicrotonalWorkspace workspace;
    enum class View { melody, chords, live };
    View view = View::melody;
    bool chordPage() const { return view == View::chords; }
    bool livePage() const { return view == View::live; }
    int controlsPage = 0;
    juce::ComboBox system, grammar, palettePreset, output;
    juce::ComboBox bars, meter, grid, grouping, phrase, mode, chordLength, chordRhythm, chordShape, voicing;
    juce::TextEditor ratios;
    juce::TextEditor degreePalette;
    juce::TextButton applyDegrees, advancedTab, copyMelody;
    juce::Slider divisions, base, octaves, beats, density, consonance, diversity, movement, mutation,
        population, generations, tempo;
    juce::Slider dynamics, syncopation, space, arousal, weirdness, swing, gate, humanize, crossover,
        originality, colour, brightness, chordVoices;
    juce::ToggleButton monitor, follow, switchAtLoop, midiPads;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> switchAttachment;
    juce::ToggleButton keepRhythm, editNotes, resolve, hostMeter, eachLoop;
    juce::TextButton generate, evolve, applyRatios, exportFile;
    juce::TextButton melodyTab, chordsTab, liveTab, characterTab, rhythmTab, searchTab, undo, redo;
    juce::TextButton newChords, fromChords, newPair, revoice, exportPair;
    std::array<MicrotonalVariationPad, microtonal::slotCount> variants;
    TransportButton play, soloChords, together;
    juce::Label title, subtitle, info, stats, feedback, variantStatus, hostTempo, pairHint;
    juce::Result pairAvailability = juce::Result::ok();
    bool emptyBank = true;
    std::unique_ptr<juce::FileChooser> chooser;
    std::vector<juce::File> temporaryFiles;
    bool updating = false;
    int language = -1;
    int controlsLanguage = -1;
    uint64_t revision = 0;
    int shownAudible = -2, shownQueued = -2, shownSource = -2;

    juce::String tr(const char* en, const char* pl) const {
        return juce::String::fromUTF8(processor.interfaceLanguageIndex() == 1 ? pl : en);
    }

    struct DegreeRoll : juce::Component, juce::SettableTooltipClient {
        Impl& impl;
        int selected = 0;
        explicit DegreeRoll(Impl& p) : impl(p) {}
        juce::Rectangle<float> plot() const {
            return getLocalBounds().toFloat().reduced(8).withTrimmedLeft(52).withTrimmedTop(20);
        }
        int top() const {
            int result = impl.clip.tuning.divisions;
            for (int i = 0; i < impl.clip.count; ++i)
                result = std::max(result, impl.clip.notes[size_t(i)].degree);
            return result + 1;
        }
        juce::Rectangle<float> noteBounds(int index, int highest) const {
            const auto area = plot();
            const auto& n = impl.clip.notes[size_t(index)];
            const float lane = area.getHeight() / (highest + 1);
            return {area.getX() + float(n.start / impl.clip.length) * area.getWidth(),
                    area.getBottom() - (n.degree + 1) * lane,
                    std::max(3.0f, float(n.duration / impl.clip.length) * area.getWidth()),
                    std::max(2.0f, lane - 1)};
        }
        void paint(juce::Graphics& g) override {
            g.setColour(panel);
            g.fillRoundedRectangle(getLocalBounds().toFloat(), 8);
            const auto area = plot();
            const int highest = top();
            const float lane = area.getHeight() / (highest + 1);
            const int stride = std::max(1, int(std::ceil(12.0f / lane)));
            g.setFont(font(10));
            for (int d = 0; d <= highest; ++d) {
                const float y = area.getBottom() - (d + 1) * lane;
                const bool octave = d % impl.clip.tuning.divisions == 0;
                g.setColour(octave ? violet.withAlpha(0.22f) : line.withAlpha(0.35f));
                g.drawHorizontalLine(int(y), area.getX(), area.getRight());
                if (d % stride == 0 || octave) {
                    g.setColour(octave ? violet : muted);
                    g.drawText(juce::String(d), 6, int(y - 3), 46, 13, juce::Justification::centredRight);
                }
            }
            const double bar = impl.clip.numerator * 4.0 / impl.clip.denominator;
            const int barStride = std::max(1, int(std::ceil(impl.clip.length / bar / 16)));
            for (double beat = 0; beat <= impl.clip.length + 1e-8; beat += 4.0 / impl.clip.denominator) {
                const float x = area.getX() + float(beat / impl.clip.length) * area.getWidth();
                auto metric = impl.settings;
                metric.numerator = impl.clip.numerator;
                metric.denominator = impl.clip.denominator;
                metric.groups = impl.clip.groups;
                metric.groupCount = impl.clip.groupCount;
                metric.groupUnit = impl.clip.groupUnit;
                const int weight = microtonal::metricWeight(beat, metric);
                g.setColour(line.withAlpha(weight == 3 ? 0.9f : weight == 2 ? 0.6f : 0.2f));
                g.drawVerticalLine(int(x), area.getY(), area.getBottom());
                if (weight == 3 && int(std::lround(beat / bar)) % barStride == 0) {
                    g.setColour(muted);
                    g.drawText(juce::String(1 + int(std::lround(beat / bar))), int(x), 4, 30, 15,
                               juce::Justification::left);
                }
            }
            if (impl.clip.count == 0) {
                g.setColour(muted);
                g.setFont(font(15));
                g.drawFittedText(impl.tr("Generate a sequence to explore this pitch space.",
                                         "Wygeneruj sekwencję, aby zbadać ten system wysokości."),
                                 area.toNearestInt().reduced(20), juce::Justification::centred, 2);
            }
            for (int i = 0; i < impl.clip.count; ++i) {
                g.setColour(impl.clip.notes[size_t(i)].locked ? gold
                            : i == selected                   ? accent
                                                              : violet.withAlpha(0.8f));
                g.fillRoundedRectangle(noteBounds(i, highest), 2);
            }
            const int source = impl.processor.microtonalPlaybackSource();
            const bool hearingClip =
                impl.chordPage()
                    ? source != 0
                    : source != 1 && impl.processor.audibleMicrotonalVariation() == impl.workspace.selected;
            if (hearingClip && impl.processor.isMicrotonalMode() && impl.processor.isPlaying() &&
                impl.clip.count) {
                const double phase = std::fmod(impl.processor.playPosition(), impl.clip.length);
                const float x = area.getX() + float(phase / impl.clip.length) * area.getWidth();
                g.setColour(teal);
                g.drawVerticalLine(int(x), area.getY(), area.getBottom());
            }
        }
        bool exported = false;
        void mouseDrag(const juce::MouseEvent& e) override {
            if (!exported && e.mods.isLeftButtonDown() && !e.mods.isAnyModifierKeyDown() && e.getDistanceFromDragStart() > 5 && impl.clip.count) {
                exported = true;
                impl.dragMidi();
            }
        }
        void mouseDown(const juce::MouseEvent& e) override {
            exported = false;
            const int highest = top();
            for (int i = 0; i < impl.clip.count; ++i)
                if (noteBounds(i, highest).expanded(1, 3).contains(e.position)) {
                    selected = i;
                    impl.describeNote();
                    if (!impl.chordPage() && e.mods.isShiftDown()) {
                        impl.clip.notes[size_t(i)].locked = !impl.clip.notes[size_t(i)].locked;
                        impl.processor.setMicrotonalClip(impl.clip);
                    }
                    repaint();
                    break;
                }
        }
        void mouseDoubleClick(const juce::MouseEvent& e) override {
            if (impl.chordPage() || !impl.editNotes.getToggleState())
                return;
            auto next = impl.clip;
            const auto area = plot();
            if (!area.contains(e.position))
                return;
            const double start =
                std::floor((e.position.x - area.getX()) / area.getWidth() * next.length / next.grid) *
                next.grid;
            const int highest = top();
            const int degree =
                std::clamp(int((area.getBottom() - e.position.y) / area.getHeight() * (highest + 1)), 0,
                           next.tuning.divisions * 3);
            for (int i = 0; i < next.count; ++i)
                if (noteBounds(i, highest).expanded(1, 2).contains(e.position)) {
                    if (next.notes[size_t(i)].locked)
                        return;
                    for (int j = i; j + 1 < next.count; ++j)
                        next.notes[size_t(j)] = next.notes[size_t(j + 1)];
                    --next.count;
                    impl.processor.setMicrotonalClip(next);
                    return;
                }
            if (next.count >= microtonal::maxEvents)
                return;
            next.notes[size_t(next.count++)] = {start, std::min(next.grid * 0.9, next.length - start), degree,
                                                96, false};
            std::stable_sort(
                next.notes.begin(), next.notes.begin() + next.count,
                [](const microtonal::Event& a, const microtonal::Event& b) { return a.start < b.start; });
            impl.processor.setMicrotonalClip(next);
        }
    } roll{*this};

    void add(juce::Component& c, const char* id) {
        c.setComponentID(id);
        owner.addAndMakeVisible(c);
    }
    void slider(juce::Slider& s, const char* id, double low, double high, double step) {
        add(s, id);
        s.setRange(low, high, step);
        s.setSliderStyle(juce::Slider::LinearHorizontal);
        if (low >= 0 && high <= 1) {
            s.textFromValueFunction = [](double value) { return juce::String(int(std::lround(value * 100))) + "%"; };
            s.valueFromTextFunction = [](const juce::String& value) { return value.getDoubleValue() / 100.0; };
        }
        s.setTextBoxStyle(juce::Slider::TextBoxRight, false, 72, 22);
        s.onValueChange = [this] { commit(); };
    }
    explicit Impl(MicrotonalComposerPanel& o, GeneticVSTComposerJUCEAudioProcessor& p)
        : owner(o), processor(p) {
        add(system, "microtonalSystem");
        add(grammar, "microtonalGrammar");
        add(palettePreset, "microtonalPalettePreset");
        add(copyMelody, "microtonalCopyMelody");
        add(switchAtLoop, "microtonalSwitchAtLoop");
        add(midiPads, "microtonalMidiPads");
        midiPads.onClick = [this] {
            commitSetting(&microtonal::Settings::midiPads, midiPads.getToggleState());
            sync();
        };
        add(liveTab, "microtonalLiveTab");
        add(soloChords, "microtonalLiveChords");
        soloChords.onClick = [this] { toggleSource(1); };
        switchAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
            processor.parameters, "quantiseSwitch", switchAtLoop);
        add(output, "microtonalOutputMode");
        add(ratios, "microtonalRatios");
        add(applyRatios, "applyMicrotonalRatios");
        add(generate, "generateMicrotonal");
        add(evolve, "evolveMicrotonal");
        add(play, "playMicrotonal");
        add(exportFile, "exportMicrotonal");
        add(monitor, "microtonalMonitor");
        add(follow, "microtonalFollow");
        add(roll, "microtonalDegreeRoll");
        for (auto* component : std::initializer_list<juce::Component*>{
                 &bars,        &meter,      &grid,       &grouping,     &phrase,    &mode,      &chordLength,
                 &chordRhythm, &chordShape, &voicing,    &keepRhythm,   &editNotes, &resolve,   &hostMeter,
                 &eachLoop,    &melodyTab,  &chordsTab,  &characterTab, &rhythmTab, &searchTab, &undo,
                 &redo,        &newChords,  &fromChords, &newPair,      &revoice,   &together,  &exportPair,
                 &degreePalette, &applyDegrees, &advancedTab})
            owner.addAndMakeVisible(component);
        bars.setComponentID("microtonalBars");
        meter.setComponentID("microtonalMeter");
        grid.setComponentID("microtonalGrid");
        grouping.setComponentID("microtonalGrouping");
        phrase.setComponentID("microtonalPhraseType");
        mode.setComponentID("microtonalMode");
        keepRhythm.setComponentID("microtonalKeepRhythm");
        editNotes.setComponentID("microtonalEditNotes");
        hostMeter.setComponentID("microtonalHostMeter");
        eachLoop.setComponentID("microtonalEachLoop");
        degreePalette.setComponentID("microtonalDegreePalette");
        applyDegrees.setComponentID("microtonalApplyDegrees");
        advancedTab.setComponentID("microtonalAdvanced");
        chordsTab.setComponentID("microtonalChordsTab");
        rhythmTab.setComponentID("microtonalRhythmTab");
        melodyTab.setComponentID("microtonalMelodyTab");
        newChords.setComponentID("generateMicrotonalChords");
        fromChords.setComponentID("microtonalMelodyFromChords");
        newPair.setComponentID("microtonalNewPair");
        revoice.setComponentID("revoiceMicrotonalChords");
        chordLength.setComponentID("microtonalChordLength");
        chordRhythm.setComponentID("microtonalChordRhythm");
        chordShape.setComponentID("microtonalChordShape");
        voicing.setComponentID("microtonalVoicing");
        resolve.setComponentID("microtonalResolve");
        together.setComponentID("microtonalPlayTogether");
        undo.setComponentID("microtonalUndo");
        redo.setComponentID("microtonalRedo");
        for (auto* l : {&title, &subtitle, &info, &stats, &feedback, &variantStatus, &hostTempo, &pairHint}) {
            owner.addAndMakeVisible(*l);
            l->setColour(juce::Label::textColourId, muted);
            l->setFont(font(12));
        }
        title.setColour(juce::Label::textColourId, text);
        variantStatus.setComponentID("microtonalLiveStatus");
        feedback.setComponentID("microtonalFeedback");
        pairHint.setComponentID("microtonalPairHint");
        hostTempo.setComponentID("microtonalHostTempo");
        hostTempo.setJustificationType(juce::Justification::centredRight);
        title.setFont(font(23, true));
        feedback.setFont(font(11));
        ratios.setMultiLine(false);
        ratios.setText("1/1 9/8 7/6 5/4 4/3 3/2 7/4");
        ratios.onReturnKey = [this] { apply(); };
        degreePalette.onReturnKey = [this] { commitDegrees(); };
        applyDegrees.onClick = [this] { commitDegrees(); };
        copyMelody.onClick = [this] {
            const auto result = processor.copyMelodyToMicrotonal();
            feedback.setText(
                result.failed()
                    ? interfaceText(result.getErrorMessage(), processor.interfaceLanguageIndex())
                    : tr("Melody copied in this tuning.", "Skopiowano melodię w wybranym stroju."),
                juce::dontSendNotification);
            sync();
        };
        slider(divisions, "microtonalDivisions", 2, 72, 1);
        // Keep exact saved frequencies when another control commits the form. The displayed
        // three decimals must not quantize the underlying base or turn Evolve into a new search.
        slider(base, "microtonalBaseHz", 20, 1000, 0);
        slider(octaves, "microtonalOctaves", 1, 3, 1);
        slider(beats, "microtonalBeats", 0.125, 128, 0);
        slider(tempo, "microtonalTempo", 20, 400, 1);
        slider(density, "microtonalDensity", 0, 1, 0.01);
        slider(consonance, "microtonalConsonance", 0, 1, 0.01);
        slider(diversity, "microtonalDiversity", 0, 1, 0.01);
        slider(movement, "microtonalMovement", 0, 1, 0.01);
        slider(mutation, "microtonalMutation", 0, 1, 0.01);
        slider(population, "microtonalPopulation", 8, 512, 1);
        slider(generations, "microtonalGenerations", 1, 2000, 1);
        slider(dynamics, "microtonalDynamics", 0, 1, 0.01);
        slider(syncopation, "microtonalSyncopation", 0, 1, 0.01);
        slider(space, "microtonalSpace", 0, 1, 0.01);
        slider(arousal, "microtonalArousal", 0, 1, 0.01);
        slider(weirdness, "microtonalWeirdness", 0, 1, 0.01);
        slider(swing, "microtonalSwing", 0, 0.75, 0.01);
        slider(gate, "microtonalGate", 0.1, 1, 0.01);
        slider(humanize, "microtonalHumanize", 0, 1, 0.01);
        tempo.onValueChange = [this] { commitSetting(&microtonal::Settings::tempo, tempo.getValue()); };
        swing.onValueChange = [this] { commitSetting(&microtonal::Settings::swing, swing.getValue()); };
        gate.onValueChange = [this] { commitSetting(&microtonal::Settings::gate, gate.getValue()); };
        humanize.onValueChange = [this] { commitSetting(&microtonal::Settings::humanize, humanize.getValue()); };
        slider(crossover, "microtonalCrossover", 0, 1, 0.01);
        slider(originality, "microtonalChordOriginality", 0, 1, 0.01);
        slider(colour, "microtonalChordColour", 0, 1, 0.01);
        slider(brightness, "microtonalChordBrightness", 0, 1, 0.01);
        slider(chordVoices, "microtonalChordVoices", 2, 6, 1);
        for (auto* slider : {&originality, &colour, &brightness, &chordVoices})
            slider->onValueChange = [this] { commitChords(); };
        meter.setEditableText(true);
        grouping.setEditableText(true);
        meter.onChange = [this] {
            if (updating)
                return;
            composer::TimeSignature signature;
            std::string error;
            if (!composer::parseMeter(meter.getText().toStdString(), signature, error)) {
                feedback.setText(juce::String(error), juce::dontSendNotification);
                return;
            }
            settings.numerator = signature.numerator;
            settings.denominator = signature.denominator;
            settings.hostMeter = false;
            settings.groupCount = 0;
            settings.groupUnit = signature.denominator;
            commit(false);
            sync();
        };
        grouping.onChange = [this] {
            if (updating)
                return;
            auto next = settings;
            std::string error;
            if (!microtonal::setGrouping(next, grouping.getText().toStdString(), error)) {
                feedback.setText(juce::String(error), juce::dontSendNotification);
                return;
            }
            settings = next;
            commit(false);
            sync();
        };
        for (auto* box : {&bars, &grid, &phrase, &mode})
            box->onChange = [this] { commit(); };
        for (auto* box : {&chordLength, &chordRhythm, &chordShape, &voicing})
            box->onChange = [this] { commitChords(); };
        resolve.onClick = [this] { commitChords(); };
        keepRhythm.onClick = [this] { commit(); };
        hostMeter.onClick = [this] { commitSetting(&microtonal::Settings::hostMeter, hostMeter.getToggleState()); };
        eachLoop.onClick = [this] { commitSetting(&microtonal::Settings::evolveEachLoop, eachLoop.getToggleState()); };
        editNotes.setTooltip(
            tr("Shift-click to lock a note. With editing on, double-click to add or remove an unlocked note.",
               "Shift+klik blokuje dźwięk. Przy włączonej edycji podwójny klik dodaje lub usuwa odblokowany "
               "dźwięk."));
        undo.onClick = [this] {
            processor.undoMicrotonal();
            sync();
        };
        redo.onClick = [this] {
            processor.redoMicrotonal();
            sync();
        };
        melodyTab.onClick = [this] { showView(View::melody); };
        chordsTab.onClick = [this] { showView(View::chords); };
        liveTab.onClick = [this] { showView(View::live); };
        characterTab.onClick = [this] {
            controlsPage = 0;
            visibility();
            owner.resized();
        };
        rhythmTab.onClick = [this] {
            controlsPage = 1;
            visibility();
            owner.resized();
        };
        searchTab.onClick = [this] {
            controlsPage = 2;
            visibility();
            owner.resized();
        };
        advancedTab.onClick = [this] {
            controlsPage = 3;
            visibility();
            owner.resized();
        };
        newChords.onClick = [this] {
            if (processor.isGenerating())
                processor.cancelGeneration();
            else if (commitChords())
                processor.generateMicrotonalChords();
        };
        fromChords.onClick = [this] {
            if (commit())
                processor.generateMicrotonalFromChords();
        };
        newPair.onClick = [this] {
            if (commit() && commitChords())
                processor.generateMicrotonalChords(true);
        };
        revoice.onClick = [this] {
            const auto result = processor.revoiceMicrotonalChords();
            if (result.failed())
                feedback.setText(result.getErrorMessage(), juce::dontSendNotification);
        };
        together.onClick = [this] { toggleSource(2); };
        for (int i = 0; i < microtonal::slotCount; ++i) {
            add(variants[size_t(i)], ("microtonalVariation" + juce::String(i)).toRawUTF8());
            variants[size_t(i)].onClick = [this, i] {
                if (juce::ModifierKeys::getCurrentModifiersRealtime().isShiftDown())
                    processor.pinMicrotonalVariation(i);
                else
                    selectSlot(i);
                sync();
            };
        }
        base.setNumDecimalPlacesToDisplay(3);
        beats.setNumDecimalPlacesToDisplay(3);
        tempo.setTextValueSuffix(" BPM");
        system.onChange = [this] {
            if (updating)
                return;
            const int id = system.getSelectedId();
            const auto previousTuning = settings.tuning;
            if (previousTuning.rational && id != customRatios)
                ratios.setText(juce::String(microtonal::ratioText(previousTuning)), false);
            if (id == diatonic19 || id == overtone31) {
                settings.tuning.rational = false;
                settings.tuning.divisions = id == diatonic19 ? 19 : 31;
                settings.grammar = id == diatonic19 ? microtonal::PitchGrammar::scaleSteps
                                                    : microtonal::PitchGrammar::harmonicSeries;
                settings.paletteCount = 0;
                std::string error;
                if (id == diatonic19)
                    microtonal::setGeneratedPalette(settings, 7, error);
            } else if (id == justDiatonic || id == harmonicSeventh) {
                ratios.setText(id == justDiatonic ? "1/1 9/8 5/4 4/3 3/2 5/3 15/8" : "1/1 5/4 3/2 7/4");
                settings.paletteCount = 0;
                settings.grammar = id == justDiatonic ? microtonal::PitchGrammar::scaleSteps
                                                      : microtonal::PitchGrammar::harmonicSeries;
                apply();
                return;
            } else if (id >= 2 && id <= 72) {
                settings.tuning.rational = false;
                settings.tuning.divisions = id;
            } else if (id == customEdo) {
                settings.tuning.rational = false;
            } else if (id == customRatios) {
                apply();
                return;
            }
            if (id != diatonic19 && !microtonal::sameTuning(previousTuning, settings.tuning))
                settings.paletteCount = 0;
            commit(false);
            sync();
        };
        grammar.onChange = [this] {
            if (!updating) {
                settings.grammar = static_cast<microtonal::PitchGrammar>(grammar.getSelectedId() - 1);
                commit(false);
                sync();
            }
        };
        palettePreset.onChange = [this] {
            if (updating)
                return;
            const int id = palettePreset.getSelectedId();
            std::string error;
            if (id == 1)
                settings.paletteCount = 0;
            else if (!microtonal::setGeneratedPalette(settings, id, error))
                return;
            commit(false);
            sync();
        };
        output.onChange = [this] {
            if (output.isEnabled())
                commitSetting(&microtonal::Settings::mpe, output.getSelectedId() == 2);
        };
        monitor.onClick = [this] { commitSetting(&microtonal::Settings::monitor, monitor.getToggleState()); };
        follow.onClick = [this] { commitSetting(&microtonal::Settings::followHost, follow.getToggleState()); };
        applyRatios.onClick = [this] { apply(); };
        generate.onClick = [this] {
            if (processor.isGenerating())
                processor.cancelGeneration();
            else if (commit())
                processor.generateMicrotonal(false);
        };
        evolve.onClick = [this] {
            if (commit())
                processor.generateMicrotonal(true);
        };
        play.onClick = [this] { toggleSource(chordPage() ? 1 : 0); };
        exportFile.onClick = [this] { chooseExport(chordPage() ? 1 : 0); };
        exportPair.setComponentID("exportMicrotonalPair");
        exportPair.onClick = [this] { chooseExport(2); };
        sync();
    }
    void dragMidi() {
        auto file = juce::File::getSpecialLocation(juce::File::tempDirectory)
                        .getNonexistentChildFile("microtonal", ".mid", false);
        if (processor.exportMicrotonalMidi(file, chordPage() ? 1 : 0).wasOk()) {
            temporaryFiles.push_back(file);
            juce::DragAndDropContainer::performExternalDragDropOfFiles({file.getFullPathName()}, false,
                                                                       &roll);
        }
    }
    void showView(View next) {
        view = next;
        feedback.setText({}, juce::dontSendNotification);
        sync();
        owner.resized();
        owner.refreshDisplay();
    }
    bool selectSlot(int slot) {
        if (chordPage() || !juce::isPositiveAndBelow(slot, microtonal::slotCount))
            return false;
        if (livePage() && (!workspace.variations[size_t(slot)].count ||
                           (processor.isPlaying() && processor.microtonalPlaybackSource() == 1)))
            return true;
        const auto result = processor.selectMicrotonalVariation(slot, livePage());
        feedback.setText(result.failed() ? interfaceText(result.getErrorMessage(), processor.interfaceLanguageIndex())
                                         : juce::String(), juce::dontSendNotification);
        return true;
    }
    void toggleSource(int source) {
        if ((processor.previewRequested() || processor.isPlaying()) &&
            processor.microtonalPlaybackSource() == source)
            processor.stopMicrotonalAudition();
        else
            processor.startMicrotonalAudition(source);
    }
    void chooseExport(int source) {
        chooser = std::make_unique<juce::FileChooser>(
            tr("Export microtonal MIDI", "Eksportuj mikrotonowe MIDI"), juce::File(), "*.mid");
        chooser->launchAsync(
            juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles |
                juce::FileBrowserComponent::warnAboutOverwriting,
            [this, source](const juce::FileChooser& chosen) {
                if (chosen.getResult() == juce::File())
                    return;
                const auto result =
                    processor.exportMicrotonalMidi(chosen.getResult().withFileExtension("mid"), source);
                feedback.setText(result.wasOk() ? tr("MIDI exported with pitch bends.",
                                                     "MIDI wyeksportowane z pitch bendami.")
                                                : result.getErrorMessage(),
                                 juce::dontSendNotification);
            });
    }
    ~Impl() {
        chooser.reset();
        for (const auto& file : temporaryFiles)
            file.deleteFile();
    }
    template <typename T>
    void commitSetting(T microtonal::Settings::* field, T value) {
        if (updating)
            return;
        const auto result = processor.setMicrotonalSetting(field, value);
        if (result.failed()) {
            sync();
            feedback.setText(interfaceText(result.getErrorMessage(), language), juce::dontSendNotification);
        } else {
            settings.*field = value;
            feedback.setText({}, juce::dontSendNotification);
        }
    }
    bool commit(bool readControls = true) {
        if (updating)
            return true;
        if (readControls) {
            if (!settings.tuning.rational)
                settings.tuning.divisions = int(divisions.getValue());
            if (settings.paletteCount && settings.palette[size_t(settings.paletteCount - 1)] >= settings.tuning.divisions)
                settings.paletteCount = 0;
            settings.baseHz = base.getValue();
            settings.octaves = int(octaves.getValue());
            settings.beats = beats.getValue();
            settings.density = density.getValue();
            settings.consonance = consonance.getValue();
            settings.diversity = diversity.getValue();
            settings.motion = movement.getValue();
            settings.mutation = mutation.getValue();
            settings.population = int(population.getValue());
            settings.generations = int(generations.getValue());
            constexpr int lengths[]{0, 1, 2, 3, 4, 6, 8, 12, 16};
            settings.bars = lengths[std::clamp(bars.getSelectedId(), 1, 9) - 1];
            settings.division = 4 << std::clamp(grid.getSelectedId(), 1, 3);
            settings.phraseType = std::clamp(phrase.getSelectedId() - 1, 0, 2);
            settings.mode = std::clamp(mode.getSelectedId() - 1, 0, 2);
            settings.lockRhythm = keepRhythm.getToggleState();
            settings.dynamics = dynamics.getValue();
            settings.syncopation = syncopation.getValue();
            settings.space = space.getValue();
            settings.arousal = arousal.getValue();
            settings.weirdness = weirdness.getValue();
            settings.crossover = crossover.getValue();
        }
        const auto result = processor.setMicrotonalSettings(settings);
        if (result.failed()) {
            sync();
            feedback.setText(interfaceText(result.getErrorMessage(), language), juce::dontSendNotification);
        }
        return result.wasOk();
    }
    bool commitChords() {
        if (updating)
            return true;
        auto cs = workspace.chordSettings;
        constexpr int lengths[]{0, 1, 2, 3, 4, 6, 8, 12, 16};
        cs.bars = lengths[std::clamp(chordLength.getSelectedId(), 1, 9) - 1];
        cs.rhythm = std::clamp(chordRhythm.getSelectedId() - 1, 0, 2);
        cs.rhythmShape = std::clamp(chordShape.getSelectedId() - 1, 0, 2);
        cs.voicing = std::clamp(voicing.getSelectedId() - 1, 0, 2);
        cs.voices = int(chordVoices.getValue());
        cs.originality = originality.getValue();
        cs.colour = colour.getValue();
        cs.brightness = brightness.getValue();
        cs.resolve = resolve.getToggleState();
        const auto result = processor.setMicrotonalChordSettings(cs);
        if (result.wasOk())
            workspace.chordSettings = cs;
        else
            feedback.setText(result.getErrorMessage(), juce::dontSendNotification);
        return result.wasOk();
    }
    void visibility() {
        const bool melody = view == View::melody, chords = chordPage(), live = livePage();
        auto show = [](bool active, std::initializer_list<juce::Component*> controls) {
            for (auto* control : controls)
                control->setVisible(active);
        };
        show(!live, {&system, &grammar, &divisions, &base, &octaves, &beats, &bars, &meter, &grid, &grouping,
                     &hostMeter, &undo, &redo, &roll, &info, &exportFile});
        show(melody, {&evolve, &phrase, &mode, &editNotes, &characterTab, &rhythmTab, &searchTab, &advancedTab});
        show(melody || (live && emptyBank), {&generate, &copyMelody});
        show(chords, {&newChords, &fromChords, &newPair, &revoice, &chordLength, &chordRhythm, &chordShape,
                      &voicing, &chordVoices, &originality, &colour, &brightness, &resolve, &exportPair});
        for (auto& variant : variants)
            variant.setVisible(melody || (live && !emptyBank));
        show(melody && controlsPage == 0, {&consonance, &movement, &space, &density, &mutation, &syncopation});
        show(melody && controlsPage == 3, {&diversity, &dynamics, &arousal, &weirdness});
        show(chords || (melody && controlsPage == 0), {&degreePalette, &applyDegrees});
        show(!chords, {&switchAtLoop, &variantStatus});
        show(live, {&midiPads, &soloChords});
        show(!live && settings.tuning.rational, {&ratios, &applyRatios});
        palettePreset.setVisible(!live && !settings.tuning.rational);
        show(melody && controlsPage == 1, {&swing, &gate, &humanize, &keepRhythm, &eachLoop});
        show(melody && controlsPage == 2, {&population, &generations, &crossover});
        stats.setVisible(chords || (melody && controlsPage == 2));
        auto markTab = [](juce::TextButton& tab, bool active, juce::Colour tint) {
            tab.setColour(juce::TextButton::buttonColourId, active ? tint : surface);
            tab.setColour(juce::TextButton::buttonOnColourId, tint);
            tab.setColour(juce::TextButton::textColourOffId, active ? background : text);
            tab.setToggleState(active, juce::dontSendNotification);
        };
        markTab(melodyTab, melody, violet);
        markTab(chordsTab, chords, violet);
        markTab(liveTab, live, teal);
        int index = 0;
        for (auto* tab : {&characterTab, &rhythmTab, &searchTab, &advancedTab})
            markTab(*tab, index++ == controlsPage, teal);
        owner.repaint();
    }
    void commitDegrees() {
        auto next = settings;
        std::string error;
        if (!microtonal::setDegreePalette(next, degreePalette.getText().toStdString(), error)) {
            feedback.setText(tr("Use increasing degrees starting at 0, below the octave division. Empty means all degrees.",
                                "Wpisz rosnące stopnie od 0 do wartości mniejszej niż podział oktawy. Puste pole: wszystkie."),
                             juce::dontSendNotification);
            return;
        }
        const auto result = processor.setMicrotonalSettings(next);
        if (result.wasOk()) {
            settings = next;
            feedback.setText(tr("Degree palette applies to the next melody and chord search.",
                                "Wybrane stopnie dotyczą następnej generacji melodii i akordów."),
                             juce::dontSendNotification);
        } else
            feedback.setText(result.getErrorMessage(), juce::dontSendNotification);
    }
    void apply() {
        auto t = settings.tuning;
        std::string error;
        if (!microtonal::parseRatios(ratios.getText().toStdString(), t, error)) {
            feedback.setText(
                tr("Invalid ratios: start at 1/1; use increasing fractions below 2/1.",
                   "Błędne proporcje: zacznij od 1/1; ułamki muszą rosnąć i być mniejsze od 2/1."),
                juce::dontSendNotification);
            const int id = settings.tuning.rational ? customRatios :
                (system.indexOfItemId(settings.tuning.divisions) >= 0 ? settings.tuning.divisions : customEdo);
            system.setSelectedId(id, juce::dontSendNotification);
            return;
        }
        if (!microtonal::sameTuning(settings.tuning, t))
            settings.paletteCount = 0;
        settings.tuning = t;
        commit(false);
        feedback.setText({}, juce::dontSendNotification);
        sync();
    }
    void describeNote() {
        if (clip.count == 0) {
            info.setText(tr("Notation: degree / octave division, cents from base, frequency in Hz.",
                            "Zapis: stopień / podział oktawy, centy od podstawy, częstotliwość w Hz."),
                         juce::dontSendNotification);
            return;
        }
        roll.selected = std::clamp(roll.selected, 0, clip.count - 1);
        const int d = clip.notes[size_t(roll.selected)].degree;
        const double centValue = microtonal::cents(clip.tuning, d);
        const auto match = microtonal::approximateRatio(centValue);
        juce::String notation;
        if (clip.tuning.rational) {
            const auto r = clip.tuning.ratios[size_t(d % clip.tuning.divisions)];
            notation = juce::String(r.numerator) + "/" + juce::String(r.denominator) + " x 2^" +
                       juce::String(d / clip.tuning.divisions);
        } else
            notation = juce::String(d) + "\\" + juce::String(clip.tuning.divisions);
        info.setText(notation + "   |   " + juce::String(centValue, 3) + " c   |   " +
                         juce::String(microtonal::frequency(clip, d), 3) + " Hz   |   " +
                         tr("approx. ", "ok. ") + juce::String(match.ratio.numerator) + "/" +
                         juce::String(match.ratio.denominator) + " (" + juce::String(match.errorCents, 2) +
                         " c)",
                     juce::dontSendNotification);
    }
    void syncMore() {
        if (controlsLanguage != language) {
            controlsLanguage = language;
            title.setText(tr("MICROTONAL COMPOSER", "MIKROTONOWY KOMPOZYTOR"), juce::dontSendNotification);
            melodyTab.setButtonText(tr("Melody", "Melodia"));
            chordsTab.setButtonText(tr("Chords", "Akordy"));
            liveTab.setButtonText(tr("Live", "Na żywo"));
            liveTab.setTooltip(tr("Perform with the twelve variations and switch between melody, chords and the pair.",
                                  "Graj wariantami i przełączaj odsłuch między melodią, akordami i duetem."));
            midiPads.setButtonText(tr("MIDI pads 48–59", "Pady MIDI 48–59"));
            midiPads.setTooltip(tr("A note-on selects a variation. While stopped it prepares the slot. Start the DAW or press Play to hear it.",
                                   "Naciśnięcie pada wybiera wariant. Przy zatrzymanym transporcie przygotowuje go do wejścia. Uruchom DAW lub kliknij Graj."));
            characterTab.setButtonText(tr("Character", "Charakter"));
            rhythmTab.setButtonText(tr("Rhythm / playback", "Rytm / odtwarzanie"));
            searchTab.setButtonText(tr("Search", "Wyszukiwanie"));
            keepRhythm.setButtonText(tr("Keep rhythm", "Zachowaj rytm"));
            hostMeter.setButtonText("DAW");
            hostMeter.setTooltip(tr("Use the meter reported by the DAW. Entering a meter here selects it manually.",
                                    "Przejmuj metrum z DAW. Wpisanie metrum w tym polu wybiera je ręcznie."));
            eachLoop.setButtonText(tr("Evolve each loop", "Ewoluuj co pętlę"));
            editNotes.setButtonText(tr("Edit notes", "Edytuj dźwięki"));
            resolve.setButtonText(tr("Resolve to base", "Zakończ na podstawie"));
            undo.setButtonText(tr("Undo", "Cofnij"));
            redo.setButtonText(tr("Redo", "Ponów"));
            newChords.setButtonText(tr("New chords only", "Nowe akordy"));
            fromChords.setButtonText(tr("Melody from chords", "Melodia do akordów"));
            newPair.setButtonText(tr("New chords + melody", "Nowe akordy + melodia"));
            revoice.setButtonText(tr("Revoice", "Zmień przewroty"));
            switchAtLoop.setButtonText(tr("Switch at loop", "Zmiana co pętlę"));
            switchAtLoop.setTooltip(tr("Launch the last selected variation at the end of the playing loop. "
                                       "The Melody bank shares this switch.",
                                       "Uruchom ostatnio wybrany wariant na końcu granej pętli. Ten "
                                       "przełącznik działa też w banku Melodia."));
            copyMelody.setTooltip(tr("Copy the selected Melody bank phrase into this slot. Each stored pitch "
                                     "moves to the nearest allowed degree within the chosen octaves. Timing, "
                                     "accents and locks carry over. Undo restores the slot.",
                                     "Kopiuje wybraną frazę z banku Melodia do tego miejsca. Każda wysokość "
                                     "trafia na najbliższy dozwolony stopień w wybranych oktawach. Kopia "
                                     "zachowuje rytm, akcenty i blokady. Cofnij przywraca wariant."));
            exportPair.setButtonText(tr("Melody + chords MIDI", "MIDI melodii + akordów"));
            auto choices = [&](juce::ComboBox& box, const juce::StringArray& entries) {
                box.clear(juce::dontSendNotification);
                box.addItemList(entries, 1);
            };
            choices(bars, {tr("Custom beats", "Własna długość"), "1", "2", "3", "4", "6", "8", "12", "16"});
            choices(chordLength,
                    {tr("Follow melody", "Jak melodia"), "1", "2", "3", "4", "6", "8", "12", "16"});
            choices(grid, {"1/8", "1/16", "1/32"});
            choices(phrase, {"Riff", tr("Motif", "Motyw"), tr("Melody", "Melodia")});
            choices(mode, {tr("Full melody", "Pełna melodia"), tr("Rhythm only", "Tylko rytm"),
                           tr("Melody on rhythm", "Melodia na rytmie")});
            choices(chordRhythm, {tr("One per bar", "Raz na takt"), tr("Twice per bar", "Dwa razy na takt"),
                                  tr("Beat groups", "Grupy uderzeń")});
            choices(chordShape, {tr("Even", "Równo"), tr("Long-short", "Długi-krótki"),
                                 tr("Short-long", "Krótki-długi")});
            choices(voicing, {tr("Close", "Skupione"), tr("Open", "Rozłożone"),
                              tr("Voice leading", "Prowadzenie głosów")});
            meter.clear(juce::dontSendNotification);
            int id = 1;
            for (const auto signature : composer::timeSignatures())
                meter.addItem(juce::String(signature.numerator) + "/" + juce::String(signature.denominator),
                              id++);
        }
        constexpr int lengths[]{0, 1, 2, 3, 4, 6, 8, 12, 16};
        for (int i = 0; i < 9; ++i) {
            if (lengths[i] == settings.bars)
                bars.setSelectedId(i + 1, juce::dontSendNotification);
            if (lengths[i] == workspace.chordSettings.bars)
                chordLength.setSelectedId(i + 1, juce::dontSendNotification);
        }
        meter.setText(juce::String(settings.numerator) + "/" + juce::String(settings.denominator),
                      juce::dontSendNotification);
        grid.setSelectedId(settings.division == 32   ? 3
                           : settings.division == 16 ? 2
                                                     : 1,
                           juce::dontSendNotification);
        grouping.clear(juce::dontSendNotification);
        int groupId = 1;
        for (const auto& text : composer::groupingChoices(settings.numerator, settings.denominator))
            grouping.addItem(juce::String(text), groupId++);
        std::array<int, 16> groups = settings.groups;
        int groupCount = settings.groupCount, groupUnit = settings.groupUnit;
        if (groupCount == 0)
            composer::defaultGrouping(settings.numerator, settings.denominator, groups, groupCount,
                                      groupUnit);
        grouping.setText(juce::String(composer::groupingText(groups, groupCount)),
                         juce::dontSendNotification);
        phrase.setSelectedId(settings.phraseType + 1, juce::dontSendNotification);
        mode.setSelectedId(settings.mode + 1, juce::dontSendNotification);
        keepRhythm.setToggleState(settings.lockRhythm, juce::dontSendNotification);
        hostMeter.setToggleState(settings.hostMeter, juce::dontSendNotification);
        eachLoop.setToggleState(settings.evolveEachLoop, juce::dontSendNotification);
        beats.setEnabled(settings.bars == 0);
        dynamics.setValue(settings.dynamics, juce::dontSendNotification);
        syncopation.setValue(settings.syncopation, juce::dontSendNotification);
        space.setValue(settings.space, juce::dontSendNotification);
        arousal.setValue(settings.arousal, juce::dontSendNotification);
        weirdness.setValue(settings.weirdness, juce::dontSendNotification);
        swing.setValue(settings.swing, juce::dontSendNotification);
        gate.setValue(settings.gate, juce::dontSendNotification);
        humanize.setValue(settings.humanize, juce::dontSendNotification);
        crossover.setValue(settings.crossover, juce::dontSendNotification);
        const auto& cs = workspace.chordSettings;
        chordRhythm.setSelectedId(cs.rhythm + 1, juce::dontSendNotification);
        chordShape.setSelectedId(cs.rhythmShape + 1, juce::dontSendNotification);
        voicing.setSelectedId(cs.voicing + 1, juce::dontSendNotification);
        chordVoices.setValue(cs.voices, juce::dontSendNotification);
        originality.setValue(cs.originality, juce::dontSendNotification);
        colour.setValue(cs.colour, juce::dontSendNotification);
        brightness.setValue(cs.brightness, juce::dontSendNotification);
        resolve.setToggleState(cs.resolve, juce::dontSendNotification);
        copyMelody.setButtonText(tr("Copy Melody into slot ", "Kopiuj melodię do wariantu ") +
                                 juce::String(workspace.selected + 1));
        midiPads.setToggleState(settings.midiPads, juce::dontSendNotification);
        shownAudible = shownQueued = shownSource = -2;
        for (int i = 0; i < microtonal::slotCount; ++i) {
            auto& button = variants[size_t(i)];
            const auto& c = workspace.variations[size_t(i)];
            button.setPhrase(i, c, livePage(), settings.midiPads, language == 1);
            button.setTooltip(tr("Select a variation. Shift-click to pin it against regeneration.",
                                 "Wybierz wariant. Shift+klik przypina go przed ponownym generowaniem."));
        }
    }
    void refreshVariants() {
        const int audible = processor.audibleMicrotonalVariation();
        const int queued = processor.queuedMicrotonalVariation();
        const int source = processor.isPlaying() ? processor.microtonalPlaybackSource() : -1;
        if (livePage() && audible >= 0)
            variants[size_t(audible)].setLoopProgress(processor.microtonalLoopProgress());
        if (audible == shownAudible && queued == shownQueued && source == shownSource)
            return;
        shownAudible = audible;
        shownQueued = queued;
        shownSource = source;
        auto status = tr("Variations   1–9  0  -  =", "Warianty   1–9  0  -  =");
        if (source == 1)
            status = tr("Playing chords", "Grają akordy");
        else if (audible >= 0)
            status = tr("Playing ", "Gra ") + juce::String(audible + 1).paddedLeft('0', 2) +
                     (source == 2 ? tr(" + chords", " + akordy") : juce::String());
        else if (livePage()) {
            status = emptyBank ? tr("Empty variation bank", "Pusty bank wariantów")
                               : tr("Selected ", "Wybrany wariant ") + juce::String(workspace.selected + 1).paddedLeft('0', 2);
            if (!emptyBank && processor.microtonalPlaybackSource() == 1)
                status += tr("   /   Next start: chords", "   /   Start zagra akordy");
        }
        if (queued >= 0)
            status += tr("   /   After this loop: ", "   /   Po pętli zagra ") +
                      juce::String(queued + 1).paddedLeft('0', 2);
        variantStatus.setText(status, juce::dontSendNotification);
        variantStatus.setColour(juce::Label::textColourId, queued >= 0 ? gold : livePage() ? text : muted);
        for (int i = 0; i < microtonal::slotCount; ++i) {
            auto& pad = variants[size_t(i)];
            if (i != audible || !livePage())
                pad.setLoopProgress(-1);
            const bool selected = i == workspace.selected;
            const auto label = i == queued ? tr("Next loop", "Następna pętla") :
                               i == audible ? tr("Playing", "Gra") :
                               selected ? tr("Selected", "Wybrany") : juce::String();
            pad.setEnabled(!livePage() || (workspace.variations[size_t(i)].count > 0 && source != 1));
            pad.setPerformanceState(label, i == queued ? gold : i == audible ? teal : selected ? violet : muted,
                                    i == queued || i == audible || selected);
        }
    }
    void sync() {
        revision = processor.microtonalRevision();
        workspace = processor.microtonalSnapshot();
        settings = workspace.settings;
        emptyBank = std::none_of(workspace.variations.begin(), workspace.variations.end(),
                                 [](const auto& c) { return c.count > 0; });
        pairAvailability = processor.microtonalPairAvailability();
        clip = chordPage() ? workspace.chords : workspace.clip;
        if (clip.count == 0) {
            clip.tuning = settings.tuning;
            clip.baseHz = settings.baseHz;
            clip.length = microtonal::phraseLength(settings);
            clip.numerator = settings.numerator;
            clip.denominator = settings.denominator;
            clip.groups = settings.groups;
            clip.groupCount = settings.groupCount;
            clip.groupUnit = settings.groupUnit;
            clip.grid = 4.0 / settings.division;
            clip.polyphonic = chordPage();
        }
        updating = true;
        if (language != processor.interfaceLanguageIndex()) {
            language = processor.interfaceLanguageIndex();
            system.clear(juce::dontSendNotification);
            system.addSectionHeading(tr("Musical starting points", "Muzyczne punkty wyjścia"));
            system.addItem(tr("19-EDO / seven scale degrees", "19-EDO / siedem stopni skali"), diatonic19);
            system.addItem(tr("31-EDO / harmonic series", "31-EDO / szereg harmoniczny"), overtone31);
            system.addItem(tr("Just diatonic / scale steps", "Diatonika naturalna / stopnie"), justDiatonic);
            system.addItem(tr("4:5:6:7 / harmonic seventh", "4:5:6:7 / septyma naturalna"), harmonicSeventh);
            system.addSectionHeading(tr("Choose tuning", "Wybierz strój"));
            for (int edo : {7, 8, 9, 10, 12, 13, 17, 19, 22, 24, 31, 53})
                system.addItem(juce::String(edo) + "-EDO", edo);
            system.addItem(tr("Custom EDO", "Własny podział EDO"), customEdo);
            system.addItem(tr("Exact ratios", "Dokładne proporcje"), customRatios);
            grammar.clear(juce::dontSendNotification);
            grammar.addItemList({tr("Simple ratios", "Proste proporcje"), tr("Scale steps", "Stopnie skali"),
                                 tr("Harmonic series", "Szereg harmoniczny")}, 1);
            palettePreset.clear(juce::dontSendNotification);
            palettePreset.addItem(tr("All degrees", "Wszystkie stopnie"), 1);
            palettePreset.addItem(tr("5 degrees from fifths", "5 stopni z kwint"), 5);
            palettePreset.addItem(tr("7 degrees from fifths", "7 stopni z kwint"), 7);
            palettePreset.addItem(tr("Custom degrees", "Własne stopnie"), 99);
            palettePreset.setItemEnabled(99, false);
            output.clear(juce::dontSendNotification);
            output.addItem(tr("Pitch bend / +/-2 semitones", "Pitch bend / +/-2 półtony"), 1);
            output.addItem("MPE / +/-48", 2);
            applyRatios.setButtonText(tr("Apply", "Zastosuj"));
            applyDegrees.setButtonText(tr("Use degrees", "Użyj stopni"));
            advancedTab.setButtonText(tr("More", "Więcej"));
            degreePalette.setTextToShowWhenEmpty(tr("All degrees", "Wszystkie stopnie"), muted);
            degreePalette.setTooltip(tr("Octave-relative degree numbers, starting at 0. Example in 19-EDO: 0 3 6 8 11 14 17. Empty uses the complete pitch space. Applies to the next search; locked notes retain their pitches.",
                                        "Numery stopni w oktawie, od 0. Przykład w 19-EDO: 0 3 6 8 11 14 17. Puste pole używa całego stroju. Dotyczy następnej generacji; blokady zachowują wysokości."));
            evolve.setButtonText(tr("Evolve sequence", "Ewoluuj sekwencję"));
            exportFile.setButtonText(tr("Export MIDI...", "Eksportuj MIDI..."));
            roll.setTooltip(tr("Drag the degree roll to an instrument track to export MIDI.",
                               "Przeciągnij wykres stopni na ścieżkę instrumentu, aby wyeksportować MIDI."));
            monitor.setButtonText(tr("Internal sound", "Dźwięk wewnętrzny"));
            follow.setButtonText(tr("Follow DAW", "Podążaj za DAW"));
            hostTempo.setTooltip(tr("Tempo comes from the DAW. Turn off Follow DAW to adjust the local tempo.",
                                    "Tempo pochodzi z DAW. Wyłącz Podążaj za DAW, aby ustawić tempo lokalne."));
            consonance.setTooltip(tr("Reward proximity to simple frequency ratios. A harmonic-timbre "
                                     "heuristic, not a universal measure of beauty.",
                                     "Premiuje bliskość prostych proporcji częstotliwości. Heurystyka dla "
                                     "barw harmonicznych, nie uniwersalna miara piękna."));
            ratios.setTooltip(
                tr("2-72 increasing fractions from 1/1 to below 2/1. The octave repeats automatically.",
                   "Od 2 do 72 rosnących ułamków od 1/1 do wartości poniżej 2/1. Oktawa powtarza się "
                   "automatycznie."));
            output.setTooltip(
                tr("Match the receiving instrument's pitch bend range. MPE requires an MPE-capable receiver.",
                   "Dopasuj zakres pitch bend w instrumencie docelowym. MPE wymaga instrumentu obsługującego "
                   "MPE."));
        }
        const bool preset = system.indexOfItemId(settings.tuning.divisions) >= 0;
        system.setSelectedId(settings.tuning.rational ? customRatios
                             : preset                 ? settings.tuning.divisions
                                                      : customEdo,
                             juce::dontSendNotification);
        grammar.setSelectedId(int(settings.grammar) + 1, juce::dontSendNotification);
        int paletteId = settings.paletteCount ? 99 : 1;
        for (int tones : {5, 7}) {
            auto generated = settings;
            std::string error;
            const bool available = microtonal::setGeneratedPalette(generated, tones, error);
            palettePreset.setItemEnabled(tones, available);
            if (available && settings.paletteCount == tones &&
                std::equal(settings.palette.begin(), settings.palette.begin() + tones,
                           generated.palette.begin()))
                paletteId = tones;
        }
        palettePreset.setSelectedId(paletteId, juce::dontSendNotification);
        const auto description =
            settings.grammar == microtonal::PitchGrammar::scaleSteps
                ? tr("Scale steps favour neighbouring tones in melodies and alternate degrees in chords.",
                     "Melodia chętniej przechodzi na sąsiedni stopień palety. Akordy dobierają dźwięki co "
                     "drugi stopień.")
            : settings.grammar == microtonal::PitchGrammar::harmonicSeries
                ? tr("Harmonic series favours intervals and chord tones near the overtones of a shared "
                     "fundamental.",
                     "Generator szuka dźwięków bliskich alikwotom wspólnego tonu podstawowego.")
                : tr("Simple ratios favour intervals close to small whole-number frequency ratios.",
                     "Generator premiuje interwały, których częstotliwości mają proste proporcje.");
        subtitle.setText(description, juce::dontSendNotification);
        grammar.setTooltip(description);
        if (clip.count &&
            (!microtonal::sameTuning(clip.tuning, settings.tuning) || clip.baseHz != settings.baseHz)) {
            auto tuningName = [this](const microtonal::Tuning& t, double hz) {
                const auto name = t.rational ? juce::String(t.divisions) + tr(" ratios", " proporcji")
                                             : juce::String(t.divisions) + "-EDO";
                return name + " / " + juce::String(hz, 2) + " Hz";
            };
            subtitle.setText(tr("Displayed phrase  ", "Widoczna fraza  ") +
                                 tuningName(clip.tuning, clip.baseHz) +
                                 tr("     •     Next search  ", "     •     Następna generacja  ") +
                                 tuningName(settings.tuning, settings.baseHz),
                             juce::dontSendNotification);
        }
        divisions.setValue(settings.tuning.divisions, juce::dontSendNotification);
        if (!degreePalette.hasKeyboardFocus(true))
            degreePalette.setText(juce::String(microtonal::degreePaletteText(settings)), false);
        divisions.setEnabled(!settings.tuning.rational);
        if (settings.tuning.rational && !ratios.hasKeyboardFocus(true))
            ratios.setText(juce::String(microtonal::ratioText(settings.tuning)), false);
        base.setValue(settings.baseHz, juce::dontSendNotification);
        octaves.setValue(settings.octaves, juce::dontSendNotification);
        beats.setValue(settings.beats, juce::dontSendNotification);
        tempo.setValue(settings.tempo, juce::dontSendNotification);
        density.setValue(settings.density, juce::dontSendNotification);
        consonance.setValue(settings.consonance, juce::dontSendNotification);
        diversity.setValue(settings.diversity, juce::dontSendNotification);
        movement.setValue(settings.motion, juce::dontSendNotification);
        mutation.setValue(settings.mutation, juce::dontSendNotification);
        population.setValue(settings.population, juce::dontSendNotification);
        generations.setValue(settings.generations, juce::dontSendNotification);
        syncMore();
        title.setText(livePage() ? tr("Live variations", "Warianty na żywo")
                                 : tr("Microtonal composer", "Kompozytor mikrotonowy"), juce::dontSendNotification);
        if (livePage())
            subtitle.setText(tr("Choose a pad or use the number row: 1–9, 0, -, =. Space starts or stops playback.",
                                "Wybierz pad lub użyj klawiszy 1–9, 0, -, =. Spacja uruchamia i zatrzymuje odsłuch."),
                             juce::dontSendNotification);
        pairHint.setText(pairAvailability.failed() ? tr("Pair   /   ", "Duet   /   ") +
                             interfaceText(pairAvailability.getErrorMessage(), language) : juce::String(),
                         juce::dontSendNotification);
        monitor.setToggleState(settings.monitor, juce::dontSendNotification);
        follow.setToggleState(settings.followHost, juce::dontSendNotification);
        updating = false;
        describeNote();
        visibility();
        owner.repaint();
    }
};

MicrotonalComposerPanel::MicrotonalComposerPanel(GeneticVSTComposerJUCEAudioProcessor& p)
    : impl(std::make_unique<Impl>(*this, p)) {}
MicrotonalComposerPanel::~MicrotonalComposerPanel() = default;

bool MicrotonalComposerPanel::selectVariation(int slot) {
    return impl->selectSlot(slot);
}
void MicrotonalComposerPanel::togglePlayback() {
    auto& p = *impl;
    if (p.processor.previewRequested() || p.processor.isPlaying())
        p.processor.stopMicrotonalAudition();
    else
        p.processor.startMicrotonalAudition(p.livePage() ? p.processor.microtonalPlaybackSource() :
                                            p.chordPage() ? 1 : 0);
}
void MicrotonalComposerPanel::refreshDisplay() {
    auto& p = *impl;
    if (p.revision != p.processor.microtonalRevision() || p.language != p.processor.interfaceLanguageIndex())
        p.sync();
    const bool busy = p.processor.isGenerating();
    p.generate.setButtonText(busy ? p.tr("Cancel search ", "Anuluj szukanie ") +
                                        juce::String(int(p.processor.generationProgress() * 100)) + "%"
                                  : p.tr("Generate melody bank", "Generuj bank melodii"));
    p.newChords.setButtonText(busy ? p.tr("Cancel search", "Anuluj szukanie")
                                   : p.tr("New chords only", "Nowe akordy"));
    const bool compatible =
        p.workspace.clip.count > 0 && microtonal::sameTuning(p.workspace.clip.tuning, p.settings.tuning) &&
        p.workspace.clip.baseHz == p.settings.baseHz &&
        std::all_of(p.workspace.clip.notes.begin(), p.workspace.clip.notes.begin() + p.workspace.clip.count,
                    [&](const microtonal::Event& n) {
                        return n.locked || n.degree <= p.settings.tuning.divisions * p.settings.octaves;
                    });
    p.evolve.setEnabled(!busy && compatible);
    p.evolve.setTooltip(
        p.tr("Evolve the selected variation. Keep rhythm protects timing; locked notes always survive.",
             "Ewoluuj wybrany wariant. Zachowaj rytm chroni czasy, a zablokowane dźwięki zawsze pozostają."));
    p.exportFile.setEnabled(p.clip.count > 0);
    p.fromChords.setEnabled(!busy && p.workspace.chords.count > 0);
    p.newPair.setEnabled(!busy);
    p.copyMelody.setEnabled(!busy);
    p.revoice.setEnabled(!busy && p.workspace.chords.count > 0);
    p.undo.setEnabled(p.processor.canUndoMicrotonal());
    p.redo.setEnabled(p.processor.canRedoMicrotonal());
    const bool playing = p.processor.previewRequested() || p.processor.isPlaying();
    const int source = p.processor.microtonalPlaybackSource();
    const bool playingPage = playing && source == (p.chordPage() ? 1 : 0);
    const bool playingBoth = playing && source == 2;
    p.soloChords.setEnabled(p.workspace.chords.count > 0 || (playing && source == 1));
    p.together.setEnabled(playingBoth || p.pairAvailability.wasOk());
    p.exportPair.setEnabled(p.pairAvailability.wasOk());
    p.play.setEnabled(p.clip.count > 0 || playingPage);
    p.play.setPlaying(playingPage);
    p.play.setButtonText(playingPage ? p.tr("Stop", "Stop") : p.chordPage() ? p.tr("Play chords", "Graj akordy") :
                          p.tr("Play melody", "Graj melodię"));
    p.soloChords.setPlaying(playing && source == 1);
    p.soloChords.setButtonText(playing && source == 1 ? p.tr("Stop chords", "Zatrzymaj akordy") : p.tr("Play chords", "Graj akordy"));
    p.together.setPlaying(playingBoth);
    p.together.setButtonText(playingBoth ? p.tr("Stop both", "Zatrzymaj oba") : p.tr("Play together", "Graj razem"));
    const bool polyphonicOutput = playing ? source != 0 : p.livePage() ? source != 0 : p.chordPage();
    p.output.setSelectedId(polyphonicOutput || p.settings.mpe ? 2 : 1, juce::dontSendNotification);
    p.output.setEnabled(!polyphonicOutput);
    p.refreshVariants();
    const double bpm = p.processor.reportedHostTempo();
    const bool usingHostTempo = p.settings.followHost && bpm > 0;
    p.tempo.setVisible(!usingHostTempo);
    p.hostTempo.setVisible(usingHostTempo);
    if (usingHostTempo)
        p.hostTempo.setText("DAW  " + juce::String(bpm, 1) + " BPM", juce::dontSendNotification);
    if (p.stats.isVisible()) {
        const auto stat = p.processor.microtonalSearchStats(p.chordPage());
        p.stats.setText(
            p.tr("Generation ", "Pokolenie ") + juce::String(stat.generation) + " / " +
                juce::String(p.settings.generations) + p.tr("   |   Evaluations ", "   |   Oceny ") +
                juce::String(juce::int64(stat.evaluations)) + "   |   Fitness " +
                juce::String(stat.best.total, 3) + "\n" + p.tr("Ratio affinity ", "Zgodność proporcji ") +
                juce::String(stat.best.harmonicity, 3) + p.tr("   |   Variety ", "   |   Różnorodność ") +
                juce::String(stat.best.variety, 3) +
                p.tr("   |   Rhythm planner ", "   |   Planowanie rytmu ") +
                juce::String(juce::int64(stat.rhythmEvaluations)),
            juce::dontSendNotification);
    }
    p.roll.repaint();
}
void MicrotonalComposerPanel::resized() {
    auto& p = *impl;
    const int w = getWidth(), x = 298, rw = w - x - 12;
    p.title.setBounds(12, 0, w - 366, 32);
    p.subtitle.setBounds(12, 34, w - 24, 28);
    p.melodyTab.setBounds(w - 348, 4, 106, 28);
    p.chordsTab.setBounds(w - 236, 4, 106, 28);
    p.liveTab.setBounds(w - 124, 4, 112, 28);
    const int footerX = p.livePage() ? 12 : x;
    p.output.setBounds(footerX, 716, 224, 28);
    p.monitor.setBounds(footerX + 234, 716, 160, 28);
    p.follow.setBounds(footerX + 402, 716, 146, 28);
    p.tempo.setBounds(w - 154, 716, 142, 26);
    p.hostTempo.setBounds(p.tempo.getBounds());
    p.variantStatus.setFont(font(p.livePage() ? 27 : 14, true));
    p.pairHint.setFont(font(p.livePage() ? 16 : 13));
    p.feedback.setFont(font(p.livePage() ? 16 : 12));
    if (p.livePage()) {
        p.variantStatus.setBounds(12, 73, w - 24, 38);
        p.play.setBounds(12, 124, 154, 42);
        p.soloChords.setBounds(174, 124, 154, 42);
        p.together.setBounds(336, 124, 164, 42);
        p.switchAtLoop.setBounds(w - 420, 124, 184, 42);
        p.midiPads.setBounds(w - 222, 124, 210, 42);
        p.pairHint.setBounds(12, 171, w - 24, 28);
        const int padWidth = (w - 24 - 3 * 12) / 4;
        for (int i = 0; i < microtonal::slotCount; ++i)
            p.variants[size_t(i)].setBounds(12 + (i % 4) * (padWidth + 12), 208 + (i / 4) * 151, padWidth, 140);
        p.generate.setBounds(w / 2 - 250, 381, 244, 48);
        p.copyMelody.setBounds(w / 2 + 6, 381, 244, 48);
        p.feedback.setBounds(12, 663, w - 24, 37);
        return;
    }
    p.system.setBounds(12, 92, 246, 28);
    p.divisions.setBounds(12, 146, 104, 24);
    p.base.setBounds(124, 146, 134, 24);
    p.grammar.setBounds(12, 200, 246, 28);
    p.ratios.setBounds(12, 256, 246, 28);
    p.applyRatios.setBounds(172, 289, 86, 25);
    p.palettePreset.setBounds(12, 256, 246, 28);
    p.bars.setBounds(12, 346, 116, 28);
    p.meter.setBounds(142, 346, 116, 28);
    p.grid.setBounds(12, 402, 96, 28);
    p.grouping.setBounds(120, 402, 138, 28);
    p.phrase.setBounds(12, 458, 116, 28);
    p.mode.setBounds(142, 458, 116, 28);
    p.octaves.setBounds(12, 514, 116, 24);
    p.beats.setBounds(142, 514, 116, 24);
    p.generate.setBounds(12, 550, 246, 31);
    p.evolve.setBounds(12, 587, 246, 29);
    p.copyMelody.setBounds(12, 622, 246, 29);
    p.undo.setBounds(12, 659, 116, 28);
    p.redo.setBounds(142, 659, 116, 28);
    p.feedback.setBounds(12, 692, 246, 50);
    p.roll.setBounds(x, 76, rw, 228);
    p.info.setBounds(x, 308, rw, 28);
    p.play.setBounds(x, 342, 140, 32);
    p.together.setBounds(x + 148, 342, 148, 32);
    p.exportFile.setBounds(x + rw - 132, 344, 132, 32);
    p.exportPair.setBounds(x + 304, 344, std::max(100, rw - 450), 32);
    p.pairHint.setBounds(x, 373, rw, 18);
    const int tab = (rw - 24) / 4;
    p.characterTab.setBounds(x, 392, tab, 28);
    p.rhythmTab.setBounds(x + tab + 8, 392, tab, 28);
    p.searchTab.setBounds(x + 2 * (tab + 8), 392, tab, 28);
    p.advancedTab.setBounds(x + 3 * (tab + 8), 392, tab, 28);
    const int cw = (rw - 32) / 3;
    juce::Slider* character[]{&p.density, &p.space, &p.syncopation, &p.movement, &p.consonance, &p.mutation};
    for (int i = 0; i < 6; ++i)
        character[i]->setBounds(x + (i % 3) * (cw + 16), 450 + (i / 3) * 52, cw, 24);
    const int degreeY = p.chordPage() ? 595 : 554;
    p.degreePalette.setBounds(x, degreeY, cw * 2 + 16, 24);
    p.applyDegrees.setBounds(x + (cw + 16) * 2, degreeY, cw, 24);
    juce::Slider* more[]{&p.diversity, &p.dynamics, &p.arousal, &p.weirdness};
    for (int i = 0; i < 4; ++i)
        more[i]->setBounds(x + (i % 3) * (cw + 16), 450 + (i / 3) * 52, cw, 24);
    juce::Slider* rhythm[]{&p.swing, &p.gate, &p.humanize};
    for (int i = 0; i < 3; ++i)
        rhythm[i]->setBounds(x + (i % 3) * (cw + 16), 450 + (i / 3) * 52, cw, 24);
    p.keepRhythm.setBounds(x + cw + 16, 502, cw, 24);
    p.hostMeter.setBounds(196, 321, 68, 24);
    p.eachLoop.setBounds(x, 554, cw + 60, 24);
    p.population.setBounds(x, 450, cw, 24);
    p.generations.setBounds(x + cw + 16, 450, cw, 24);
    p.crossover.setBounds(x + (cw + 16) * 2, 450, cw, 24);
    p.stats.setBounds(x, p.chordPage() ? 620 : 488, rw, 56);
    p.editNotes.setBounds(x + rw - 180, 586, 180, 24);
    p.switchAtLoop.setBounds(x + rw - 374, 586, 176, 24);
    p.variantStatus.setBounds(x, 586, rw - 382, 24);
    const int vw = (rw - 5 * 8) / 6;
    for (int i = 0; i < microtonal::slotCount; ++i)
        p.variants[size_t(i)].setBounds(x + (i % 6) * (vw + 8), 616 + (i / 6) * 44, vw, 38);
    const int button = (rw - 24) / 4;
    juce::TextButton* actions[]{&p.newChords, &p.fromChords, &p.newPair, &p.revoice};
    for (int i = 0; i < 4; ++i)
        actions[i]->setBounds(x + i * (button + 8), 392, button, 32);
    const int cc = (rw - 24) / 4;
    p.chordLength.setBounds(x, 458, cc, 28);
    p.chordRhythm.setBounds(x + cc + 8, 458, cc, 28);
    p.chordShape.setBounds(x + (cc + 8) * 2, 458, cc, 28);
    p.voicing.setBounds(x + (cc + 8) * 3, 458, cc, 28);
    p.chordVoices.setBounds(x, 530, cc, 24);
    p.originality.setBounds(x + cc + 8, 530, cc, 24);
    p.colour.setBounds(x + (cc + 8) * 2, 530, cc, 24);
    p.brightness.setBounds(x + (cc + 8) * 3, 530, cc, 24);
    p.resolve.setBounds(x + rw - 248, 562, 248, 28);
}
void MicrotonalComposerPanel::paint(juce::Graphics& g) {
    auto& p = *impl;
    if (p.livePage()) {
        g.setColour(line);
        g.drawHorizontalLine(705, 12.0f, float(getWidth() - 12));
        return;
    }
    g.setColour(panel.withAlpha(0.6f));
    g.fillRoundedRectangle(0, 76, 270, float(getHeight() - 76), 10);
    auto label = [&](const char* en, const char* pl, int x, int y, int width) {
        g.setColour(muted);
        g.setFont(font(11));
        g.drawText(p.tr(en, pl), x, y, width, 20, juce::Justification::left);
    };
    label("Tuning / starting point", "Strój / punkt wyjścia", 12, 72, 246);
    label("Degrees / octave", "Stopnie / oktawa", 12, 124, 108);
    label("Base pitch / Hz", "Podstawa / Hz", 124, 124, 134);
    label("Melody and harmony rules", "Reguły melodii i harmonii", 12, 178, 246);
    if (p.settings.tuning.rational)
        label("Exact ratios (1/1 to under 2/1)", "Proporcje (od 1/1 do poniżej 2/1)", 12, 232, 246);
    else
        label("Degree palette", "Paleta stopni", 12, 232, 246);
    label("Length / bars", "Długość / takty", 12, 324, 116);
    label("Meter", "Metrum", 142, 324, 54);
    label("Grid", "Siatka", 12, 380, 96);
    label("Grouping", "Grupowanie", 120, 380, 138);
    if (!p.chordPage()) {
        label("Phrase type", "Typ frazy", 12, 436, 116);
        label("Source mode", "Tryb źródła", 142, 436, 116);
    }
    label("Octaves", "Oktawy", 12, 492, 116);
    label("Custom beats", "Własne uderzenia", 142, 492, 116);
    const int x = 298, rw = getWidth() - x - 12, cw = (rw - 32) / 3;
    if (!p.chordPage()) {
        if (p.controlsPage == 0) {
            const char* en[]{"Density / next search", "Rests / next search", "Syncopation / next search",
                             "Movement / next search", "Simple ratios / next search", "Change amount / Evolve"};
            const char* pl[]{"Gęstość / generacja", "Pauzy / generacja", "Synkopy / generacja",
                             "Ruch / generacja", "Proste proporcje / generacja", "Zakres zmian / ewolucja"};
            for (int i = 0; i < 6; ++i)
                label(en[i], pl[i], x + (i % 3) * (cw + 16), 428 + (i / 3) * 52, cw);
            label("Degree palette / next search", "Używane stopnie / następna generacja", x, 532, rw);
        } else if (p.controlsPage == 1) {
            const char* en[]{"Swing / live", "Gate / live", "Humanize / live"};
            const char* pl[]{"Swing / od razu", "Gate / od razu", "Humanizacja / od razu"};
            for (int i = 0; i < 3; ++i)
                label(en[i], pl[i], x + (i % 3) * (cw + 16), 428 + (i / 3) * 52, cw);
        } else if (p.controlsPage == 3) {
            const char* en[]{"Pitch variety", "Rhythmic variety", "Energy macro", "Surprise macro"};
            const char* pl[]{"Odmiany wysokości", "Odmiany rytmu", "Makro energii", "Makro zaskoczenia"};
            for (int i = 0; i < 4; ++i)
                label(en[i], pl[i], x + (i % 3) * (cw + 16), 428 + (i / 3) * 52, cw);
        } else {
            label("Population", "Populacja", x, 428, cw);
            label("Generations", "Pokolenia", x + cw + 16, 428, cw);
            label("Crossover", "Krzyżowanie", x + (cw + 16) * 2, 428, cw);
        }
        g.setColour(violet);
        g.setFont(font(11));
        const auto name = p.clip.tuning.rational ? p.tr("Ratios", "Proporcje")
                                                 : juce::String(p.clip.tuning.divisions) + "-EDO";
        g.drawText(name + " / " + juce::String(p.clip.numerator) + "/" + juce::String(p.clip.denominator) +
                       " / " + juce::String(p.clip.length, 2) + p.tr(" beats", " uderzeń"),
                   x + 304, 348, rw - 450, 24, juce::Justification::left);
    } else {
        const int cc = (rw - 24) / 4;
        const char* en[]{"Chord length / bars", "Harmonic rhythm", "Rhythm shape", "Voicing", "Voices",
                         "Originality",         "Colour",          "Brightness"};
        const char* pl[]{"Długość akordów / takty",
                         "Rytm harmoniczny",
                         "Kształt rytmu",
                         "Przewroty",
                         "Głosy",
                         "Oryginalność",
                         "Kolor",
                         "Jasność"};
        for (int i = 0; i < 8; ++i)
            label(en[i], pl[i], x + (i % 4) * (cc + 8), i < 4 ? 436 : 508, cc);
        label("Degree palette / next search", "Używane stopnie / następna generacja", x, 569, rw - 252);
        label("Polyphonic MIDI uses one MPE member channel per voice (+/-48 semitones).",
              "Polifoniczne MIDI używa osobnego kanału MPE dla każdego głosu (+/-48 półtonów).", x, 684, rw);
    }
}
