#include "PluginEditor.h"
#include "EditorFormat.h"
#include <chrono>
#include <memory>
#include <stdexcept>

namespace {
using Processor = GeneticVSTComposerJUCEAudioProcessor;
void check(bool ok, const char* message) {
    if (!ok)
        throw std::runtime_error(message);
}
void parameter(Processor& p, const char* id, float value) {
    auto* param = p.parameters.getParameter(id);
    param->setValueNotifyingHost(param->convertTo0to1(value));
}
void awaitSearch(Processor& p) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while (p.isGenerating() && std::chrono::steady_clock::now() < deadline)
        juce::Thread::sleep(1);
    check(!p.isGenerating(), "search timeout");
}
juce::MouseEvent mouse(PianoRoll& roll, juce::Point<float> point, juce::Point<float> down,
                       bool dragged = false) {
    return {juce::Desktop::getInstance().getMainMouseSource(),
            point,
            juce::ModifierKeys::leftButtonModifier,
            1,
            0,
            0,
            0,
            0,
            &roll,
            &roll,
            juce::Time::getCurrentTime(),
            down,
            juce::Time::getCurrentTime(),
            1,
            dragged};
}
void testPhraseBassWorkflow() {
    auto p = std::make_unique<Processor>();
    p->prepareToPlay(48000, 256);
    p->setInterfaceLanguage(1);
    composer::Clip melody;
    melody.numerator = 5;
    melody.length = 5;
    melody.count = 2;
    melody.notes[0] = {0, 3, 67, 93, true};
    melody.notes[1] = {3, 1, 70, 88};
    melody.groups = {3, 2};
    melody.groupCount = 2;
    p->selectClip(3);
    p->setClip(3, melody);
    check(p->setCustomHarmony("Cm:3 Fm:2").wasOk(), "bass test chord progression");
    auto editor = std::make_unique<GeneticVSTComposerJUCEAudioProcessorEditor>(*p);
    auto* add = dynamic_cast<juce::ComboBox*>(editor->findChildWithID("add-phrase-layer"));
    auto* solo = dynamic_cast<juce::Button*>(editor->findChildWithID("solo-phrase-layer-1"));
    auto* style = dynamic_cast<juce::ComboBox*>(editor->findChildWithID("phrase-bass-style"));
    auto* lane = editor->findChildWithID("phrase-track-1");
    auto* options = dynamic_cast<juce::Button*>(editor->findChildWithID("search-details"));
    auto* controls = editor->findChildWithID("character-density");
    check(add && solo && style && lane && options && controls && add->isVisible() &&
              !lane->isVisible() && !solo->isVisible() && !style->isVisible() && controls->isVisible(),
          "a plain melody must offer Add bass without showing empty layer controls");

    juce::AudioBuffer<float> audio(2, 256);
    juce::MidiBuffer midi;
    const auto block = [&] { midi.clear(); p->processBlock(audio, midi); };
    const auto events = [&](int channel, bool on) {
        int count = 0;
        for (const auto event : midi) {
            const auto m = event.getMessage();
            if (m.getChannel() == channel && (on ? m.isNoteOn() : m.isNoteOff()))
                ++count;
        }
        return count;
    };
    p->startAudition();
    block();
    check(events(1, true) == 1 && events(15, true) == 0, "plain audition started with an unexpected part");
    block();
    const auto beat = p->playPosition();
    add->setSelectedId(4, juce::sendNotificationSync);
    style->setSelectedId(3, juce::sendNotificationSync);
    block();
    check(p->playPosition() > beat && events(1, true) == 0 && events(1, false) == 0 && events(15, true) == 1,
          "joining bass retriggered a held melody note or missed the sustained bass");
    check(lane->isVisible() && style->getSelectedId() == 3 && solo->isVisible() && add->isVisible() &&
              !p->isGenerating() && composer::samePlayback(p->selectedClip(), melody) && p->selectedClip().notes[0].locked,
          "adding bass changed the source phrase or failed to expose the new part");
    for (int i = 0; i < composer::slotCount; ++i)
        if (i != 3)
            check(p->bankSnapshot()[i].phraseBass == -1, "other variation acquired a bass override");

    options->onClick();
    check(options->getToggleState() && !controls->isVisible() && lane->isVisible(), "generation options hid the active bass");
    options->onClick();
    solo->setToggleState(true, juce::dontSendNotification);
    solo->onClick();
    block();
    check(events(1, false) == 1 && events(15, false) == 0 && events(15, true) == 0, "solo interrupted the bass");
    solo->setToggleState(false, juce::dontSendNotification);
    solo->onClick();
    block();
    check(events(1, true) == 1 && events(15, true) == 0 && p->playPosition() > beat, "unsolo missed the held melody");
    style->setSelectedId(2, juce::sendNotificationSync);
    const auto bass = p->displayedBassClip();
    check(bass.count == 2 && bass.notes[0].pitch % 12 == 0 && bass.notes[1].pitch % 12 == 5 &&
              bass.notes[0].duration == 3 && bass.notes[1].start == 3 && bass.length == 5,
          "root bass missed a 3+2 group or the harmonic change");
    block();
    check(events(1, true) == 0 && events(15, true) == 1, "changing bass style restarted the melody");

    juce::TemporaryFile bassFile(".mid"), melodyFile(".mid"), bothFile(".mid");
    check(p->exportBassMidi(bassFile.getFile()).wasOk() && p->exportMidi(melodyFile.getFile(), false).wasOk() &&
              p->exportMidi(bothFile.getFile()).wasOk(), "could not export separate bass and melody parts");
    const auto attacks = [](const juce::File& file, int channel) {
        juce::FileInputStream input(file);
        juce::MidiFile result;
        check(result.readFrom(input) && result.getNumTracks() == 1 && result.getTimeFormat() == 960 &&
                  result.getLastTimestamp() == 4800, "a dragged part lost its tempo grid or phrase length");
        const auto* seq = result.getTrack(0);
        std::vector<std::pair<double, int>> notes;
        bool oddMeter = false;
        for (int i = 0; i < seq->getNumEvents(); ++i) {
            const auto& m = seq->getEventPointer(i)->message;
            if (m.isTimeSignatureMetaEvent()) {
                int n, d;
                m.getTimeSignatureInfo(n, d);
                oddMeter = n == 5 && d == 4;
            }
            if (m.isNoteOn() && m.getChannel() == channel)
                notes.emplace_back(m.getTimeStamp(), m.getNoteNumber());
        }
        check(oddMeter, "stem export lost 5/4");
        return notes;
    };
    const auto bassNotes = attacks(bassFile.getFile(), 15), melodyNotes = attacks(melodyFile.getFile(), 1);
    check(bassNotes.size() == 2 && bassNotes[1].first == 2880 && melodyNotes.size() == 2 &&
              attacks(melodyFile.getFile(), 15).empty() && attacks(bassFile.getFile(), 1).empty() &&
              attacks(bothFile.getFile(), 15) == bassNotes && attacks(bothFile.getFile(), 1) == melodyNotes,
          "dragged parts disagree with the combined MIDI export");
    style->setSelectedId(1, juce::sendNotificationSync);
    block();
    check(add->isVisible() && !lane->isVisible() && events(15, false) == 1 && events(1, false) == 0,
          "removing bass interrupted the melody or left a hanging bass note");
    p->undo();
    check(p->selectedClip().phraseBass == 1, "undo failed to restore the previous bass style");
    juce::MemoryBlock state;
    p->getStateInformation(state);
    p->soloPhraseBass(true);
    p->selectClip(2);
    p->selectClip(3);
    check(!p->isBassSolo(), "switching phrases left the old bass solo latched");
    p->setStateInformation(state.getData(), int(state.getSize()));
    check(p->selectedIndex() == 3 && p->selectedClip().phraseBass == 1 &&
              composer::samePlayback(p->displayedBassClip(), bass), "project recall changed the selected bass");

    parameter(*p, "customSearch", 1);
    parameter(*p, "searchPopulation", 24);
    parameter(*p, "searchGenerations", 5);
    p->removePhraseLayer(1);
    editor->refreshDisplay();
    for (int track = 1; track <= 3; ++track) {
        const auto before = p->phraseLayers();
        add->setSelectedId(track, juce::sendNotificationSync);
        awaitSearch(*p);
        editor->refreshDisplay();
        const auto after = p->phraseLayers();
        check(after.clips[track - 1].count && after.clips[track - 1].length == 5 &&
                  composer::samePlayback(p->selectedClip(), melody), "GA part failed to join the selected 5/4 melody");
        for (int other = 0; other < track - 1; ++other)
            check(composer::samePlayback(before.clips[other], after.clips[other]), "adding a part replaced an earlier one");
    }
    const auto previous = p->phraseLayers();
    auto* mute = dynamic_cast<juce::Button*>(editor->findChildWithID("mute-phrase-layer-2"));
    check(mute && mute->isVisible(), "missing live mute control");
    mute->onClick();
    check(p->phraseLayers().muted[2], "riff mute did not reach the document");
    check(p->exportMidi(bothFile.getFile()).wasOk() && attacks(bothFile.getFile(), 14).empty() &&
              !attacks(bothFile.getFile(), 13).empty() && !attacks(bothFile.getFile(), 15).empty(),
          "phrase MIDI export did not follow ensemble mute");
    check(p->exportPhraseLayer(2, bassFile.getFile()).wasOk() && !attacks(bassFile.getFile(), 14).empty() &&
              attacks(bassFile.getFile(), 1).empty(), "a muted riff could not be exported separately");
    auto* regen = dynamic_cast<juce::Button*>(editor->findChildWithID("regenerate-phrase-layer"));
    check(regen && regen->isVisible(), "selected GA part missing regenerate action");
    regen->onClick();
    awaitSearch(*p);
    const auto changed = p->phraseLayers();
    check(composer::samePlayback(previous.clips[0], changed.clips[0]) &&
              composer::samePlayback(previous.clips[1], changed.clips[1]) && changed.muted[2],
          "regenerating motif replaced its accompaniment");

    // A held MPE note can already occupy channel 15 when the player adds a bass part.
    auto tuned = std::make_unique<Processor>();
    tuned->prepareToPlay(48000, 256);
    parameter(*tuned, "microEnabled", 1);
    parameter(*tuned, "microOutput", 2);
    composer::Clip chord;
    chord.count = 14;
    for (int i = 0; i < chord.count; ++i)
        chord.notes[i] = {0, 3, 60 + i, 92, false, 17};
    tuned->setClip(0, chord);
    tuned->startAudition();
    midi.clear();
    tuned->processBlock(audio, midi);
    check(events(15, true) == 1, "MPE fixture did not occupy channel 15");
    tuned->setPhraseBass(2);
    midi.clear();
    tuned->processBlock(audio, midi);
    int released = 0, attacked = 0;
    for (const auto event : midi) {
        released += event.getMessage().isNoteOff();
        attacked += event.getMessage().isNoteOn();
    }
    check(released == 1 && events(15, false) == 1 && attacked == 2 && events(15, true) == 1,
          "adding bass to MPE retriggered unrelated voices or shared the bass channel");

}
} // namespace
void runUsabilityTests() {
    testPhraseBassWorkflow();
    {
        auto p = std::make_unique<Processor>();
        auto source = composer::makeInitialBank()[0];
        source.notes[3].locked = true;
        p->setClip(0, source);
        p->selectClip(0);
        const auto before = p->bankSnapshot();
        const auto revision = p->documentRevision();
        check(p->previewAdjustment(4, 8, composer::PhraseAdjustment::Denser).wasOk() && p->hasDraft(),
              "directional edit did not create an auditionable preview");
        check(p->bankSnapshot()[0].count == before[0].count &&
                  p->displayedClip().count > source.count, "shape preview rewrote the committed bank");
        p->discardDraft();
        check(!p->hasDraft() && p->selectedClip().count == source.count, "discard did not restore the original phrase");
        check(p->previewAdjustment(4, 8, composer::PhraseAdjustment::Denser).wasOk(), "repeat shape preview failed");
        p->applyDraft();
        check(p->selectedClip().count > source.count && p->documentRevision() > revision,
              "keeping a shape preview did not commit the edit");
        p->undo();
        check(p->selectedClip().count == source.count, "undo did not restore the source after shaping");
        parameter(*p, "lockRhythm", 1);
        check(p->previewAdjustment(0, source.length, composer::PhraseAdjustment::Denser).failed() && !p->hasDraft(),
              "directional rhythm edit bypassed Keep rhythm");
        p->setInterfaceLanguage(1);
        auto editor = std::make_unique<GeneticVSTComposerJUCEAudioProcessorEditor>(*p);
        auto* density = editor->findChildWithID("character-density");
        auto* syncopation = editor->findChildWithID("character-syncopation");
        auto* motion = editor->findChildWithID("character-melodicMotion");
        auto* energy = editor->findChildWithID("character-arousal");
        auto* more = dynamic_cast<juce::Button*>(editor->findChildWithID("character-controls"));
        auto* adjustment = dynamic_cast<juce::ComboBox*>(editor->findChildWithID("phrase-adjustment"));
        check(adjustment && adjustment->getText() == juce::String::fromUTF8("Gęściej"),
              "selected phrase adjustment was not translated");
        adjustment->setSelectedId(4, juce::dontSendNotification);
        p->setInterfaceLanguage(0);
        editor->refreshDisplay();
        check(adjustment->getSelectedId() == 4 && adjustment->getText() == "Less syncopation",
              "switching language changed or cleared the selected phrase adjustment");
        check(density && syncopation && motion && energy && more && density->isVisible() &&
                  syncopation->isVisible() && motion->isVisible() && !energy->isVisible(),
              "main musical controls are not separated from the macros");
        more->onClick();
        check(energy->isVisible() && !density->isVisible(), "expanded controls do not reveal the energy macro");
    }
    {
        Processor layout;
        using Editor = GeneticVSTComposerJUCEAudioProcessorEditor;
        auto editor = std::make_unique<Editor>(layout);
        check(fittedEditorSize({1024, 2048}, 1.75f) == juce::Point<int>{1000, 763} &&
                  fittedEditorSize({3440, 720}, 1.75f) == juce::Point<int>{881, 672} &&
                  fittedEditorSize({3840, 2160}, 1.75f) == juce::Point<int>{2065, 1575} &&
                  fittedEditorSize({870, 630}, 1.75f) == juce::Point<int>{870, 630},
              "fit to screen cropped a portrait or ultrawide display, or ignored zoom limits");
        auto find = [&](const juce::String& id) -> juce::Component* {
            for (auto* child : editor->getChildren())
                if (child->getComponentID() == id)
                    return child;
            return nullptr;
        };
        for (const auto size : {juce::Point<int>{870, 630}, {1180, 900}, {1600, 1100}}) {
            editor->showMelodyComposer();
            editor->setSize(size.x, size.y);
            auto* details = find("search-details");
            auto* activity = find("midi-activity");
            auto* grouping = find("metric-grouping");
            auto* phrase = find("phrase-type");
            auto* zoom = find("interface-size");
            check(details && activity && grouping && phrase && zoom, "layout review controls missing");
            check(!details->getBounds().intersects(activity->getBounds()) &&
                      details->getBottom() <= activity->getY(),
                  "search settings are obscured by the MIDI activity footer");
            check(!zoom->getBounds().intersects(details->getBounds()) &&
                      zoom->getBottom() <= activity->getY(),
                  "interface size action overlaps search settings or the footer");
            check(phrase->getY() - grouping->getBottom() >= 16,
                  "phrase controls leave no room for their label below grouping");
            for (const auto page : {&Editor::showMelodyComposer, &Editor::showChordComposer,
                                    &Editor::showCompositionWorkspace, &Editor::showMicrotonalChords}) {
                ((*editor).*page)();
                check(zoom->isVisible() && zoom->getBottom() <= 71 &&
                          editor->getLocalBounds().contains(editor->getLocalArea(zoom, zoom->getLocalBounds())),
                      "zoom is hidden or outside the shared header");
                for (auto* neighbour : editor->getChildren())
                    if (neighbour != zoom && neighbour->isVisible() && dynamic_cast<juce::Button*>(neighbour))
                        check(!zoom->getBounds().intersects(neighbour->getBounds()),
                              "zoom overlaps another action");
            }
        }
        layout.prepareToPlay(48000, 128);
        microtonal::Clip clip;
        clip.count = 1;
        clip.notes[0] = {0, 1, 2, 90};
        layout.setMicrotonalClip(clip);
        layout.startMicrotonalAudition();
        juce::AudioBuffer<float> audio(2, 128);
        juce::MidiBuffer midi;
        layout.processBlock(audio, midi);
        midi.clear();
        layout.processBlock(audio, midi);
        check(layout.isPlaying(), "microtonal zoom transport fixture did not start");
        const auto revision = layout.microtonalRevision();
        const auto before = layout.playPosition();
        editor->setInterfaceZoom(0.75f);
        midi.clear();
        layout.processBlock(audio, midi);
        check(editor->getWidth() < 1600 && layout.isMicrotonalMode() && layout.isPlaying() &&
                  layout.playPosition() > before && layout.microtonalRevision() == revision,
              "zoom interrupted the phrase or changed the edited workspace");
    }
    {
        Processor scoped;
        scoped.setInterfaceLanguage(1);
        auto editor = std::make_unique<GeneticVSTComposerJUCEAudioProcessorEditor>(scoped);
        auto findButton = [&](const juce::String& name) -> juce::Button* {
            for (auto* child : editor->getChildren())
                if (auto* button = dynamic_cast<juce::Button*>(child);
                    button && button->getButtonText() == name)
                    return button;
            return nullptr;
        };
        auto findRoll = [&]() -> PianoRoll* {
            for (auto* child : editor->getChildren())
                if (auto* value = dynamic_cast<PianoRoll*>(child))
                    return value;
            return nullptr;
        };
        auto* micro = findButton(juce::String::fromUTF8("Mikrotony"));
        check(micro != nullptr && micro->isVisible() && findRoll() != nullptr,
              "microtones are not visible on the main composition panel");
        check(micro->getBounds().getRight() < findRoll()->getBounds().getX(),
              "microtones are still buried inside the advanced workflow");
        check(findButton("Loop range") == nullptr && findButton(juce::String::fromUTF8("Zapętl fragment")) == nullptr,
              "a separate loop toggle is still required");
        auto* allTime = findButton(juce::String::fromUTF8("Cała fraza"));
        check(allTime && !allTime->isVisible(), "clear selection is shown without a selection");
        const auto revision = scoped.documentRevision();
        findRoll()->setRegion(2, 4);
        auto range = scoped.playbackRegion();
        check(range.enabled && range.start == 2 && range.end == 4 && range.slot == scoped.selectedIndex(),
              "ruler selection did not automatically enable its playback loop");
        check(findButton(juce::String::fromUTF8("Zmień tylko tutaj")) != nullptr && allTime->isVisible(),
              "the main action and selection reset did not follow the ruler scope");
        editor->showWorkflowPage(5);
        check(micro->isVisible() && allTime->isVisible(), "changing workflow tabs hid the main controls");
        check(scoped.documentRevision() == revision, "a preview range invalidated the document revision");
        scoped.setPlaybackRegion(3, 5, true);
        editor->refreshDisplay();
        check(findRoll()->regionStart() == 3 && findRoll()->regionEnd() == 5 && findRoll()->hasTimeSelection(),
              "the editor did not refresh a processor-owned range");
        editor.reset();
        editor = std::make_unique<GeneticVSTComposerJUCEAudioProcessorEditor>(scoped);
        check(findRoll()->regionStart() == 3 && findRoll()->regionEnd() == 5 && findRoll()->hasTimeSelection(),
              "closing the editor lost the active loop selection");
        parameter(scoped, "customSearch", 1);
        parameter(scoped, "searchPopulation", 16);
        parameter(scoped, "searchGenerations", 2);
        const auto before = scoped.bankSnapshot();
        auto* optimise = findButton(juce::String::fromUTF8("Zmień tylko tutaj"));
        check(optimise && optimise->getBounds().getX() < findRoll()->getBounds().getX(),
              "range optimisation is not the main evolution action");
        optimise->onClick();
        awaitSearch(scoped);
        const auto after = scoped.bankSnapshot();
        for (int i = 1; i < composer::slotCount; ++i)
            check(before[i].seed == after[i].seed && before[i].count == after[i].count,
                  "the contextual evolution action changed another variation");
        allTime = findButton(juce::String::fromUTF8("Cała fraza"));
        allTime->onClick();
        check(!scoped.playbackRegion().enabled && !findRoll()->hasTimeSelection() && !allTime->isVisible(),
              "Whole phrase did not clear the loop and restore the default scope");
        check(findButton(juce::String::fromUTF8("Rozwiń wybrany")) != nullptr,
              "clearing the range did not restore phrase evolution");
        findRoll()->setRegion(2, 4);
        findRoll()->mouseDoubleClick(mouse(*findRoll(), {100, 10}, {100, 10}));
        check(!findRoll()->hasTimeSelection() && !scoped.playbackRegion().enabled && !scoped.previewRequested(),
              "double-clicking the ruler auditioned notes instead of clearing the selection");
        scoped.prepareToPlay(48000, 128);
        findRoll()->setRegion(0, 0.5);
        parameter(scoped, "evolveEachLoop", 1);
        scoped.setPreview(true);
        const auto loopSerial = scoped.searchSerial();
        const auto loopBank = scoped.bankSnapshot();
        juce::AudioBuffer<float> loopAudio(2, 128);
        juce::MidiBuffer loopMidi;
        for (int block = 0; block < 200 && scoped.searchSerial() == loopSerial; ++block) {
            loopMidi.clear();
            scoped.processBlock(loopAudio, loopMidi);
            scoped.serviceMessageThread();
        }
        check(scoped.searchSerial() != loopSerial, "Each loop did not evolve the time selection");
        awaitSearch(scoped);
        parameter(scoped, "evolveEachLoop", 0);
        scoped.setPreview(false);
        const auto loopResult = scoped.bankSnapshot();
        check(scoped.selectedIndex() == 0, "Each loop switched away from the selected section");
        for (int i = 1; i < composer::slotCount; ++i)
            check(loopResult[i].seed == loopBank[i].seed && loopResult[i].count == loopBank[i].count,
                  "Each loop regenerated other variations while a time selection was active");
        findRoll()->selectAllTime();
        for (const auto& text : {"Słuchaj A", "Wyczyść A", "Zakończ nagranie"}) {
            auto* button = findButton(juce::String::fromUTF8(text));
            check(button && !button->isVisible(), "an unavailable secondary action is still visible");
        }
        auto* tools = dynamic_cast<juce::ComboBox*>(editor->findChildWithID("phrase-tools"));
        check(tools && tools->getSelectedId() == 1, "the instrument should open with extra tools collapsed");
        tools->setSelectedId(8, juce::sendNotificationSync);
        scoped.captureComparison();
        parameter(scoped, "capturePhrase", 1);
        editor->refreshDisplay();
        check(findButton(juce::String::fromUTF8("Słuchaj A"))->isVisible() &&
                  findButton(juce::String::fromUTF8("Zakończ nagranie"))->isVisible(),
              "secondary actions were not revealed when needed");
        parameter(scoped, "capturePhrase", 0);
        findButton("PL")->onClick();
        editor->refreshDisplay();
        check(findButton("Play") && findButton("Microtones"), "returning to English left primary actions in Polish");
    }
    auto p = std::make_unique<Processor>();
    // Original normalized automation ranges are unchanged; extensions have separate IDs.
    check(dynamic_cast<juce::AudioParameterChoice*>(p->parameters.getParameter("meter"))->choices.size() == 5,
          "legacy meter automation range changed");
    check(dynamic_cast<juce::AudioParameterChoice*>(p->parameters.getParameter("progression"))
                  ->choices.size() == 5,
          "legacy progression automation range changed");
    check(dynamic_cast<juce::AudioParameterChoice*>(p->parameters.getParameter("bars"))->choices.size() == 4,
          "legacy phrase-length automation range changed");
    check(dynamic_cast<juce::AudioParameterChoice*>(p->parameters.getParameter("scale"))->choices.size() == 9,
          "legacy scale automation range changed");
    p->setPhraseBarCount(6);
    check(p->phraseBarCount() == 6 && int(p->parameters.getRawParameterValue("bars")->load()) == 2,
          "six-bar length rewrote the original Length parameter");
    p->setPhraseBarCount(4);
    p->setScaleChoice(10);
    check(p->scaleIndex() == 10, "Phrygian was not selected");
    p->setScaleChoice(1);
    check(p->scaleIndex() == 1 && p->parameters.getRawParameterValue("extendedScale")->load() < 0.5f,
          "returning to a base scale left the extension active");
    p->applyPreset(2);
    check(p->parameters.getRawParameterValue("arousal")->load() > 0.7f &&
              int(p->parameters.getRawParameterValue("phraseType")->load()) == 0,
          "rhythmic starting point did not raise arousal");
    // Arpeggio is a separate parameter: Phrase type keeps three values and its automation range.
    p->setPhraseMenu(6);
    check(p->phraseMenuId() == 6 && p->phraseTypeSetting() == 3 &&
              p->parameters.getRawParameterValue("arpeggio")->load() > 0.5f &&
              dynamic_cast<juce::AudioParameterChoice*>(p->parameters.getParameter("phraseType"))->choices.size() == 3,
          "Arpeggio was not selected from the phrase menu");
    p->setPhraseMenu(5);
    check(p->phraseMenuId() == 5 && p->phraseTypeSetting() == 2 &&
              p->parameters.getRawParameterValue("arpeggio")->load() < 0.5f,
          "Melody after Arpeggio kept the arpeggio");
    p->setPhraseMenu(6);
    p->applyPreset(1);
    check(p->phraseTypeSetting() == 2 && p->phraseMenuId() == 5, "a starting point kept the arpeggio");
    p->setChordLengthMenu(8);
    check(p->chordBarCount() == 12, "12-bar chord length was not applied");
    p->setChordLengthMenu(1);
    check(p->chordBarCount() == p->phraseBarCount(), "Follow melody ignored the melody length");
    check(p->setTimeSignature("11/16").wasOk(), "typed meter rejected");
    check(p->setTimeSignature("9/7").failed() && p->timeSignature().numerator == 11,
          "invalid meter changed settings");
    p->setProgressionPreset(21);
    parameter(*p, "customSearch", 1);
    parameter(*p, "searchPopulation", 24);
    parameter(*p, "searchGenerations", 9);
    parameter(*p, "crossover", 0.75f);
    parameter(*p, "bars", 0);
    p->generate(false);
    awaitSearch(*p);
    check(p->selectedClip().numerator == 11 && p->selectedClip().denominator == 16 &&
              p->selectedClip().length == 2.75,
          "processor did not use custom meter");
    check(p->searchDescription().contains("9/9") && p->searchDescription().contains("Evaluations 240"),
          "processor search statistics missing");
    juce::MemoryBlock state;
    p->getStateInformation(state);
    auto restored = std::make_unique<Processor>();
    restored->setStateInformation(state.getData(), int(state.getSize()));
    check(restored->timeSignature().numerator == 11 && restored->timeSignature().denominator == 16 &&
              restored->progressionIndex() == 21,
          "extended meter/progression not restored");
    check(restored->configuredSearchBudget().population == 24 &&
              restored->configuredSearchBudget().generations == 9,
          "search budget not restored");
    auto legacyXml = juce::AudioProcessor::getXmlFromBinary(state.getData(), int(state.getSize()));
    auto* legacyParameters = legacyXml->getChildByName("Parameters");
    for (const char* id :
         {"meterOverride", "meterNumerator", "meterDenominator", "extendedProgression", "customSearch",
          "searchPopulation", "searchGenerations", "crossover", "auditionSound"})
        legacyParameters->removeChildElement(legacyParameters->getChildByAttribute("id", id), true);
    legacyParameters->getChildByAttribute("id", "meter")->setAttribute("value", 3.0);
    legacyParameters->getChildByAttribute("id", "progression")->setAttribute("value", 4.0);
    juce::MemoryBlock legacyState;
    juce::AudioProcessor::copyXmlToBinary(*legacyXml, legacyState);
    restored->setStateInformation(legacyState.getData(), int(legacyState.getSize()));
    check(restored->timeSignature().numerator == 7 && restored->timeSignature().denominator == 8 &&
              restored->progressionIndex() == 4 && restored->configuredSearchBudget().population == 128 &&
              restored->configuredSearchBudget().generations == 100,
          "old sessions must clear extended overrides and retain original meter/progression indices");
    const auto beforeOversize = p->selectedClip();
    p->setTimeSignature("32/1");
    parameter(*p, "bars", 1);
    p->generate(false);
    awaitSearch(*p);
    check(p->statusText().contains("exceed 128") &&
              composer::similarity(beforeOversize, p->selectedClip()) == 1,
          "oversize generation silently truncated or replaced the bank");
    p->setInterfaceLanguage(1);
    check(p->statusText().contains("taktów") && !p->statusText().contains("exceed 128"),
          "Polish interface left the status in English");
    p->setInterfaceLanguage(0);
    check(p->statusText().contains("exceed 128"), "English interface did not restore the status");
    p->setStateInformation(state.getData(), int(state.getSize()));
    check(restored->setCustomHarmony("Cm:4 Ab:4 Eb:4 Bb:4").wasOk(), "custom harmony entry failed");
    restored->setProgressionPreset(5);
    check(restored->customHarmonyText().isEmpty() && restored->progressionIndex() == 5,
          "preset did not replace custom harmony");
    restored->setTimeSignature("4/4");
    check(restored->timeSignature().numerator == 4 && restored->timeSignature().denominator == 4,
          "return to original meter failed");

    auto file = juce::File::getSpecialLocation(juce::File::tempDirectory)
                    .getNonexistentChildFile("composer-meter", ".mid", false);
    check(p->exportMidi(file).wasOk(), "custom meter MIDI export failed");
    auto stream = file.createInputStream();
    juce::MidiFile midiFile;
    check(stream && midiFile.readFrom(*stream), "exported MIDI not readable");
    bool signatureFound = false;
    for (int t = 0; t < midiFile.getNumTracks(); ++t)
        for (const auto* event : *midiFile.getTrack(t))
            if (event->message.isTimeSignatureMetaEvent()) {
                int n = 0, d = 0;
                event->message.getTimeSignatureInfo(n, d);
                signatureFound |= n == 11 && d == 16;
            }
    check(signatureFound, "custom meter missing from exported MIDI");
    file.deleteFile();
    // Starting audition must be audible even after silent MIDI-only/host-follow use.
    for (int sound = 0; sound < 3; ++sound) {
        p->prepareToPlay(48000, 512);
        parameter(*p, "follow", 1);
        parameter(*p, "monitor", 0);
        parameter(*p, "volume", 0);
        parameter(*p, "auditionSound", float(sound));
        p->startAudition();
        juce::AudioBuffer<float> audio(2, 512);
        juce::MidiBuffer midi;
        float peak = 0;
        // Restore queues one block of note-offs before new playback may begin. A generated
        // phrase may also open with a rest of up to an eighth note, so listen for one beat.
        for (int block = 0; block < 50 && peak == 0; ++block) {
            midi.clear();
            p->processBlock(audio, midi);
            peak = std::max(peak, audio.getMagnitude(0, 512));
        }
        check(p->isPlaying() && peak > 0,
              "audition did not enable an audible internal sound");
        p->setPreview(false);
        midi.clear();
        p->processBlock(audio, midi);
        check(!p->isPlaying(), "audition Stop did not stop preview");
    }
    // Gesture routing can be checked without invoking an OS drag or touching the DAW.
    PianoRoll roll;
    roll.setSize(850, 270);
    roll.setVisible(true);
    roll.setClip(p->selectedClip());
    int edits = 0, drags = 0, auditions = 0, regions = 0;
    roll.onEdit = [&](composer::Clip) { ++edits; };
    roll.onMidiDrag = [&] { ++drags; };
    roll.onAudition = [&] { ++auditions; };
    roll.onRegionChange = [&](double, double) { ++regions; };
    const juce::Point<float> start{400, 150};
    roll.mouseDown(mouse(roll, start, start));
    roll.mouseUp(mouse(roll, start, start));
    check(edits == 0 && drags == 0, "plain piano-roll click altered notes or started drag");
    roll.mouseDown(mouse(roll, start, start));
    roll.mouseDrag(mouse(roll, {430, 160}, start, true));
    roll.mouseDrag(mouse(roll, {450, 160}, start, true));
    roll.mouseUp(mouse(roll, {450, 160}, start, true));
    check(drags == 1 && edits == 0, "piano-roll drag must export once and preserve notes");
    roll.mouseDoubleClick(mouse(roll, start, start));
    check(auditions == 1, "piano-roll double-click did not audition");
    roll.mouseDown(mouse(roll, {100, 10}, {100, 10}));
    roll.mouseDrag(mouse(roll, {200, 10}, {100, 10}, true));
    roll.mouseUp(mouse(roll, {200, 10}, {100, 10}, true));
    check(regions >= 2 && drags == 1, "range selection triggered a file drag");
    roll.mouseDown(mouse(roll, {849, 10}, {849, 10}));
    roll.mouseUp(mouse(roll, {849, 10}, {849, 10}));
    check(roll.regionStart() < roll.regionEnd(), "ruler click at the right edge selected an empty range");
    roll.setEditable(false);
    roll.mouseDown(mouse(roll, start, start));
    roll.mouseDrag(mouse(roll, {430, 160}, start, true));
    roll.mouseUp(mouse(roll, {430, 160}, start, true));
    check(drags == 2 && edits == 0, "draft piano roll must still export");
    const auto plain = juce::File::getSpecialLocation(juce::File::tempDirectory)
                           .getNonexistentChildFile("humanize-off", ".mid", false);
    const auto varied = juce::File::getSpecialLocation(juce::File::tempDirectory)
                            .getNonexistentChildFile("humanize-on", ".mid", false);
    parameter(*p, "humanize", 0);
    check(p->exportMidi(plain).wasOk(), "plain export failed");
    parameter(*p, "humanize", 1);
    check(p->exportMidi(varied).wasOk() && p->exportMidi(varied).wasOk(), "humanized export failed");
    juce::MemoryBlock first, second, repeat;
    check(plain.loadFileAsData(first) && varied.loadFileAsData(second), "could not read humanize MIDI");
    check(p->exportMidi(varied).wasOk() && varied.loadFileAsData(repeat), "humanize repeat export failed");
    check(first != second && second == repeat, "humanize was not deterministic or did not change the MIDI");
    plain.deleteFile();
    varied.deleteFile();
    parameter(*p, "humanize", 0);
}

