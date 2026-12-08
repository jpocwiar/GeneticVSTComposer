#include "BankPresetLibrary.h"
#include "PluginEditor.h"
#include <memory>
#include <stdexcept>

namespace {
using Processor = GeneticVSTComposerJUCEAudioProcessor;
void check(bool ok, const char* message) {
    if (!ok)
        throw std::runtime_error(message);
}
juce::ValueTree state(Processor& p) {
    juce::MemoryBlock data;
    p.getStateInformation(data);
    return juce::ValueTree::fromXml(
        *juce::AudioProcessor::getXmlFromBinary(data.getData(), int(data.getSize())));
}
struct TestLibrary {
    juce::File directory = juce::File::getSpecialLocation(juce::File::tempDirectory)
                               .getNonexistentChildFile("genetic-preset-test", "", false);
    ~TestLibrary() { directory.deleteRecursively(); }
};
void snapshot(juce::Component& component, const juce::File& directory, const char* name) {
    if (directory == juce::File())
        return;
    check(directory.createDirectory().wasOk(), "preset snapshot directory");
    juce::FileOutputStream stream(directory.getChildFile(name));
    check(stream.openedOk(), "preset snapshot output");
    stream.setPosition(0);
    stream.truncate();
    juce::PNGImageFormat png;
    png.writeImageToStream(component.createComponentSnapshot(component.getLocalBounds()), stream);
}
} // namespace

