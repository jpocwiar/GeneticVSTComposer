#include "MicrotonalChordPanel.h"
#include "ComposerTheme.h"
#include "EditorFormat.h"
#include "InterfaceText.h"
#include "PluginEditor.h"
#include "ScaleControls.h"
#include <cmath>

using namespace palette;

namespace {
constexpr int customEdo = 101, customRatios = 102;
constexpr int diatonic19 = 201, overtone31 = 202, justDiatonic = 203, harmonicSeventh = 204;
constexpr int lengths[]{0, 1, 2, 3, 4, 6, 8, 12, 16};
}

struct MicrotonalChordPanel::Impl {
    MicrotonalChordPanel& owner;
    GeneticVSTComposerJUCEAudioProcessor& processor;
    microtonal::Settings settings;
    microtonal::Clip clip;
    GeneticVSTComposerJUCEAudioProcessor::MicrotonalWorkspace workspace;
    juce::ComboBox system, grammar, tonic, scale;
    juce::ComboBox bars, meter, grid, grouping, chordLength, chordRhythm, chordShape, voicing;
    juce::TextEditor ratios, degreePalette;
    juce::TextButton applyRatios, applyDegrees, exportFile, exportPair;
    juce::TextButton newChords, fromChords, newPair, revoice;
    juce::Slider divisions, base, octaves, beats, originality, colour, brightness, chordVoices;
    juce::ToggleButton resolve, hostMeter, midiPads;
    TransportButton play, together;
    juce::Label title, subtitle, info, stats, feedback, pairHint, chordTypes;
    juce::Result pairAvailability = juce::Result::ok();
    std::unique_ptr<juce::FileChooser> chooser;
    std::vector<juce::File> temporaryFiles;
    // Rule 3 chord labels (D14), one per chord of the displayed clip, and whether the chords of the
    // next search stack every other scale degree instead.
    std::vector<pitch::ChordLabel> labels;
    bool stacked = false;
    // The Tonic and Scale lists of the tuning they were filled for (D9, D10).
    std::vector<std::string> scaleIds;
    pitch::Tuning shownTuning;
    double shownBase = -1;
    int shownLanguage = -1;
    bool updating = false;
    int language = -1;
    uint64_t revision = 0;

    juce::String tr(const char* en, const char* pl) const {
        return juce::String::fromUTF8(processor.interfaceLanguageIndex() == 1 ? pl : en);
    }