void renderMusicalControlPreviews(const juce::File& directory) {
    check(directory.createDirectory().wasOk(), "control preview directory");
    auto p = std::make_unique<Processor>();
    p->setInterfaceLanguage(1);
    auto editor = std::make_unique<GeneticVSTComposerJUCEAudioProcessorEditor>(*p);
    const auto snapshot = [&](const char* name, int w, int h) {
        editor->setSize(w, h);
        editor->refreshDisplay();
        const auto picture = editor->createComponentSnapshot(editor->getLocalBounds(), true);
        juce::FileOutputStream output(directory.getChildFile(name));
        check(output.openedOk() && output.setPosition(0) && output.truncate().wasOk() &&
                  juce::PNGImageFormat().writeImageToStream(picture, output), "control snapshot");
    };
    snapshot("controls-pl.png", 1180, 900);
    snapshot("controls-pl-compact.png", 870, 630);
    auto* add = dynamic_cast<juce::ComboBox*>(editor->findChildWithID("add-phrase-layer"));
    parameter(*p, "customSearch", 1);
    parameter(*p, "searchPopulation", 24);
    parameter(*p, "searchGenerations", 8);
    add->setSelectedId(1, juce::sendNotificationSync);
    awaitSearch(*p);
    editor->refreshDisplay();
    snapshot("melody-bass-pl.png", 1180, 900);
    snapshot("melody-bass-pl-compact.png", 870, 630);
    auto* options = dynamic_cast<juce::Button*>(editor->findChildWithID("search-details"));
    options->onClick();
    snapshot("melody-options-pl.png", 1180, 900);
    options->onClick();
    p->undo();
    editor->refreshDisplay();
    auto* more = dynamic_cast<juce::Button*>(editor->findChildWithID("character-controls"));
    check(more && bool(more->onClick), "expanded control action missing");
    more->onClick();
    snapshot("controls-more-pl.png", 1180, 900);
    more->onClick();
    check(p->previewAdjustment(0, p->selectedClip().length, composer::PhraseAdjustment::Denser).wasOk(), "shape snapshot setup");
    snapshot("controls-preview-pl.png", 1180, 900);
    p->discardDraft();
    auto s = p->microtonalSnapshot().settings;
    s.tuning.divisions = 19;
    std::string error;
    check(microtonal::setDegreePalette(s, "0 3 6 8 11 14 17", error) && p->setMicrotonalSettings(s).wasOk(),
          "micro palette snapshot setup");
    microtonal::Clip c;
    c.tuning = s.tuning;
    c.count = 16;
    for (int i = 0; i < c.count; ++i)
        c.notes[size_t(i)] = {double(i), .75, s.palette[size_t(i % 7)] + (i / 7 % 2) * 19, 90, false};
    p->setMicrotonalClip(c);
    p->setTunedSystem(true);
    editor->showMelodyComposer();
    snapshot("controls-tuned-pl.png", 1180, 900);
    snapshot("controls-tuned-pl-compact.png", 870, 630);
    editor->showMicrotonalChords();
    snapshot("controls-microtonal-pl.png", 1180, 900);
    snapshot("controls-microtonal-pl-compact.png", 870, 630);
    p->setTunedSystem(false);
    p->setInterfaceLanguage(0);
    editor->showMelodyComposer();
    snapshot("controls-en.png", 1180, 900);
    snapshot("controls-en-compact.png", 870, 630);
}
