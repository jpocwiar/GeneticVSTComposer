#include "ComposerEngine.h"
#include <algorithm>
#include <cmath>

namespace composer {
Clip adjustPhrase(const Clip& input, double start, double end, PhraseAdjustment action,
                  const Settings& settings, double amount) {
    auto clip = input;
    if (!std::isfinite(start) || !std::isfinite(end) || !std::isfinite(amount) ||
        !std::isfinite(clip.length) || !std::isfinite(clip.grid) || clip.grid <= 0 ||
        start < 0 || end > clip.length || end <= start || amount <= 0 ||
        clip.count <= 0 || clip.count > maxNotes || int(action) < 0 || int(action) > int(PhraseAdjustment::LessMovement))
        return clip;
    amount = std::clamp(amount, 0.0, 1.0);
    const bool pitches = action == PhraseAdjustment::MoreMovement || action == PhraseAdjustment::LessMovement;
    if (!pitches && (settings.lockRhythm || settings.mode == 2))
        return clip;
    if (pitches && settings.mode == 1)
        return clip;
    auto meter = settings;
    sanitise(meter.harmony);
    meter.numerator = clip.numerator;
    meter.denominator = clip.denominator;
    meter.groups = clip.groups;
    meter.groupCount = clip.groupCount;
    meter.groupUnit = clip.groupUnit;
    std::vector<int> editable;
    for (int i = 0; i < clip.count; ++i)
        if (!clip.notes[size_t(i)].locked && clip.notes[size_t(i)].start >= start &&
            clip.notes[size_t(i)].start < end)
            editable.push_back(i);
    const int budget = int(std::lround(editable.size() * amount));
    if (action == PhraseAdjustment::Denser) {
        // Split a sustain, or fill an available grid cell in the following gap.
        int changed = 0;
        const int originalCount = clip.count;
        for (int index : editable) {
            if (changed >= budget || clip.count == maxNotes)
                break;
            auto& note = clip.notes[size_t(index)];
            double availableEnd = end;
            for (int j = 0; j < originalCount; ++j)
                if (clip.notes[size_t(j)].start > note.start + 1e-8)
                    availableEnd = std::min(availableEnd, clip.notes[size_t(j)].start);
            const double split = std::ceil((note.start + clip.grid - 1e-8) / clip.grid) * clip.grid;
            const bool sustain = note.start + note.duration >= split + clip.grid - 1e-8;
            const double finish = std::min(availableEnd, sustain ? note.start + note.duration
                                                               : split + std::min(clip.grid, note.duration));
            if (split - note.start < clip.grid - 1e-8 || finish - split < clip.grid - 1e-8)
                continue;
            if (!sustain && split < note.start + note.duration - 1e-8)
                continue;
            auto added = note;
            added.start = split;
            added.duration = finish - split;
            // Do not extend an already overlapping note into a protected voice.
            bool protectedVoice = false;
            for (int j = 0; j < originalCount; ++j) {
                const auto& other = clip.notes[size_t(j)];
                if (j != index && (other.locked || other.start < start || other.start >= end ||
                                    other.pitch == note.pitch) && split < other.start + other.duration - 1e-8 &&
                    finish > other.start + 1e-8)
                    protectedVoice = true;
            }
            if (protectedVoice)
                continue;
            if (sustain)
                note.duration = split - note.start;
            clip.notes[size_t(clip.count++)] = added;
            ++changed;
        }
    } else if (action == PhraseAdjustment::Sparser) {
        // Remove weak interior notes first, keeping the entrance and final destination.
        std::stable_sort(editable.begin(), editable.end(), [&](int a, int b) {
            const auto& x = clip.notes[size_t(a)];
            const auto& y = clip.notes[size_t(b)];
            const double sx = metricWeight(x.start, meter) + std::min(1.0, x.duration);
            const double sy = metricWeight(y.start, meter) + std::min(1.0, y.duration);
            return sx < sy;
        });
        std::array<bool, maxNotes> remove{};
        int changed = 0;
        for (int index : editable)
            if (index != 0 && index != clip.count - 1 && changed < std::min(budget, clip.count / 2)) {
                remove[size_t(index)] = true;
                ++changed;
            }
        int retained = 0;
        for (int i = 0; i < clip.count; ++i)
            if (!remove[size_t(i)])
                clip.notes[size_t(retained++)] = clip.notes[size_t(i)];
        clip.count = retained;
    } else if (pitches) {
        const int low = std::clamp(settings.low, 0, 126), high = std::clamp(settings.high, low + 1, 127);
        for (int index : editable) {
            if (index == 0 || index == clip.count - 1)
                continue;
            auto& note = clip.notes[size_t(index)];
            const int previous = clip.notes[size_t(index - 1)].pitch;
            const int direction = note.pitch >= previous ? 1 : -1;
            const int distance = std::abs(note.pitch - previous);
            const int target = action == PhraseAdjustment::MoreMovement
                                   ? previous + direction * (distance + std::max(2, int(std::lround(amount * 7))))
                                   : previous + direction * int(std::floor(distance * (1 - amount)));
            const bool chordAnchor = (meter.harmony.count || meter.progression > 0) &&
                                     (meter.tension == 0 || metricWeight(note.start, meter) >= 2);
            const int proposed = chordAnchor ? harmonicPitchTarget(target, note.start + meter.timeOffset, meter)
                                              : snapPitch(target, settings.root, settings.scale, low, high);
            bool collision = false;
            for (int j = 0; j < clip.count; ++j) {
                const auto& other = clip.notes[size_t(j)];
                if (j != index && other.pitch == proposed && note.start < other.start + other.duration - 1e-8 &&
                    note.start + note.duration > other.start + 1e-8)
                    collision = true;
            }
            if (collision)
                continue;
            const auto& previousNote = clip.notes[size_t(index - 1)];
            const auto& nextNote = clip.notes[size_t(index + 1)];
            const double previousPitch = previousNote.pitch + previousNote.cents * .01;
            const double nextPitch = nextNote.pitch + nextNote.cents * .01;
            const double currentPitch = note.pitch + note.cents * .01;
            const double before = std::abs(currentPitch - previousPitch) + std::abs(nextPitch - currentPitch);
            const double after = std::abs(proposed - previousPitch) + std::abs(nextPitch - proposed);
            if ((action == PhraseAdjustment::MoreMovement && after > before + 1e-8) ||
                (action == PhraseAdjustment::LessMovement && after < before - 1e-8)) {
                note.pitch = proposed;
                note.cents = 0;
            }
        }
    } else {
        const bool more = action == PhraseAdjustment::MoreSyncopation;
        int changed = 0;
        for (int index : editable) {
            if (changed >= budget)
                break;
            auto& note = clip.notes[size_t(index)];
            const double original = note.start;
            int bestWeight = metricWeight(original, meter);
            double best = original;
            const auto* previous = index > 0 ? &clip.notes[size_t(index - 1)] : nullptr;
            const bool shortenPrevious = previous && !previous->locked && previous->start >= start && previous->start < end;
            const double earliest = previous ? std::max(start, previous->start +
                                 (shortenPrevious ? std::min(clip.grid, previous->duration) : previous->duration)) : start;
            const double latest = std::min(end, index + 1 < clip.count
                                                   ? clip.notes[size_t(index + 1)].start : clip.length);
            for (int step : {-1, 1, -2, 2}) {
                const double candidate = original + step * clip.grid;
                if (candidate < earliest - 1e-8 || candidate + std::min(clip.grid, note.duration) > latest + 1e-8 ||
                    candidate >= end - 1e-8)
                    continue;
                const int weight = metricWeight(candidate, meter);
                if ((more && weight < bestWeight) || (!more && weight > bestWeight)) {
                    bestWeight = weight;
                    best = candidate;
                }
            }
            if (best != original) {
                note.start = best;
                note.duration = std::min(note.duration, latest - best);
                if (shortenPrevious && clip.notes[size_t(index - 1)].start + clip.notes[size_t(index - 1)].duration > best)
                    clip.notes[size_t(index - 1)].duration = best - clip.notes[size_t(index - 1)].start;
                ++changed;
            }
        }
    }
    std::stable_sort(clip.notes.begin(), clip.notes.begin() + clip.count,
                     [](const Note& a, const Note& b) { return a.start < b.start; });
    for (int i = 0; i < clip.count; ++i) {
        auto& note = clip.notes[size_t(i)];
        if (!note.locked && note.start >= start && note.start < end && note.cents != 0 &&
            !isValidMicrotonalPassing(clip, i, meter))
            note.cents = 0;
    }
    return clip;
}
} // namespace composer
