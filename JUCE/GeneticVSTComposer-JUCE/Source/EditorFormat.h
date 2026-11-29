#pragma once
#include "ComposerEngine.h"
#include <JuceHeader.h>

// Shared by the piano roll, the guide and the editor. Call sites stay identical to the
// helpers that used to live in PluginEditor.cpp.
inline juce::Font font(float size, bool bold = false) {
#if JUCE_MAC
    return juce::Font(juce::FontOptions("Avenir Next", size, bold ? juce::Font::bold : juce::Font::plain));
#else
    return juce::Font(juce::FontOptions(size, bold ? juce::Font::bold : juce::Font::plain));
#endif
}
// Leave room for the DAW's window frame when choosing a new size from the zoom menu.
inline juce::Point<int> fittedEditorSize(juce::Rectangle<int> displayArea, float maximumZoom) {
    const float fit = std::min((displayArea.getWidth() - 24) / 1180.0f, (displayArea.getHeight() - 48) / 900.0f);
    const float scale = juce::jlimit(0.7f, maximumZoom, fit);
    return {std::max(870, juce::roundToInt(1180 * scale)), std::max(630, juce::roundToInt(900 * scale))};
}
inline juce::String noteName(int pitch) {
    return juce::MidiMessage::getMidiNoteName(pitch, true, true, 4);
}
// E4-50 is E4 a quarter tone flat.
inline juce::String noteName(const composer::Note& note, bool microtonal) {
    if (!microtonal || note.cents == 0)
        return noteName(note.pitch);
    return noteName(note.pitch) + (note.cents > 0 ? "+" : "") + juce::String(note.cents);
}
