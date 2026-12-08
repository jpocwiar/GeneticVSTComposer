#pragma once
#include <JuceHeader.h>
#include <memory>
class GeneticVSTComposerJUCEAudioProcessor;

// The Chords page of the microtonal module: its pitch and rhythm settings in the left column, the
// chord sequence on degree lanes, the chord search and the duet with the selected phrase. The
// Melody page is shared by every system (docs/TUNING_SYSTEMS_PLAN_PL.md, step 6).
class MicrotonalChordPanel : public juce::Component {
  public:
    explicit MicrotonalChordPanel(GeneticVSTComposerJUCEAudioProcessor&);
    ~MicrotonalChordPanel() override;
    void refreshDisplay();
    void togglePlayback();
    void resized() override;
    void paint(juce::Graphics&) override;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MicrotonalChordPanel)
};
