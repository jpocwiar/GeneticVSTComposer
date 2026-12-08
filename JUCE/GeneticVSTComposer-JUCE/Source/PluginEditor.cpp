#include "PluginEditor.h"
#include "ChordComposerPanel.h"
#include "ChordGenerator.h"
#include "ComposerGuide.h"
#include "CompositionPanel.h"
#include "EditorFormat.h"
#include "InterfaceText.h"
#include "MicrotonalChordPanel.h"
#include "TheoryModule.h"
#include <cmath>
using namespace palette;
namespace {
constexpr std::array<const char*, 4> trackNames{"Melody", "Bass", "Riff", "Motif"};
}
VariationButton::VariationButton(int i) : juce::Button("Variation " + juce::String(i + 1)), slot(i) {
    addAndMakeVisible(pin);
    pin.setTooltip("Pin this variation to preserve it when generating a new bank.");
    pin.onClick = [this] {
        if (onPin)
            onPin();
    };
    setTooltip("Click to select. Double-click to audition. MIDI note " + juce::String(48 + i) +
               " triggers this variation.");
}
void VariationButton::setClip(const composer::Clip& c, bool active, bool showMicrotones) {
    clip = soundingRows(c);
    system = systemName(c);
    selected = active;
    microtonal = showMicrotones || !system.isEmpty();
    setTitle(c.riffKey >= 0 ? noteName(48 + slot) + " " + interfaceText(composer::riffKeyName(c.riffKey), interfaceLanguage)
                            : interfaceText("Variation ", interfaceLanguage) + juce::String(slot + 1));
    pin.setButtonText(c.favourite ? "*" : "+");
    pin.setColour(juce::TextButton::textColourOffId, c.favourite ? gold : muted);
    repaint();
}
void VariationButton::setPlaybackState(bool isAudible, bool isQueued) {
    if (audible != isAudible || queued != isQueued) {
        audible = isAudible;
        queued = isQueued;
        repaint();
    }
}
void VariationButton::resized() {
    pin.setBounds(getWidth() - 29, 7, 22, 22);
}
void VariationButton::mouseDoubleClick(const juce::MouseEvent&) {
    if (onAudition)
        onAudition();
}
void VariationButton::advanceAnimation(double beat, float pulse, bool animate, float elapsed) {
    const float amount = animate ? 1.0f - std::exp(-elapsed * 16.0f) : 1.0f;
    const float nextHover = hoverMix + (float(isMouseOver(true)) - hoverMix) * amount;
    const float nextSelect = selectMix + (float(selected) - selectMix) * amount;
    const float nextEnergy = audible ? pulse : 0.0f;
    const bool changed = std::abs(nextHover - hoverMix) > 0.002f ||
                         std::abs(nextSelect - selectMix) > 0.002f ||
                         std::abs(nextEnergy - energy) > 0.005f || (audible && beat != beatPosition);
    hoverMix = nextHover;
    selectMix = nextSelect;
    energy = nextEnergy;
    beatPosition = beat;
    const float pinHover = float(pin.getProperties().getWithDefault("hoverAmount", 0.0f));
    const float nextPin = pinHover + (float(pin.isMouseOver()) - pinHover) * amount;
    pin.getProperties().set("hoverAmount", nextPin);
    if (std::abs(pinHover - nextPin) > 0.002f)
        pin.repaint();
    if (changed)
        repaint();
}
void VariationButton::paintButton(juce::Graphics& g, bool, bool down) {
    auto bounds = getLocalBounds().toFloat().reduced(0.7f);
    const auto tint = queued ? gold : selected ? accent : teal;
    const auto fill =
        panel.interpolatedWith(surface, hoverMix * 0.7f).interpolatedWith(tint, selectMix * 0.07f);
    g.setGradientFill(juce::ColourGradient(fill.brighter(down ? 0.01f : 0.05f), bounds.getTopLeft(),
                                           fill.darker(0.12f), bounds.getBottomLeft(), false));
    g.fillRoundedRectangle(bounds, 8);
    g.setColour(line.interpolatedWith(tint, queued ? 0.75f : selectMix * 0.8f + hoverMix * 0.15f));
    g.drawRoundedRectangle(bounds, 8, 1);
    if (selected || queued || audible) {
        g.setColour(tint.withAlpha(0.7f + energy * 0.25f));
        g.fillRoundedRectangle(bounds.getX() + 9, bounds.getY(), bounds.getWidth() - 18, 2, 1);
    }
    if (clip.riffKey >= 0) {
        const auto key = noteName(48 + slot).dropLastCharacters(1);
        const auto role = interfaceText(composer::riffKeyName(clip.riffKey), interfaceLanguage);
        g.setColour(tint.withAlpha(selected ? .23f : .12f));
        g.fillRoundedRectangle(8.f, 6.f, 27.f, 20.f, 4.f);
        g.setColour(selected ? accent : teal);
        g.setFont(font(13, true));
        g.drawText(key, 8, 6, 27, 20, juce::Justification::centred);
        g.setColour(palette::text);
        g.setFont(font(14, true));
        g.drawFittedText(role, 40, 5, std::max(20, getWidth() - (audible || queued ? 80 : 72)), 22,
                         juce::Justification::centredLeft, 1, .8f);
    } else {
        g.setColour(selected ? accent : palette::text.withAlpha(0.8f));
        g.setFont(font(11, true));
        g.drawText(juce::String(slot + 1).paddedLeft('0', 2), 10, 6, 24, 18, juce::Justification::centredLeft);
        g.setFont(font(9));
        g.setColour(muted.withAlpha(0.8f));
        const bool pl = interfaceLanguage == 1;
        const char* familyText = clip.family == 0 ? (pl ? "Rozwinięcie" : "Development")
                                 : clip.family == 1 ? (pl ? "Odpowiedź" : "Response")
                                 : clip.family == 2 ? (pl ? "Kontrast" : "Contrast") : nullptr;
        // A phrase in another tuning names its system, so a mixed bank reads at a glance.
        if (!system.isEmpty())
            g.setColour(palette::violet);
        g.drawFittedText(!system.isEmpty() ? system : familyText ? juce::String::fromUTF8(familyText) : noteName(48 + slot),
                         36, 6, std::max(20, getWidth() - 70), 18, juce::Justification::centredLeft, 1, .75f);
    }
    if (audible || queued) {
        const float x = float(getWidth() - 37);
        g.setColour(tint.withAlpha(0.12f + energy * 0.15f));
        g.fillEllipse(x - 3, 9, 10, 10);
        g.setColour(tint);
        g.fillEllipse(x, 12, 4, 4);
    }
    auto r = bounds.reduced(10, 0).withTop(29).withBottom(bounds.getBottom() - 7);
    int lo = 127, hi = 0;
    for (int i = 0; i < clip.count; ++i) {
        lo = std::min(lo, clip.notes[i].pitch);
        hi = std::max(hi, clip.notes[i].pitch);
    }
    hi = std::max(hi, lo + 12);
    if (audible && beatPosition >= 0) {
        const float x = r.getX() + float(std::fmod(beatPosition, clip.length) / clip.length) * r.getWidth();
        g.setColour(teal.withAlpha(0.45f));
        g.drawLine(x, r.getY(), x, r.getBottom(), 1.0f);
    }
    for (int i = 0; i < clip.count; ++i) {
        const auto& n = clip.notes[i];
        const bool sounding = audible && beatPosition >= n.start && beatPosition < n.start + n.duration;
        g.setColour(n.locked                     ? gold
                    : sounding                   ? palette::text
                    : microtonal && n.cents != 0 ? violet
                                                 : (selected ? accent : teal.withAlpha(0.65f)));
        const float pitch = n.pitch + (microtonal ? n.cents / 100.0f : 0.0f);
        g.fillRoundedRectangle(r.getX() + float(n.start / clip.length) * r.getWidth(),
                               r.getY() + (hi - pitch) / (hi - lo) * std::max(1.0f, r.getHeight() - 3),
                               std::max(2.0f, float(n.duration / clip.length) * r.getWidth() - 1), 2.5f, 1);
    }
}

void TransportButton::setPlaying(bool active) {
    if (playing != active) {
        playing = active;
        setButtonText(active ? "Stop" : "Play");
        repaint();
    }
}
void TransportButton::paintButton(juce::Graphics& g, bool over, bool down) {
    const auto background = findColour(juce::TextButton::buttonColourId);
    const bool light = background.getPerceivedBrightness() > 0.5f;
    getLookAndFeel().drawButtonBackground(g, *this, background, over, down);
    g.setColour(isEnabled() ? (light ? palette::background : palette::accent) : palette::muted);
    const float y = getHeight() * 0.5f;
    if (playing)
        g.fillRoundedRectangle(14, y - 5, 10, 10, 1);
    else {
        juce::Path triangle;
        triangle.startNewSubPath(14, y - 6);
        triangle.lineTo(14, y + 6);
        triangle.lineTo(24, y);
        triangle.closeSubPath();
        g.fillPath(triangle);
    }
    g.setFont(font(13, true));
    g.setColour(isEnabled() ? (light ? palette::background : palette::text) : palette::muted);
    g.drawText(getButtonText(), 34, 0, getWidth() - 39, getHeight(), juce::Justification::centredLeft);
}

