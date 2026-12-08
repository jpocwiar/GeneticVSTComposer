#include "PianoRoll.h"
#include "ComposerTheme.h"
#include "EditorFormat.h"
#include "InterfaceText.h"
#include <cmath>
using namespace palette;

PianoRoll::PianoRoll() {
    setWantsKeyboardFocus(true);
    setNoteEditing(false);
}
void PianoRoll::setNoteEditing(bool enabled) {
    noteEditing = enabled;
    setMouseCursor(enabled ? juce::MouseCursor::NormalCursor : juce::MouseCursor::DraggingHandCursor);
    setTooltip(
        enabled
            ? "Edit notes: click to add, drag to move or resize; right-click to delete. Shift-click locks. "
              "Microtonal passing notes are chosen by the generator."
            : "Drag the piano roll to an instrument track to export MIDI. Double-click to audition. "
              "Shift-click a note to lock it. Drag the bar ruler to loop a section; double-click the ruler "
              "to clear the selection. Enable Edit notes for "
              "manual editing.");
    repaint();
}
void PianoRoll::setMicrotonal(bool enabled) {
    if (microtonal != enabled) {
        microtonal = enabled;
        repaint();
    }
}
void PianoRoll::setClip(const composer::Clip& c, bool resetView) {
    const auto previous = chosen >= 0 && chosen < clip.count ? clip.notes[chosen] : composer::Note{};
    const bool retainSelection = !resetView && chosen >= 0;
    const bool otherSystem = c.standardTuning() != clip.standardTuning() || c.baseHz != clip.baseHz ||
                             !pitch::sameTuning(c.tuning, clip.tuning);
    resetView = resetView || c.seed != clip.seed || otherSystem;
    tuned = !c.standardTuning();
    divisions = std::max(1, c.tuning.divisions);
    topDegree = tuned ? std::max(0, pitch::highestDegree(c.tuning, c.baseHz)) : 127;
    clip = c;
    sourceActivity.fill(0);
    if (resetView) {
        selectionStart = 0;
        selectionEnd = clip.length;
    } else {
        selectionStart = std::min(selectionStart, std::max(0.0, clip.length - clip.grid));
        selectionEnd = juce::jlimit(selectionStart + clip.grid, clip.length, selectionEnd);
    }
    chosen = -1;
    if (retainSelection)
        for (int i = 0; i < c.count; ++i)
            if (c.notes[i].pitch == previous.pitch && c.notes[i].start == previous.start) {
                chosen = i;
                break;
            }
    if (!resetView) {
        repaint();
        return;
    }
    if (tuned) {
        // At least an octave of degrees, around the phrase.
        low = c.count ? c.notes[0].pitch : 0;
        high = low;
        for (int i = 0; i < c.count; ++i) {
            low = std::min(low, c.notes[i].pitch);
            high = std::max(high, c.notes[i].pitch);
        }
        low = std::max(0, low - 2);
        high = std::min(topDegree, std::max(low + divisions, high + 2));
        low = std::max(0, std::min(low, high - divisions));
        repaint();
        return;
    }
    low = 60;
    high = 72;
    for (int i = 0; i < c.count; ++i) {
        low = std::min(low, c.notes[i].pitch);
        high = std::max(high, c.notes[i].pitch);
    }
    low = std::max(0, low - 3);
    high = std::min(127, std::max(low + 17, high + 3));
    repaint();
}
void PianoRoll::setPitchSpace(PitchSpace next) {
    const bool same = pitch::sameTuning(next.tuning, space.tuning) && next.baseHz == space.baseHz &&
                      next.tonic == space.tonic && next.degrees == space.degrees && next.name == space.name &&
                      (next.scale ? next.scale->id : "") == (space.scale ? space.scale->id : "");
    if (same)
        return;
    space = std::move(next);
    repaint();
}
void PianoRoll::setTransposition(int steps) {
    if (transposition != steps) {
        transposition = steps;
        if (tuned)
            repaint();
    }
}
bool PianoRoll::ownSpace() const {
    return tuned && pitch::sameTuning(space.tuning, clip.tuning) && space.baseHz == clip.baseHz;
}
juce::String PianoRoll::degreeName(int degree, bool withOctave) const {
    if (!ownSpace())
        return juce::String::fromUTF8(pitch::noteName(clip.tuning, clip.baseHz, degree, 0, withOctave).c_str());
    return juce::String::fromUTF8(
        (space.scale ? pitch::scaleNoteName(clip.tuning, clip.baseHz, degree, space.tonic, *space.scale, withOctave)
                     : pitch::noteName(clip.tuning, clip.baseHz, degree, space.tonic, withOctave))
            .c_str());
}
bool PianoRoll::inScale(int degree) const {
    if (!ownSpace() || space.degrees.empty())
        return true;
    const int relative = ((degree - space.tonic) % divisions + divisions) % divisions;
    return std::find(space.degrees.begin(), space.degrees.end(), relative) != space.degrees.end();
}
void PianoRoll::setReference(const composer::Clip& c, bool visible) {
    reference = c;
    showReference = visible;
    repaint();
}
void PianoRoll::setHarmony(const composer::Harmony& h) {
    harmony = h;
    repaint();
}
void PianoRoll::selectAllTime() {
    setRegion(0, clip.length);
}
void PianoRoll::setRegion(double start, double end) {
    selectionStart = juce::jlimit(0.0, clip.length - clip.grid, start);
    selectionEnd = juce::jlimit(selectionStart + clip.grid, clip.length, end);
    if (onRegionChange)
        onRegionChange(selectionStart, selectionEnd);
    repaint();
}
void PianoRoll::setActivity(const GeneticVSTComposerJUCEAudioProcessor::VisualState& state,
                            bool showingAudible, bool animate, float elapsed) {
    bool changedEnergy = false;
    const float attack = animate ? 1.0f - std::exp(-elapsed * 40.0f) : 1.0f;
    const float release = animate ? 1.0f - std::exp(-elapsed * 9.0f) : 1.0f;
    auto smooth = [&](float& current, float target) {
        const float next = current + (target - current) * (target > current ? attack : release);
        changedEnergy |= std::abs(next - current) > 0.001f;
        current = next < 0.001f ? 0.0f : next;
    };
    std::array<float, composer::maxNotes> sourceLevels{};
    for (size_t pitch = 0; pitch < noteActivity.size(); ++pitch) {
        smooth(noteActivity[pitch], state.notes[pitch]);
        const int source = state.sourceNotes[pitch];
        if (showingAudible && source >= 0 && source < clip.count)
            sourceLevels[size_t(source)] = std::max(sourceLevels[size_t(source)], state.notes[pitch]);
    }
    for (size_t i = 0; i < sourceActivity.size(); ++i)
        smooth(sourceActivity[i], sourceLevels[i]);
    if (changedEnergy)
        repaint();
}
void PianoRoll::setPlayhead(double beat) {
    if (playhead != beat) {
        playhead = beat;
        repaint();
    }
}
juce::Rectangle<float> PianoRoll::gridArea() const {
    return {48, 44, float(getWidth() - 49), float(getHeight() - 69)};
}
juce::Rectangle<float> PianoRoll::noteRect(const composer::Note& n) const {
    auto r = gridArea();
    const float row = r.getHeight() / (high - low + 1);
    // Microtonal notes sit between rows: E half-flat is half a row below E.
    const float pitch = n.pitch + (microtonal && !tuned ? n.cents / 100.0f : 0.0f);
    return {r.getX() + float(n.start / clip.length) * r.getWidth(), r.getY() + (high - pitch) * row + 1,
            std::max(3.0f, float(n.duration / clip.length) * r.getWidth() - 1), std::max(2.0f, row - 2)};
}
double PianoRoll::beatAt(float x) const {
    auto r = gridArea();
    return juce::jlimit(0.0, clip.length - clip.grid,
                        std::floor((x - r.getX()) / r.getWidth() * clip.length / clip.grid) * clip.grid);
}
int PianoRoll::pitchAt(float y) const {
    auto r = gridArea();
    return juce::jlimit(0, maxPitch(), high - int((y - r.getY()) / (r.getHeight() / (high - low + 1))));
}
void PianoRoll::paint(juce::Graphics& g) {
    g.fillAll(background.darker(0.12f));
    const auto r = gridArea();
    const float row = r.getHeight() / (high - low + 1);
    // In a dense tuning (31- or 53-EDO) a row is too low for a name, but the rows of the scale are
    // several rows apart: they are named when their smallest step leaves room for the text.
    int scaleStep = 0;
    if (tuned && ownSpace() && !space.degrees.empty()) {
        scaleStep = divisions - space.degrees.back() + space.degrees.front();
        for (size_t i = 1; i < space.degrees.size(); ++i)
            scaleStep = std::min(scaleStep, space.degrees[i] - space.degrees[i - 1]);
    }
    for (int p = low; p <= high; ++p) {
        const float y = r.getY() + (high - p) * row;
        if (tuned) {
            // Degree lanes named by D11: tonic rows stand out, scale rows are lighter than the rest,
            // names where there is room.
            const bool own = ownSpace();
            const int tonic = own ? space.tonic : 0;
            const bool home = ((p - tonic) % divisions + divisions) % divisions == 0;
            const bool scaleRow = inScale(p);
            g.setColour(home ? juce::Colour(0xff1d2333) : scaleRow ? juce::Colour(0xff19212e) : juce::Colour(0xff131a26));
            g.fillRect(r.getX(), y, r.getWidth(), row);
            g.setColour(home ? violet.withAlpha(0.35f) : scaleRow ? juce::Colour(0xff2c3646) : surface.darker(0.22f));
            g.fillRoundedRectangle(2.0f, y + 0.5f, 42.0f, std::max(1.0f, row - 1.0f), 1.5f);
            if (home || row > 11 || (scaleRow && scaleStep > 0 && row * float(scaleStep) >= 10.0f)) {
                const float height = std::max(row, 10.0f);
                g.setFont(font(row > 11 ? 10.0f : 9.0f));
                g.setColour(home ? text : scaleRow ? muted : muted.withAlpha(0.6f));
                g.drawFittedText(degreeName(p, true), 3, int(y + row / 2 - height / 2), 38, int(height),
                                 juce::Justification::centredRight, 1, 0.7f);
            }
            g.setColour(home ? violet.withAlpha(0.3f) : line.withAlpha(0.3f));
            g.drawHorizontalLine(int(y), r.getX(), r.getRight());
            continue;
        }
        const int pc = p % 12;
        const bool black = pc == 1 || pc == 3 || pc == 6 || pc == 8 || pc == 10;
        g.setColour(black ? juce::Colour(0xff131a26) : juce::Colour(0xff19212e));
        g.fillRect(r.getX(), y, r.getWidth(), row);
        const float energy = noteActivity[size_t(p)];
        g.setColour((black ? surface.darker(0.22f) : juce::Colour(0xff384658))
                        .interpolatedWith(teal, energy * 0.65f));
        g.fillRoundedRectangle(2.0f, y + 0.5f, 42.0f, std::max(1.0f, row - 1.0f), 1.5f);
        if (energy > 0.01f) {
            g.setGradientFill(juce::ColourGradient(teal.withAlpha(energy * 0.16f), r.getX(), y,
                                                   teal.withAlpha(0.0f), r.getX() + 140, y, false));
            g.fillRect(r.getX(), y, r.getWidth(), row);
        }
        if (pc == 0 || (row > 13 && !black)) {
            g.setFont(font(10));
            g.setColour(pc == 0 ? text : muted);
            g.drawText(noteName(p), 4, int(y), 36, int(row), juce::Justification::centredRight);
        }
        g.setColour(line.withAlpha(0.3f));
        g.drawHorizontalLine(int(y), r.getX(), r.getRight());
    }
    const double bar = clip.numerator * 4.0 / clip.denominator;
    const double drawGrid = clip.length > 32 ? 1.0 : clip.grid;
    for (double t = 0; t < clip.length + 0.001; t += drawGrid) {
        const float x = r.getX() + float(t / clip.length) * r.getWidth();
        const bool barLine = std::abs(std::remainder(t, bar)) < 0.001;
        const bool beat = std::abs(t - std::round(t)) < 0.001;
        g.setColour(line.withAlpha(barLine ? 1.0f : (beat ? 0.6f : 0.25f)));
        g.drawVerticalLine(int(x), r.getY(), r.getBottom());
        if (barLine && t < clip.length) {
            g.setFont(font(11, true));
            g.setColour(muted);
            g.drawText(juce::String(int(t / bar) + 1), int(x) + 5, 1, 30, 20,
                       juce::Justification::centredLeft);
        }
    }
    const float selX = r.getX() + float(selectionStart / clip.length) * r.getWidth();
    const float selW = float((selectionEnd - selectionStart) / clip.length) * r.getWidth();
    if (hasTimeSelection()) {
        g.setColour(teal.withAlpha(0.2f));
        g.fillRect(selX, 0.0f, selW, 22.0f);
        g.setColour(teal);
        g.fillRect(selX, 21.0f, selW, 2.0f);
    }
    g.setFont(font(9));
    g.setColour(muted);
    g.drawText(interfaceText("BARS", interfaceLanguage), 3, 1, 40, 20, juce::Justification::centredRight);
    if (tuned) {
        // Chord symbols belong to 12-TET. A phrase in another tuning names its pitch space instead.
        g.setColour(violet);
        auto title = (clip.tuning.rational ? juce::String(clip.tuning.divisions) + " " +
                                                 interfaceText("ratios", interfaceLanguage)
                                           : juce::String(clip.tuning.divisions) + "-EDO");
        if (ownSpace() && space.name.isNotEmpty())
            title += "  /  " + space.name;
        title += "  /  " + juce::String(clip.baseHz, 2) + " Hz";
        // The chosen note: name, degree notation, cents from the base, frequency and the nearest
        // simple ratio.
        juce::String detail;
        if (chosen >= 0 && chosen < clip.count) {
            const int d = clip.notes[chosen].pitch;
            const int n = std::max(1, clip.tuning.divisions);
            const double from = pitch::cents(clip.tuning, d);
            const auto match = pitch::approximateRatio(from);
            juce::String notation = juce::String(d) + "\\" + juce::String(n);
            if (clip.tuning.rational) {
                const auto ratio = clip.tuning.ratios[size_t(d % n)];
                notation = juce::String(ratio.numerator) + "/" + juce::String(ratio.denominator) + " x 2^" +
                           juce::String(d / n);
            }
            const auto name = pitch::hasNoteNames(clip.tuning) ? degreeName(d, true) + "   " : juce::String();
            detail = "     |     " + name + notation + "   " + juce::String(from, 1) + " c   " +
                     juce::String(pitch::frequency(clip.tuning, clip.baseHz, d), 2) + " Hz   " +
                     interfaceText("approx. ", interfaceLanguage) + juce::String(match.ratio.numerator) + "/" +
                     juce::String(match.ratio.denominator) + " (" + juce::String(match.errorCents, 1) + " c)";
        }
        // Keys 60 and up move the phrase by steps of its tuning (D7): the interval by name.
        if (transposition != 0) {
            const auto interval = juce::String::fromUTF8(pitch::intervalName(clip.tuning, transposition).c_str());
            detail += "     |     " + interfaceText("KEYS", interfaceLanguage) + " +" + juce::String(transposition) +
                      (interval.isNotEmpty() ? "  " + interval : juce::String());
        }
        g.drawFittedText(interfaceText("DEGREES", interfaceLanguage) + "  /  " + title + detail, int(r.getX()) + 4,
                         25, int(r.getWidth()) - 8, 17, juce::Justification::centredLeft, 1, 0.8f);
    } else if (harmony.count > 0) {
        for (double offset = 0; offset < clip.length; offset += std::max(0.25, harmony.length)) {
            for (int i = 0; i < harmony.count; ++i) {
                const auto& chord = harmony.chords[i];
                const double start = offset + chord.start;
                if (start >= clip.length)
                    break;
                const float x = r.getX() + float(start / clip.length) * r.getWidth();
                const float width =
                    float(std::min(chord.duration, clip.length - start) / clip.length) * r.getWidth();
                g.setColour(i % 2 == 0 ? surface : panel);
                g.fillRect(x, 25.0f, width - 1, 17.0f);
                g.setColour(gold);
                const auto name = juce::String(composer::chordName(chord));
                g.drawFittedText(name, int(x) + 4, 25, std::max(1, int(width) - 6), 17,
                                 juce::Justification::centredLeft, 1);
            }
        }
    } else {
        g.setColour(muted.withAlpha(0.6f));
        g.drawText(interfaceText("HARMONY  /  create a sequence on Chords", interfaceLanguage),
                   int(r.getX()) + 4, 25, int(r.getWidth()) - 8, 17, juce::Justification::centredLeft);
    }
    g.saveState();
    g.reduceClipRegion(r.toNearestInt());
    g.setColour(teal.withAlpha(0.035f));
    g.fillRect(selX, r.getY(), selW, r.getHeight());
    if (showReference && reference.baseHz == clip.baseHz && pitch::sameTuning(reference.tuning, clip.tuning)) {
        for (int i = 0; i < reference.count; ++i) {
            const auto& n = reference.notes[i];
            bool unchanged = false;
            for (int j = 0; j < clip.count; ++j) {
                const auto& current = clip.notes[j];
                if (current.pitch == n.pitch && (!microtonal || current.cents == n.cents) &&
                    std::abs(current.start - n.start) < 0.001 &&
                    std::abs(current.duration - n.duration) < 0.001) {
                    unchanged = true;
                    break;
                }
            }
            if (!unchanged) {
                g.setColour(gold.withAlpha(0.55f));
                g.drawRoundedRectangle(noteRect(n).reduced(0.5f), 2, 1);
            }
        }
    }
    for (int i = 0; i < clip.count; ++i) {
        const auto& n = clip.notes[i];
        auto bounds = noteRect(n);
        const float energy = playhead >= 0 ? sourceActivity[size_t(i)] : 0.0f;
        const auto colour = n.locked ? gold
                            : microtonal && n.cents != 0
                                ? violet
                                : teal.interpolatedWith(accent, float(n.pitch % 12) / 18.0f);
        if (energy > 0.01f) {
            g.setColour(colour.withAlpha(energy * 0.12f));
            g.fillRoundedRectangle(bounds.expanded(5, 3), 4);
            g.setColour(colour.withAlpha(energy * 0.18f));
            g.fillRoundedRectangle(bounds.expanded(2, 1), 3);
        }
        const auto fill = colour.withAlpha(0.65f + n.velocity / 127.0f * 0.3f)
                              .interpolatedWith(juce::Colours::white, energy * 0.45f);
        g.setGradientFill(juce::ColourGradient(fill.brighter(0.10f), bounds.getTopLeft(), fill.darker(0.17f),
                                               bounds.getBottomLeft(), false));
        g.fillRoundedRectangle(bounds, 2.5f);
        g.setColour(juce::Colours::white.withAlpha(0.16f + energy * 0.25f));
        g.fillRoundedRectangle(bounds.withHeight(1), 0.5f);
        if (i == chosen) {
            g.setColour(text);
            g.drawRoundedRectangle(bounds.reduced(0.5f), 2, 1);
        }
        if (bounds.getWidth() > 28 && bounds.getHeight() > 10) {
            g.setFont(font(9, true));
            g.setColour(background);
            // A phrase in another tuning names its degree, as the rows do, not a 12-TET key.
            g.drawText(tuned ? degreeName(n.pitch, true) : noteName(n, microtonal), bounds.toNearestInt().reduced(3, 0),
                       juce::Justification::centredLeft);
        }
    }
    if (hasTimeSelection()) {
        g.setColour(background.withAlpha(0.48f));
        g.fillRect(r.getX(), r.getY(), selX - r.getX(), r.getHeight());
        g.fillRect(selX + selW, r.getY(), std::max(0.0f, r.getRight() - selX - selW), r.getHeight());
        g.setColour(teal.withAlpha(0.7f));
        g.drawVerticalLine(int(selX), r.getY(), r.getBottom());
        g.drawVerticalLine(int(selX + selW), r.getY(), r.getBottom());
    }
    if (playhead >= 0) {
        const float x = r.getX() + float(playhead / clip.length) * r.getWidth();
        g.setGradientFill(
            juce::ColourGradient(teal.withAlpha(0.0f), x - 34, 0, teal.withAlpha(0.16f), x, 0, false));
        g.fillRect(x - 34, r.getY(), 34.0f, r.getHeight());
        g.setColour(teal.withAlpha(0.12f));
        g.fillRect(x - 3, r.getY(), 6.0f, r.getHeight());
        g.setColour(juce::Colours::white.withAlpha(0.88f));
        g.drawLine(x, r.getY(), x, r.getBottom(), 1.2f);
        juce::Path marker;
        marker.addTriangle(x - 4, r.getY(), x + 4, r.getY(), x, r.getY() + 6);
        g.setColour(teal);
        g.fillPath(marker);
    }
    g.restoreState();
    for (int i = 0; i < clip.count; ++i) {
        const auto& n = clip.notes[i];
        const float x = r.getX() + float(n.start / clip.length) * r.getWidth();
        g.setColour(i == chosen ? text : (n.locked ? gold.withAlpha(0.7f) : teal.withAlpha(0.6f)));
        const float h = n.velocity / 127.0f * 17;
        g.fillRect(x, r.getBottom() + 23 - h, 3.0f, h);
    }
    g.setColour(muted);
    g.setFont(font(9));
    g.drawText(chosen >= 0 ? "V " + juce::String(clip.notes[chosen].velocity)
                           : interfaceText("VEL", interfaceLanguage),
               4, getHeight() - 22,
               36, 20, juce::Justification::centredRight);
}
void PianoRoll::mouseDown(const juce::MouseEvent& e) {
    grabKeyboardFocus();
    changed = false;
    changingVelocity = false;
    dragArmed = midiDragged = false;
    selectingTime = e.mods.isLeftButtonDown() && e.position.y < 24 && e.position.x >= gridArea().getX();
    if (selectingTime) {
        selectionAnchor = std::min(beatAt(e.position.x), clip.length - clip.grid);
        selectionStart = selectionAnchor;
        selectionEnd = std::min(clip.length, selectionAnchor + clip.grid);
        if (onRegionChange)
            onRegionChange(selectionStart, selectionEnd);
        repaint();
        return;
    }
    if (!noteEditing || !editable) {
        chosen = -1;
        for (int i = clip.count - 1; i >= 0; --i)
            if (noteRect(clip.notes[i]).expanded(1).contains(e.position)) {
                chosen = i;
                break;
            }
        if (editable && chosen >= 0 && e.mods.isShiftDown() && e.mods.isLeftButtonDown()) {
            clip.notes[chosen].locked = !clip.notes[chosen].locked;
            if (onEdit)
                onEdit(clip);
        } else
            dragArmed = e.mods.isLeftButtonDown() && clip.count > 0;
        repaint();
        return;
    }
    if (e.position.y >= gridArea().getBottom() && e.position.x >= gridArea().getX()) {
        float distance = 9.0f;
        int nearest = -1;
        for (int i = 0; i < clip.count; ++i) {
            const float x = noteRect(clip.notes[i]).getX();
            if (std::abs(x - e.position.x) < distance) {
                distance = std::abs(x - e.position.x);
                nearest = i;
            }
        }
        if (nearest >= 0) {
            chosen = nearest;
            if (!clip.notes[chosen].locked) {
                changingVelocity = true;
                mouseDrag(e);
            }
        }
        return;
    }
    chosen = -1;
    for (int i = clip.count - 1; i >= 0; --i)
        if (noteRect(clip.notes[i]).expanded(1).contains(e.position)) {
            chosen = i;
            break;
        }
    if (chosen >= 0) {
        if (e.mods.isShiftDown()) {
            clip.notes[chosen].locked = !clip.notes[chosen].locked;
            if (onEdit)
                onEdit(clip);
        } else if (e.mods.isPopupMenu()) {
            if (!clip.notes[chosen].locked) {
                for (int i = chosen; i < clip.count - 1; ++i)
                    clip.notes[i] = clip.notes[i + 1];
                --clip.count;
                if (onEdit)
                    onEdit(clip);
                chosen = -1;
            }
        } else {
            original = clip.notes[chosen];
            resizingNote = e.position.x > noteRect(original).getRight() - 6;
        }
    } else if (gridArea().contains(e.position) && !e.mods.isPopupMenu() && clip.count < composer::maxNotes) {
        chosen = clip.count++;
        clip.notes[chosen] = {beatAt(e.position.x), clip.grid, pitchAt(e.position.y), 96, false};
        original = clip.notes[chosen];
        resizingNote = true;
        changed = true;
    }
    repaint();
}
void PianoRoll::mouseDrag(const juce::MouseEvent& e) {
    if (dragArmed && !midiDragged && e.getDistanceFromDragStart() > 5) {
        midiDragged = true;
        if (onMidiDrag)
            onMidiDrag();
        return;
    }
    if (selectingTime) {
        const double end = beatAt(e.position.x);
        selectionStart = std::min(selectionAnchor, end);
        selectionEnd = std::min(clip.length, std::max(selectionAnchor, end) + clip.grid);
        if (onRegionChange)
            onRegionChange(selectionStart, selectionEnd);
        repaint();
        return;
    }
    if (!editable || !noteEditing)
        return;
    if (chosen < 0 || clip.notes[chosen].locked || e.mods.isShiftDown() || e.mods.isPopupMenu())
        return;
    auto& n = clip.notes[chosen];
    if (changingVelocity)
        n.velocity =
            juce::jlimit(1, 127, int(std::round((gridArea().getBottom() + 23 - e.position.y) / 17 * 127)));
    else if (resizingNote)
        n.duration =
            juce::jlimit(clip.grid, clip.length - n.start, beatAt(e.position.x) + clip.grid - n.start);
    else {
        const double delta =
            std::round(e.getDistanceFromDragStartX() / gridArea().getWidth() * clip.length / clip.grid) *
            clip.grid;
        n.start = juce::jlimit(0.0, clip.length - n.duration, original.start + delta);
        n.pitch = juce::jlimit(0, maxPitch(),
                               original.pitch - int(std::round(e.getDistanceFromDragStartY() /
                                                               (gridArea().getHeight() / (high - low + 1)))));
    }
    changed = true;
    repaint();
}
void PianoRoll::mouseUp(const juce::MouseEvent&) {
    if (changed && onEdit)
        onEdit(clip);
    changed = false;
    selectingTime = changingVelocity = false;
    dragArmed = false;
}
void PianoRoll::mouseDoubleClick(const juce::MouseEvent& e) {
    if (e.position.y < 24 && e.position.x >= gridArea().getX()) {
        selectAllTime();
        return;
    }
    if (!noteEditing && onAudition)
        onAudition();
}
void PianoRoll::mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails& w) {
    int shift = w.deltaY > 0 ? 2 : -2;
    if (low + shift >= 0 && high + shift <= 127) {
        low += shift;
        high += shift;
        repaint();
    }
}
bool PianoRoll::keyPressed(const juce::KeyPress& k) {
    if (k.getModifiers().isCommandDown() && k.getKeyCode() == 'A') {
        selectAllTime();
        return true;
    }
    if (!editable || chosen < 0)
        return false;
    auto& n = clip.notes[chosen];
    if (k.getTextCharacter() == 'l' || k.getTextCharacter() == 'L')
        n.locked = !n.locked;
    else if (!noteEditing)
        return false;
    else if (!n.locked && (k.getKeyCode() == juce::KeyPress::deleteKey ||
                           k.getKeyCode() == juce::KeyPress::backspaceKey)) {
        for (int i = chosen; i < clip.count - 1; ++i)
            clip.notes[i] = clip.notes[i + 1];
        --clip.count;
        chosen = -1;
    } else if (!n.locked && k.getKeyCode() == juce::KeyPress::upKey)
        n.pitch = std::min(maxPitch(), n.pitch + 1);
    else if (!n.locked && k.getKeyCode() == juce::KeyPress::downKey)
        n.pitch = std::max(0, n.pitch - 1);
    else
        return false;
    if (onEdit)
        onEdit(clip);
    repaint();
    return true;
}