void runBankPresetTests(const juce::File& screenshots) {
    TestLibrary temp;
    BankPresetLibrary library(temp.directory);
    check(library.files().isEmpty() && !temp.directory.exists(), "opening library created files");
    for (const char* name : {"", "../escape", "a/b", "a\\b", "CON", "LPT1", "NUL.x", "trailing.", " leading"})
        check(BankPresetLibrary::validateName(name).failed(), "unsafe preset name accepted");
    check(BankPresetLibrary::validateName(juce::String::repeatedString("a", 81)).failed(), "long name accepted");
    check(BankPresetLibrary::validateName("Riff #01 @ 140").wasOk(), "valid musical preset name rejected");
    const auto name = juce::String::fromUTF8("Nocny motyw łąka");
    auto p = std::make_unique<Processor>();
    auto clip = p->selectedClip();
    clip.notes[0].locked = true;
    clip.notes[0].velocity = 61;
    clip.favourite = true;
    p->setClip(4, clip);
    p->selectClip(4);
    check(p->setCustomHarmony("Cm:4 Ab:4 Eb:4 Bb:4").wasOk(), "preset harmony setup");
    p->useSelectedAsGroove();
    p->captureComparison();
    auto* swing = p->parameters.getParameter("swing");
    swing->setValueNotifyingHost(swing->convertTo0to1(0.31f));
    // The merged preset format must retain Compose as well as both note workspaces.
    check(p->captureMotif(0, clip.length).wasOk() && p->setCompositionRole(2).wasOk() &&
              p->preferVariation(4, 0).wasOk(), "preset creative context setup");
    check(p->createComposition().wasOk() &&
              p->updateCompositionSection(1, "Bridge", 3, 0.8f, 0.9f).wasOk() &&
              p->setCompositionSectionHarmony(1, "Am:4 F:4 G7:4").wasOk(), "preset sections setup");
    auto micro = p->microtonalSnapshot().clip;
    micro.count = 1;
    micro.notes[0] = {0, 0.5, 3, 83, true};
    p->setMicrotonalClip(micro);
    p->setMicrotonalMode(true);
    check(library.save(*p, name).wasOk(), "named preset save failed");
    check(p->bankPresetName() == name && library.files().size() == 1, "saved preset not in library");
    const auto saved = library.find(name);
    const auto originalBytes = saved.loadFileAsString();
    auto restored = std::make_unique<Processor>();
    check(restored->loadBank(saved).wasOk(), "named preset load failed");
    check(state(*p).isEquivalentTo(state(*restored)), "preset failed to restore the complete document");
    const auto composition = restored->compositionSnapshot();
    check(composition.sections.size() == 4 && composition.sections[1].name == "Bridge" &&
              composition.sections[1].harmony.count == 3 && composition.role == 2 &&
              composition.preserveHook && composition.preference.comparisons == 1,
          "named preset lost Compose sections, motif or learned preferences");
    check(!restored->previewRequested() && !restored->hasDraft(), "preset restored transient playback");
    // Duplicate names never silently replace data, including different letter casing.
    p->setBankPresetName("Unsaved edit");
    clip.notes[0].velocity = 105;
    p->setClip(4, clip);
    check(library.save(*p, name.toUpperCase()).failed(), "duplicate name overwritten without approval");
    check(p->bankPresetName() == "Unsaved edit" && saved.loadFileAsString() == originalBytes,
          "failed save changed preset identity or file");
    check(library.save(*p, name.toUpperCase(), true).wasOk(), "explicit preset update failed");
    check(library.files().size() == 1 && p->bankPresetName() == name, "update duplicated or renamed preset");
    check(restored->loadBank(saved).wasOk() && restored->selectedClip().notes[0].velocity == 105,
          "preset update did not reach disk");
    check(state(*p).isEquivalentTo(state(*restored)), "preset update lost part of the merged document");
    check(library.save(*p, "Another bank").wasOk() && library.files().size() == 2, "save as lost original preset");

    // A failed replacement leaves both the previous destination and current name intact.
    const auto blocked = temp.directory.getChildFile("Blocked.genetic");
    check(blocked.createDirectory().wasOk(), "failed-write fixture");
    check(p->saveBank(blocked, "Blocked").failed() && blocked.isDirectory() &&
              p->bankPresetName() == "Another bank", "failed write changed destination or current preset");
    const auto exportFile = temp.directory.getChildFile("Portable.genetic");
    check(p->saveBank(exportFile).wasOk() && restored->loadBank(exportFile).wasOk(), "portable bank export");
    check(restored->bankPresetName() == "Another bank", "portable export lost preset name");

    // Older .genetic files have no name metadata; derive a useful name from the file.
    auto legacy = state(*p);
    legacy.removeProperty("presetName", nullptr);
    juce::MemoryBlock bytes;
    juce::AudioProcessor::copyXmlToBinary(*legacy.createXml(), bytes);
    const auto legacyFile = temp.directory.getChildFile("Legacy bank.genetic");
    check(legacyFile.replaceWithData(bytes.getData(), bytes.getSize()) && restored->loadBank(legacyFile).wasOk(),
          "old bank file rejected");
    check(restored->bankPresetName() == "Legacy bank", "old bank did not acquire its filename");
    auto session = std::make_unique<Processor>();
    session->setStateInformation(bytes.getData(), int(bytes.getSize()));
    check(session->bankPresetName().isEmpty(), "old DAW session inherited a preset name");
    const auto invalid = temp.directory.getChildFile("Invalid.genetic");
    check(invalid.replaceWithText("not a bank"), "invalid preset fixture");
    const auto before = state(*restored);
    check(restored->loadBank(invalid).failed() && before.isEquivalentTo(state(*restored)),
          "invalid preset changed the current document");

    // The name is carried inside the DAW state, without depending on a library path.
    juce::MemoryBlock daw;
    p->getStateInformation(daw);
    session->setStateInformation(daw.getData(), int(daw.getSize()));
    check(session->bankPresetName() == "Another bank", "DAW restore lost preset identity");

    p->setInterfaceLanguage(1);
    p->setTunedSystem(false);
    auto editor = std::make_unique<GeneticVSTComposerJUCEAudioProcessorEditor>(*p, library);
    editor->setVisible(true);
    juce::Button* save = nullptr;
    juce::Button* selector = nullptr;
    for (auto* child : editor->getChildren())
        if (auto* button = dynamic_cast<juce::Button*>(child)) {
            if (button->getButtonText() == "Another bank")
                selector = button;
            if (button->getButtonText() == "Zapisz jako...")
                save = button;
        }
    check(save && selector, "preset controls missing or untranslated");
    snapshot(*editor, screenshots, "presets-pl.png");
    editor->showChordComposer();
    check(selector->isVisible() && save->isVisible(), "preset controls hidden in Chords");
    editor->showCompositionWorkspace();
    for (bool compact : {false, true}) {
        editor->setSize(compact ? 870 : 1180, compact ? 630 : 900);
        check(selector->isVisible() && save->isVisible(), "preset controls hidden in Compose");
        snapshot(*editor, screenshots, compact ? "presets-compose-pl-compact.png" : "presets-compose-pl.png");
    }
    p->setTunedSystem(true);
    editor->showMicrotonalChords();
    check(selector->isVisible() && save->isVisible(), "preset controls hidden in Chords of another tuning");
    // File import must display the workspace stored in the preset immediately.
    editor->filesDropped({saved.getFullPathName()}, 0, 0);
    check(p->isTunedSystem(), "file import changed the restored tuning system");
    save->onClick();
    auto clickFormButton = [&](juce::Button* button) {
        const auto centre = button->getLocalBounds().getCentre();
        auto* hit = editor->getComponentAt(editor->getLocalPoint(button, centre));
        check(hit == button && !hit->isCurrentlyBlockedByAnotherModalComponent(),
              "preset button is covered or blocked inside the host editor");
        const auto now = juce::Time::getCurrentTime();
        const auto point = centre.toFloat();
        const juce::MouseEvent e{juce::Desktop::getInstance().getMainMouseSource(), point,
            juce::ModifierKeys::leftButtonModifier, 1, 0, 0, 0, 0, hit, hit, now, point, now, 1, false};
        hit->mouseDown(e);
        hit->mouseUp(e);
    };
    auto openForm = [&] {
        auto* form = editor->findChildWithID("bankPresetForm");
        check(form && form->isVisible(), "save form did not open inside the plugin");
        return form;
    };
    auto* dialog = openForm();
    auto* input = dynamic_cast<juce::TextEditor*>(dialog->findChildWithID("presetName"));
    auto* confirm = dynamic_cast<juce::Button*>(dialog->findChildWithID("presetSave"));
    auto* cancel = dynamic_cast<juce::Button*>(dialog->findChildWithID("presetCancel"));
    check(input && confirm && cancel && input->getText() == name, "save form controls or name missing");
    input->setText("../escape", false);
    input->onTextChange();
    check(!confirm->isEnabled(), "save form accepted unsafe name");
    const juce::String fresh = "Wieczorny riff";
    input->setText(fresh, false);
    input->onTextChange();
    check(confirm->isEnabled(), "save form rejected valid name");
    snapshot(*dialog, screenshots, "save-preset-pl.png");
    clickFormButton(cancel);
    check(!dialog->isVisible() && library.find(fresh) == juce::File(), "Cancel did not dismiss without saving");
    save->onClick();
    dialog = openForm();
    input = dynamic_cast<juce::TextEditor*>(dialog->findChildWithID("presetName"));
    input->setText(fresh, false);
    input->onTextChange();
    clickFormButton(dynamic_cast<juce::Button*>(dialog->findChildWithID("presetSave")));
    check(!dialog->isVisible() && library.find(fresh).existsAsFile() && p->bankPresetName() == fresh,
          "Save did not commit and dismiss");
    save->onClick();
    dialog = openForm();
    input = dynamic_cast<juce::TextEditor*>(dialog->findChildWithID("presetName"));
    input->onReturnKey();
    check(dialog->isVisible(), "overwrite lacked confirmation");
    input->onReturnKey();
    check(!dialog->isVisible(), "confirmed overwrite did not dismiss");
    save->onClick();
    dialog = openForm();
    dynamic_cast<juce::TextEditor*>(dialog->findChildWithID("presetName"))->onEscapeKey();
    check(!dialog->isVisible(), "Escape did not dismiss");
    save->onClick();
    editor.reset();
}