using Editor = GeneticVSTComposerJUCEAudioProcessorEditor;
void Editor::attach(juce::ComboBox& box, const char* id) {
    auto* p = dynamic_cast<juce::AudioParameterChoice*>(processor.parameters.getParameter(id));
    box.addItemList(p->choices, 1);
    addAndMakeVisible(box);
    comboAttachments.push_back(std::make_unique<ComboAttachment>(processor.parameters, id, box));
}
void Editor::attach(juce::Slider& s, const char* id, bool rotary) {
    s.setLookAndFeel(&look);
    s.setSliderStyle(rotary ? juce::Slider::RotaryHorizontalVerticalDrag : juce::Slider::LinearHorizontal);
    s.setTextBoxStyle(rotary ? juce::Slider::TextBoxBelow : juce::Slider::TextBoxRight, false,
                      rotary ? 52 : 42, 18);
    if (rotary) {
        s.setRotaryParameters(juce::MathConstants<float>::pi * 1.25f, juce::MathConstants<float>::pi * 2.75f,
                              true);
        s.textFromValueFunction = [](double v) { return juce::String(int(std::round(v * 100))) + "%"; };
    }
    s.setDoubleClickReturnValue(true, processor.parameters.getParameter(id)->convertFrom0to1(
                                          processor.parameters.getParameter(id)->getDefaultValue()));
    addAndMakeVisible(s);
    sliderAttachments.push_back(std::make_unique<SliderAttachment>(processor.parameters, id, s));
    if (rotary) {
        s.textFromValueFunction = [](double v) { return juce::String(int(std::round(v * 100))) + "%"; };
        s.valueFromTextFunction = [](const juce::String& value) { return value.getDoubleValue() / 100.0; };
        s.updateText();
    }
}
void Editor::attach(juce::ToggleButton& b, const char* id) {
    addAndMakeVisible(b);
    buttonAttachments.push_back(std::make_unique<ButtonAttachment>(processor.parameters, id, b));
}
GeneticVSTComposerJUCEAudioProcessorEditor::GeneticVSTComposerJUCEAudioProcessorEditor(
    GeneticVSTComposerJUCEAudioProcessor& p, BankPresetLibrary library)
    : AudioProcessorEditor(&p), processor(p), presetLibrary(std::move(library)) {
    setLookAndFeel(&look);
    setOpaque(true);
    setWantsKeyboardFocus(true);
    attach(root, "root");
    addAndMakeVisible(scale);
    scale.addItemList(GeneticVSTComposerJUCEAudioProcessor::extendedScaleNames(), 1);
    scale.onChange = [this] {
        if (scale.getSelectedId() > 0)
            processor.setScaleChoice(scale.getSelectedId() >= 10 ? scale.getSelectedId()
                                                                 : scale.getSelectedId() - 1);
    };
    scale.setTooltip("The main scale guides generation. Extra scales keep the original Scale automation "
                     "range and are stored separately.");
    addAndMakeVisible(bars);
    bars.addItemList({"1 bar", "2 bars", "3 bars", "4 bars", "6 bars", "8 bars", "12 bars", "16 bars"}, 1);
    bars.onChange = [this] {
        constexpr int values[]{1, 2, 3, 4, 6, 8, 12, 16};
        const int id = bars.getSelectedId();
        if (id >= 1 && id <= 8)
            processor.setPhraseBarCount(values[id - 1]);
    };
    bars.setTooltip("Phrase length for the next melody. 3, 6, 12 and 16 bars keep the original Length "
                    "automation on 1, 2, 4 and 8.");
    attach(grid, "grid");
    addAndMakeVisible(meter);
    meter.setEditableText(true);
    for (const auto& m : composer::timeSignatures())
        meter.addItem(juce::String(m.numerator) + "/" + juce::String(m.denominator), meter.getNumItems() + 1);
    meter.setTooltip("Choose a meter or type your own, e.g. 11/8. Numerator 1-32; denominator 1, 2, 4, 8, 16 "
                     "or 32. Applies to new generations.");
    meter.onChange = [this] {
        const auto result = processor.setTimeSignature(meter.getText());
        if (result.wasOk())
            hostMeter.setToggleState(false, juce::sendNotificationSync);
        report(result);
    };
    addAndMakeVisible(grouping);
    grouping.setComponentID("metric-grouping");
    grouping.setTooltip("Metric groups inside one bar, such as 2+2+3. The meter default stays in use until you "
                        "choose another grouping.");
    grouping.onChange = [this] {
        if (grouping.getSelectedId() > 0)
            applyGroupingText(grouping.getText());
    };
    addAndMakeVisible(groupingEntry);
    groupingEntry.setFont(font(13));
    groupingEntry.setTextToShowWhenEmpty("2+2+3", muted);
    groupingEntry.setTooltip("Type groups separated by +. Add @8 to count eighths in a quarter meter, for "
                             "example 3+3+2@8.");
    groupingEntry.onReturnKey = [this] { applyGroupingText(groupingEntry.getText()); };
    groupingEntry.onFocusLost = [this] { applyGroupingText(groupingEntry.getText()); };
    addAndMakeVisible(hostMeter);
    attach(hostMeter, "hostMeter");
    hostMeter.setTooltip("While enabled, the host time signature replaces the meter. If the host has none, the "
                         "current meter stays.");
    attach(mode, "mode");
    addAndMakeVisible(phraseType);
    phraseType.addItemList(
        {juce::String::fromUTF8("Riff ½ bar"), "Riff 1 bar", "Riff 2 bars", "Motif", "Melody"}, 1);
    phraseType.onChange = [this] {
        if (phraseType.getSelectedId() > 0)
            processor.setPhraseMenu(phraseType.getSelectedId());
    };
    phraseType.setComponentID("phrase-type");
    phraseType.setTooltip(
        "Riff: a short hook whose cell of half a bar, one bar or two bars repeats. Motif: a "
        "recognisable idea with small changes. Melody: a longer phrase with development and an "
        "ending.");
    addAndMakeVisible(melodyTab);
    addAndMakeVisible(chordsTab);
    addAndMakeVisible(composeTab);
    addAndMakeVisible(systemSelector);
    systemSelector.setComponentID("system-selector");
    systemSelector.addItem("12-TET", 1);
    for (const auto& choice : theory::generalModule().systems())
        systemSelector.addItem(juce::String(choice.name), 100 + choice.tuning.divisions);
    systemSelector.addItem("Other tunings...", 2);
    systemSelector.setSelectedId(1, juce::dontSendNotification);
    systemSelector.onChange = [this] { chooseSystem(); };
    // Pitch settings of the microtonal module for the Melody page in another system (D5).
    for (auto* c : std::initializer_list<juce::Component*>{&tuningButton, &copyMelody, &pitchRule, &tuningPreset,
                                                           &tonicBox, &scaleBox, &consonance, &octaves, &baseHz,
                                                           &divisions, &ratiosEntry, &degreeEntry, &applyRatios,
                                                           &applyDegrees})
        addChildComponent(*c);
    tuningButton.setComponentID("tuning-details");
    tuningButton.onClick = [this] { showWorkflowPage(5); };
    copyMelody.setComponentID("copy-melody");
    copyMelody.onClick = [this] { report(processor.copyMelodyToMicrotonal()); };
    pitchRule.setComponentID("pitch-rule");
    pitchRule.onChange = [this] {
        auto s = processor.microtonalSettings();
        s.grammar = static_cast<microtonal::PitchGrammar>(juce::jlimit(0, 3, pitchRule.getSelectedId() - 1));
        commitTuning(s);
    };
    tuningPreset.setComponentID("tuning-preset");
    tuningPreset.onChange = [this] { chooseTuningPreset(); };
    tonicBox.setComponentID("tuned-tonic");
    tonicBox.onChange = [this] {
        const int tonic = tonicBox.getSelectedId() - 1;
        if (tonic >= 0)
            chooseScale(scaleIdOf(processor.microtonalSettings()), tonic);
    };
    scaleBox.setComponentID("tuned-scale");
    scaleBox.onChange = [this] {
        const int item = scaleBox.getSelectedId();
        if (item >= 1 && item <= int(shownScaleIds.size()))
            chooseScale(shownScaleIds[size_t(item - 1)], processor.microtonalSettings().tonic);
    };
    consonance.setComponentID("character-consonance");
    consonance.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
    consonance.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 52, 18);
    consonance.setRotaryParameters(juce::MathConstants<float>::pi * 1.25f, juce::MathConstants<float>::pi * 2.75f,
                                   true);
    consonance.setRange(0, 1, 0.01);
    consonance.setDoubleClickReturnValue(true, microtonal::Settings{}.consonance);
    consonance.textFromValueFunction = [](double v) { return juce::String(int(std::round(v * 100))) + "%"; };
    consonance.valueFromTextFunction = [](const juce::String& value) { return value.getDoubleValue() / 100.0; };
    consonance.getProperties().set("accentColour", int(gold.getARGB()));
    consonance.onValueChange = [this] {
        auto s = processor.microtonalSettings();
        s.consonance = consonance.getValue();
        commitTuning(s);
    };
    auto linear = [](juce::Slider& s, const char* id, double low, double high, double step) {
        s.setComponentID(id);
        s.setSliderStyle(juce::Slider::LinearHorizontal);
        s.setTextBoxStyle(juce::Slider::TextBoxRight, false, 48, 18);
        s.setRange(low, high, step);
    };
    linear(octaves, "tuning-octaves", 1, 3, 1);
    octaves.onValueChange = [this] {
        auto s = processor.microtonalSettings();
        s.octaves = int(octaves.getValue());
        commitTuning(s);
    };
    // A continuous range keeps an exact saved base; the text box only rounds what it shows.
    linear(baseHz, "tuning-base", 20, 1000, 0);
    baseHz.setSkewFactorFromMidPoint(220);
    baseHz.setNumDecimalPlacesToDisplay(1);
    baseHz.onValueChange = [this] {
        auto s = processor.microtonalSettings();
        s.baseHz = baseHz.getValue();
        commitTuning(s);
    };
    linear(divisions, "tuning-divisions", 2, 72, 1);
    divisions.onValueChange = [this] {
        auto s = processor.microtonalSettings();
        const auto next = pitch::edo(int(divisions.getValue()));
        if (s.tuning.rational || pitch::sameTuning(s.tuning, next))
            return;
        retune(s, next);
        commitTuning(s);
    };
    ratiosEntry.setComponentID("tuning-ratios");
    ratiosEntry.setText("1/1 9/8 7/6 5/4 4/3 3/2 7/4", false);
    ratiosEntry.onReturnKey = [this] { applyRatioText(); };
    applyRatios.setComponentID("apply-tuning-ratios");
    applyRatios.onClick = [this] { applyRatioText(); };
    degreeEntry.setComponentID("degree-palette");
    degreeEntry.onReturnKey = [this] { applyDegreeText(); };
    applyDegrees.setComponentID("apply-degree-palette");
    applyDegrees.onClick = [this] { applyDegreeText(); };
    addChildComponent(archiveNotice);
    addChildComponent(archiveSwap);
    addChildComponent(archiveDelete);
    archiveNotice.setComponentID("archive-notice");
    archiveSwap.setComponentID("archive-swap");
    archiveDelete.setComponentID("archive-delete");
    archiveNotice.setColour(juce::Label::textColourId, palette::muted);
    archiveSwap.onClick = [this] {
        if (auto result = processor.swapArchivedBank(); result.failed())
            status.setText(tr(result.getErrorMessage()), juce::dontSendNotification);
        refreshDisplay();
    };
    archiveDelete.onClick = [this] {
        processor.discardArchivedBank();
        refreshDisplay();
    };
    composeTab.setComponentID("compose-main-tab");
    composeTab.getProperties().set("segment", true);
    composeTab.onClick = [this] { showCompositionWorkspace(); };
    composeTab.setTooltip("Develop a motif, compare ideas and build independent sections with MIDI context.");
    melodyTab.getProperties().set("segment", true);
    chordsTab.getProperties().set("segment", true);
    // Each system has a Melody page and a Chords page. The module of the System provides the
    // Chords page: the 12-TET chord composer or the chords of the microtonal module.
    melodyTab.onClick = [this] { showMelodyComposer(); };
    chordsTab.onClick = [this] {
        if (processor.isTunedSystem())
            showMicrotonalChords();
        else
            showChordComposer();
    };
    melodyTab.setTooltip("Generate, play and export a melody, riff or motif.");
    chordsTab.setTooltip("Create the harmonic sequence, choose inversions and drag chord MIDI.");
    addAndMakeVisible(harmony);
    for (const auto& progression : composer::progressionPresets())
        harmony.addItem(progression.name, harmony.getNumItems() + 1);
    harmony.addItem("Custom chords...", 1000);
    harmony.addItem("Chord composer...", 1001);
    harmony.onChange = [this] {
        if (harmony.getSelectedId() == 1001) {
            showChordComposer();
            refresh();
        } else if (harmony.getSelectedId() == 1000) {
            showWorkflowPage(1);
            chordText.grabKeyboardFocus();
        } else
            processor.setProgressionPreset(harmony.getSelectedId() - 1);
    };
    attach(quality, "quality");
    attach(auditionSound, "auditionSound");
    auditionSound.setTooltip("Built-in audition tone. These sounds follow microtonal tuning too.");
    attach(customSearch, "customSearch");
    attach(searchPopulation, "searchPopulation");
    attach(searchGenerations, "searchGenerations");
    attach(crossover, "crossover");
    crossover.textFromValueFunction = [](double v) { return juce::String(int(std::round(v * 100))) + "%"; };
    crossover.valueFromTextFunction = [](const juce::String& value) { return value.getDoubleValue() / 100; };
    crossover.updateText();
    quality.setTooltip("Quick: 64 x 40. Balanced: 128 x 100. Deep: 256 x 300. Generation settings include the budget and "
                       "actual statistics.");
    searchPopulation.setTooltip("Individuals in each generation, 16-512. Applies when Custom budget is on.");
    searchGenerations.setTooltip(
        "Evolutionary generations, 1-2000. The initial population is evaluated separately.");
    crossover.setTooltip("Chance of crossing two tournament-selected parents before mutation.");
    addAndMakeVisible(searchDetails);
    searchDetails.setComponentID("search-details");
    searchDetails.onClick = [this] { showSearch(!searchOpen); };
    addAndMakeVisible(explainScore);
    explainScore.setTooltip(
        "Show how each fitness term scores the displayed phrase under the current settings. "
        "Fitness is the search's internal measure, not a rating of the music.");
    explainScore.onClick = [this] {
        explainingScore = !explainingScore;
        shownSearchPage = -1;
        refresh();
    };
    addAndMakeVisible(searchInfo);
    searchInfo.setFont(font(10.5f));
    searchInfo.setColour(juce::Label::textColourId, muted);
    const char* ids[]{"density", "space", "syncopation", "melodicMotion", "tension", "mutation",
                      "diversity", "dynamics", "valence", "arousal", "weirdness"};
    const char* tips[]{
        "Next search: fewer or more note onsets. Energy and rests also affect the final note count.",
        "Next search: the target amount of silence between notes.",
        "Next search: prefer weaker metric positions. Grouping determines the beat accents.",
        "Next search: prefer smaller steps or larger pitch intervals, inside the chosen register.",
        "Next search: allow more non-chord and chromatic notes. Fit to scale can remove chromatic colours.",
        "Evolve only: distance from the selected parent. Locked notes always stay intact.",
        "Next search: variety of pitches and intervals while keeping the phrase recognisable.",
        "Next search: variety of note lengths. Melodic movement has its own control.",
        "Next search: a combined bias towards consonance, upward motion and a higher register.",
        "Next search: an energy macro combining more notes, a wider range and a higher register.",
        "Next search: a surprise macro combining weaker rhythmic positions and wider jumps."};
    for (int i = 0; i < int(knobs.size()); ++i) {
        attach(knobs[i], ids[i], true);
        knobs[i].setComponentID(juce::String("character-") + ids[i]);
        knobs[i].setTooltip(tips[i]);
    }
    addAndMakeVisible(characterControls);
    characterControls.setComponentID("character-controls");
    characterControls.onClick = [this] {
        advancedCharacter = !advancedCharacter;
        updateCharacterControls();
        resized();
        repaint();
    };
    addAndMakeVisible(characterHint);
    characterHint.setComponentID("character-hint");
    characterHint.setFont(font(10.5f));
    characterHint.setMinimumHorizontalScale(1.0f);
    characterHint.setColour(juce::Label::textColourId, muted);
    attach(low, "low");
    attach(high, "high");
    attach(swing, "swing");
    attach(gate, "gate");
    attach(humanize, "humanize");
    humanize.setTooltip("Small timing and velocity variation during playback and export. The piano roll "
                        "keeps the original notes. Zero leaves the performance unchanged.");
    attach(tempo, "tempo");
    addChildComponent(hostTempoReadout);
    hostTempoReadout.setJustificationType(juce::Justification::centred);
    hostTempoReadout.setTooltip("Tempo from the DAW, in quarter notes per minute.");
    attach(volume, "volume");
    low.textFromValueFunction = [](double v) { return noteName(int(v)); };
    high.textFromValueFunction = low.textFromValueFunction;
    low.valueFromTextFunction = [](const juce::String& input) {
        const auto value = input.trim();
        for (int pitch = 0; pitch < 128; ++pitch)
            if (noteName(pitch).equalsIgnoreCase(value))
                return double(pitch);
        return value.getDoubleValue();
    };
    high.valueFromTextFunction = low.valueFromTextFunction;
    low.updateText();
    high.updateText();
    for (auto* s : {&swing, &gate, &volume}) {
        s->textFromValueFunction = [](double v) { return juce::String(int(std::round(v * 100))) + "%"; };
        s->valueFromTextFunction = [](const juce::String& value) { return value.getDoubleValue() / 100.0; };
        s->updateText();
    }
    attach(snap, "snap");
    attach(withChords, "auditionChords");
    withChords.setTooltip("Play the melody and the active chord sequence together through the internal "
                          "sounds. Melody MIDI and chord MIDI remain separate exports.");
    attach(chordMidi, "chordMidiOut");
    chordMidi.setTooltip("While With chords is playing, also send the chord voices as MIDI notes on channel 16. "
                         "Turned off while MPE uses channels 2-16.");
    attach(lockRhythm, "lockRhythm");
    attach(follow, "follow");
    attach(monitor, "monitor");
    attach(quantiseSwitch, "quantiseSwitch");
    follow.setTooltip(
        "Follow DAW tempo and transport. When stopped, Play or a MIDI key auditions at the DAW tempo.");
    monitor.setTooltip("Built-in audition sound. Turn off when routing MIDI to another instrument.");
    lockRhythm.setTooltip("Keep all note starts and durations when evolving a phrase.");
    harmony.setTooltip("Choose a progression, enter Custom chords, or open Chord composer for creative "
                       "progressions, voiced chord audition and separate chord MIDI export.");
    mode.setTooltip("Melody on rhythm uses the selected variation as a rhythmic template.");
    addAndMakeVisible(preset);
    preset.onClick = [this] { showPresetMenu(); };
    for (auto* b : {&generate, &evolve, &panic, &undo, &redo, &save, &load, &import, &exportBoth, &exportFile,
                    &help})
        addAndMakeVisible(*b);
    addAndMakeVisible(buildFamily);
    addAndMakeVisible(newRole);
    buildFamily.setComponentID("build-riff-family");
    newRole.setComponentID("replace-riff-role");
    familyBass.setComponentID("riff-family-bass");
    attach(familyBass, "familyBass");
    for (auto* control : std::initializer_list<juce::Component*>{&addLayer, &bassStyle, &regenerateLayer, &removeLayer, &workflowMenu})
        addAndMakeVisible(control);
    addLayer.setComponentID("add-phrase-layer");
    regenerateLayer.setComponentID("regenerate-phrase-layer");
    removeLayer.setComponentID("remove-phrase-layer");
    bassStyle.setComponentID("phrase-bass-style");
    addLayer.onChange = [this] {
        const int id = addLayer.getSelectedId();
        addLayer.setSelectedId(0, juce::dontSendNotification);
        if (id == 4) {
            processor.setPhraseBass(1);
            selectTrack(1);
        } else if (id >= 1 && id <= 3) {
            requestLayer(id);
        }
    };
    regenerateLayer.setColour(juce::TextButton::buttonColourId, accent);
    regenerateLayer.setColour(juce::TextButton::textColourOffId, background);
    regenerateLayer.onClick = [this] {
        if (processor.isGeneratingLayer())
            processor.cancelGeneration();
        else
            requestLayer(selectedTrack);
    };
    removeLayer.onClick = [this] {
        if (selectedTrack == 1 && !generatedBass)
            processor.setPhraseBass(0);
        else if (selectedTrack > 0)
            processor.removePhraseLayer(selectedTrack);
        selectTrack(0);
    };
    bassStyle.onChange = [this] {
        const int id = bassStyle.getSelectedId();
        processor.setPhraseBass(id == 4 ? -1 : id - 1);
        refreshDisplay();
    };
    for (int i = 0; i < 4; ++i) {
        auto& track = trackButtons[i];
        auto& mute = trackMutes[i];
        auto& solo = trackSolos[i];
        for (auto* item : {&track, &mute, &solo})
            addAndMakeVisible(item);
        track.setComponentID("phrase-track-" + juce::String(i));
        mute.setComponentID("mute-phrase-layer-" + juce::String(i));
        solo.setComponentID("solo-phrase-layer-" + juce::String(i));
        track.onClick = [this, i] { selectTrack(i); };
        mute.onClick = [this, i] {
            processor.setLayerMuted(i, !trackMuted[i]);
            refreshDisplay();
        };
        solo.onClick = [this, i] {
            processor.soloPhraseLayer(processor.soloedPhraseLayer() == i ? -1 : i);
            refreshDisplay();
        };
        mute.setButtonText("M");
        solo.setButtonText("S");
        track.setColour(juce::TextButton::buttonOnColourId, teal);
        mute.setColour(juce::TextButton::buttonOnColourId, gold);
        solo.setColour(juce::TextButton::buttonOnColourId, accent);
    }
    workflowMenu.setComponentID("phrase-tools");
    workflowMenu.onChange = [this] {
        const int id = workflowMenu.getSelectedId();
        showWorkflowPage(id == 8 ? 7 : id - 2);
    };
    buildFamily.onClick = [this] { processor.buildRiffFamily(); };
    newRole.onClick = [this] { processor.buildRiffFamily(true); };
    addAndMakeVisible(play);
    addAndMakeVisible(roll);
    for (auto* l : {&status, &phraseTitle, &phraseInfo, &tempoInfo}) {
        addAndMakeVisible(*l);
        l->setFont(font(11));
        l->setColour(juce::Label::textColourId, muted);
    }
    phraseTitle.setFont(font(20, true));
    phraseTitle.setColour(juce::Label::textColourId, text);
    phraseInfo.setJustificationType(juce::Justification::centredRight);
    generate.setColour(juce::TextButton::buttonColourId, accent);
    generate.setColour(juce::TextButton::textColourOffId, background);
    play.setColour(juce::TextButton::buttonColourId, accent);
    play.setColour(juce::TextButton::textColourOffId, background);
    generate.onClick = [this] {
        if (processor.isGenerating())
            processor.cancelGeneration();
        else
            processor.generate(false);
    };
    evolve.onClick = [this] {
        if (roll.hasTimeSelection())
            processor.evolveRegion(roll.regionStart(), roll.regionEnd());
        else
            processor.generate(true);
    };
    play.setComponentID("main-play");
    play.onClick = [this] {
        // The duet of the Chords page plays on the microtonal player, also when it follows the DAW.
        if (processor.isMicrotonalMode() && (processor.previewRequested() || processor.isPlaying()))
            processor.stopMicrotonalAudition();
        else if (processor.previewRequested() && !processor.isAuditioningChords())
            processor.setPreview(false);
        else
            processor.startAudition();
    };
    play.setTooltip("Audition the phrase at the current tempo with Internal sound.");
    panic.onClick = [this] {
        if (microPage)
            processor.stopMicrotonalAudition();
        else
            processor.panic();
    };
    undo.onClick = [this] {
        processor.undo();
        refresh();
    };
    redo.onClick = [this] {
        processor.redo();
        refresh();
    };
    save.onClick = [this] { savePresetAs(); };
    load.onClick = [this] { chooseFile(3); };
    import.onClick = [this] { chooseFile(0); };
    exportBoth.onClick = [this] { chooseFile(7); };
    exportBoth.setTooltip("Export a type 1 MIDI file. Track 1 is the melody, including swing, gate, Fit to "
                          "scale, humanize and MPE. Track 2 is the exact chord voicing on channel 1.");
    exportFile.onClick = [this] { chooseFile(1); };
    help.onClick = [this] { showGuide(); };
    help.setTooltip("Read the in-plugin guide: Polish / English, examples and shortcuts.");
    roll.onEdit = [this](composer::Clip clip) {
        if (processor.hasDraft() || processor.isComparing() || processor.isAuditioningChords() ||
            processor.selectedIndex() != shownSlot)
            return;
        if (selectedTrack > 0)
            processor.editPhraseLayer(selectedTrack, std::move(clip));
        else
            processor.setClip(shownSlot, std::move(clip));
    };
    roll.onMidiDrag = [this] { startMidiDrag(); };
    roll.onAudition = [this] { processor.startAudition(); };
    addAndMakeVisible(capturePhrase);
    addAndMakeVisible(finishCapture);
    addAndMakeVisible(evolveEachLoop);
    attach(capturePhrase, "capturePhrase");
    attach(evolveEachLoop, "evolveEachLoop");
    capturePhrase.setTooltip("Record incoming MIDI as a phrase. Notes are not variation triggers while this is "
                             "armed.");
    finishCapture.setTooltip("Turn the captured notes into the selected variation. An empty capture leaves the "
                             "bank unchanged.");
    evolveEachLoop.setTooltip("Evolve at each loop with the current Evolution amount. A time selection limits "
                              "changes to that range; otherwise select the best new variation.");
    finishCapture.onClick = [this] {
        if (processor.parameters.getRawParameterValue("capturePhrase")->load() > 0.5f) {
            if (auto* parameter = processor.parameters.getParameter("capturePhrase"))
                parameter->setValueNotifyingHost(0.0f);
        } else
            processor.finishCapture();
        refresh();
    };
    addAndMakeVisible(editNotes);
    editNotes.onClick = [this] { roll.setNoteEditing(editNotes.getToggleState()); };
    editNotes.setTooltip("Optional note drawing and editing. Off: drag the piano roll to export MIDI; "
                         "double-click to audition.");
    roll.onRegionChange = [this](double start, double end) {
        processor.setPlaybackRegion(start, end, roll.hasTimeSelection());
        updateSelectionControls();
    };
    for (auto* button : {&captureA,     &compare,       &clearA,        &allTime,      &exportRange,
                         &simplify,     &movement,      &answer,        &resolve,      &applyHarmony,
                         &clearHarmony, &importHarmony, &chordComposer, &adaptMelody, &importGroove, &captureGroove,
                         &applyGroove,  &arrange,       &combine,       &applyDraft,   &discardDraft})
        addAndMakeVisible(*button);
    for (auto* value : {&playbackInfo, &workflowInfo, &regionInfo}) {
        addAndMakeVisible(*value);
        value->setFont(font(11));
        value->setColour(juce::Label::textColourId, muted);
    }
    playbackInfo.setJustificationType(juce::Justification::centredRight);
    captureA.onClick = [this] {
        processor.captureComparison();
        refresh();
    };
    compare.onClick = [this] {
        processor.toggleComparison();
        refresh();
    };
    clearA.onClick = [this] {
        processor.clearComparison();
        refresh();
    };
    clearA.setTooltip("Remove the A reference and its ghost notes; return to B.");
    captureA.setTooltip("Save the displayed phrase as reference A, independently of the bank.");
    compare.setTooltip(
        "Compare saved A with the selected phrase B. Export always writes the displayed phrase.");
    quantiseSwitch.setTooltip(
        "Switch variations or A/B at the end of the audible loop. Immediate while stopped.");
    allTime.onClick = [this] { roll.selectAllTime(); };
    allTime.setTooltip("Clear the time selection and return to the whole phrase. You can also double-click the bar ruler.");
    exportRange.onClick = [this] { chooseFile(6); };
    exportRange.setTooltip("Export just the selected ruler range, including a section of an arrangement.");
    auto regionAction = [this](composer::RegionAction action) {
        report(processor.applyRegion(roll.regionStart(), roll.regionEnd(), action));
    };
    simplify.onClick = [regionAction] { regionAction(composer::RegionAction::Simplify); };
    movement.onClick = [regionAction] { regionAction(composer::RegionAction::MoreMovement); };
    answer.onClick = [regionAction] { regionAction(composer::RegionAction::Answer); };
    resolve.onClick = [regionAction] { regionAction(composer::RegionAction::Resolve); };
    addAndMakeVisible(phraseAdjustment);
    phraseAdjustment.setComponentID("phrase-adjustment");
    phraseAdjustment.addItemList({"Denser", "Sparser", "More syncopation", "Less syncopation",
                                   "More pitch movement", "Less pitch movement"}, 1);
    phraseAdjustment.setSelectedId(1);
    addAndMakeVisible(previewAdjustment);
    previewAdjustment.setComponentID("preview-adjustment");
    previewAdjustment.onClick = [this] {
        report(processor.previewAdjustment(roll.regionStart(), roll.regionEnd(),
                    static_cast<composer::PhraseAdjustment>(phraseAdjustment.getSelectedId() - 1)));
    };
    previewAdjustment.setTooltip("Preview a directional edit of the whole phrase or selected range. Keep or discard after listening.");
    simplify.setTooltip("Thin unlocked notes whose onsets lie in the selected time range.");
    movement.setTooltip("Increase melodic movement inside the selected range.");
    answer.setTooltip("Create an answering variation inside the selected range.");
    resolve.setTooltip("Resolve the ending of this range towards the current chord or scale.");
    addAndMakeVisible(chordText);
    chordText.setFont(font(14));
    chordText.setTextToShowWhenEmpty("Cm:4 Fm:2 G7:2", muted);
    chordText.setTooltip("Chord:duration, separated by spaces. Durations are quarter-note beats, not bars.");
    chordText.onReturnKey = [this] { report(processor.setCustomHarmony(chordText.getText())); };
    applyHarmony.onClick = [this] { report(processor.setCustomHarmony(chordText.getText())); };
    adaptMelody.onClick = [this] { report(processor.adaptMelodyToChords()); };
    adaptMelody.setColour(juce::TextButton::textColourOffId, teal);
    adaptMelody.setTooltip("Adapt the selected melody to these exact chords, keeping its rhythm, dynamics "
                           "and contour as far as possible. A melody time selection limits the edit. "
                           "Locked notes and other variations stay unchanged. Undo restores the melody.");
    clearHarmony.onClick = [this] {
        processor.clearCustomHarmony();
        chordText.clear();
        refresh();
    };
    importHarmony.onClick = [this] { chooseFile(4); };
    chordComposer.onClick = [this] { showChordComposer(); };
    chordComposer.setColour(juce::TextButton::textColourOffId, teal);
    chordComposer.setTooltip("Create creative progressions with Originality, audition inversions and "
                             "drag their MIDI from the Chords tab.");
    importGroove.onClick = [this] { chooseFile(5); };
    captureGroove.onClick = [this] {
        processor.useSelectedAsGroove();
        refresh();
    };
    for (auto* slider : {&grooveTiming, &grooveVelocity}) {
        addAndMakeVisible(*slider);
        slider->setSliderStyle(juce::Slider::LinearHorizontal);
        slider->setTextBoxStyle(juce::Slider::TextBoxRight, false, 44, 22);
        slider->setRange(0, 1, 0.01);
        slider->setValue(0.5, juce::dontSendNotification);
        slider->textFromValueFunction = [](double value) {
            return juce::String(int(std::round(value * 100))) + "%";
        };
        slider->valueFromTextFunction = [](const juce::String& value) {
            return value.getDoubleValue() / 100;
        };
        slider->updateText();
    }
    grooveTiming.setTooltip(
        "Strength of note-start alignment to the groove reference. Locked notes stay intact.");
    grooveVelocity.setTooltip("Strength of accent transfer from the groove reference.");
    applyGroove.onClick = [this] {
        report(processor.applyGroove(float(grooveTiming.getValue()), float(grooveVelocity.getValue())));
    };
    arrange.onClick = [this] { report(processor.previewArrangement()); };
    addAndMakeVisible(arrangementForm);
    arrangementForm.onChange = [this] {
        if (arrangementForm.getSelectedId() > 0)
            processor.setArrangementForm(arrangementForm.getSelectedId() - 1);
    };
    arrangementForm.setTooltip("Arrangement keeps A A' B A''. AAAB develops only the last bar. ABAC answers "
                               "then returns. Call / Response answers, develops and resolves.");
    attach(auditionReverb, "auditionReverb", false);
    auditionReverb.setTooltip("Wet mix of the internal audition reverb. Zero leaves the dry monitor unchanged. "
                              "Outgoing MIDI is never reverberated.");
    for (auto* box : {&rhythmSource, &pitchSource, &accentSource}) {
        addAndMakeVisible(*box);
        for (int i = 1; i <= 12; ++i)
            box->addItem("Variation " + juce::String(i).paddedLeft('0', 2), i);
        box->setSelectedId(1, juce::dontSendNotification);
    }
    rhythmSource.setTooltip("Provides note starts, durations and phrase length.");
    pitchSource.setTooltip("Provides pitches, mapped by relative position through the source phrase.");
    accentSource.setTooltip(
        "Provides velocity accents, mapped by relative position through the source phrase.");
    combine.onClick = [this] {
        report(processor.previewCombination(rhythmSource.getSelectedId() - 1, pitchSource.getSelectedId() - 1,
                                            accentSource.getSelectedId() - 1));
    };
    applyDraft.onClick = [this] {
        processor.applyDraft();
        refresh();
    };
    discardDraft.onClick = [this] {
        processor.discardDraft();
        refresh();
    };
    applyDraft.setColour(juce::TextButton::buttonColourId, gold);
    applyDraft.setColour(juce::TextButton::textColourOffId, background);
    applyDraft.setTooltip("Replace the selected variation with this preview. Undo can restore it.");
    discardDraft.setTooltip("Discard the temporary preview and return to the committed phrase.");
    attach(microEnabled, "microEnabled");
    microEnabled.getProperties().set("prominent", true);
    microEnabled.getProperties().set("accentColour", int(violet.getARGB()));
    addAndMakeVisible(tuning);
    const auto tuningOptions = GeneticVSTComposerJUCEAudioProcessor::tuningNames();
    for (int i = 1; i < tuningOptions.size(); ++i)
        tuning.addItem(tuningOptions[i], i);
    tuning.onChange = [this] {
        if (tuning.getSelectedId() > 0) {
            auto* parameter = processor.parameters.getParameter("tuning");
            parameter->setValueNotifyingHost(parameter->convertTo0to1(float(tuning.getSelectedId())));
        }
    };
    microEnabled.onClick = [this] {
        if (microEnabled.getToggleState() &&
            processor.parameters.getRawParameterValue("tuning")->load() < 1) {
            auto* parameter = processor.parameters.getParameter("tuning");
            parameter->setValueNotifyingHost(parameter->convertTo0to1(1));
        }
    };
    attach(microOutput, "microOutput");
    attach(bendRange, "bendRange");
    bendRange.textFromValueFunction = [](double v) {
        return juce::String::fromUTF8("±") + juce::String(int(v));
    };
    bendRange.valueFromTextFunction = [](const juce::String& value) {
        return value.retainCharacters("0123456789").getDoubleValue();
    };
    bendRange.updateText();
    microEnabled.setTooltip("Enable microtonal generation. The genetic search chooses short passing notes "
                            "and resolves them into the phrase; the chord layer stays in 12-TET.");
    tuning.setTooltip("The microtonal colour available to the generator. Micro switches the feature on or "
                      "off; the algorithm chooses useful passing notes rather than retuning every note.");
    microOutput.setTooltip("Pitch bend: channel 1 for one melody voice. MPE: independent pitch per note "
                           "on channels 2-16. Internal preview needs no external setup.");
    bendRange.setTooltip(
        juce::String::fromUTF8("Set the receiving synth's pitch-bend range to this value. MPE uses ±48."));
    addAndMakeVisible(microInfo);
    addAndMakeVisible(openFullTuning);
    openFullTuning.setComponentID("open-full-tuning");
    openFullTuning.onClick = [this] {
        processor.setTunedSystem(true);
        refresh();
        showWorkflowPage(5);
    };
    microInfo.setFont(font(11));
    microInfo.setColour(juce::Label::textColourId, muted);
    for (int i = 0; i < 12; ++i) {
        variants[i] = std::make_unique<VariationButton>(i);
        addAndMakeVisible(*variants[i]);
        variants[i]->onClick = [this, i] {
            processor.selectClip(i);
            refresh();
        };
        variants[i]->onPin = [this, i] {
            processor.toggleFavourite(i);
            refresh();
        };
        variants[i]->onAudition = [this, i] {
            processor.selectClip(i);
            processor.startAudition();
            refresh();
        };
    }
    setResizable(true, true);
    setResizeLimits(870, 630, 2200, 1700);
    addAndMakeVisible(activity);
    activity.setComponentID("midi-activity");
    addAndMakeVisible(interfaceSizeButton);
    interfaceSizeButton.setComponentID("interface-size");
    interfaceSizeButton.onClick = [this] { showInterfaceSizeMenu(); };
    addAndMakeVisible(motion);
    motion.setToggleState(true, juce::dontSendNotification);
    motion.setTooltip(
        "Animate playback highlights, hover transitions and MIDI activity. Turn off for reduced motion.");
    for (int i = 0; i < int(knobs.size()); ++i) {
        knobs[i].getProperties().set("accentColour", int((i == 5   ? violet
                                                          : i == 4 ? gold
                                                          : i == 2 ? teal
                                                                   : accent)
                                                             .getARGB()));
        knobs[i].getProperties().set("displayValue", knobs[i].valueToProportionOfLength(knobs[i].getValue()));
    }
    evolve.setColour(juce::TextButton::textColourOffId, violet);
    addAndMakeVisible(interfaceLanguageButton);
    interfaceLanguageButton.onClick = [this] {
        storeInterfaceLanguage(processor.interfaceLanguageIndex() == 1 ? 0 : 1);
    };
    interfaceLanguageButton.setTooltip("Interface language for this editor. Automation names stay in English.");
    if (juce::SystemStats::getEnvironmentVariable("COMPOSER_DISABLE_UI_PREFS", {}).isEmpty()) {
        juce::PropertiesFile::Options options;
        options.applicationName = "GeneticComposer";
        options.filenameSuffix = ".settings";
        options.osxLibrarySubFolder = "Preferences";
        options.folderName = "Genetic Composer";
        options.storageFormat = juce::PropertiesFile::storeAsXML;
        preferences = std::make_unique<juce::PropertiesFile>(options);
        storeInterfaceLanguage(preferences->getIntValue("language", 0));
    } else
        applyInterfaceLanguage();
    setSize(1240, 900);
    if (preferences)
        setInterfaceZoom(float(preferences->getDoubleValue("interfaceZoom", 0.0)));
    updateMainPage();
    timerCallback();
    startTimerHz(60);
}
juce::String Editor::tr(const juce::String& english) const {
    return interfaceText(english, processor.interfaceLanguageIndex());
}
void Editor::storeInterfaceLanguage(int language) {
    processor.setInterfaceLanguage(language);
    if (preferences) {
        preferences->setValue("language", processor.interfaceLanguageIndex());
        preferences->saveIfNeeded();
    }
    if (guide)
        guide->setLanguage(processor.interfaceLanguageIndex());
    applyInterfaceLanguage();
    repaint();
}
void Editor::applyInterfaceLanguage() {
    const auto text = [this](juce::Button& button, const char* english) {
        button.setButtonText(tr(english));
    };
    const auto translateChoices = [this](juce::ComboBox& menu, const juce::StringArray& names) {
        const auto selectedId = menu.getSelectedId();
        for (int i = 0; i < names.size(); ++i)
            menu.changeItemText(i + 1, tr(names[i]));
        menu.setSelectedId(selectedId, juce::dontSendNotification);
    };
    translateChoices(scale, GeneticVSTComposerJUCEAudioProcessor::extendedScaleNames());
    translateChoices(bars, {"1 bar", "2 bars", "3 bars", "4 bars", "6 bars", "8 bars", "12 bars", "16 bars"});
    translateChoices(phraseType, {juce::String::fromUTF8("Riff ½ bar"), "Riff 1 bar", "Riff 2 bars", "Motif", "Melody"});
    translateChoices(mode, processor.parameters.getParameter("mode")->getAllValueStrings());
    translateChoices(quality, processor.parameters.getParameter("quality")->getAllValueStrings());
    harmony.changeItemText(1, tr("Scale only"));
    harmony.changeItemText(1000, tr("Custom chords..."));
    harmony.changeItemText(1001, tr("Chord composer..."));
    text(customSearch, "Custom budget");
    text(generate, "Generate melody bank");
    text(evolve, "Evolve selected");
    text(buildFamily, "Build family");
    buildFamily.setTooltip(tr("Use this riff as theme C and replace unpinned keys with related parts."));
    newRole.setTooltip(tr("Search again for this key only, with its matching bass."));
    constexpr const char* bassLabels[]{"Bass off", "Chord roots", "Bass from riff"};
    for (int i = 0; i < 3; ++i)
        familyBass.changeItemText(i + 1, tr(bassLabels[i]));
    familyBass.setSelectedItemIndex(int(processor.parameters.getRawParameterValue("familyBass")->load()),
                                    juce::dontSendNotification);
    text(panic, "Stop all");
    text(undo, "Undo");
    text(redo, "Redo");
    text(save, "Save as...");
    text(load, "Open...");
    save.setTooltip(tr("Save the complete bank as a named preset. Ctrl/Cmd+S updates the current preset."));
    load.setTooltip(tr("Open a .genetic bank file. Use Save as to add it to your presets."));
    preset.setTooltip(tr("Your saved banks and factory starting points. Each bank preset restores all variations, chords and settings."));
    text(import, "Import MIDI");
    text(exportBoth, "Melody + chords");
    text(exportFile, "Export...");
    text(melodyTab, "Melody");
    text(chordsTab, "Chords");
    systemSelector.changeItemText(2, tr("Other tunings..."));
    text(archiveSwap, "Swap");
    text(archiveDelete, "Delete");
    archiveNotice.setText(tr("This session also has variations from the previous version."), juce::dontSendNotification);
    archiveSwap.setTooltip(tr("Bring the earlier variations into the bank. The current ones take their place, and Undo reverses it."));
    archiveDelete.setTooltip(tr("Remove the earlier variations from this session. Undo brings them back."));
    composeTab.setButtonText(processor.interfaceLanguageIndex() == 1 ? "Komponuj" : "Compose");
    for (auto& variant : variants)
        if (variant) variant->setInterfaceLanguage(processor.interfaceLanguageIndex());
    text(withChords, "With chords");
    text(chordMidi, "Chord MIDI");
    text(snap, "Fit to scale");
    text(lockRhythm, "Keep rhythm");
    text(follow, "Follow DAW");
    text(monitor, "Internal sound");
    text(microEnabled, "Microtones");
    text(openFullTuning, "Compose in EDO or ratios");
    text(copyMelody, "Copy into this tuning");
    copyMelody.setTooltip(tr("Copy the selected phrase into the next free variation. Each pitch moves to the nearest allowed degree of this tuning. Timing, accents and locks carry over."));
    text(applyRatios, "Apply");
    text(applyDegrees, "Use degrees");
    tuningButton.setTooltip(tr("Tuning of the next generation. Open the starting points, a custom EDO, exact ratios and custom degrees."));
    octaves.setTooltip(tr("Pitch range of the next search, in octaves above the base pitch."));
    baseHz.setTooltip(tr("Frequency of degree 0. Existing phrases keep their own base pitch."));
    divisions.setTooltip(tr("Equal steps per octave of a custom EDO."));
    shownTuningLanguage = -1;
    shownTuningRevision = ~uint64_t{0};
    systemSelector.setTooltip(tr("Tuning system for the next generation. Existing phrases keep their own system."));
    text(quantiseSwitch, "Switch at loop");
    text(editNotes, "Edit notes");
    text(motion, "Motion");
    text(allTime, "Whole phrase");
    text(exportRange, "Export range...");
    text(simplify, "Simplify");
    text(movement, "More movement");
    text(answer, "Answer");
    text(resolve, "Resolve");
    text(previewAdjustment, "Preview change");
    const char* adjustmentNames[]{"Denser", "Sparser", "More syncopation", "Less syncopation",
                                   "More pitch movement", "Less pitch movement"};
    const int adjustmentChoice = std::max(1, phraseAdjustment.getSelectedId());
    for (int i = 0; i < 6; ++i)
        phraseAdjustment.changeItemText(i + 1, tr(adjustmentNames[i]));
    phraseAdjustment.setSelectedId(adjustmentChoice, juce::dontSendNotification);
    updateCharacterControls();
    text(applyHarmony, "Apply chords");
    text(clearHarmony, "Clear");
    text(importHarmony, "Import harmony MIDI");
    text(chordComposer, "Chord composer...");
    text(adaptMelody, "Adapt melody");
    text(importGroove, "Import groove MIDI");
    text(captureGroove, "Use selected");
    text(applyGroove, "Apply groove");
    text(arrange, "Preview arrangement");
    text(hostMeter, "Host");
    text(capturePhrase, "Capture phrase");
    text(finishCapture, "Finish capture");
    text(evolveEachLoop, "Each loop");
    arrangementForm.clear(juce::dontSendNotification);
    const char* forms[]{"A A' B A''", "AAAB", "ABAC", "Call / Response"};
    for (int i = 0; i < 4; ++i)
        arrangementForm.addItem(tr(forms[i]), i + 1);
    arrangementForm.setSelectedId(processor.arrangementFormIndex() + 1, juce::dontSendNotification);
    text(combine, "Preview combination");
    text(applyDraft, "Keep preview");
    text(discardDraft, "Discard");
    text(captureA, "Capture A");
    text(clearA, "Clear A");
    microInfo.setText(tr("Internal preview needs no MIDI setup. For an external instrument, match Pitch bend or MPE and the bend range."),
                      juce::dontSendNotification);
    workflowMenu.clear(juce::dontSendNotification);
    const char* tools[]{"Phrase tools...", "Edit region", "Chord text", "Groove", "Arrange", "Combine", "Tuning / MIDI", "Live / MIDI"};
    for (int i = 0; i < 8; ++i) workflowMenu.addItem(tr(tools[i]), i + 1);
    workflowMenu.setSelectedId(workflowPage == 7 ? 8 : workflowPage + 2, juce::dontSendNotification);
    addLayer.clear(juce::dontSendNotification);
    for (int i = 1; i < 4; ++i)
        addLayer.addItem(tr(trackNames[i]), i);
    addLayer.addSeparator();
    addLayer.addItem(tr("Simple chord roots"), 4);
    addLayer.setTooltip(tr("Generate a part to fit the other tracks in this variation."));
    updateBassMenu();
    for (int i = 0; i < 4; ++i) {
        const auto name = tr(trackNames[i]);
        trackButtons[i].setButtonText(name);
        trackMutes[i].setTitle(tr("Mute") + " / " + name);
        trackMutes[i].setTooltip(trackMutes[i].getTitle());
        trackSolos[i].setTitle(tr("Solo") + " / " + name);
        trackSolos[i].setTooltip(trackSolos[i].getTitle());
    }
    text(removeLayer, "Remove part");
    regenerateLayer.setTooltip(tr("Generate another take of this part against the other tracks."));
    interfaceLanguageButton.setButtonText(processor.interfaceLanguageIndex() == 1 ? "PL" : "EN");
    interfaceSizeButton.setTooltip(tr("Interface size. Choose a zoom level or fit the editor to this screen."));
    preset.setButtonText(processor.bankPresetName().isNotEmpty() ? processor.bankPresetName() : tr("Bank presets..."));
    searchDetails.setButtonText(tr("Options"));
    grouping.setTextWhenNothingSelected(tr("Patterns..."));
    exportFile.setTooltip(tr("Export the arrangement. Drag the piano roll for the selected part."));
    explainScore.setButtonText(tr(explainingScore ? "Show statistics" : "Explain score"));
    shownLanguage = processor.interfaceLanguageIndex();
    shownRevision = ~uint64_t{0};
    shownSearchSerial = ~uint64_t{0};
    shownStatusSerial = 0;
    roll.setInterfaceLanguage(shownLanguage);
}
float Editor::layoutZoom() const noexcept {
    const float requested = preferredZoom > 0 ? preferredZoom : 1.75f;
    return std::max(0.1f, std::min(requested, std::min(getWidth() / 1180.0f, getHeight() / 900.0f)));
}
void Editor::setInterfaceZoom(float choice) {
    preferredZoom = choice <= 0 ? 0.0f : juce::jlimit(0.7f, 1.75f, choice);
    const auto* display = juce::Desktop::getInstance().getDisplays().getDisplayForRect(getScreenBounds());
    const auto area = display ? display->userBounds.toNearestInt() : juce::Rectangle<int>(0, 0, 1280, 800);
    const auto size = fittedEditorSize(area, preferredZoom > 0 ? preferredZoom : 1.75f);
    setSize(size.x, size.y);
    if (preferences)
        preferences->setValue("interfaceZoom", double(preferredZoom));
    resized();
    repaint();
}
void Editor::showInterfaceSizeMenu() {
    juce::PopupMenu menu;
    menu.addItem(1, tr("Fit screen"), true, preferredZoom == 0);
    const float choices[]{0.75f, 1.0f, 1.25f, 1.5f, 1.75f};
    for (int i = 0; i < 5; ++i)
        menu.addItem(i + 2, juce::String(juce::roundToInt(choices[i] * 100)) + "%", true,
                     preferredZoom == choices[i]);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&interfaceSizeButton),
                      [safe = juce::Component::SafePointer<Editor>(this)](int selected) {
        if (!safe || selected == 0)
            return;
        const float scales[]{0.75f, 1.0f, 1.25f, 1.5f, 1.75f};
        safe->setInterfaceZoom(selected == 1 ? 0.0f : scales[selected - 2]);
    });
}
GeneticVSTComposerJUCEAudioProcessorEditor::~GeneticVSTComposerJUCEAudioProcessorEditor() {
    stopTimer();
    processor.soloPhraseBass(false);
    chordPanel.reset();
    microPanel.reset();
    compositionPanel.reset();
    presetDialog.reset();
    chooser.reset();
    setLookAndFeel(nullptr);
    for (auto& file : dragFiles)
        file.deleteFile();
}
void Editor::label(juce::Graphics& g, const juce::String& s, juce::Rectangle<int> r, bool heading) {
    g.setColour(heading ? text : muted);
    g.setFont(font(heading ? 11 : 12, heading));
    g.drawText(tr(s), r, juce::Justification::centredLeft);
}
void Editor::paint(juce::Graphics& g) {
    g.fillAll(background);
    const float zoom = layoutZoom();
    g.addTransform(juce::AffineTransform::scale(zoom));
    const int w = int(getWidth() / zoom), h = int(getHeight() / zoom);
    g.setGradientFill(juce::ColourGradient(background.brighter(0.03f), 0, 0, background.darker(0.2f),
                                           float(w), float(h), false));
    g.fillRect(0, 0, w, h);
    g.setGradientFill(juce::ColourGradient(violet.withAlpha(0.045f), float(w) * 0.45f, 0,
                                           violet.withAlpha(0.0f), float(w) * 0.45f, 450, true));
    g.fillRect(0, 0, w, h);
    auto panelSurface = [&](juce::Rectangle<float> bounds) {
        g.setColour(juce::Colours::black.withAlpha(0.17f));
        g.fillRoundedRectangle(bounds.translated(0, 3), 12);
        g.setGradientFill(juce::ColourGradient(panel.brighter(0.02f), bounds.getTopLeft(),
                                               panel.darker(0.08f), bounds.getBottomLeft(), false));
        g.fillRoundedRectangle(bounds, 12);
        g.setColour(line.withAlpha(0.5f));
        g.drawRoundedRectangle(bounds.reduced(0.5f), 12, 1);
        g.setColour(juce::Colours::white.withAlpha(0.025f));
        g.drawLine(bounds.getX() + 13, bounds.getY() + 1, bounds.getRight() - 13, bounds.getY() + 1);
    };
    if ((!chordPage && !microPage && !compositionPage)) {
        panelSurface({20, 92, 262, 300});
        panelSurface({20, 404, 262, float(h - 446)});
        panelSurface({296, 92, float(w - 308), 438});
    }
    g.setColour(line.withAlpha(0.65f));
    g.drawHorizontalLine(71, 20, float(w - 20));
    g.drawHorizontalLine(h - 64, 0, float(w));
    // A small, code-drawn double helix: the visual identity belongs to the instrument.
    for (int i = 0; i < 7; ++i) {
        const float y = 22 + i * 4.7f, x = 38 + std::sin(float(i * 0.8 + motionPhase)) * 11;
        g.setColour(teal.withAlpha(0.28f + onsetPulse * 0.22f));
        g.drawLine(x, y, 76 - x, y, 1);
        g.setColour(accent);
        g.fillEllipse(x - 2, y - 2, 4, 4);
        g.setColour(teal);
        g.fillEllipse(76 - x - 2, y - 2, 4, 4);
    }
    g.setColour(text);
    g.setFont(font(26, true));
    g.drawText("GENETIC", 70, 14, 200, 34, juce::Justification::centredLeft);
    g.setFont(font(10));
    g.setColour(muted);
    g.drawText("M I D I   C O M P O S E R", 72, 45, 200, 16, juce::Justification::centredLeft);
    if (chordPage || microPage || compositionPage) {
        label(g, "Reverb", {592, h - 53, 48, 22});
        label(g, "BPM", {730, h - 53, 34, 22});
        label(g, "Level", {844, h - 53, 34, 22});
        return;
    }
    label(g, "COMPOSITION", {36, 105, 95, 18}, true);
    label(g, tunedPage ? "Tonic" : "Root", {36, 131, 62, 16});
    label(g, "Scale", {108, 131, 168, 16});
    if (selectedTrack == 0) {
        label(g, "Length", {36, 188, 74, 16});
        label(g, "Grid", {118, 188, 66, 16});
        label(g, "Meter", {192, 188, 74, 16});
        label(g, "Grouping", {36, 236, 170, 16});
        label(g, "Phrase type", {36, 286, 100, 16});
        if (mode.isVisible())
            label(g, "Source mode", {146, 286, 120, 16});
    } else {
        label(g, "Melody loop", {36, 192, 230, 20}, true);
        const auto value = [&](const char* title, const juce::String& content, int x, int y, int width) {
            label(g, title, {x, y, width, 16});
            g.setFont(font(16, true));
            g.setColour(text);
            g.drawFittedText(content, x, y + 17, width, 22, juce::Justification::centredLeft, 1);
        };
        value("Meter", inheritedMeter, 36, 222, 84);
        value("Grouping", inheritedGrouping, 136, 222, 132);
        value("Length in bars", inheritedBars, 36, 276, 96);
        value("Grid", inheritedGrid, 136, 276, 132);
    }
    label(g, tunedPage ? juce::String("Melody and harmony rules")
                       : shownHarmony.isNotEmpty() ? "Using sequence from Chords" : "Harmony preset / or open Chords",
          {36, 340, 230, 16});
    label(g, searchOpen ? "Generation settings" : "CHARACTER", {36, 408, 230, 16}, true);
    const juce::String names[]{"Density", "Rests", "Syncopation", "Pitch movement", "Tension", "Change amount",
                               "Pitch variety", "Rhythmic variety", "Brightness bias", "Energy macro", "Surprise macro"};
    for (int i = 0; i < int(knobs.size()); ++i) {
        if (!knobs[size_t(i)].isVisible())
            continue;
        const int position = i < 6 ? i : i - 6;
        g.setFont(font(10));
        g.setColour(muted);
        g.drawFittedText(tr(names[i]), 36 + (position % 3) * 79, 486 + (position / 3) * 76, 72, 16,
                         juce::Justification::centred, 1);
    }
    if (consonance.isVisible()) {
        g.setFont(font(10));
        g.setColour(muted);
        g.drawFittedText(tr("Consonance"), 115, 562, 72, 16, juce::Justification::centred, 1);
    }
    if (searchOpen) {
        label(g, "Quality", {36, 444, 84, 22});
        label(g, "Population", {36, 516, 100, 24});
        label(g, "Generations", {36, 552, 100, 24});
        label(g, "Crossover", {36, 588, 100, 24});
    } else if (tunedPage) {
        label(g, "Octaves", {36, 658, 104, 16});
        label(g, "Base pitch / Hz", {158, 658, 108, 16});
    } else if (selectedTrack != 1) {
        label(g, "Low note", {36, 658, 104, 16});
        label(g, "High note", {158, 658, 108, 16});
    }
    const int mainX = 304, mainW = w - mainX - 20;
    if (workflowPage >= 0)
        panelSurface({float(mainX), 570, float(mainW), 102});
    if (workflowPage == 7) {
        label(g, "Swing", {mainX + 10, 636, 40, 26});
        label(g, "Gate", {mainX + 172, 636, 40, 26});
        label(g, "Humanize", {mainX + 320, 636, 62, 26});
    }
    if (workflowPage == 2) {
        label(g, "Timing", {mainX + 12, 638, 46, 26});
        label(g, "Velocity", {mainX + 244, 638, 54, 26});
    }
    if (workflowPage == 3) {
        const char* parts[]{"A / original", "A' / develop", "B / answer", "A'' / ending"};
        const int partWidth = (mainW - 40) / 4;
        for (int i = 0; i < 4; ++i) {
            auto cell = juce::Rectangle<int>(mainX + 12 + i * (partWidth + 4), 603, partWidth, 28);
            g.setColour(i == 0 ? accent.withAlpha(0.15f) : surface);
            g.fillRoundedRectangle(cell.toFloat(), 4);
            g.setColour(i == 0 ? accent : text);
            g.setFont(font(12, true));
            g.drawText(tr(parts[i]), cell, juce::Justification::centred);
        }
    }
    if (workflowPage == 4) {
        const int width = (mainW - 48) / 3;
        label(g, "Rhythm", {mainX + 12, 595, width, 16});
        label(g, "Pitches", {mainX + 24 + width, 595, width, 16});
        label(g, "Accents", {mainX + 36 + width * 2, 595, width, 16});
    }
    if (workflowPage == 5 && tunedPage) {
        label(g, "Tuning", {mainX + 12, 602, 72, 28});
        label(g, "Degrees", {mainX + 12, 638, 72, 28});
    } else if (workflowPage == 5) {
        label(g, "Palette", {mainX + 12, 602, 72, 28});
        label(g, "Bend", {mainX + 622, 602, 40, 28});
    }
    label(g, "VARIATIONS", {mainX, workflowPage < 0 ? 551 : 682, 146, 20}, true);
    g.setColour(muted);
    g.setFont(font(11));

    label(g, "Reverb", {592, h - 53, 48, 22});
    label(g, "BPM", {730, h - 53, 34, 22});
    label(g, "Level", {844, h - 53, 34, 22});
    if (processor.isGenerating()) {
        g.setColour(line);
        g.fillRoundedRectangle(36, 743, 230, 3, 1.5f);
        g.setColour(accent);
        g.fillRoundedRectangle(36, 743, 230 * processor.generationProgress(), 3, 1.5f);
    }
}
void Editor::resized() {
    const float zoom = layoutZoom();
    const int w = int(getWidth() / zoom), h = int(getHeight() / zoom), x = 304, mw = w - x - 20;
    melodyTab.setBounds(276, 23, 82, 32);
    chordsTab.setBounds(363, 23, 82, 32);
    composeTab.setBounds(450, 23, 82, 32);
    systemSelector.setBounds(537, 24, 110, 30);
    archiveNotice.setBounds(276, 58, std::max(120, w - 276 - 200), 24);
    archiveSwap.setBounds(w - 190, 58, 82, 24);
    archiveDelete.setBounds(w - 102, 58, 82, 24);
    activity.setBounds(20, h - 58, 224, 34);
    preset.setBounds(w - 532, 25, 170, 30);
    undo.setBounds(w - 350, 25, 54, 30);
    redo.setBounds(w - 290, 25, 54, 30);
    load.setBounds(w - 224, 25, 82, 30);
    save.setBounds(w - 136, 25, 82, 30);
    help.setBounds(w - 44, 25, 24, 30);
    interfaceLanguageButton.setBounds(164, 25, 36, 30);
    interfaceSizeButton.setBounds(205, 25, 64, 30);
    interfaceSizeButton.setButtonText("UI " + juce::String(juce::roundToInt(zoom * 100)) + "%");
    root.setBounds(36, 151, 62, 30);
    scale.setBounds(108, 151, 168, 30);
    bars.setBounds(36, 208, 74, 30);
    grid.setBounds(118, 208, 66, 30);
    meter.setBounds(192, 208, 74, 30);
    grouping.setBounds(36, 254, 88, 26);
    groupingEntry.setBounds(130, 254, 64, 26);
    hostMeter.setBounds(200, 254, 76, 26);
    phraseType.setBounds(36, 304, mode.isVisible() ? 100 : 230, 30);
    mode.setBounds(146, 304, 120, 30);
    harmony.setBounds(36, 358, 230, 30);
    for (int i = 0; i < int(knobs.size()); ++i) {
        const int position = i < 6 ? i : i - 6;
        knobs[i].setBounds(36 + (position % 3) * 79, 426 + (position / 3) * 76, 72, 60);
    }
    characterControls.setBounds(36, 590, 230, 26);
    characterHint.setBounds(32, 620, 238, 36);
    low.setBounds(32, 679, 116, 24);
    high.setBounds(154, 679, 116, 24);
    quality.setBounds(124, 440, 142, 30);
    const int bankY = workflowPage < 0 ? 546 : 677;
    buildFamily.setBounds(x + 136, bankY, 142, 28);
    newRole.setBounds(x + 286, bankY, 158, 28);
    familyBass.setBounds(w - 176, bankY, 152, 28);
    generate.setBounds(36, 748, 154, 32);
    regenerateLayer.setBounds(generate.getBounds());
    evolve.setBounds(36, 788, 230, 28);
    searchDetails.setBounds(196, 748, 70, 32);
    phraseTitle.setBounds(x, 96, 320, 32);
    phraseInfo.setBounds(x + 330, 100, mw - 330, 26);
    applyDraft.setBounds(w - 240, 98, 132, 28);
    discardDraft.setBounds(w - 100, 98, 80, 28);
    int toolsX = x + 12;
    for (auto* button : std::initializer_list<juce::Component*>{&captureA, &compare, &clearA, &quantiseSwitch,
                                                               &evolveEachLoop, &capturePhrase, &finishCapture}) {
        if (!button->isVisible()) continue;
        const int width = button == &captureA ? 76 : button == &compare || button == &clearA ? 68 :
                          button == &evolveEachLoop ? 84 : 106;
        button->setBounds(toolsX, 600, width, 28);
        toolsX += width + 5;
    }
    playbackInfo.setBounds(x + 190, 498, mw - 372, 26);
    int tabX = x;
    const bool showMix = tracksPresent[1] || tracksPresent[2] || tracksPresent[3] ||
                         trackMuted[0] || processor.soloedPhraseLayer() == 0;
    for (int i = 0; i < 4; ++i) {
        if (!tracksPresent[i])
            continue;
        trackButtons[i].setBounds(tabX, 137, 72, 30);
        tabX += 74;
        if (showMix) {
            trackMutes[i].setBounds(tabX, 137, 32, 30);
            trackSolos[i].setBounds(tabX + 34, 137, 32, 30);
            tabX += 68;
        }
        tabX += 10;
    }
    addLayer.setBounds(tabX, 137, 157, 30);
    roll.setBounds(x, 175, mw, 269);
    play.setBounds(x, 456, 70, 32);
    int actionX = x + 80;
    if (bassStyle.isVisible()) {
        bassStyle.setBounds(actionX, 456, 138, 32);
        actionX += 144;
    }
    if (selectedTrack > 0) {
        removeLayer.setBounds(actionX, 456, 103, 32);
        actionX += 109;
    }
    withChords.setBounds(actionX, 456, 100, 32);
    if (withChords.isVisible())
        actionX += 104;
    editNotes.setBounds(actionX, 456, 102, 32);
    import.setBounds(w - 234, 456, 108, 32);
    exportFile.setBounds(w - 120, 456, 100, 32);
    workflowMenu.setBounds(x, 497, 178, 28);
    tempoInfo.setBounds(w - 185, 498, 165, 26);
    allTime.setBounds(w - 160, 496, 140, 28);
    chordMidi.setBounds(x + 490, 636, 100, 26);
    snap.setBounds(x + 590, 636, 114, 26);
    swing.setBounds(x + 50, 636, 112, 26);
    gate.setBounds(x + 211, 636, 100, 26);
    humanize.setBounds(x + 383, 636, 100, 26);
    lockRhythm.setBounds(x + 10, 540, 130, 26);
    exportBoth.setBounds(w - 179, 540, 159, 26);
    workflowInfo.setBounds(x + 12, 573, mw - 24, 24);
    regionInfo.setBounds(x + 12, 602, 168, 28);
    phraseAdjustment.setBounds(x + 188, 602, 196, 28);
    previewAdjustment.setBounds(x + 392, 602, 142, 28);
    exportRange.setBounds(w - 164, 602, 132, 28);
    const int regionWidth = (mw - 48) / 4;
    std::array<juce::TextButton*, 4> actions{&simplify, &movement, &answer, &resolve};
    for (int i = 0; i < 4; ++i)
        actions[i]->setBounds(x + 12 + i * (regionWidth + 8), 638, regionWidth, 28);
    chordText.setBounds(x + 12, 602, mw - 24, 28);
    applyHarmony.setBounds(x + 12, 638, 118, 28);
    clearHarmony.setBounds(x + 138, 638, 66, 28);
    importHarmony.setBounds(x + 212, 638, 188, 28);
    adaptMelody.setBounds(x + 408, 638, 208, 28);
    chordComposer.setBounds(x + 624, 638, mw - 636, 28);
    importGroove.setBounds(x + 12, 602, 174, 28);
    captureGroove.setBounds(x + 194, 602, 124, 28);
    grooveTiming.setBounds(x + 60, 638, 174, 26);
    grooveVelocity.setBounds(x + 300, 638, 174, 26);
    applyGroove.setBounds(w - 160, 638, 128, 28);
    arrange.setBounds(x + 12, 638, 168, 28);
    arrangementForm.setBounds(x + 188, 638, 196, 28);
    const int sourceWidth = (mw - 48) / 3;
    rhythmSource.setBounds(x + 12, 612, sourceWidth, 26);
    pitchSource.setBounds(x + 24 + sourceWidth, 612, sourceWidth, 26);
    accentSource.setBounds(x + 36 + 2 * sourceWidth, 612, sourceWidth, 26);
    combine.setBounds(x + 12, 642, 186, 26);
    microEnabled.setBounds(138, 99, 128, 30);
    tuning.setBounds(x + 88, 602, 312, 28);
    microOutput.setBounds(x + 410, 602, 202, 28);
    bendRange.setBounds(x + 666, 603, mw - 678, 26);
    microInfo.setBounds(x + 12, 636, mw - 238, 31);
    openFullTuning.setBounds(x + mw - 214, 638, 202, 26);
    tuningButton.setBounds(138, 99, 128, 30);
    tonicBox.setBounds(36, 151, 62, 30);
    scaleBox.setBounds(108, 151, 168, 30);
    pitchRule.setBounds(36, 358, 230, 30);
    consonance.setBounds(115, 502, 72, 60);
    octaves.setBounds(32, 679, 116, 24);
    baseHz.setBounds(154, 679, 116, 24);
    copyMelody.setBounds(x + 136, bankY, 196, 28);
    tuningPreset.setBounds(x + 88, 602, 220, 28);
    divisions.setBounds(x + 316, 603, 180, 26);
    ratiosEntry.setBounds(x + 316, 602, 240, 28);
    applyRatios.setBounds(x + 562, 602, 74, 28);
    degreeEntry.setBounds(x + 88, 638, 220, 28);
    applyDegrees.setBounds(x + 316, 638, 110, 28);
    if (tunedPage)
        microOutput.setBounds(x + mw - 214, 602, 202, 28);
    customSearch.setBounds(36, 480, 230, 28);
    searchPopulation.setBounds(142, 514, 124, 28);
    searchGenerations.setBounds(142, 550, 124, 28);
    crossover.setBounds(142, 586, 124, 28);
    searchInfo.setBounds(36, 620, 230, 70);
    explainScore.setBounds(36, 697, 230, 27);
    const int gap = 8, cardW = (mw - 5 * gap) / 6, cardTop = bankY + 35;
    const int cardH = (h - 64 - cardTop - 20) / 2;
    for (int i = 0; i < 12; ++i)
        variants[i]->setBounds(x + (i % 6) * (cardW + gap), cardTop + (i / 6) * (cardH + 8), cardW, cardH);
    auditionSound.setBounds(256, h - 54, 108, 30);
    monitor.setBounds(368, h - 54, 112, 30);
    follow.setBounds(484, h - 54, 104, 30);
    auditionReverb.setBounds(640, h - 53, 84, 26);
    tempo.setBounds(768, h - 53, 70, 26);
    hostTempoReadout.setBounds(tempo.getBounds());
    volume.setBounds(880, h - 53, 78, 26);
    panic.setBounds(w - 208, h - 54, 86, 30);
    motion.setBounds(w - 116, h - 54, 96, 30);
    status.setBounds(20, h - 22, w - 40, 19);
    if (chordPanel)
        chordPanel->setBounds(20, 84, w - 40, h - 154);
    if (microPanel)
        microPanel->setBounds(20, 84, w - 40, h - 154);
    if (compositionPanel)
        compositionPanel->setBounds(20, 84, w - 40, h - 154);
    if (presetDialog)
        presetDialog->setBounds(0, 0, w, h);
    if (guide)
        guide->setBounds(0, 0, w, h);
    for (auto* child : getChildren())
        if (dynamic_cast<juce::ResizableCornerComponent*>(child) == nullptr &&
            dynamic_cast<juce::ResizableBorderComponent*>(child) == nullptr)
            child->setTransform(juce::AffineTransform::scale(zoom));
}
void Editor::applyGroupingText(const juce::String& text) {
    const auto trimmed = text.trim();
    if (trimmed == processor.groupingText())
        return;
    if (auto result = processor.setGroupingText(trimmed); result.failed()) {
        processor.setStatus(result.getErrorMessage());
        groupingEntry.setText(processor.groupingText(), false);
    }
    refresh();
}
void Editor::report(const juce::Result& result) {
    if (result.failed())
        processor.setStatus(result.getErrorMessage());
    refresh();
}
void Editor::showWorkflowPage(int page) {
    if (chordPage || microPage || compositionPage)
        showMelodyComposer();
    if (page == 6) { showSearch(true); return; }
    if (page >= 0) {
        selectedTrack = 0;
        pendingTrack = 0;
    }
    workflowPage = juce::jlimit(-1, 7, page);
    workflowMenu.setSelectedId(workflowPage == 7 ? 8 : workflowPage + 2, juce::dontSendNotification);
    refresh();
    updateWorkflow();
    resized();
    repaint();
}
void Editor::showSearch(bool open) {
    searchOpen = open;
    shownSearchPage = -1;
    updateWorkflow();
    refresh();
    resized();
    repaint();
}
void Editor::showGuide() {
    if (!guide) {
        guide = std::make_unique<ComposerGuide>();
        guide->onClose = [this] {
            guide->setVisible(false);
            grabKeyboardFocus();
        };
        guide->onLanguage = [this](int language) { storeInterfaceLanguage(language); };
        addChildComponent(*guide);
    }
    guide->setLanguage(processor.interfaceLanguageIndex());
    if (compositionPage)
        guide->showChapter(12);
    else if (microPage)
        guide->showChapter(9);
    guide->setVisible(true);
    guide->toFront(true);
    resized();
}
void Editor::showChordComposer() {
    processor.soloPhraseBass(false);
    compositionPage = false;
    microPage = false;
    processor.setMicrotonalMode(false);
    chordPage = true;
    if (!chordPanel) {
        chordPanel = std::make_unique<ChordComposerPanel>(processor);
        chordPanel->onShowHelp = [this] {
            showGuide();
            guide->showChapter(11);
        };
        chordPanel->onShowMelody = [this] { showMelodyComposer(); };
        addChildComponent(*chordPanel);
    }
    chordPanel->refreshDisplay();
    updateMainPage();
    resized();
    repaint();
}
void Editor::showMelodyComposer() {
    // A duet started on the Chords page keeps playing; the main Play button stops it.
    compositionPage = false;
    microPage = false;
    chordPage = false;
    shownSlot = -1;
    updateMainPage();
    resized();
    repaint();
}
void Editor::showMicrotonalChords() {
    processor.soloPhraseBass(false);
    compositionPage = false;
    chordPage = false;
    microPage = true;
    if (!microPanel) {
        microPanel = std::make_unique<MicrotonalChordPanel>(processor);
        addChildComponent(*microPanel);
    }
    microPanel->refreshDisplay();
    updateMainPage();
    resized();
    repaint();
}
void Editor::chooseSystem() {
    const int id = systemSelector.getSelectedId();
    if (id > 100) {
        const auto current = processor.microtonalTuning();
        const auto next = pitch::edo(id - 100);
        if (!pitch::sameTuning(current, next)) {
            auto settings = processor.microtonalSettings();
            retune(settings, next);
            if (auto result = processor.setMicrotonalSettings(settings); result.failed()) {
                status.setText(tr(result.getErrorMessage()), juce::dontSendNotification);
                updateSystemControls();
                return;
            }
        }
    }
    if (id == 0)
        return; // The shown name of a tuning outside the list.
    const bool tuned = id != 1;
    processor.setTunedSystem(tuned);
    // The pages stay; the module of the new system provides them. Compose exists in 12-TET only.
    if (chordPage || microPage) {
        if (tuned)
            showMicrotonalChords();
        else
            showChordComposer();
    } else if (compositionPage && tuned) {
        showMelodyComposer();
    }
    refresh();
    // Other tunings: the starting points, a custom EDO and exact ratios.
    if (id == 2 && !microPage)
        showWorkflowPage(5);
    updateSystemControls();
}
void Editor::updateSystemControls() {
    const bool tuned = processor.isTunedSystem();
    if (tuned) {
        const auto tuning = processor.microtonalTuning();
        const int id = tuning.rational ? 0 : 100 + tuning.divisions;
        if (id != 0 && systemSelector.indexOfItemId(id) >= 0) {
            if (systemSelector.getSelectedId() != id)
                systemSelector.setSelectedId(id, juce::dontSendNotification);
        } else {
            composer::Clip shown;
            shown.tuning = tuning;
            const auto name = systemName(shown);
            if (systemSelector.getText() != name)
                systemSelector.setText(name, juce::dontSendNotification);
        }
    } else if (systemSelector.getSelectedId() != 1) {
        systemSelector.setSelectedId(1, juce::dontSendNotification);
    }
    composeTab.setEnabled(!tuned);
    composeTab.setTooltip(tr(tuned ? "Available in 12-TET."
                                   : "Develop a motif, compare ideas and build independent sections with MIDI context."));
    const bool archived = processor.hasArchivedBank();
    for (auto* part : std::initializer_list<juce::Component*>{&archiveNotice, &archiveSwap, &archiveDelete})
        part->setVisible(archived);
}
void Editor::showCompositionWorkspace() {
    processor.soloPhraseBass(false);
    chordPage = false;
    microPage = false;
    compositionPage = true;
    processor.setMicrotonalMode(false);
    if (!compositionPanel) {
        compositionPanel = std::make_unique<CompositionPanel>(processor);
        compositionPanel->onShowMelody = [this] { showMelodyComposer(); };
        addChildComponent(*compositionPanel);
    }
    compositionPanel->refreshDisplay();
    updateMainPage();
    resized();
    repaint();
}
void Editor::updateMainPage() {
    for (auto* child : getChildren()) {
        const bool global = child == &melodyTab || child == &chordsTab || child == &systemSelector || child == &composeTab ||
                            child == &activity || child == &preset || child == &undo || child == &redo ||
                            child == &load || child == &save || child == &help || child == &auditionSound ||
                            child == &monitor || child == &follow || child == &tempo || child == &volume ||
                            child == &panic || child == &motion || child == &interfaceLanguageButton ||
                            child == &interfaceSizeButton || child == &status || child == &auditionReverb;
        if (child == &hostTempoReadout || child == presetDialog.get() || child == chordPanel.get() || child == microPanel.get() || child == compositionPanel.get() || child == guide.get() ||
            child == &archiveNotice || child == &archiveSwap || child == &archiveDelete ||
            dynamic_cast<juce::ResizableCornerComponent*>(child) != nullptr ||
            dynamic_cast<juce::ResizableBorderComponent*>(child) != nullptr)
            continue;
        child->setVisible(global || (!chordPage && !microPage && !compositionPage));
    }
    if (chordPanel)
        chordPanel->setVisible(chordPage);
    if (microPanel)
        microPanel->setVisible(microPage);
    if (compositionPanel)
        compositionPanel->setVisible(compositionPage);
    composeTab.setColour(juce::TextButton::buttonColourId, compositionPage ? palette::teal : palette::surface);
    composeTab.setColour(juce::TextButton::textColourOffId, compositionPage ? palette::background : palette::muted);
    updateSystemControls();
    const bool melodyPage = !chordPage && !microPage && !compositionPage, chordsShown = chordPage || microPage;
    melodyTab.setColour(juce::TextButton::buttonColourId, melodyPage ? palette::teal : palette::surface);
    melodyTab.setColour(juce::TextButton::textColourOffId, melodyPage ? palette::background : palette::muted);
    chordsTab.setColour(juce::TextButton::buttonColourId, chordsShown ? palette::teal : palette::surface);
    chordsTab.setColour(juce::TextButton::textColourOffId, chordsShown ? palette::background : palette::muted);
    if ((!chordPage && !microPage && !compositionPage)) {
        updateWorkflow();
        refresh();
    }
}
void Editor::updateWorkflow() {
    const bool melody = !chordPage && !microPage && !compositionPage;
    const bool performance = melody && workflowPage == 7;
    for (auto* c : std::initializer_list<juce::Component*>{&captureA, &quantiseSwitch, &evolveEachLoop,
             &capturePhrase, &swing, &gate, &humanize, &chordMidi, &snap})
        c->setVisible(performance);
    workflowInfo.setVisible(melody && workflowPage >= 0);
    lockRhythm.setVisible(melody && workflowPage == 0);
    exportBoth.setVisible(melody && workflowPage == 1);
    searchDetails.setToggleState(searchOpen, juce::dontSendNotification);
    for (auto* c : std::initializer_list<juce::Component*>{&characterHint, &characterControls, &low, &high})
        c->setVisible(melody && !searchOpen);
    for (auto* component : std::initializer_list<juce::Component*>{&regionInfo, &simplify, &movement, &answer, &resolve,
                                                                  &phraseAdjustment, &previewAdjustment})
        component->setVisible((!chordPage && !microPage && !compositionPage) && workflowPage == 0);
    for (auto* component : std::initializer_list<juce::Component*>{&chordText, &applyHarmony, &clearHarmony,
                                                                   &importHarmony, &chordComposer, &adaptMelody})
        component->setVisible((!chordPage && !microPage && !compositionPage) && workflowPage == 1);
    for (auto* component : std::initializer_list<juce::Component*>{
             &importGroove, &captureGroove, &grooveTiming, &grooveVelocity, &applyGroove})
        component->setVisible((!chordPage && !microPage && !compositionPage) && workflowPage == 2);
    arrange.setVisible((!chordPage && !microPage && !compositionPage) && workflowPage == 3);
    arrangementForm.setVisible((!chordPage && !microPage && !compositionPage) && workflowPage == 3);
    for (auto* component :
         std::initializer_list<juce::Component*>{&rhythmSource, &pitchSource, &accentSource, &combine})
        component->setVisible((!chordPage && !microPage && !compositionPage) && workflowPage == 4);
    microEnabled.setVisible((!chordPage && !microPage && !compositionPage));
    for (auto* component : std::initializer_list<juce::Component*>{&tuning, &microOutput,
                                                                   &bendRange, &microInfo, &openFullTuning})
        component->setVisible((!chordPage && !microPage && !compositionPage) && workflowPage == 5);
    for (auto* component : std::initializer_list<juce::Component*>{
             &quality, &customSearch, &searchPopulation, &searchGenerations, &crossover, &searchInfo, &explainScore})
        component->setVisible((!chordPage && !microPage && !compositionPage) && searchOpen);
    const char* descriptions[]{
        "Drag the bar ruler to loop and edit a section. Double-click the ruler to return to the whole phrase.",
        "Enter chord:beats, e.g. Cm:4 Fm:2 G7:2, or open Chord composer to generate and export voiced "
        "chords.",
        "Import a reference or capture a variation, then apply its timing and accents.",
        "Turn the selected motif into four sections. Audition the preview before keeping it.",
        "Choose the sources below. Notes are matched by relative phrase position.",
        "",
        "",
        "Compare takes, capture MIDI or change how phrases respond while playing."};
    // Region shaping and the arrangement belong to 12-TET; they explain themselves for another tuning.
    if (workflowPage >= 0)
        workflowInfo.setText(workflowPage == 5 ? (tunedPage ? tuningDescription(processor.microtonalSettings())
                                                            : microDescription())
                             : !westernPhrase && workflowPage == 0
                                 ? tr("Shaping a region works in 12-TET. Loop selection, range export and Keep "
                                      "rhythm work in every tuning.")
                             : !westernPhrase && workflowPage == 3
                                 ? tr("Available in 12-TET. This phrase uses another tuning system.")
                             : tunedPage && workflowPage == 7
                                 ? tr("Compare takes or capture MIDI. Keys 48-59 choose variations; from key 60 each "
                                      "key moves the phrase one step of its tuning, and capture reads key 60 + k as "
                                      "degree k.")
                                 : tr(descriptions[workflowPage]),
                             juce::dontSendNotification);
    updateSelectionControls();
    updatePitchControls();
}
void Editor::updateCharacterControls() {
    const bool visible = !chordPage && !microPage && !compositionPage;
    for (int i = 0; i < int(knobs.size()); ++i)
        knobs[size_t(i)].setVisible(visible && !searchOpen && (i == 5 || (advancedCharacter ? i >= 6 : i < 5)));
    if (selectedTrack > 0)
        knobs[5].setVisible(false);
    const int modeIndex = selectedTrack > 0 ? 0 : int(processor.parameters.getRawParameterValue("mode")->load());
    for (int i : {3, 4, 6, 8})
        knobs[size_t(i)].setEnabled(modeIndex != 1);
    for (int i : {0, 1, 2, 7})
        knobs[size_t(i)].setEnabled(modeIndex != 2);
    characterControls.setButtonText(tr(advancedCharacter ? "Main controls" : "More controls"));
    characterHint.setText(tr(advancedCharacter
                                ? "Macros combine several features.\nChange amount: Evolve only."
                                : "Character: next generation.\nSwing / Gate: live."),
                          juce::dontSendNotification);
    updatePitchControls();
}
void Editor::updateSelectionControls() {
    const bool scoped = roll.hasTimeSelection();
    evolve.setButtonText(tr(scoped ? "Change only here" : "Evolve selected"));
    evolve.setTooltip(tr(scoped
                            ? "Optimise unlocked notes in the selected range of this variation. Other notes and "
                              "variations stay unchanged. Undo restores the previous phrase."
                            : "Evolve the selected phrase into new variations. Select time on the ruler to optimise only that section."));
    allTime.setVisible((!chordPage && !microPage && !compositionPage) && scoped);
    tempoInfo.setVisible((!chordPage && !microPage && !compositionPage) && !scoped);
    exportRange.setVisible((!chordPage && !microPage && !compositionPage) && workflowPage == 0 && scoped);
    regionInfo.setColour(juce::Label::textColourId, scoped ? teal : muted);
    regionInfo.setText(scoped ? tr("Loop: beats ") + juce::String(roll.regionStart(), 2) + " - " +
                                   juce::String(roll.regionEnd(), 2)
                             : tr("Scope: whole phrase"),
                       juce::dontSendNotification);
}
juce::String Editor::tuningDescription(const microtonal::Settings& s) const {
    const char* rules[]{"Simple ratios favour intervals close to small whole-number frequency ratios.",
                        "Scale steps favour neighbouring tones in melodies and alternate degrees in chords.",
                        "Harmonic series favours intervals and chord tones near the overtones of a shared "
                        "fundamental.",
                        "Scale and tonic gives the phrase a tonal centre: strong beats favour degrees that sound "
                        "stable above the tonic, melodies move by scale steps and end on the tonic. Consonance "
                        "is harmonic entropy."};
    return tr(rules[juce::jlimit(0, 3, int(s.grammar))]);
}
void Editor::syncTuningControls() {
    shownTuningRevision = processor.microtonalRevision();
    const auto s = processor.microtonalSettings();
    if (shownTuningLanguage != processor.interfaceLanguageIndex()) {
        shownTuningLanguage = processor.interfaceLanguageIndex();
        tuningPreset.clear(juce::dontSendNotification);
        tuningPreset.addSectionHeading(tr("Musical starting points"));
        tuningPreset.addItem(tr("19-EDO / seven scale degrees"), 201);
        tuningPreset.addItem(tr("31-EDO / harmonic series"), 202);
        tuningPreset.addItem(tr("Just diatonic / scale steps"), 203);
        tuningPreset.addItem(tr("4:5:6:7 / harmonic seventh"), 204);
        tuningPreset.addSectionHeading(tr("Choose tuning"));
        for (int edo : {7, 8, 9, 10, 12, 13, 17, 19, 22, 24, 31, 53})
            tuningPreset.addItem(juce::String(edo) + "-EDO", edo);
        tuningPreset.addItem(tr("Custom EDO"), 101);
        tuningPreset.addItem(tr("Exact ratios"), 102);
        pitchRule.clear(juce::dontSendNotification);
        // The rule of new sessions first; ids stay the saved rule + 1.
        pitchRule.addItem(tr("Scale and tonic"), 4);
        pitchRule.addItem(tr("Simple ratios"), 1);
        pitchRule.addItem(tr("Scale steps"), 2);
        pitchRule.addItem(tr("Harmonic series"), 3);
        degreeEntry.setTextToShowWhenEmpty(tr("All degrees"), muted);
        degreeEntry.setTooltip(tr("Degree numbers above the tonic within an octave, starting at 0. Example in 19-EDO: "
                                  "0 3 6 8 11 14 17. Empty uses the complete pitch space. Applies to the next search; "
                                  "locked notes retain their pitches."));
        tonicBox.setTooltip(tr("The degree the scale starts on. Phrases end on it and resolving chords contain it. "
                               "Applies to the next search."));
        scaleBox.setTooltip(tr("Scales of this tuning: Western scales where the tuning has letter names, scales "
                               "with two step sizes (MOS) and the harmonic series. Applies to the next search; "
                               "custom degrees are entered on the Tuning / MIDI page."));
        ratiosEntry.setTooltip(tr("2-72 increasing fractions from 1/1 to below 2/1. The octave repeats automatically."));
        consonance.setTooltip(tr("Reward proximity to simple frequency ratios. A harmonic-timbre heuristic, not a "
                                 "universal measure of beauty."));
    }
    tunedRational = s.tuning.rational;
    const bool listed = tuningPreset.indexOfItemId(s.tuning.divisions) >= 0;
    tuningPreset.setSelectedId(s.tuning.rational ? 102 : listed ? s.tuning.divisions : 101,
                               juce::dontSendNotification);
    pitchRule.setSelectedId(int(s.grammar) + 1, juce::dontSendNotification);
    syncScaleControls(s);
    if (!degreeEntry.hasKeyboardFocus(true))
        degreeEntry.setText(juce::String(microtonal::degreePaletteText(s)), false);
    if (s.tuning.rational && !ratiosEntry.hasKeyboardFocus(true))
        ratiosEntry.setText(juce::String(microtonal::ratioText(s.tuning)), false);
    divisions.setValue(s.tuning.divisions, juce::dontSendNotification);
    octaves.setValue(s.octaves, juce::dontSendNotification);
    baseHz.setValue(s.baseHz, juce::dontSendNotification);
    consonance.setValue(s.consonance, juce::dontSendNotification);
    // The scale shows the palette now; the button names the tuning, also 12-EDO at another base.
    tuningButton.setButtonText(s.tuning.rational ? juce::String(s.tuning.divisions) + "/oct"
                                                 : juce::String(s.tuning.divisions) + "-EDO");
    pitchRule.setTooltip(tuningDescription(s));
    if (workflowPage == 5)
        workflowInfo.setText(tuningDescription(s), juce::dontSendNotification);
    updatePitchControls();
}
void Editor::commitTuning(const microtonal::Settings& s) {
    shownTuningRevision = ~uint64_t{0};
    report(processor.setMicrotonalSettings(s));
}
void Editor::syncScaleControls(const microtonal::Settings& s) {
    const int language = processor.interfaceLanguageIndex();
    if (!pitch::sameTuning(shownScaleTuning, s.tuning) || shownScaleBase != s.baseHz ||
        shownScaleLanguage != language) {
        shownScaleTuning = s.tuning;
        shownScaleBase = s.baseHz;
        shownScaleLanguage = language;
        // Each tonic spelled as the tonic of its own scale (D11): degree numbers or ratios when the
        // tuning has no letter names.
        tonicBox.clear(juce::dontSendNotification);
        for (int degree = 0; degree < s.tuning.divisions; ++degree)
            tonicBox.addItem(juce::String(pitch::noteName(s.tuning, s.baseHz, degree, degree, false)), degree + 1);
        // Western scales, then a submenu per MOS family, then the harmonic series and every degree.
        scaleBox.clear(juce::dontSendNotification);
        shownScaleIds.clear();
        auto* root = scaleBox.getRootMenu();
        const auto catalog = theory::generalModule().scales(s.tuning);
        auto add = [&](juce::PopupMenu& menu, const std::string& id, const juce::String& text) {
            shownScaleIds.push_back(id);
            menu.addItem(int(shownScaleIds.size()), text);
        };
        bool heading = false;
        for (const auto& scale : catalog)
            if (scale.group == pitch::ScaleGroup::western) {
                if (!std::exchange(heading, true))
                    root->addSectionHeader(tr("Western scales"));
                add(*root, scale.id, tr(scale.name));
            }
        // A family is "mos:period:generator:size"; two families with one name (53-EDO has two
        // pentatonics) also show their generator, e.g. 22\53.
        const auto familyOf = [](const std::string& id) { return id.substr(0, id.find_last_of(':')); };
        const auto titleOf = [this](const pitch::Scale& s) {
            return s.name == s.family ? juce::String(s.family) : tr(s.name) + "  " + s.family;
        };
        std::vector<std::string> families;
        std::vector<juce::String> titles;
        for (const auto& scale : catalog)
            if (scale.group == pitch::ScaleGroup::mos &&
                std::find(families.begin(), families.end(), familyOf(scale.id)) == families.end()) {
                families.push_back(familyOf(scale.id));
                titles.push_back(titleOf(scale));
            }
        if (!families.empty())
            root->addSectionHeader(tr("Two step sizes (MOS)"));
        for (size_t f = 0; f < families.size(); ++f) {
            auto title = titles[f];
            if (std::count(titles.begin(), titles.end(), titles[f]) > 1) {
                const auto parts = juce::StringArray::fromTokens(juce::String(families[f]), ":", "");
                title << "  (" << parts[2] << "\\" << s.tuning.divisions << ")";
            }
            juce::PopupMenu family;
            for (const auto& mode : catalog)
                if (mode.group == pitch::ScaleGroup::mos && familyOf(mode.id) == families[f])
                    add(family, mode.id, title + "  " + mode.pattern);
            root->addSubMenu(title, family);
        }
        root->addSeparator();
        for (const auto& scale : catalog)
            if (scale.group == pitch::ScaleGroup::harmonic || scale.group == pitch::ScaleGroup::all)
                add(*root, scale.id, tr(scale.name));
        add(*root, "custom", tr("Custom degrees"));
        scaleBox.setItemEnabled(int(shownScaleIds.size()), false);
    }
    auto found = std::find(shownScaleIds.begin(), shownScaleIds.end(), scaleIdOf(s));
    if (found == shownScaleIds.end()) {
        // A scale the catalog lists under another entry, e.g. Major in 7-EDO is All degrees.
        std::vector<int> degrees(s.palette.begin(), s.palette.begin() + s.paletteCount);
        if (degrees.empty())
            for (int degree = 0; degree < s.tuning.divisions; ++degree)
                degrees.push_back(degree);
        if (const auto scale = pitch::identifyScale(s.tuning, degrees))
            found = std::find(shownScaleIds.begin(), shownScaleIds.end(), scale->id);
    }
    scaleBox.setSelectedId(found != shownScaleIds.end() ? int(found - shownScaleIds.begin()) + 1
                                                        : int(shownScaleIds.size()),
                           juce::dontSendNotification);
    tonicBox.setSelectedId(s.tonic + 1, juce::dontSendNotification);
}
std::string Editor::scaleIdOf(const microtonal::Settings& s) const {
    if (auto id = processor.microtonalScale(); !id.empty())
        return id;
    if (s.paletteCount == 0)
        return "all";
    const std::vector<int> degrees(s.palette.begin(), s.palette.begin() + s.paletteCount);
    if (const auto scale = pitch::identifyScale(s.tuning, degrees))
        return scale->id;
    return "custom";
}
void Editor::chooseScale(const std::string& id, int tonic) {
    shownTuningRevision = ~uint64_t{0};
    report(processor.setMicrotonalScale(id, tonic));
}
// A palette belongs to its tuning. The scale stays when the new tuning offers it (Major from 19-
// to 31-EDO) and the tonic moves to the nearest degree; otherwise every degree is available.
void Editor::retune(microtonal::Settings& s, const pitch::Tuning& next) const {
    const double tonicCents = pitch::cents(s.tuning, s.tonic);
    const auto distance = [tonicCents](double cents) {
        const double d = std::fmod(std::abs(cents - tonicCents), 1200.0);
        return std::min(d, 1200.0 - d);
    };
    const auto id = scaleIdOf(s);
    s.tuning = next;
    s.tonic = 0;
    for (int degree = 1; degree < next.divisions; ++degree)
        if (distance(pitch::cents(next, degree)) < distance(pitch::cents(next, s.tonic)) - 1e-9)
            s.tonic = degree;
    s.palette.fill(0);
    s.paletteCount = 0;
    const auto scale = id == "custom" ? std::nullopt : pitch::findScale(next, id);
    if (scale && scale->group != pitch::ScaleGroup::all && int(scale->degrees.size()) < next.divisions) {
        std::copy(scale->degrees.begin(), scale->degrees.end(), s.palette.begin());
        s.paletteCount = int(scale->degrees.size());
    }
}
void Editor::chooseTuningPreset() {
    auto s = processor.microtonalSettings();
    const int id = tuningPreset.getSelectedId();
    std::string error;
    // Leaving exact ratios keeps the last applied ratios for the way back, not an unfinished edit.
    if (s.tuning.rational && id != 102)
        ratiosEntry.setText(juce::String(microtonal::ratioText(s.tuning)), false);
    // Starting points bring their own palette on degree 0.
    if (id == 201 || id == 202) {
        s.tuning = pitch::edo(id == 201 ? 19 : 31);
        s.grammar = id == 201 ? microtonal::PitchGrammar::scaleSteps : microtonal::PitchGrammar::harmonicSeries;
        s.paletteCount = 0;
        s.tonic = 0;
        if (id == 201)
            microtonal::setGeneratedPalette(s, 7, error);
    } else if (id == 203 || id == 204) {
        if (!microtonal::parseRatios(id == 203 ? "1/1 9/8 5/4 4/3 3/2 5/3 15/8" : "1/1 5/4 3/2 7/4", s.tuning, error))
            return;
        s.paletteCount = 0;
        s.tonic = 0;
        s.grammar = id == 203 ? microtonal::PitchGrammar::scaleSteps : microtonal::PitchGrammar::harmonicSeries;
    } else if (id == 102) {
        if (s.tuning.rational)
            return;
        // Exact ratios start from the ratios last shown here.
        auto next = s.tuning;
        if (!microtonal::parseRatios(ratiosEntry.getText().toStdString(), next, error)) {
            processor.setStatus("Invalid ratios: start at 1/1; use increasing fractions below 2/1.");
            syncTuningControls();
            refresh();
            return;
        }
        retune(s, next);
    } else if (id == 101 || (id >= 2 && id <= 72)) {
        const auto next = pitch::edo(id == 101 ? int(divisions.getValue()) : id);
        if (pitch::sameTuning(s.tuning, next)) {
            tunedRational = false;
            updatePitchControls();
            return;
        }
        retune(s, next);
    } else {
        return;
    }
    commitTuning(s);
}
void Editor::applyRatioText() {
    auto s = processor.microtonalSettings();
    auto t = s.tuning;
    std::string error;
    if (!microtonal::parseRatios(ratiosEntry.getText().toStdString(), t, error)) {
        processor.setStatus("Invalid ratios: start at 1/1; use increasing fractions below 2/1.");
        refresh();
        return;
    }
    if (!microtonal::sameTuning(s.tuning, t))
        retune(s, t);
    commitTuning(s);
}
void Editor::applyDegreeText() {
    auto s = processor.microtonalSettings();
    std::string error;
    if (!microtonal::setDegreePalette(s, degreeEntry.getText().toStdString(), error)) {
        processor.setStatus("Use increasing degrees starting at 0, below the octave division. Empty means all degrees.");
        refresh();
        return;
    }
    commitTuning(s);
}
void Editor::updatePitchControls() {
    const bool melody = !chordPage && !microPage && !compositionPage;
    const bool western = melody && !tunedPage, tuned = melody && tunedPage;
    for (auto* c : std::initializer_list<juce::Component*>{&root, &scale, &harmony, &microEnabled})
        c->setVisible(western);
    for (auto* c : std::initializer_list<juce::Component*>{&tuningButton, &tonicBox, &scaleBox, &pitchRule})
        c->setVisible(tuned);
    if (tunedPage)
        for (auto* c : std::initializer_list<juce::Component*>{&knobs[4], &knobs[8], &low, &high, &buildFamily,
                                                               &newRole, &familyBass})
            c->setVisible(false);
    consonance.setVisible(tuned && !searchOpen && !advancedCharacter);
    octaves.setVisible(tuned && !searchOpen);
    baseHz.setVisible(tuned && !searchOpen);
    copyMelody.setVisible(tuned && selectedTrack == 0);
    const bool tuningPage = melody && workflowPage == 5;
    for (auto* c : std::initializer_list<juce::Component*>{&tuning, &bendRange, &microInfo, &openFullTuning})
        c->setVisible(tuningPage && !tunedPage);
    microOutput.setVisible(tuningPage);
    for (auto* c : std::initializer_list<juce::Component*>{&tuningPreset, &degreeEntry, &applyDegrees})
        c->setVisible(tuningPage && tunedPage);
    divisions.setVisible(tuningPage && tunedPage && !tunedRational);
    ratiosEntry.setVisible(tuningPage && tunedPage && tunedRational);
    applyRatios.setVisible(tuningPage && tunedPage && tunedRational);
}
juce::String Editor::microDescription() const {
    const bool enabled = processor.parameters.getRawParameterValue("microEnabled")->load() > 0.5f;
    return tr(enabled ? "Microtones ON: the next search may add passing notes. Set their palette and MIDI output below."
                      : "Microtones OFF: plain 12-tone playback. Enable Microtones in Composition.");
}
void Editor::refresh() {
    if (shownLanguage != processor.interfaceLanguageIndex())
        applyInterfaceLanguage();
    if (processor.isTunedSystem() != tunedPage) {
        tunedPage = processor.isTunedSystem();
        shownTuningRevision = ~uint64_t{0};
        shownRevision = ~uint64_t{0};
        updateWorkflow();
        resized();
        repaint();
    }
    if (tunedPage && (shownTuningRevision != processor.microtonalRevision() ||
                      shownTuningLanguage != processor.interfaceLanguageIndex()))
        syncTuningControls();
    const auto presetName = processor.bankPresetName();
    const auto presetText = presetName.isNotEmpty() ? presetName : tr("Bank presets...");
    if (preset.getButtonText() != presetText)
        preset.setButtonText(presetText);
    const bool showSourceMode = selectedTrack == 0 && !chordPage && !microPage && !compositionPage &&
                                (searchOpen || processor.parameters.getRawParameterValue("mode")->load() != 0);
    if (mode.isVisible() != showSourceMode) {
        mode.setVisible(showSourceMode);
        resized();
        repaint();
    }
    const auto meterNow = processor.timeSignature();
    if (!meter.hasKeyboardFocus(true) && (meterNow.numerator != shownMeterNumerator ||
                                           meterNow.denominator != shownMeterDenominator)) {
        meter.setText(juce::String(meterNow.numerator) + "/" + juce::String(meterNow.denominator),
                      juce::dontSendNotification);
        shownMeterNumerator = meterNow.numerator;
        shownMeterDenominator = meterNow.denominator;
    }
    if (meterNow.numerator != shownGroupNumerator || meterNow.denominator != shownGroupDenominator) {
        shownGroupNumerator = meterNow.numerator;
        shownGroupDenominator = meterNow.denominator;
        grouping.clear(juce::dontSendNotification);
        int id = 1;
        for (const auto& choice : composer::groupingChoices(meterNow.numerator, meterNow.denominator))
            grouping.addItem(juce::String(choice), id++);
    }
    const auto groupsNow = processor.groupingText();
    if (!groupingEntry.hasKeyboardFocus(true) && groupingEntry.getText() != groupsNow)
        groupingEntry.setText(groupsNow, false);
    if (arrangementForm.getNumItems() > 0 &&
        arrangementForm.getSelectedId() != processor.arrangementFormIndex() + 1)
        arrangementForm.setSelectedId(processor.arrangementFormIndex() + 1, juce::dontSendNotification);
    const bool custom = customSearch.getToggleState();
    quality.setEnabled(!custom);
    searchPopulation.setEnabled(custom);
    searchGenerations.setEnabled(custom);
    const bool busy = processor.isGenerating();
    const auto budget = processor.configuredSearchBudget();
    const auto searchSerial = processor.searchSerial();
    if (searchSerial != shownSearchSerial || busy != shownSearchBusy ||
        budget.population != shownBudgetPopulation || budget.generations != shownBudgetGenerations ||
        int(searchOpen) != shownSearchPage) {
        if (searchSerial != shownSearchSerial || busy != shownSearchBusy ||
            budget.population != shownBudgetPopulation || budget.generations != shownBudgetGenerations) {
            shownSearchDescription = processor.searchDescription();
            searchDetails.setTooltip(tr("Generation settings"));
            shownSearchSerial = searchSerial;
            shownSearchBusy = busy;
            shownBudgetPopulation = budget.population;
            shownBudgetGenerations = budget.generations;
        }
        if (searchOpen && !explainingScore) {
            searchInfo.setText(tr(shownSearchDescription), juce::dontSendNotification);
            searchInfo.setTooltip({});
        }
        explainScore.setButtonText(tr(explainingScore ? "Show statistics" : "Explain score"));
        shownSearchPage = int(searchOpen);
    }
    // The explanation follows the displayed phrase and every control, so it is recomputed while shown.
    if (searchOpen && explainingScore && !chordPage) {
        auto terms = processor.fitnessBreakdown();
        double score = 0;
        for (const auto& term : terms)
            score += term.value;
        const auto signedValue = [](double value) {
            return (value >= 0 ? "+" : "") + juce::String(value, 2);
        };
        juce::String detail, all;
        for (const auto& term : terms)
            all << tr(term.name) << "  " << signedValue(term.value) << "\n";
        std::stable_sort(terms.begin(), terms.end(),
                         [](const auto& a, const auto& b) { return std::abs(a.value) > std::abs(b.value); });
        for (size_t i = 0; i < std::min<size_t>(5, terms.size()); ++i)
            detail << (i ? "  |  " : "") << tr(terms[i].name) << " " << signedValue(terms[i].value);
        const auto subject =
            processor.hasDraft()
                ? juce::String("Score of the preview")
                : "Score of variation " + juce::String(processor.selectedIndex() + 1).paddedLeft('0', 2);
        searchInfo.setText(tr(subject + " under the current settings: ") + signedValue(score) + "\n" + detail,
                           juce::dontSendNotification);
        searchInfo.setTooltip(all.trimEnd());
    }
    const auto version = processor.documentRevision();
    const int progression = processor.progressionIndex();
    if (version != shownRevision || progression != shownProgression) {
        harmony.setSelectedId(processor.customHarmonyText().isNotEmpty() ? 1000 : progression + 1,
                              juce::dontSendNotification);
        shownProgression = progression;
    }
    const int scaleNow = processor.scaleIndex();
    const int scaleId = scaleNow >= 10 ? scaleNow : scaleNow + 1;
    if (!scale.isPopupActive() && scale.getSelectedId() != scaleId)
        scale.setSelectedId(scaleId, juce::dontSendNotification);
    if (!bars.isPopupActive() && bars.getSelectedId() != processor.phraseLengthMenuId())
        bars.setSelectedId(processor.phraseLengthMenuId(), juce::dontSendNotification);
    if (!phraseType.isPopupActive() && phraseType.getSelectedId() != processor.phraseMenuId())
        phraseType.setSelectedId(processor.phraseMenuId(), juce::dontSendNotification);
    const auto slot = processor.selectedIndex();
    const int familyMode = int(processor.parameters.getRawParameterValue("familyBass")->load());
    const bool layerFinished = pendingTrack > 0 && !processor.isGeneratingLayer();
    if (slot != pendingSlot)
        pendingTrack = 0;
    if (processor.hasDraft() || processor.isComparing())
        selectedTrack = 0;
    const bool draft = processor.hasDraft();
    const int tuningNow = processor.tuningIndex(), output = processor.microtonalOutput();
    const int bend = int(processor.parameters.getRawParameterValue("bendRange")->load());
    const bool microtonal = processor.parameters.getRawParameterValue("microEnabled")->load() > 0.5f;
    const int rawTuning = std::max(1, int(processor.parameters.getRawParameterValue("tuning")->load()));
    tuning.setSelectedId(rawTuning, juce::dontSendNotification);
    const bool tuningChanged = tuningNow != shownTuning || output != shownOutput || bend != shownBend;
    if (tuningChanged) {
        if (workflowPage == 5)
            workflowInfo.setText(microDescription(), juce::dontSendNotification);
        scale.setEnabled(true);
        scale.setTooltip("The main scale guides generation. Micro adds passing-note colours without "
                         "replacing this scale.");
        roll.setMicrotonal(microtonal);
        shownTuning = tuningNow;
        shownOutput = output;
        shownBend = bend;
    }
    const auto region = processor.playbackRegion();
    const bool regionChanged = region.slot == slot &&
                               (region.enabled != roll.hasTimeSelection() || region.start != roll.regionStart() ||
                                region.end != roll.regionEnd());
    if (version != shownRevision || slot != shownSlot || tuningChanged || regionChanged ||
        selectedTrack != shownTrack || familyMode != shownFamilyMode || layerFinished) {
        auto bank = processor.bankSnapshot();
        shownRiffKey = bank[slot].riffKey;
        newRole.setButtonText(tr(shownRiffKey == 7 ? "New answer" : "New version"));
        newRole.setVisible(!chordPage && !microPage && !compositionPage && !tunedPage && shownRiffKey > 0 && selectedTrack == 0);
        familyBass.setVisible(workflowPage == 7 && !chordPage && !microPage && !compositionPage && !tunedPage && shownRiffKey >= 0);
        for (int i = 0; i < 12; ++i)
            variants[i]->setClip(bank[i], i == slot, microtonal);
        const auto melody = processor.displayedClip();
        const auto layers = processor.phraseLayers();
        melodyHasNotes = melody.count > 0;
        if (westernPhrase != melody.standardTuning()) {
            westernPhrase = melody.standardTuning();
            updateWorkflow();
        }
        bassFamily = melody.riffKey >= 0;
        legacyBassMode = melody.bassMode(familyMode);
        generatedBass = layers.clips[0].count > 0;
        trackMuted = layers.muted;
        for (int i = 1; i < 4; ++i)
            tracksPresent[i] = layers.clips[i - 1].count > 0 || (i == 1 && legacyBassMode > 0);
        if (layerFinished && pendingTrack > 0) {
            if (layers.clips[pendingTrack - 1].count && !draft && !processor.isComparing())
                selectedTrack = pendingTrack;
            pendingTrack = 0;
        }
        if (!tracksPresent[selectedTrack])
            selectedTrack = 0;
        if (selectedTrack > 0 && workflowPage >= 0) {
            workflowPage = -1;
            workflowMenu.setSelectedId(1, juce::dontSendNotification);
            updateWorkflow();
        }
        const bool legacyBass = selectedTrack == 1 && !generatedBass;
        const auto c = selectedTrack == 0 ? melody : legacyBass ? processor.displayedBassClip() : layers.clips[selectedTrack - 1];
        roll.setClip(c, selectedTrack != shownTrack || slot != shownSlot);
        shownTrack = selectedTrack;
        shownFamilyMode = familyMode;
        if (selectedTrack > 0) {
            inheritedMeter = juce::String(melody.numerator) + "/" + juce::String(melody.denominator);
            auto groups = melody.groups;
            int count = melody.groupCount, unit = melody.groupUnit;
            if (count == 0)
                composer::defaultGrouping(melody.numerator, melody.denominator, groups, count, unit);
            inheritedGrouping = juce::String(composer::groupingText(groups, count));
            if (unit != melody.denominator)
                inheritedGrouping += " @" + juce::String(unit);
            const auto barCount = melody.length / (melody.numerator * 4.0 / melody.denominator);
            inheritedBars = juce::String(barCount, std::abs(std::round(barCount) - barCount) < 0.0001 ? 0 : 2);
            inheritedGrid = "1/" + juce::String(juce::roundToInt(4.0 / melody.grid));
        }
        if (region.slot == slot && region.enabled) {
            roll.setRegion(region.start, region.end);
        } else {
            roll.selectAllTime();
        }
        if (selectedTrack > 0)
            roll.setReference(melody, true);
        else
            roll.setReference(processor.comparisonClip(), processor.hasComparison());
        roll.setHarmony(processor.harmonySnapshot());
        const auto draftDescription = processor.draftDescription();
        const auto slotName = shownRiffKey >= 0
                                  ? noteName(48 + slot).dropLastCharacters(1) + "  /  " +
                                        tr(composer::riffKeyName(shownRiffKey))
                                  : tr("Variation ") + juce::String(slot + 1).paddedLeft('0', 2);
        phraseTitle.setText(draft ? (draftDescription.startsWith("Arrangement")
                                         ? tr("PREVIEW / Arrangement")
                                         : draftDescription.startsWith("Combined phrase:")
                                             ? tr("PREVIEW / Combined phrase")
                                             : tr("PREVIEW / ") + tr(draftDescription.upToFirstOccurrenceOf(" / ", false, false)))
                                  : selectedTrack > 0 ? slotName + "  /  " + tr(trackNames[selectedTrack]) : slotName,
                            juce::dontSendNotification);
        phraseTitle.setTooltip(draft ? tr(processor.draftDescription()) : juce::String());
        phraseTitle.setColour(juce::Label::textColourId, draft ? gold : text);
        phraseTitle.setFont(font(draft ? 17 : 20, true));
        int locked = 0, microtonalNotes = 0;
        for (int i = 0; i < c.count; ++i) {
            locked += c.notes[i].locked;
            microtonalNotes += c.notes[i].cents != 0;
        }
        phraseInfo.setText(tr(juce::String(c.count) + " notes   /   " +
                               juce::String(c.length / (c.numerator * 4.0 / c.denominator), 1) +
                               " bars   /   " + juce::String(locked) + " locked" +
                               (microtonal ? "   /   " + juce::String(microtonalNotes) + " microtonal" : "")),
                           juce::dontSendNotification);
        const auto currentHarmony = processor.customHarmonyText();
        if (currentHarmony != shownHarmony) {
            chordText.setText(currentHarmony, false);
            shownHarmony = currentHarmony;
        }
        snap.setEnabled(true);
        snap.setTooltip(tunedPage ? "Fit melody pitches to the selected scale of this tuning during playback and "
                                    "export, also after moving the phrase with keys 60 and up. Turn off to hear "
                                    "the phrase's original degrees."
                                  : "Fit melody pitches to the selected scale during playback and export, keeping "
                                    "microtonal offsets. This can change borrowed chord tones. Turn off to hear "
                                    "the generator's original pitches.");
        shownRevision = version;
        shownSlot = slot;
        resized();
        repaint();
    }
    // With chords plays the chords of the page's system: 12-TET chords on the main player, and
    // chords in another tuning as a duet with a phrase of that tuning.
    const auto chordsNow = processor.chordClipSnapshot();
    const bool hasChords = chordsNow.count > 0 && chordsNow.standardTuning() != tunedPage;
    const bool showChordLayer = hasChords && !chordPage && !microPage && !compositionPage;
    if (withChords.isVisible() != showChordLayer) {
        withChords.setVisible(showChordLayer);
        resized();
    }
    withChords.setEnabled(hasChords);
    chordMidi.setEnabled(hasChords && output != 2);
    if (output == 2 && processor.parameters.getRawParameterValue("chordMidiOut")->load() > 0.5f) {
        if (auto* chordMidiParameter = processor.parameters.getParameter("chordMidiOut"))
            chordMidiParameter->setValueNotifyingHost(0.0f);
        processor.setStatus("Chord MIDI stays off while MPE uses channels 2-16.");
    }
    withChords.setTooltip(
        tunedPage ? "Play a phrase in this tuning together with the chords of the same tuning."
        : hasChords ? "Play melody and chords together through separate internal sound layers. Enable Chord MIDI "
                    "to also send the chords on channel 16."
                  : "Create chords in the Chords tab first, then enable this to hear both parts together.");
    chordMidi.setTooltip(output == 2 ? "MPE uses channels 2-16 for the melody, so chord MIDI on channel 16 stays off."
                                     : "Send the sounding chord voices on MIDI channel 16 while With chords plays. "
                                       "Internal sound does not have to be on.");
    roll.setEditable(!draft && !processor.isComparing() && !processor.isAuditioningChords() &&
                     (selectedTrack != 1 || generatedBass));
    applyDraft.setVisible(draft && (!chordPage && !microPage && !compositionPage));
    discardDraft.setVisible(draft && (!chordPage && !microPage && !compositionPage));
    phraseInfo.setVisible(!draft && (!chordPage && !microPage && !compositionPage));
    for (auto* action : {&simplify, &movement, &answer, &resolve})
        action->setEnabled(!draft && !processor.isGenerating() && westernPhrase);
    previewAdjustment.setEnabled(!draft && !processor.isGenerating() && westernPhrase);
    phraseAdjustment.setEnabled(westernPhrase);
    arrange.setEnabled(westernPhrase);
    arrangementForm.setEnabled(westernPhrase);
    updateCharacterControls();
    applyGroove.setEnabled(!draft && processor.hasGrooveReference() && !processor.isGenerating());
    adaptMelody.setEnabled(!processor.isGenerating() && processor.canAdaptMelodyToChords());
    adaptMelody.setButtonText(tr(roll.hasTimeSelection() ? "Adapt range" : "Adapt melody"));
    microOutput.setEnabled(microtonal || tunedPage);
    tuning.setEnabled(microtonal);
    bendRange.setEnabled(output == 1);

    updateLayerControls();
    compare.setEnabled(processor.hasComparison());
    clearA.setEnabled(processor.hasComparison());
    bool toolsChanged = false;
    auto showTool = [&](juce::Component& tool, bool visible) {
        toolsChanged |= tool.isVisible() != visible;
        tool.setVisible(visible);
    };
    showTool(compare, workflowPage == 7 && (!chordPage && !microPage && !compositionPage) && processor.hasComparison());
    showTool(clearA, workflowPage == 7 && (!chordPage && !microPage && !compositionPage) && processor.hasComparison());
    showTool(finishCapture, workflowPage == 7 && (!chordPage && !microPage && !compositionPage) && capturePhrase.getToggleState());
    if (toolsChanged)
        resized();
    compare.setButtonText(processor.isComparing() ? tr("Hear B") : tr("Hear A"));
    compare.setColour(juce::TextButton::textColourOffId, processor.isComparing() ? gold : text);
    captureGroove.setTooltip(processor.hasGrooveReference()
                                 ? "Replace the saved groove reference with the selected variation."
                                 : "Capture the selected variation as a groove reference.");
    undo.setEnabled(processor.canUndo() && !draft);
    redo.setEnabled(processor.canRedo() && !draft);
    copyMelody.setEnabled(!draft && !processor.isGenerating());
    updatePitchControls();
}
void Editor::updateBassMenu() {
    bassMenuFamily = bassFamily;
    bassStyle.clear(juce::dontSendNotification);
    bassStyle.addItem(tr("Bass from melody"), 3);
    bassStyle.addItem(tr("Chord roots"), 2);
    if (bassFamily)
        bassStyle.addItem(tr("Use family setting"), 4);
}
void Editor::selectTrack(int track) {
    selectedTrack = juce::jlimit(0, 3, track);
    pendingTrack = 0;
    refreshDisplay();
}
void Editor::requestLayer(int track) {
    if (track < 1 || track > 3 || processor.isGeneratingLayer())
        return;
    pendingTrack = track;
    pendingSlot = processor.selectedIndex();
    processor.generatePhraseLayer(track);
    refreshDisplay();
}
void Editor::updateLayerControls() {
    if (chordPage || microPage || compositionPage)
        return;
    const bool busy = processor.isGeneratingLayer();
    const bool editable = melodyHasNotes && !processor.hasDraft() && !processor.isComparing() &&
                          !processor.isAuditioningChords() && !processor.isGenerating() && !busy;
    const bool showMix = tracksPresent[1] || tracksPresent[2] || tracksPresent[3] ||
                         trackMuted[0] || processor.soloedPhraseLayer() == 0;
    const bool mixLayoutChanged = trackMutes[0].isVisible() != showMix;
    const bool phrasePlayback = !processor.hasDraft() && !processor.isComparing() && !processor.isAuditioningChords();
    for (int i = 0; i < 4; ++i) {
        const bool exists = tracksPresent[i];
        trackButtons[i].setVisible(exists);
        trackButtons[i].setEnabled(i == 0 || phrasePlayback);
        trackMutes[i].setEnabled(phrasePlayback);
        trackSolos[i].setEnabled(phrasePlayback);
        trackButtons[i].setToggleState(selectedTrack == i, juce::dontSendNotification);
        trackMutes[i].setVisible(exists && showMix);
        trackSolos[i].setVisible(exists && showMix);
        trackMutes[i].setToggleState(trackMuted[i], juce::dontSendNotification);
        trackSolos[i].setToggleState(processor.soloedPhraseLayer() == i, juce::dontSendNotification);
    }
    if (bassMenuFamily != bassFamily)
        updateBassMenu();
    const bool legacy = selectedTrack == 1 && !generatedBass;
    const bool layoutChanged = bassStyle.isVisible() != legacy;
    bassStyle.setVisible(legacy);
    bassStyle.setEnabled(editable);
    bassStyle.setSelectedId(legacyBassMode + 1, juce::dontSendNotification);
    addLayer.setTextWhenNothingSelected(tr(busy ? "Generating part..." : "+ Add part..."));
    addLayer.setVisible(busy || !(generatedBass && tracksPresent[2] && tracksPresent[3]));
    addLayer.setEnabled(editable && westernPhrase);
    addLayer.setTooltip(tr(westernPhrase ? "Generate a part to fit the other tracks in this variation."
                                         : "Available in 12-TET. This phrase uses another tuning system."));
    addLayer.setItemEnabled(1, !generatedBass);
    addLayer.setItemEnabled(2, !tracksPresent[2]);
    addLayer.setItemEnabled(3, !tracksPresent[3]);
    addLayer.setItemEnabled(4, !tracksPresent[1]);
    for (auto* control : std::initializer_list<juce::Component*>{&bars, &grid, &meter, &grouping, &groupingEntry, &hostMeter, &phraseType})
        control->setVisible(selectedTrack == 0);
    mode.setVisible(selectedTrack == 0 && (searchOpen || processor.parameters.getRawParameterValue("mode")->load() != 0));
    low.setVisible(selectedTrack != 1 && !searchOpen);
    high.setVisible(selectedTrack != 1 && !searchOpen);
    generate.setVisible(selectedTrack == 0);
    evolve.setVisible(selectedTrack == 0);
    buildFamily.setVisible(selectedTrack == 0);
    regenerateLayer.setVisible(selectedTrack > 0);
    regenerateLayer.setEnabled(editable || busy);
    if (selectedTrack > 0) {
        const char* names[]{"", "New bass take", "New riff take", "New motif take"};
        regenerateLayer.setButtonText(tr(busy ? "Cancel part search" : names[selectedTrack]));
    }
    removeLayer.setVisible(selectedTrack > 0);
    removeLayer.setEnabled(editable);
    editNotes.setVisible(!legacy);
    editNotes.setEnabled(!processor.hasDraft() && !processor.isComparing() && !processor.isAuditioningChords());
    workflowMenu.setVisible(selectedTrack == 0);
    if (layoutChanged || mixLayoutChanged)
        resized();
}
void Editor::advanceVisuals() {
    const double now = juce::Time::getMillisecondCounterHiRes() * 0.001;
    const float elapsed = lastFrame > 0 ? float(juce::jlimit(0.001, 0.1, now - lastFrame)) : 1.0f / 60;
    lastFrame = now;
    const bool animate = motion.getToggleState() && !(guide && guide->isVisible());
    const auto state = processor.visualState();
    float midiEnergy = 0;
    for (float level : state.notes)
        midiEnergy = std::max(midiEnergy, level);
    if (state.noteOnSerial > seenNoteSerial)
        onsetPulse = 1.0f;
    else
        onsetPulse *= std::exp(-elapsed * 7.0f);
    seenNoteSerial = state.noteOnSerial;
    const bool running = processor.isPlaying(), searching = processor.isGenerating();
    const double reported = processor.playPosition();
    if (reported != lastReportedBeat) {
        lastReportedBeat = reported;
        beatReceivedAt = now;
    }
    // Extrapolate only between fresh audio block reports, and never across a
    // stopped transport. The audio thread remains the source of musical time.
    double beat = reported;
    if (running && animate && reported >= 0)
        beat += std::min(0.04, now - beatReceivedAt) * processor.tempo() / 60.0;
    const bool showingAudible = running && !processor.isCompositionPlaying() &&
                                !processor.audibleChords() && !processor.audibleComparison() &&
                                processor.audibleIndex() == processor.selectedIndex();
    if (showingAudible)
        beat = std::fmod(std::max(0.0, beat), processor.displayedClip().length);
    roll.setPlayhead(showingAudible ? beat : -1);
    roll.setActivity(selectedTrack > 0 || processor.audibleChords() || processor.isCompositionPlaying()
                         ? GeneticVSTComposerJUCEAudioProcessor::VisualState{} : state,
                     showingAudible, animate, elapsed);
    activity.update(state.outputPeak, midiEnergy, state.noteOnSerial, running, searching,
                    processor.generationProgress(), reported, animate);
    for (auto& variant : variants)
        variant->advanceAnimation(reported, animate ? onsetPulse : midiEnergy, animate, elapsed);
    const float transition = animate ? 1.0f - std::exp(-elapsed * 18.0f) : 1.0f;
    for (auto* child : getChildren()) {
        if (!child->isVisible())
            continue;
        auto* button = dynamic_cast<juce::Button*>(child);
        auto* slider = dynamic_cast<juce::Slider*>(child);
        if (!button && !slider && !dynamic_cast<juce::ComboBox*>(child))
            continue;
        auto& properties = child->getProperties();
        const float hover = float(properties.getWithDefault("hoverAmount", 0.0f));
        const float next =
            hover + (float(child->isMouseOver(true) && child->isEnabled()) - hover) * transition;
        const float press = float(properties.getWithDefault("pressAmount", 0.0f));
        const float nextPress = press + (float(button && button->isDown()) - press) * transition;
        properties.set("hoverAmount", next);
        properties.set("pressAmount", nextPress);
        bool changed = std::abs(next - hover) > 0.002f || std::abs(nextPress - press) > 0.002f;
        if (slider && slider->getSliderStyle() == juce::Slider::RotaryHorizontalVerticalDrag) {
            const float target = float(slider->valueToProportionOfLength(slider->getValue()));
            const float shown = float(properties.getWithDefault("displayValue", target));
            const float value = shown + (target - shown) * transition;
            properties.set("displayValue", value);
            changed |= std::abs(value - shown) > 0.0001f;
        }
        if (changed)
            child->repaint();
    }
    if (animate && (running || searching || onsetPulse > 0.01f)) {
        motionPhase += elapsed * (searching ? 2.8 : running ? processor.tempo() / 80.0 : 0.4);
        const float zoom = layoutZoom();
        repaint(juce::Rectangle<float>(18, 15, 45, 46)
                    .transformedBy(juce::AffineTransform::scale(zoom))
                    .toNearestInt());
    }
}
void Editor::timerCallback() {
    if (!isShowing() && shownRevision != 0) {
        if (timerRate != 10) {
            timerRate = 10;
            startTimerHz(timerRate);
        }
        return;
    }
    refreshDisplay();
}
void Editor::refreshDisplay() {
    const auto hostTempo = processor.reportedHostTempo();
    const bool clockFromHost = follow.getToggleState() && hostTempo > 0;
    hostTempoReadout.setVisible(clockFromHost);
    tempo.setVisible(!clockFromHost);
    if (clockFromHost)
        hostTempoReadout.setText(juce::String(hostTempo, 2), juce::dontSendNotification);
    // A preset, Undo or the host can change the System. The Chords page follows it.
    if (microPage && !processor.isTunedSystem())
        showChordComposer();
    else if (chordPage && processor.isTunedSystem())
        showMicrotonalChords();
    else if (compositionPage && processor.isTunedSystem())
        showMelodyComposer();
    updateSystemControls();
    if (compositionPage) {
        if (shownLanguage != processor.interfaceLanguageIndex())
            applyInterfaceLanguage();
        compositionPanel->refreshDisplay();
        status.setText(processor.statusText(), juce::dontSendNotification);
        advanceVisuals();
        return;
    }
    if (microPage) {
        if (shownLanguage != processor.interfaceLanguageIndex())
            applyInterfaceLanguage();
        microPanel->refreshDisplay();
        status.setText(processor.statusText(), juce::dontSendNotification);
        advanceVisuals();
        return;
    }
    const int desiredRate = motion.getToggleState() && !(guide && guide->isVisible()) ? 60 : 30;
    if (timerRate != desiredRate) {
        timerRate = desiredRate;
        startTimerHz(timerRate);
    }
    refresh();
    const auto statusSerial = processor.statusSerial();
    if (statusSerial != shownStatusSerial) {
        status.setText(processor.statusText(), juce::dontSendNotification);
        shownStatusSerial = statusSerial;
    }
    const bool busy = processor.isGenerating();
    generate.setButtonText(processor.isGeneratingLayer() ? tr("Cancel part search") : busy ? tr("Cancel search  ") +
                                      juce::String(int(processor.generationProgress() * 100)) + "%"
                                : tr("Generate melody bank"));
    buildFamily.setEnabled(selectedTrack == 0 && !busy && !processor.hasDraft() && !processor.isGeneratingLayer());
    newRole.setEnabled(selectedTrack == 0 && !busy && !processor.hasDraft() && !processor.isGeneratingLayer());
    newRole.setVisible(!chordPage && !microPage && !compositionPage && !tunedPage && shownRiffKey > 0 && selectedTrack == 0);
    familyBass.setVisible(workflowPage == 7 && !chordPage && !microPage && !compositionPage && !tunedPage && shownRiffKey >= 0);
    evolve.setEnabled(selectedTrack == 0 && !busy && !processor.hasDraft() && !processor.isGeneratingLayer());
    updateSelectionControls();
    generate.setEnabled(busy || (selectedTrack == 0 && !processor.hasDraft() && !processor.isGeneratingLayer()));
    const bool melodyPreview = (processor.previewRequested() && !processor.isAuditioningChords()) ||
                               (processor.isMicrotonalMode() && processor.isPlaying());
    play.setPlaying(melodyPreview);
    play.setButtonText(tr(melodyPreview ? "Stop" : "Play"));
    roll.setInterfaceLanguage(processor.interfaceLanguageIndex());
    tempoInfo.setText(juce::String(processor.tempo(), 1) + " BPM  /  " +
                          tr(processor.isPlaying() ? "PLAYING" : "READY"),
                      juce::dontSendNotification);
    const bool hearingComposition = processor.isCompositionPlaying();
    // The duet of the Chords page plays on the microtonal player, with its own sounding phrase.
    const bool duetPlayer = processor.isMicrotonalMode();
    const bool hearingChords = !hearingComposition &&
                               (duetPlayer ? processor.isPlaying() && processor.microtonalPlaybackSource() == 1
                                           : processor.audibleChords());
    const int audible = duetPlayer ? processor.audibleMicrotonalVariation() : processor.audibleIndex(),
              queued = hearingComposition || hearingChords ? -1
                       : duetPlayer                        ? processor.queuedMicrotonalVariation()
                                                           : processor.queuedIndex();
    const bool hearingA = processor.audibleComparison();
    const bool pendingCompare = !hearingComposition && !hearingChords && processor.isComparing() != hearingA;
    juce::String audibleText =
        hearingA ? "A reference"
                 : (processor.hasDraft() ? "Preview" : "B / " + juce::String(audible + 1).paddedLeft('0', 2));
    juce::String playback =
        processor.isPlaying() ? (hearingChords ? "Hearing chords" : "Hearing " + audibleText) : "Ready";
    if (hearingComposition)
        playback = juce::String(processor.interfaceLanguageIndex() == 1 ? "Kompozycja / sekcja "
                                                                       : "Composition / section ") +
                   juce::String(processor.audibleCompositionSection() + 1);
    if (processor.isPlaying() && (queued >= 0 || pendingCompare))
        playback +=
            "  >  " + juce::String(processor.isComparing() ? "A" : "B") +
            (queued >= 0 && !processor.isComparing() ? " / " + juce::String(queued + 1).paddedLeft('0', 2)
                                                     : "") +
            " next loop";
    playbackInfo.setText(tr(playback), juce::dontSendNotification);
    playbackInfo.setColour(juce::Label::textColourId, queued >= 0 || pendingCompare ? gold : muted);
    for (int i = 0; i < 12; ++i)
        variants[i]->setPlaybackState(processor.isPlaying() && !hearingComposition && !hearingChords && !hearingA &&
                                          !processor.hasDraft() && i == audible,
                                      i == queued);
    advanceVisuals();
    if (busy || busy != shownBusy) {
        const float zoom = layoutZoom();
        repaint(juce::Rectangle<float>(32, 709, 238, 12)
                    .transformedBy(juce::AffineTransform::scale(zoom))
                    .toNearestInt());
    }
    shownBusy = busy;
}
bool Editor::keyPressed(const juce::KeyPress& k) {
    if (presetDialog && presetDialog->isVisible())
        return false;
    if (guide && guide->isVisible()) {
        if (k.getKeyCode() == juce::KeyPress::escapeKey)
            guide->onClose();
        return true;
    }
    for (auto* focused = juce::Component::getCurrentlyFocusedComponent(); focused != nullptr;
         focused = focused->getParentComponent()) {
        if (dynamic_cast<juce::TextEditor*>(focused) != nullptr)
            return false;
        if (focused == this)
            break;
    }
    if (!chordPage && !microPage && !compositionPage && !k.getModifiers().isAnyModifierKeyDown()) {
        // The number row follows the twelve variation cards from left to right.
        const int slot = juce::String("1234567890-=").indexOfChar(k.getKeyCode());
        if (slot >= 0) {
            processor.selectClip(slot);
            refreshDisplay();
            return true;
        }
    }
    if (k.getModifiers().isCommandDown() &&
        (k.getTextCharacter() == 's' || k.getTextCharacter() == 'S' || k.getKeyCode() == 'S')) {
        const auto name = processor.bankPresetName();
        if (k.getModifiers().isShiftDown() || presetLibrary.find(name) == juce::File())
            savePresetAs();
        else
            saveNamedPreset(name, true);
        return true;
    }
    if (k.getKeyCode() == juce::KeyPress::escapeKey) {
        if (compositionPage)
            processor.stopComposition();
        else if (microPage)
            processor.stopMicrotonalAudition();
        else
            processor.panic();
        return true;
    }
    if (k.getKeyCode() == juce::KeyPress::spaceKey) {
        if (compositionPage) {
            if (processor.compositionArmed() || processor.isCompositionPlaying() || processor.previewRequested()) {
                processor.stopComposition();
                processor.setPreview(false);
            } else if (compositionPanel && compositionPanel->pageIndex() == 1)
                processor.auditionComposition(true);
            else
                processor.startAudition();
            return true;
        }
        if (microPage)
            microPanel->togglePlayback();
        else if (processor.previewRequested())
            processor.setPreview(false);
        else if (chordPage)
            processor.startChordAudition();
        else
            processor.startAudition();
        return true;
    }
    if (k.getModifiers().isCommandDown() &&
        (k.getTextCharacter() == 'z' || k.getTextCharacter() == 'Z' || k.getKeyCode() == 'Z')) {
        if (microPage) {
            if (k.getModifiers().isShiftDown())
                processor.redoMicrotonal();
            else
                processor.undoMicrotonal();
            microPanel->refreshDisplay();
            return true;
        }
        if (k.getModifiers().isShiftDown())
            processor.redo();
        else
            processor.undo();
        refresh();
        return true;
    }
    return false;
}
bool Editor::isInterestedInFileDrag(const juce::StringArray& files) {
    if (microPage)
        return files.size() == 1 && files[0].endsWithIgnoreCase(".genetic");
    return files.size() == 1 &&
           (files[0].endsWithIgnoreCase(".mid") || files[0].endsWithIgnoreCase(".midi") ||
            files[0].endsWithIgnoreCase(".genetic"));
}
void Editor::filesDropped(const juce::StringArray& files, int, int) {
    if (!isInterestedInFileDrag(files))
        return;
    juce::File file(files[0]);
    auto result = file.hasFileExtension("genetic") ? processor.loadBank(file)
                  : selectedTrack > 0 && !chordPage && !compositionPage ? processor.importPhraseLayer(selectedTrack, file)
                                                                      : processor.importMidi(file);
    if (result.failed())
        processor.setStatus(result.getErrorMessage());
    else if (file.hasFileExtension("genetic"))
        bankLoaded();
    refresh();
}
void Editor::bankLoaded() {
    // A preset may change the System; the Melody page shows the restored one.
    showMelodyComposer();
    roll.selectAllTime();
    refresh();
}
void Editor::showPresetMenu() {
    const auto files = presetLibrary.files();
    const auto name = processor.bankPresetName();
    juce::PopupMenu menu;
    menu.setLookAndFeel(&look);
    menu.addSectionHeader(tr("My bank presets"));
    if (files.isEmpty())
        menu.addItem(99, tr("No saved presets yet"), false);
    for (int i = 0; i < files.size(); ++i) {
        const auto label = files[i].getFileNameWithoutExtension();
        menu.addItem(1000 + i, label, true, label == name);
    }
    juce::PopupMenu factory;
    const char* names[]{"Balanced", "Airy / spacious", "Rhythmic / driving",
                        "Chromatic / restless", "Bass / restrained"};
    for (int i = 0; i < 5; ++i)
        factory.addItem(i + 1, tr(names[i]));
    menu.addSubMenu(tr("Starting points..."), factory, !microPage);
    menu.addSeparator();
    menu.addItem(10, tr("Save changes to current preset"), presetLibrary.find(name) != juce::File());
    menu.addItem(11, tr("Save preset as..."));
    menu.addItem(12, tr("Open bank file..."));
    menu.addItem(13, tr("Export bank file..."));
    menu.addItem(14, tr("Open presets folder"));
    juce::Component::SafePointer<Editor> safe(this);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&preset), [safe, files, name](int id) {
        if (!safe || id == 0)
            return;
        if (id >= 1000 && id - 1000 < files.size()) {
            const auto result = safe->processor.loadBank(files[id - 1000]);
            if (result.wasOk()) {
                safe->processor.setBankPresetName(files[id - 1000].getFileNameWithoutExtension());
                safe->bankLoaded();
            } else
                safe->report(result);
        } else if (id >= 1 && id <= 5) {
            safe->processor.applyPreset(id - 1);
            safe->refresh();
        } else if (id == 10)
            safe->saveNamedPreset(name, true);
        else if (id == 11)
            safe->savePresetAs();
        else if (id == 12 || id == 13)
            safe->chooseFile(id == 12 ? 3 : 2);
        else if (id == 14) {
            const auto result = safe->presetLibrary.directory().createDirectory();
            if (result.wasOk())
                safe->presetLibrary.directory().revealToUser();
            else
                safe->report(result);
        }
    });
}
void Editor::saveNamedPreset(const juce::String& name, bool overwrite) {
    const auto result = presetLibrary.save(processor, name, overwrite);
    if (result.failed())
        report(result);
    else {
        processor.setStatus(tr("Bank preset saved: ") + processor.bankPresetName());
        refresh();
    }
}
namespace {
class PresetForm final : public juce::Component {
  public:
    juce::Label title, description;
    juce::TextEditor name;
    juce::TextButton save, cancel;
    juce::String replaceName;