    // The chord sequence on degree lanes: one row per degree, octaves marked. A click names the
    // chord tone; a drag exports the exact MIDI.
    struct DegreeRoll : juce::Component, juce::SettableTooltipClient {
        Impl& impl;
        int selected = 0;
        bool exported = false;
        explicit DegreeRoll(Impl& p) : impl(p) {}
        juce::Rectangle<float> plot() const {
            return getLocalBounds().toFloat().reduced(8).withTrimmedLeft(52).withTrimmedTop(20);
        }
        int top() const {
            int result = impl.clip.tuning.divisions;
            for (int i = 0; i < impl.clip.count; ++i)
                result = std::max(result, impl.clip.notes[size_t(i)].pitch);
            return result + 1;
        }
        juce::Rectangle<float> noteBounds(int index, int highest) const {
            const auto area = plot();
            const auto& n = impl.clip.notes[size_t(index)];
            const float lane = area.getHeight() / (highest + 1);
            return {area.getX() + float(n.start / impl.clip.length) * area.getWidth(),
                    area.getBottom() - (n.pitch + 1) * lane,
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
            // Rows are named where the tuning has letter names (D11), from the tonic of the next
            // search when the chords share its tuning. The rows of its scale are named when its
            // smallest step leaves room; otherwise every stride-th row, away from the tonic rows.
            const auto& tuning = impl.clip.tuning;
            const int n = tuning.divisions;
            const bool named = pitch::hasNoteNames(tuning);
            const bool own = pitch::sameTuning(tuning, impl.settings.tuning);
            const int tonic = named && own ? impl.settings.tonic : 0;
            std::vector<bool> scaleRow(size_t(n), false);
            int scaleStep = 0;
            if (named && own && impl.settings.paletteCount > 0) {
                const auto* degrees = impl.settings.palette.data();
                const int count = impl.settings.paletteCount;
                scaleStep = n - degrees[count - 1];
                for (int i = 0; i < count; ++i) {
                    scaleRow[size_t(degrees[i] % n)] = true;
                    if (i > 0)
                        scaleStep = std::min(scaleStep, degrees[i] - degrees[i - 1]);
                }
            }
            const bool byScale = scaleStep > 0 && lane * float(scaleStep) >= 12.0f;
            g.setFont(font(10));
            for (int d = 0; d <= highest; ++d) {
                const float y = area.getBottom() - (d + 1) * lane;
                const int above = ((d - tonic) % n + n) % n;
                const bool home = above == 0;
                g.setColour(home ? violet.withAlpha(0.22f) : line.withAlpha(0.35f));
                g.drawHorizontalLine(int(y), area.getX(), area.getRight());
                const bool shown = byScale ? scaleRow[size_t(above)]
                                           : home || (d % stride == 0 && std::min(above, n - above) >= stride);
                if (shown) {
                    g.setColour(home ? violet : muted);
                    const auto name = named ? juce::String::fromUTF8(
                                                  pitch::noteName(tuning, impl.clip.baseHz, d, tonic, true).c_str())
                                            : juce::String(d);
                    g.drawText(name, 6, int(y - 3), 46, 13, juce::Justification::centredRight);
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
                g.drawFittedText(impl.tr("Generate chords to explore this pitch space.",
                                         "Wygeneruj akordy, aby zbadać ten system wysokości."),
                                 area.toNearestInt().reduced(20), juce::Justification::centred, 2);
            }
            for (int i = 0; i < impl.clip.count; ++i) {
                g.setColour(i == selected ? accent : violet.withAlpha(0.8f));
                g.fillRoundedRectangle(noteBounds(i, highest), 2);
            }
            g.setFont(font(11, true));
            for (int i = 0, chord = 0; i < impl.clip.count; ++i) {
                const auto& n = impl.clip.notes[size_t(i)];
                if (i > 0 && n.start == impl.clip.notes[size_t(i - 1)].start)
                    continue;
                const int index = chord++;
                if (size_t(index) >= impl.labels.size())
                    break;
                const auto symbol = pitch::chordSymbol(impl.clip.tuning, impl.clip.baseHz,
                                                       impl.labels[size_t(index)], impl.settings.tonic);
                if (symbol.empty())
                    continue;
                const float x = area.getX() + float(n.start / impl.clip.length) * area.getWidth();
                const float width = std::max(8.0f, float(n.duration / impl.clip.length) * area.getWidth() - 4);
                g.setColour(text.withAlpha(0.9f));
                g.drawFittedText(juce::String::fromUTF8(symbol.c_str()), juce::Rectangle<float>(x + 3, area.getY() + 2, width, 14).toNearestInt(),
                                 juce::Justification::left, 1, 0.7f);
            }
            if (impl.processor.isMicrotonalMode() && impl.processor.isPlaying() &&
                impl.processor.microtonalPlaybackSource() != 0 && impl.clip.count) {
                const double phase = std::fmod(impl.processor.playPosition(), impl.clip.length);
                const float x = area.getX() + float(phase / impl.clip.length) * area.getWidth();
                g.setColour(teal);
                g.drawVerticalLine(int(x), area.getY(), area.getBottom());
            }
        }
        void mouseDrag(const juce::MouseEvent& e) override {
            if (!exported && e.mods.isLeftButtonDown() && !e.mods.isAnyModifierKeyDown() &&
                e.getDistanceFromDragStart() > 5 && impl.clip.count) {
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
                    repaint();
                    break;
                }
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
    explicit Impl(MicrotonalChordPanel& o, GeneticVSTComposerJUCEAudioProcessor& p) : owner(o), processor(p) {
        add(system, "microtonalSystem");
        add(grammar, "microtonalGrammar");
        add(tonic, "microtonalTonic");
        add(scale, "microtonalScale");
        add(ratios, "microtonalRatios");
        add(applyRatios, "applyMicrotonalRatios");
        add(degreePalette, "microtonalDegreePalette");
        add(applyDegrees, "microtonalApplyDegrees");
        add(bars, "microtonalBars");
        add(meter, "microtonalMeter");
        add(grid, "microtonalGrid");
        add(grouping, "microtonalGrouping");
        add(hostMeter, "microtonalHostMeter");
        add(chordLength, "microtonalChordLength");
        add(chordRhythm, "microtonalChordRhythm");
        add(chordShape, "microtonalChordShape");
        add(voicing, "microtonalVoicing");
        add(resolve, "microtonalResolve");
        add(newChords, "generateMicrotonalChords");
        add(fromChords, "microtonalMelodyFromChords");
        add(newPair, "microtonalNewPair");
        add(revoice, "revoiceMicrotonalChords");
        add(play, "playMicrotonal");
        add(together, "microtonalPlayTogether");
        add(exportFile, "exportMicrotonal");
        add(exportPair, "exportMicrotonalPair");
        add(roll, "microtonalDegreeRoll");
        add(midiPads, "microtonalMidiPads");
        for (auto* l : {&title, &subtitle, &info, &stats, &feedback, &pairHint, &chordTypes}) {
            owner.addAndMakeVisible(*l);
            l->setColour(juce::Label::textColourId, muted);
            l->setFont(font(12));
        }
        title.setColour(juce::Label::textColourId, text);
        title.setFont(font(23, true));
        feedback.setComponentID("microtonalFeedback");
        feedback.setFont(font(11));
        pairHint.setComponentID("microtonalPairHint");
        chordTypes.setComponentID("microtonalChordTypes");
        chordTypes.setFont(font(11));
        chordTypes.setMinimumHorizontalScale(0.75f);
        ratios.setMultiLine(false);
        ratios.setText("1/1 9/8 7/6 5/4 4/3 3/2 7/4");
        ratios.onReturnKey = [this] { apply(); };
        applyRatios.onClick = [this] { apply(); };
        degreePalette.onReturnKey = [this] { commitDegrees(); };
        applyDegrees.onClick = [this] { commitDegrees(); };
        slider(divisions, "microtonalDivisions", 2, 72, 1);
        // Keep exact saved frequencies when another control commits the form. The displayed
        // three decimals must not quantize the underlying base.
        slider(base, "microtonalBaseHz", 20, 1000, 0);
        slider(octaves, "microtonalOctaves", 1, 3, 1);
        slider(beats, "microtonalBeats", 0.125, 128, 0);
        base.setNumDecimalPlacesToDisplay(3);
        beats.setNumDecimalPlacesToDisplay(3);
        slider(originality, "microtonalChordOriginality", 0, 1, 0.01);
        slider(colour, "microtonalChordColour", 0, 1, 0.01);
        slider(brightness, "microtonalChordBrightness", 0, 1, 0.01);
        slider(chordVoices, "microtonalChordVoices", 2, 6, 1);
        for (auto* s : {&originality, &colour, &brightness, &chordVoices})
            s->onValueChange = [this] { commitChords(); };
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
        for (auto* box : {&bars, &grid})
            box->onChange = [this] { commit(); };
        for (auto* box : {&chordLength, &chordRhythm, &chordShape, &voicing})
            box->onChange = [this] { commitChords(); };
        resolve.onClick = [this] { commitChords(); };
        midiPads.onClick = [this] {
            if (updating)
                return;
            const auto result = processor.setMicrotonalSetting(&microtonal::Settings::midiPads,
                                                               midiPads.getToggleState());
            if (result.failed())
                feedback.setText(interfaceText(result.getErrorMessage(), language), juce::dontSendNotification);
            sync();
        };
        hostMeter.onClick = [this] {
            if (updating)
                return;
            const auto result = processor.setMicrotonalSetting(&microtonal::Settings::hostMeter,
                                                               hostMeter.getToggleState());
            if (result.failed())
                feedback.setText(interfaceText(result.getErrorMessage(), language), juce::dontSendNotification);
            sync();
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
                feedback.setText(interfaceText(result.getErrorMessage(), language), juce::dontSendNotification);
        };
        play.onClick = [this] { toggleSource(1); };
        together.onClick = [this] { toggleSource(2); };
        exportFile.onClick = [this] { chooseExport(1); };
        exportPair.onClick = [this] { chooseExport(2); };
        system.onChange = [this] {
            if (updating)
                return;
            const int id = system.getSelectedId();
            const auto previousTuning = settings.tuning;
            if (previousTuning.rational && id != customRatios)
                ratios.setText(juce::String(microtonal::ratioText(previousTuning)), false);
            // Starting points bring their own palette on degree 0, as on the Melody page.
            if (id == diatonic19 || id == overtone31) {
                settings.tuning = pitch::edo(id == diatonic19 ? 19 : 31);
                settings.grammar = id == diatonic19 ? microtonal::PitchGrammar::scaleSteps
                                                    : microtonal::PitchGrammar::harmonicSeries;
                settings.paletteCount = 0;
                settings.tonic = 0;
                std::string error;
                if (id == diatonic19)
                    microtonal::setGeneratedPalette(settings, 7, error);
            } else if (id == justDiatonic || id == harmonicSeventh) {
                ratios.setText(id == justDiatonic ? "1/1 9/8 5/4 4/3 3/2 5/3 15/8" : "1/1 5/4 3/2 7/4");
                settings.paletteCount = 0;
                settings.tonic = 0;
                settings.grammar = id == justDiatonic ? microtonal::PitchGrammar::scaleSteps
                                                      : microtonal::PitchGrammar::harmonicSeries;
                apply(true);
                return;
            } else if (id == customRatios) {
                apply();
                return;
            } else if (id == customEdo) {
                if (!previousTuning.rational) {
                    sync();
                    return;
                }
                scalecontrols::retune(settings, pitch::edo(previousTuning.divisions), scaleId());
            } else if (id >= 2 && id <= 72) {
                if (!microtonal::sameTuning(previousTuning, pitch::edo(id)))
                    scalecontrols::retune(settings, pitch::edo(id), scaleId());
            }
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
        tonic.onChange = [this] {
            if (!updating && tonic.getSelectedId() >= 1)
                chooseScale(scaleId(), tonic.getSelectedId() - 1);
        };
        scale.onChange = [this] {
            const int item = scale.getSelectedId();
            if (!updating && item >= 1 && item <= int(scaleIds.size()))
                chooseScale(scaleIds[size_t(item - 1)], settings.tonic);
        };
        sync();
    }
    ~Impl() {
        chooser.reset();
        for (const auto& file : temporaryFiles)
            file.deleteFile();
    }
    void dragMidi() {
        auto file = juce::File::getSpecialLocation(juce::File::tempDirectory)
                        .getNonexistentChildFile("microtonal", ".mid", false);
        if (processor.exportMicrotonalMidi(file, 1).wasOk()) {
            temporaryFiles.push_back(file);
            juce::DragAndDropContainer::performExternalDragDropOfFiles({file.getFullPathName()}, false, &roll);
        }
    }
    void toggleSource(int source) {
        if ((processor.previewRequested() || processor.isPlaying()) && processor.isMicrotonalMode() &&
            processor.microtonalPlaybackSource() == source)
            processor.stopMicrotonalAudition();
        else
            processor.startMicrotonalAudition(source);
    }
    void chooseExport(int source) {
        chooser = std::make_unique<juce::FileChooser>(tr("Export microtonal MIDI", "Eksportuj mikrotonowe MIDI"),
                                                      juce::File(), "*.mid");
        chooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles |
                                 juce::FileBrowserComponent::warnAboutOverwriting,
                             [this, source](const juce::FileChooser& chosen) {
                                 if (chosen.getResult() == juce::File())
                                     return;
                                 const auto result = processor.exportMicrotonalMidi(
                                     chosen.getResult().withFileExtension("mid"), source);
                                 feedback.setText(result.wasOk() ? tr("MIDI exported with pitch bends.",
                                                                      "MIDI wyeksportowane z pitch bendami.")
                                                                 : interfaceText(result.getErrorMessage(), language),
                                                  juce::dontSendNotification);
                             });
    }
    bool commit(bool readControls = true) {
        if (updating)
            return true;
        if (readControls) {
            if (!settings.tuning.rational && int(divisions.getValue()) != settings.tuning.divisions)
                scalecontrols::retune(settings, pitch::edo(int(divisions.getValue())), scaleId());
            settings.baseHz = base.getValue();
            settings.octaves = int(octaves.getValue());
            settings.beats = beats.getValue();
            settings.bars = lengths[std::clamp(bars.getSelectedId(), 1, 9) - 1];
            settings.division = 4 << std::clamp(grid.getSelectedId(), 1, 3);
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
            feedback.setText(interfaceText(result.getErrorMessage(), language), juce::dontSendNotification);
        return result.wasOk();
    }
    void commitDegrees() {
        auto next = settings;
        std::string error;
        if (!microtonal::setDegreePalette(next, degreePalette.getText().toStdString(), error)) {
            feedback.setText(tr("Use increasing degrees starting at 0, below the octave division, or note names that "
                                "include the tonic. Empty means all degrees.",
                                "Wpisz rosnące stopnie od 0 do wartości mniejszej niż podział oktawy albo nazwy nut "
                                "razem z toniką. Puste pole: wszystkie."),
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
            feedback.setText(interfaceText(result.getErrorMessage(), language), juce::dontSendNotification);
    }
    std::string scaleId() const { return scalecontrols::scaleIdOf(settings, processor.microtonalScale()); }
    void chooseScale(const std::string& id, int degree) {
        const auto result = processor.setMicrotonalScale(id, degree);
        if (result.failed())
            feedback.setText(interfaceText(result.getErrorMessage(), language), juce::dontSendNotification);
        sync();
    }
    void apply(bool startingPoint = false) {
        auto t = settings.tuning;
        std::string error;
        if (!microtonal::parseRatios(ratios.getText().toStdString(), t, error)) {
            feedback.setText(tr("Invalid ratios: start at 1/1; use increasing fractions below 2/1.",
                                "Błędne proporcje: zacznij od 1/1; ułamki muszą rosnąć i być mniejsze od 2/1."),
                             juce::dontSendNotification);
            const int id = settings.tuning.rational ? customRatios
                           : system.indexOfItemId(settings.tuning.divisions) >= 0 ? settings.tuning.divisions
                                                                                  : customEdo;
            system.setSelectedId(id, juce::dontSendNotification);
            return;
        }
        if (startingPoint)
            settings.tuning = t;
        else if (!microtonal::sameTuning(settings.tuning, t))
            scalecontrols::retune(settings, t, scaleId());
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
        const int d = clip.notes[size_t(roll.selected)].pitch;
        const double centValue = microtonal::cents(clip.tuning, d);
        const auto match = microtonal::approximateRatio(centValue);
        juce::String notation;
        if (clip.tuning.rational) {
            const auto r = clip.tuning.ratios[size_t(d % clip.tuning.divisions)];
            notation = juce::String(r.numerator) + "/" + juce::String(r.denominator) + " x 2^" +
                       juce::String(d / clip.tuning.divisions);
        } else
            notation = juce::String(d) + "\\" + juce::String(clip.tuning.divisions);
        juce::String chord;
        int index = -1;
        for (int i = 0; i <= roll.selected; ++i)
            index += i == 0 || clip.notes[size_t(i)].start != clip.notes[size_t(i - 1)].start;
        if (index >= 0 && size_t(index) < labels.size() && labels[size_t(index)].type >= 0) {
            const auto& label = labels[size_t(index)];
            chord = "   |   " + juce::String::fromUTF8(pitch::noteName(clip.tuning, clip.baseHz, label.root,
                                                                        settings.tonic, false).c_str()) +
                    " " + chordTypeName(label.type);
        }
        info.setText(notation + "   |   " + juce::String(centValue, 3) + " c   |   " +
                         juce::String(microtonal::frequency(clip, d), 3) + " Hz   |   " + tr("approx. ", "ok. ") +
                         juce::String(match.ratio.numerator) + "/" + juce::String(match.ratio.denominator) + " (" +
                         juce::String(match.errorCents, 2) + " c)" + chord,
                     juce::dontSendNotification);
    }
    void showChordTypes() {
        std::vector<double> error(pitch::chordTemplates().size(), -1.0);
        const int roots = settings.tuning.rational ? settings.tuning.divisions : 1;
        for (int root = 0; root < roots; ++root)
            for (const auto& shape : pitch::chordShapes(settings.tuning, root))
                if (error[size_t(shape.type)] < 0 || shape.errorCents < error[size_t(shape.type)])
                    error[size_t(shape.type)] = shape.errorCents;
        juce::String text, tip;
        for (size_t type = 1; type < error.size(); ++type)
            if (error[type] >= 0) {
                const auto cents = juce::String(error[type], 1) + " c";
                text << (text.isEmpty() ? "" : "   ") << pitch::chordTemplates()[type].id << " " << cents;
                tip << (tip.isEmpty() ? "" : "\n") << chordTypeName(int(type)) << ": " << cents;
            }
        chordTypes.setText(text.isEmpty() ? tr("No chord template fits this tuning within 20 cents.",
                                               "Żaden akord ze słownika nie mieści się w tym stroju w 20 centach.")
                                          : tr("Chords of this tuning, largest error:   ",
                                               "Akordy tego stroju, największy błąd:   ") + text,
                           juce::dontSendNotification);
        chordTypes.setTooltip(tip.isEmpty() ? juce::String()
                                            : tr("Chord types available on rule 3, with the largest error of "
                                                 "any interval between two chord tones:\n",
                                                 "Rodzaje akordów dostępne w regule 3, z największym błędem "
                                                 "interwału między dwoma dźwiękami akordu:\n") + tip);
    }
    juce::String chordTypeName(int type) const {
        static constexpr const char* polish[]{"kwinta",       "durowy",     "molowy",      "septymowy 4:5:6:7",
                                              "wielki septymowy", "mały septymowy molowy", "subminorowy",
                                              "supermajorowy", "neutralny", "sus4",        "sus2"};
        const auto& templates = pitch::chordTemplates();
        if (type < 0 || type >= int(templates.size()))
            return {};
        static_assert(sizeof(polish) / sizeof(polish[0]) == 11, "one Polish name per chord template");
        return tr(templates[size_t(type)].name, type < 11 ? polish[type] : templates[size_t(type)].name);
    }
    void translate() {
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
        grammar.addItem(tr("Scale and tonic", "Skala i tonika"), 4);
        grammar.addItemList({tr("Simple ratios", "Proste proporcje"), tr("Scale steps", "Stopnie skali"),
                             tr("Harmonic series", "Szereg harmoniczny")},
                            1);
        auto choices = [](juce::ComboBox& box, const juce::StringArray& entries) {
            box.clear(juce::dontSendNotification);
            box.addItemList(entries, 1);
        };
        choices(bars, {tr("Custom beats", "Własna długość"), "1", "2", "3", "4", "6", "8", "12", "16"});
        choices(chordLength, {tr("Follow melody", "Jak melodia"), "1", "2", "3", "4", "6", "8", "12", "16"});
        choices(grid, {"1/8", "1/16", "1/32"});
        choices(chordRhythm, {tr("One per bar", "Raz na takt"), tr("Twice per bar", "Dwa razy na takt"),
                              tr("Beat groups", "Grupy uderzeń")});
        choices(chordShape, {tr("Even", "Równo"), tr("Long-short", "Długi-krótki"), tr("Short-long", "Krótki-długi")});
        choices(voicing, {tr("Close", "Skupione"), tr("Open", "Rozłożone"), tr("Voice leading", "Prowadzenie głosów")});
        meter.clear(juce::dontSendNotification);
        int id = 1;
        for (const auto signature : composer::timeSignatures())
            meter.addItem(juce::String(signature.numerator) + "/" + juce::String(signature.denominator), id++);
        title.setText(tr("Chords in this tuning", "Akordy w tym stroju"), juce::dontSendNotification);
        applyRatios.setButtonText(tr("Apply", "Zastosuj"));
        applyDegrees.setButtonText(tr("Use degrees", "Użyj stopni"));
        degreePalette.setTextToShowWhenEmpty(tr("All degrees", "Wszystkie stopnie"), muted);
        degreePalette.setTooltip(
            tr("Octave-relative degree numbers, starting at 0. Example in 19-EDO: 0 3 6 8 11 14 17. Empty uses the "
               "complete pitch space. Applies to the next search; locked notes retain their pitches.",
               "Numery stopni w oktawie, od 0. Przykład w 19-EDO: 0 3 6 8 11 14 17. Puste pole używa całego "
               "stroju. Dotyczy następnej generacji; blokady zachowują wysokości."));
        ratios.setTextToShowWhenEmpty(tr("Exact ratios, 1/1 to under 2/1", "Proporcje, od 1/1 do poniżej 2/1"),
                                      muted);
        ratios.setTooltip(tr("2-72 increasing fractions from 1/1 to below 2/1. The octave repeats automatically.",
                             "Od 2 do 72 rosnących ułamków od 1/1 do wartości poniżej 2/1. Oktawa powtarza się "
                             "automatycznie."));
        hostMeter.setButtonText("DAW");
        hostMeter.setTooltip(tr("Use the meter reported by the DAW. Entering a meter here selects it manually.",
                                "Przejmuj metrum z DAW. Wpisanie metrum w tym polu wybiera je ręcznie."));
        resolve.setButtonText(tr("Resolve to base", "Zakończ na podstawie"));
        midiPads.setButtonText(tr("MIDI pads 48–59", "Pady MIDI 48–59"));
        midiPads.setTooltip(tr("While both play, a note-on selects the phrase that plays with the chords. "
                               "Switch at loop decides when it enters.",
                               "Podczas gry obu części naciśnięcie pada wybiera frazę grającą z akordami. "
                               "Zmiana na pętli decyduje, kiedy wejdzie."));
        fromChords.setButtonText(tr("Melody from chords", "Melodia do akordów"));
        newPair.setButtonText(tr("New chords + melody", "Nowe akordy + melodia"));
        revoice.setButtonText(tr("Revoice", "Zmień przewroty"));
        exportFile.setButtonText(tr("Export MIDI...", "Eksportuj MIDI..."));
        exportPair.setButtonText(tr("Melody + chords MIDI", "MIDI melodii + akordów"));
        roll.setTooltip(tr("Drag the degree roll to an instrument track to export MIDI.",
                           "Przeciągnij wykres stopni na ścieżkę instrumentu, aby wyeksportować MIDI."));
        fromChords.setTooltip(tr("A new melody bank on these chords, in their tuning and length.",
                                 "Nowy bank melodii do tych akordów, w ich stroju i długości."));
        together.setTooltip(tr("Play the selected phrase with these chords. Both must use the same tuning.",
                               "Zagraj wybraną frazę z tymi akordami. Obie części muszą mieć ten sam strój."));
    }
    void sync() {
        revision = processor.microtonalRevision();
        workspace = processor.microtonalSnapshot();
        settings = workspace.settings;
        pairAvailability = processor.microtonalPairAvailability();
        clip = workspace.chords;
        labels = microtonal::chordLabels(clip);
        stacked = settings.grammar == microtonal::PitchGrammar::scaleTonic &&
                  !microtonal::usesChordTemplates(settings, workspace.chordSettings);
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
            clip.polyphonic = true;
        }
        updating = true;
        if (language != processor.interfaceLanguageIndex()) {
            language = processor.interfaceLanguageIndex();
            translate();
        }
        const bool preset = system.indexOfItemId(settings.tuning.divisions) >= 0;
        system.setSelectedId(settings.tuning.rational ? customRatios : preset ? settings.tuning.divisions : customEdo,
                             juce::dontSendNotification);
        grammar.setSelectedId(int(settings.grammar) + 1, juce::dontSendNotification);
        if (!pitch::sameTuning(shownTuning, settings.tuning) || shownBase != settings.baseHz ||
            shownLanguage != language) {
            shownTuning = settings.tuning;
            shownBase = settings.baseHz;
            shownLanguage = language;
            scalecontrols::fillTonics(tonic, settings.tuning, settings.baseHz);
            scaleIds = scalecontrols::fillScales(scale, settings.tuning, language);
            showChordTypes();
        }
        scalecontrols::showScale(scale, scaleIds, settings, processor.microtonalScale());
        tonic.setSelectedId(settings.tonic + 1, juce::dontSendNotification);
        const auto description =
            settings.grammar == microtonal::PitchGrammar::scaleTonic
                ? tr("Scale and tonic gives the phrase a tonal centre: strong beats favour degrees that sound "
                     "stable above the tonic, melodies move by scale steps and end on the tonic. Consonance "
                     "is harmonic entropy.",
                     "Skala i tonika daje frazie środek tonalny: mocne części taktu wolą stopnie, które brzmią "
                     "stabilnie nad toniką, melodia idzie krokami skali i kończy się na tonice. Konsonans liczy "
                     "entropia harmoniczna.")
            : settings.grammar == microtonal::PitchGrammar::scaleSteps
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
        if (workspace.chords.count && (!microtonal::sameTuning(clip.tuning, settings.tuning) ||
                                       clip.baseHz != settings.baseHz)) {
            auto tuningName = [this](const microtonal::Tuning& t, double hz) {
                const auto name = t.rational ? juce::String(t.divisions) + tr(" ratios", " proporcji")
                                             : juce::String(t.divisions) + "-EDO";
                return name + " / " + juce::String(hz, 2) + " Hz";
            };
            subtitle.setText(tr("Displayed chords  ", "Widoczne akordy  ") + tuningName(clip.tuning, clip.baseHz) +
                                 tr("     •     Next search  ", "     •     Następna generacja  ") +
                                 tuningName(settings.tuning, settings.baseHz),
                             juce::dontSendNotification);
        }
        divisions.setValue(settings.tuning.divisions, juce::dontSendNotification);
        divisions.setEnabled(!settings.tuning.rational);
        if (!degreePalette.hasKeyboardFocus(true))
            degreePalette.setText(juce::String(microtonal::degreePaletteText(settings)), false);
        if (settings.tuning.rational && !ratios.hasKeyboardFocus(true)) {
            ratios.setText(juce::String(microtonal::ratioText(settings.tuning)), false);
            ratios.moveCaretToTop(false); // the narrow field starts at 1/1
        }
        ratios.setVisible(settings.tuning.rational);
        applyRatios.setVisible(settings.tuning.rational);
        base.setValue(settings.baseHz, juce::dontSendNotification);
        octaves.setValue(settings.octaves, juce::dontSendNotification);
        beats.setValue(settings.beats, juce::dontSendNotification);
        beats.setEnabled(settings.bars == 0);
        for (int i = 0; i < 9; ++i) {
            if (lengths[i] == settings.bars)
                bars.setSelectedId(i + 1, juce::dontSendNotification);
            if (lengths[i] == workspace.chordSettings.bars)
                chordLength.setSelectedId(i + 1, juce::dontSendNotification);
        }
        meter.setText(juce::String(settings.numerator) + "/" + juce::String(settings.denominator),
                      juce::dontSendNotification);
        grid.setSelectedId(settings.division == 32 ? 3 : settings.division == 16 ? 2 : 1, juce::dontSendNotification);
        grouping.clear(juce::dontSendNotification);
        int groupId = 1;
        for (const auto& choice : composer::groupingChoices(settings.numerator, settings.denominator))
            grouping.addItem(juce::String(choice), groupId++);
        std::array<int, 16> groups = settings.groups;
        int groupCount = settings.groupCount, groupUnit = settings.groupUnit;
        if (groupCount == 0)
            composer::defaultGrouping(settings.numerator, settings.denominator, groups, groupCount, groupUnit);
        grouping.setText(juce::String(composer::groupingText(groups, groupCount)), juce::dontSendNotification);
        hostMeter.setToggleState(settings.hostMeter, juce::dontSendNotification);
        midiPads.setToggleState(settings.midiPads, juce::dontSendNotification);
        const auto& cs = workspace.chordSettings;
        chordRhythm.setSelectedId(cs.rhythm + 1, juce::dontSendNotification);
        chordShape.setSelectedId(cs.rhythmShape + 1, juce::dontSendNotification);
        voicing.setSelectedId(cs.voicing + 1, juce::dontSendNotification);
        chordVoices.setValue(cs.voices, juce::dontSendNotification);
        originality.setValue(cs.originality, juce::dontSendNotification);
        colour.setValue(cs.colour, juce::dontSendNotification);
        brightness.setValue(cs.brightness, juce::dontSendNotification);
        resolve.setToggleState(cs.resolve, juce::dontSendNotification);
        // D14 reserve: say plainly when rule 3 cannot build chords from templates.
        juce::String hint;
        if (stacked)
            hint = workspace.chordSettings.voices < 3
                       ? tr("Two voices: chords stack every other scale degree.",
                            "Dwa głosy: akordy powstają z co drugiego stopnia skali.")
                       : tr("This scale has too few template chords, so chords stack every other scale degree.",
                            "Ta skala ma za mało akordów ze słownika, więc akordy powstają z co drugiego stopnia skali.");
        if (pairAvailability.failed())
            hint += (hint.isEmpty() ? juce::String() : juce::String("   •   ")) + tr("Pair   /   ", "Duet   /   ") +
                    interfaceText(pairAvailability.getErrorMessage(), language);
        pairHint.setText(hint, juce::dontSendNotification);
        updating = false;
        describeNote();
        owner.repaint();
    }
};

MicrotonalChordPanel::MicrotonalChordPanel(GeneticVSTComposerJUCEAudioProcessor& p)
    : impl(std::make_unique<Impl>(*this, p)) {}
MicrotonalChordPanel::~MicrotonalChordPanel() = default;

void MicrotonalChordPanel::togglePlayback() {
    impl->toggleSource(1);
}
void MicrotonalChordPanel::refreshDisplay() {
    auto& p = *impl;
    if (p.revision != p.processor.microtonalRevision() || p.language != p.processor.interfaceLanguageIndex())
        p.sync();
    const bool busy = p.processor.isGenerating();
    p.newChords.setButtonText(busy ? p.tr("Cancel search ", "Anuluj szukanie ") +
                                         juce::String(int(p.processor.generationProgress() * 100)) + "%"
                                   : p.tr("New chords only", "Nowe akordy"));
    p.exportFile.setEnabled(p.workspace.chords.count > 0);
    p.fromChords.setEnabled(!busy && p.workspace.chords.count > 0);
    p.newPair.setEnabled(!busy);
    p.revoice.setEnabled(!busy && p.workspace.chords.count > 0);
    const bool playing = (p.processor.previewRequested() || p.processor.isPlaying()) && p.processor.isMicrotonalMode();
    const int source = p.processor.microtonalPlaybackSource();
    const bool playingChords = playing && source == 1, playingBoth = playing && source == 2;
    p.play.setEnabled(p.workspace.chords.count > 0 || playingChords);
    p.play.setPlaying(playingChords);
    p.play.setButtonText(playingChords ? p.tr("Stop", "Stop") : p.tr("Play chords", "Graj akordy"));
    p.together.setEnabled(playingBoth || p.pairAvailability.wasOk());
    p.together.setPlaying(playingBoth);
    p.together.setButtonText(playingBoth ? p.tr("Stop both", "Zatrzymaj oba") : p.tr("Play together", "Graj razem"));
    p.exportPair.setEnabled(p.pairAvailability.wasOk());
    const auto stat = p.processor.microtonalSearchStats(true);
    p.stats.setText(p.tr("Generation ", "Pokolenie ") + juce::String(stat.generation) + " / " +
                        juce::String(p.settings.generations) + p.tr("   |   Evaluations ", "   |   Oceny ") +
                        juce::String(juce::int64(stat.evaluations)) + "   |   Fitness " +
                        juce::String(stat.best.total, 3),
                    juce::dontSendNotification);
    p.roll.repaint();
}
void MicrotonalChordPanel::resized() {
    auto& p = *impl;
    const int w = getWidth(), x = 298, rw = w - x - 12;
    p.title.setBounds(12, 0, w - 24, 32);
    p.subtitle.setBounds(12, 34, w - 24, 28);
    p.system.setBounds(12, 92, 246, 28);
    p.divisions.setBounds(12, 146, 104, 24);
    p.base.setBounds(124, 146, 134, 24);
    p.grammar.setBounds(12, 200, 246, 28);
    p.tonic.setBounds(12, 256, 70, 28);
    p.scale.setBounds(90, 256, 168, 28);
    p.ratios.setBounds(12, 290, 152, 25);
    p.applyRatios.setBounds(172, 290, 86, 25);
    p.hostMeter.setBounds(196, 321, 68, 24);
    p.bars.setBounds(12, 346, 116, 28);
    p.meter.setBounds(142, 346, 116, 28);
    p.grid.setBounds(12, 402, 96, 28);
    p.grouping.setBounds(120, 402, 138, 28);
    p.octaves.setBounds(12, 458, 116, 24);
    p.beats.setBounds(142, 458, 116, 24);
    p.feedback.setBounds(12, 500, 246, 80);
    p.roll.setBounds(x, 76, rw, 228);
    p.info.setBounds(x, 308, rw, 28);
    p.play.setBounds(x, 342, 140, 32);
    p.together.setBounds(x + 148, 342, 148, 32);
    p.exportFile.setBounds(x + rw - 132, 344, 132, 32);
    p.exportPair.setBounds(x + 304, 344, std::max(100, rw - 450), 32);
    p.pairHint.setBounds(x, 373, rw, 18);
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
    p.degreePalette.setBounds(x, 595, cc * 2 + 8, 24);
    p.applyDegrees.setBounds(x + (cc + 8) * 2, 595, cc, 24);
    p.stats.setBounds(x, 626, rw - 220, 40);
    p.midiPads.setBounds(x + rw - 210, 632, 210, 28);
    p.chordTypes.setBounds(x, 662, rw, 20);
}
void MicrotonalChordPanel::paint(juce::Graphics& g) {
    auto& p = *impl;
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
    label("Tonic / Scale", "Tonika / Skala", 12, 232, 246);
    label("Length / bars", "Długość / takty", 12, 324, 116);
    label("Meter", "Metrum", 142, 324, 54);
    label("Grid", "Siatka", 12, 380, 96);
    label("Grouping", "Grupowanie", 120, 380, 138);
    label("Octaves", "Oktawy", 12, 436, 116);
    label("Custom beats", "Własne uderzenia", 142, 436, 116);
    const int x = 298, rw = getWidth() - x - 12, cc = (rw - 24) / 4;
    const char* en[]{"Chord length / bars", "Harmonic rhythm", "Rhythm shape", "Voicing",
                     "Voices",              "Originality",     "Colour",       "Brightness"};
    const char* pl[]{"Długość akordów / takty", "Rytm harmoniczny", "Kształt rytmu", "Przewroty",
                     "Głosy",                   "Oryginalność",     "Kolor",         "Jasność"};
    for (int i = 0; i < 8; ++i)
        label(en[i], pl[i], x + (i % 4) * (cc + 8), i < 4 ? 436 : 508, cc);
    label("Degree palette / next search", "Używane stopnie / następna generacja", x, 569, rw - 252);
    label("Polyphonic MIDI uses one MPE member channel per voice (+/-48 semitones).",
          "Polifoniczne MIDI używa osobnego kanału MPE dla każdego głosu (+/-48 półtonów).", x, 684, rw);
}
