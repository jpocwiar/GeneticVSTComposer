#pragma once
#include "ComposerTheme.h"
#include "EditorFormat.h"
#include "MicrotonalEngine.h"

// The same slot is a compact selection button in the editor and a performance pad in Live.
class MicrotonalVariationPad : public juce::TextButton {
  public:
    void setPhrase(int index, const microtonal::Clip& clip, bool live, bool padsEnabled, bool polish) {
        expanded = live;
        number = juce::String(index + 1).paddedLeft('0', 2);
        const auto key = juce::String::charToString("1234567890-="[index]);
        mapping = (polish ? "Klawisz " : "Key ") + key;
        if (padsEnabled)
            mapping += "   /   MIDI " + juce::String(48 + index);
        pinned = clip.favourite;
        pinText = polish ? juce::String::fromUTF8("Przypięty") : juce::String("Pinned");
        count = clip.count;
        emptyText = polish ? "Pusty" : "Empty";
        juce::String caption = number + (pinned ? " *" : "") + "  /  " + juce::String(count);
        setButtonText(caption);
        setTitle((polish ? "Wariant " : "Variation ") + number);
        notes.clear();
        if (live && count > 0) {
            auto bounds = std::minmax_element(clip.notes.begin(), clip.notes.begin() + count,
                                              [](const auto& a, const auto& b) { return a.degree < b.degree; });
            const int low = bounds.first->degree, high = bounds.second->degree;
            for (int i = 0; i < count; ++i) {
                const auto& n = clip.notes[size_t(i)];
                const float y = low == high ? 0.5f : float(high - n.degree) / float(high - low);
                notes.addRectangle(float(n.start / clip.length), y * 0.90f,
                                   float(n.duration / clip.length), 0.10f);
            }
        }
        repaint();
    }
    void setPerformanceState(const juce::String& label, juce::Colour colour, bool highlighted) {
        state = label;
        tint = colour;
        marked = highlighted;
        setDescription(label + "   " + mapping + (pinned ? "   " + pinText : juce::String()));
        setColour(buttonColourId, highlighted ? colour.darker(0.65f) : palette::surface);
        repaint();
    }
    void setLoopProgress(float value) {
        const int pixels = value < 0 ? -1 : juce::roundToInt(value * (getWidth() - 30));
        if (progressPixels != pixels) {
            progressPixels = pixels;
            repaint();
        }
    }

  private:
    void paintButton(juce::Graphics& g, bool over, bool down) override {
        if (!expanded) {
            juce::TextButton::paintButton(g, over, down);
            return;
        }
        const auto box = getLocalBounds().toFloat().reduced(1);
        const auto fill = marked ? palette::panel.interpolatedWith(tint, 0.15f) : palette::panel;
        g.setColour(over && isEnabled() ? fill.brighter(down ? 0.16f : 0.08f) : fill);
        g.fillRoundedRectangle(box, 8);
        g.setColour(hasKeyboardFocus(true) ? palette::text : marked ? tint : palette::line);
        g.drawRoundedRectangle(box, 8, marked || hasKeyboardFocus(true) ? 2.0f : 1.0f);
        auto inner = getLocalBounds().reduced(15, 10);
        const auto header = inner.removeFromTop(35);
        g.setColour(count ? palette::text : palette::muted);
        g.setFont(font(29, true));
        g.drawText(number, header.withWidth(58), juce::Justification::centredLeft);
        g.setFont(font(16, true));
        g.setColour(tint);
        g.drawFittedText(count ? state : emptyText, header.withTrimmedLeft(60), juce::Justification::centredRight, 1);
        const auto footer = inner.removeFromBottom(22);
        g.setFont(font(15));
        g.setColour(palette::muted);
        g.drawText(mapping, footer, juce::Justification::centredLeft);
        if (pinned) {
            g.setColour(palette::gold);
            g.drawText(pinText, footer, juce::Justification::centredRight);
        }
        const auto plot = inner.reduced(0, 5).toFloat();
        g.setColour((marked ? tint : palette::muted).withAlpha(isEnabled() ? 0.90f : 0.36f));
        g.fillPath(notes, juce::AffineTransform::scale(plot.getWidth(), plot.getHeight())
                              .translated(plot.getX(), plot.getY()));
        if (progressPixels >= 0) {
            const auto track = inner.withHeight(3).withY(inner.getBottom()).toFloat();
            g.setColour(palette::line);
            g.fillRect(track);
            g.setColour(palette::teal);
            g.fillRect(track.withWidth(std::min(track.getWidth(), float(progressPixels))));
        }
    }
    bool expanded = false, pinned = false, marked = false;
    int count = 0, progressPixels = -1;
    juce::String number, mapping, state, emptyText, pinText;
    juce::Colour tint = palette::muted;
    juce::Path notes;
};