    PresetForm() {
        setComponentID("bankPresetForm");
        setFocusContainerType(FocusContainerType::keyboardFocusContainer);
        for (auto* child : std::initializer_list<juce::Component*>{&title, &description, &name, &save, &cancel})
            addAndMakeVisible(child);
        title.setFont(font(20, true));
        name.setComponentID("presetName");
        save.setComponentID("presetSave");
        cancel.setComponentID("presetCancel");
        name.setInputRestrictions(80);
        name.onReturnKey = [this] { if (save.isEnabled()) save.onClick(); };
        name.onEscapeKey = [this] { cancel.onClick(); };
    }
    void close() {
        exitModalState(0);
        setVisible(false);
    }
    bool keyPressed(const juce::KeyPress& key) override {
        if (key == juce::KeyPress::escapeKey) { close(); return true; }
        return false;
    }
    juce::Rectangle<int> card() const {
        return getLocalBounds().withSizeKeepingCentre(std::min(getWidth(), 480), 196);
    }
    void paint(juce::Graphics& g) override {
        g.fillAll(juce::Colours::black.withAlpha(0.55f));
        g.setColour(panel);
        g.fillRoundedRectangle(card().toFloat(), 9);
        g.setColour(line);
        g.drawRoundedRectangle(card().toFloat(), 9, 1);
    }
    void resized() override {
        auto body = card().reduced(22, 14);
        title.setBounds(body.removeFromTop(30));
        description.setBounds(body.removeFromTop(48));
        name.setBounds(body.removeFromTop(32));
        auto row = body.removeFromBottom(32);
        save.setBounds(row.removeFromRight(100));
        row.removeFromRight(8);
        cancel.setBounds(row.removeFromRight(100));
    }
};
}
void Editor::savePresetAs() {
    if (presetDialog && presetDialog->isVisible())
        return;
    auto form = std::make_unique<PresetForm>();
    auto* f = form.get();
    const auto hint = tr("Save all variations, chords and settings in your preset library. Unaccepted previews are excluded.");
    f->title.setText(tr("Save bank preset"), juce::dontSendNotification);
    f->name.setTitle(tr("Preset name"));
    f->name.setText(processor.bankPresetName(), false);
    f->cancel.setButtonText(tr("Cancel"));
    f->cancel.onClick = [f] { f->close(); };
    f->name.onTextChange = [this, f, hint] {
        f->replaceName.clear();
        const auto result = BankPresetLibrary::validateName(f->name.getText().trim());
        f->save.setEnabled(result.wasOk());
        f->save.setButtonText(tr("Save"));
        f->description.setText(result.failed() && f->name.getText().isNotEmpty()
                                   ? tr(result.getErrorMessage()) : hint, juce::dontSendNotification);
    };
    f->name.onTextChange();
    f->save.onClick = [this, f] {
        const auto name = f->name.getText().trim();
        if (BankPresetLibrary::validateName(name).failed())
            return;
        if (f->replaceName != name && presetLibrary.find(name) != juce::File()) {
            f->replaceName = name;
            f->save.setButtonText(tr("Replace"));
            f->description.setText(tr("Replace the saved bank preset: ") + name + "?", juce::dontSendNotification);
            return;
        }
        const auto result = presetLibrary.save(processor, name, f->replaceName == name);
        if (result.failed()) {
            f->description.setText(tr(result.getErrorMessage()), juce::dontSendNotification);
            return;
        }
        f->close();
        processor.setStatus(tr("Bank preset saved: ") + processor.bankPresetName());
        refresh();
    };
    presetDialog = std::move(form);
    addAndMakeVisible(*f);
    resized();
    f->toFront(false);
    f->enterModalState(false);
    f->name.grabKeyboardFocus();
    f->name.selectAll();
}
void Editor::chooseFile(int action) {
    const bool saving = action == 1 || action == 2 || action == 6 || action == 7;
    const bool bankFile = action == 2 || action == 3;
    const juce::String title = action == 4   ? "Import harmony reference MIDI"
                               : action == 5 ? "Import groove reference MIDI"
                               : action == 6 ? "Export selected time range"
                               : action == 7 ? "Export melody and chords"
                               : saving      ? (bankFile ? "Export bank file..." : "Export MIDI")
                                             : (bankFile ? "Open bank file..." : "Import MIDI");
    chooser =
        std::make_unique<juce::FileChooser>(tr(title),
                                            juce::File::getSpecialLocation(juce::File::userDocumentsDirectory)
                                                .getChildFile(saving ? (bankFile      ? juce::File::createLegalFileName(
                                                                                          processor.bankPresetName().isNotEmpty()
                                                                                              ? processor.bankPresetName()
                                                                                              : tr("My phrases")) + ".genetic"
                                                                        : action == 6 ? "Selected range.mid"
                                                                        : action == 7 ? "Melody and chords.mid"
                                                                                      : "Variation.mid")
                                                                     : ""),
                                            bankFile ? "*.genetic" : "*.mid;*.midi");
    const int flags =
        saving ? (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting)
               : (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles);
    const double rangeStart = roll.regionStart(), rangeEnd = roll.regionEnd();
    juce::Component::SafePointer<Editor> safe(this);
    const int targetTrack = selectedTrack;
    const int targetSlot = processor.selectedIndex();
    chooser->launchAsync(flags, [safe, action, targetTrack, targetSlot, rangeStart, rangeEnd](const juce::FileChooser& dialog) {
        if (!safe)
            return;
        auto file = dialog.getResult();
        if (file == juce::File())
            return;
        if (action == 1 || action == 6 || action == 7)
            file = file.withFileExtension("mid");
        if (action == 2)
            file = file.withFileExtension("genetic");
        auto& p = safe->processor;
        if (action == 0 && p.selectedIndex() != targetSlot) {
            p.setStatus("Select the original variation to import this file.");
            return;
        }
        auto result = action == 0 && targetTrack > 0 ? p.importPhraseLayer(targetTrack, file)
                      : action == 0 ? p.importMidi(file)
                      : action == 1 ? p.exportMidi(file)
                      : action == 2 ? p.saveBank(file)
                      : action == 3 ? p.loadBank(file)
                      : action == 4 ? p.importHarmonyMidi(file)
                      : action == 5 ? p.importGrooveMidi(file)
                      : action == 7 ? p.exportMelodyAndChords(file)
                                    : p.exportMidiRange(file, rangeStart, rangeEnd);
        if (result.failed())
            p.setStatus(result.getErrorMessage());
        else if (action == 1 || action == 6 || action == 7)
            p.setStatus(action == 6   ? "Selected time range exported."
                        : action == 7 ? "Melody and chords exported."
                                      : "MIDI exported.");
        else if (action == 2 || action == 3)
            p.setStatus(action == 2 ? "Phrase bank saved." : "Phrase bank restored.");
        if (result.wasOk() && action == 3)
            safe->bankLoaded();
        safe->refresh();
    });
}
void Editor::startMidiDrag() {
    auto file = juce::File::getSpecialLocation(juce::File::tempDirectory)
                    .getNonexistentChildFile(
                        "Genetic-" + juce::String(trackNames[selectedTrack]) + "-" + juce::String(processor.selectedIndex() + 1), ".mid", false);
    auto result = processor.exportPhraseLayer(selectedTrack, file);
    if (result.failed()) {
        processor.setStatus(result.getErrorMessage());
        return;
    }
    dragFiles.push_back(file);
    if (!juce::DragAndDropContainer::performExternalDragDropOfFiles({file.getFullPathName()}, false,
                                                                    &roll))
        processor.setStatus("Drag could not start. Use Export to save this MIDI file.");
}
