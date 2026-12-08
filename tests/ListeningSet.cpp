#include "PluginProcessor.h"
#include "PitchTheory.h"
#include <chrono>
#include <functional>
#include <iostream>
#include <stdexcept>
#include <thread>

// The stage 1 listening set (docs/TUNING_SYSTEMS_STAGE1_PL.md): eight tunings, each rendered as a
// melody-and-chords duet through the plugin's own player and internal sound. Every case has a
// "today" variant with the rules that existed before stage 1 and, once available, a "stage1"
// variant. Both use the same seed, so the pair is a direct A/B comparison.
namespace {
using Processor = GeneticVSTComposerJUCEAudioProcessor;
using Configure = std::function<void(microtonal::Settings&, microtonal::ChordSettings&)>;

struct ListeningCase {
    const char* id;
    const char* description;
    Configure today, stage1;
};

void require(bool condition, const std::string& message) {
    if (!condition)
        throw std::runtime_error(message);
}
void edo(microtonal::Settings& s, int divisions) { s.tuning = pitch::edo(divisions); }
void ratios(microtonal::Settings& s, const char* text) {
    std::string error;
    require(microtonal::parseRatios(text, s.tuning, error), std::string("listening ratios: ") + error);
}
void palette(microtonal::Settings& s, const char* degrees) {
    std::string error;
    require(microtonal::setDegreePalette(s, degrees, error), std::string("listening palette: ") + error);
}
void fifths(microtonal::Settings& s, int tones) {
    std::string error;
    require(microtonal::setGeneratedPalette(s, tones, error), std::string("listening palette: ") + error);
}
// A catalog scale of the tuning (D9) with the stage 1 rule "Scale and tonic" (D13).
void scale(microtonal::Settings& s, const char* id) {
    const auto found = pitch::findScale(s.tuning, id);
    require(found.has_value(), std::string("listening scale: ") + id);
    s.paletteCount = 0;
    if (int(found->degrees.size()) < s.tuning.divisions) {
        std::copy(found->degrees.begin(), found->degrees.end(), s.palette.begin());
        s.paletteCount = int(found->degrees.size());
    }
    s.grammar = microtonal::PitchGrammar::scaleTonic;
}

std::vector<ListeningCase> listeningCases() {
    using G = microtonal::PitchGrammar;
    return {
        {"A-19edo-diatonic", "19-EDO, diatonic scale on C",
         [](auto& s, auto&) { edo(s, 19); fifths(s, 7); s.grammar = G::scaleSteps; },
         [](auto& s, auto&) { edo(s, 19); scale(s, "western:0"); }},
        {"B-31edo-harmonic-seventh", "31-EDO, diatonic scale, 4:5:6:7 chords",
         [](auto& s, auto& c) { edo(s, 31); s.grammar = G::harmonicSeries; c.voices = 4; },
         [](auto& s, auto& c) { edo(s, 31); scale(s, "western:0"); c.voices = 4; c.colour = 1; }},
        {"C-22edo-pajara", "22-EDO, pajara decatonic (2L8s), 4:5:6:7 chords",
         [](auto& s, auto& c) { edo(s, 22); palette(s, "0 2 4 6 8 11 13 15 17 19"); s.grammar = G::scaleSteps; c.voices = 4; },
         [](auto& s, auto& c) { edo(s, 22); palette(s, "0 2 4 6 8 11 13 15 17 19"); s.grammar = G::scaleTonic; c.voices = 4; c.colour = 1; }},
        {"D-17edo-diatonic", "17-EDO, superpythagorean diatonic scale",
         [](auto& s, auto&) { edo(s, 17); fifths(s, 7); s.grammar = G::scaleSteps; },
         [](auto& s, auto&) { edo(s, 17); scale(s, "western:0"); }},
        {"E-53edo-diatonic", "53-EDO, diatonic scale (stage 1: 5-limit major with vE), 4:5:6 chords",
         [](auto& s, auto&) { edo(s, 53); fifths(s, 7); s.grammar = G::scaleSteps; },
         [](auto& s, auto&) { edo(s, 53); scale(s, "western5:0"); }},
        {"F-13edo-oneirotonic", "13-EDO, oneirotonic (5L3s)",
         [](auto& s, auto&) { edo(s, 13); palette(s, "0 2 4 5 7 9 10 12"); s.grammar = G::scaleSteps; },
         [](auto& s, auto&) { edo(s, 13); palette(s, "0 2 4 5 7 9 10 12"); s.grammar = G::scaleTonic; }},
        // Before stage 1 there was no tonic: "today" ends on C. Stage 1 starts the mode on D (9/8),
        // so D-A is the wolf fifth 40/27.
        {"G-just-diatonic-on-D", "Just diatonic ratios, tonic D",
         [](auto& s, auto&) { ratios(s, "1/1 9/8 5/4 4/3 3/2 5/3 15/8"); s.grammar = G::scaleSteps; },
         [](auto& s, auto&) { ratios(s, "1/1 9/8 5/4 4/3 3/2 5/3 15/8"); s.grammar = G::scaleTonic; s.tonic = 1; }},
        {"H-12edo-major", "12-EDO from C3, diatonic scale on C (control)",
         [](auto& s, auto&) { edo(s, 12); fifths(s, 7); s.grammar = G::scaleSteps; },
         [](auto& s, auto&) { edo(s, 12); scale(s, "western:0"); }},
    };
}

void await(Processor& p) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(120);
    while (p.isGenerating() && std::chrono::steady_clock::now() < deadline)
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    require(!p.isGenerating(), "listening search timed out");
}

// The chord names of step 5 (D14), or the note that the chords stack every other scale degree.
juce::String chordLine(const Processor::MicrotonalWorkspace& workspace) {
    const auto& s = workspace.settings;
    juce::String line = microtonal::usesChordTemplates(s, workspace.chordSettings) ? "    chords from templates:"
                        : s.grammar == microtonal::PitchGrammar::scaleTonic
                            ? "    chords stacked from every other degree (too few template chords):"
                            : "    chords of the older rule:";
    for (const auto& label : microtonal::chordLabels(workspace.chords)) {
        const auto name = pitch::chordName(s.tuning, s.baseHz, label, s.tonic);
        line += " " + (name.empty() ? juce::String("?") : juce::String(name)) + ",";
    }
    return line.trimCharactersAtEnd(",") + "\n";
}

juce::String renderVariant(const juce::File& directory, const ListeningCase& c, const char* variant,
                           const Configure& configure) {
    constexpr double tempo = 96, rate = 48000;
    auto p = std::make_unique<Processor>();
    auto parameter = [&](const char* id, float value) {
        auto* param = p->parameters.getParameter(id);
        param->setValueNotifyingHost(param->convertTo0to1(value));
    };
    parameter("tempo", float(tempo));
    parameter("volume", 0.8f);
    parameter("microOutput", 1);
    p->prepareToPlay(rate, 512);
    auto s = p->microtonalSnapshot().settings;
    auto chords = p->microtonalSnapshot().chordSettings;
    s.baseHz = 130.8127826503;
    s.octaves = 2;
    s.bars = 4;
    s.followHost = false;
    s.monitor = true;
    s.population = 64;
    s.generations = 80;
    s.seed = 7;
    s.paletteCount = 0;
    configure(s, chords);
    require(p->setMicrotonalSettings(s).wasOk(), std::string(c.id) + ": settings rejected");
    require(p->setMicrotonalChordSettings(chords).wasOk(), std::string(c.id) + ": chord settings rejected");
    p->setMicrotonalMode(true);
    // The search seed comes from the processor's random source, not from s.seed.
    p->setSearchSeed(7);
    p->generateMicrotonalChords(true);
    await(*p);
    const auto workspace = p->microtonalSnapshot();
    require(workspace.clip.count > 0 && workspace.chords.count > 0, std::string(c.id) + ": nothing generated");

    p->startMicrotonalAudition(2);
    const double beats = 2 * std::max(workspace.chords.length, workspace.clip.length);
    const int samples = int(std::ceil(beats * 60.0 / tempo * rate));
    juce::AudioBuffer<float> rendered(2, samples + int(rate)), block(2, 512);
    for (int position = 0; position < rendered.getNumSamples();) {
        if (position >= samples)
            p->stopMicrotonalAudition();
        const int count = std::min(512, rendered.getNumSamples() - position);
        block.setSize(2, count, false, false, true);
        juce::MidiBuffer midi;
        p->processBlock(block, midi);
        for (int channel = 0; channel < 2; ++channel)
            rendered.copyFrom(channel, position, block, channel, 0, count);
        position += count;
    }
    const float peak = rendered.getMagnitude(0, rendered.getNumSamples());
    require(peak > 0.01f, std::string(c.id) + ": silent render");
    if (peak > 0.95f)
        rendered.applyGain(0.95f / peak);
    const auto stem = juce::String(c.id) + "-" + variant;
    const auto file = directory.getChildFile(stem + ".wav");
    file.deleteFile();
    std::unique_ptr<juce::OutputStream> output = file.createOutputStream();
    juce::WavAudioFormat format;
    auto writer = format.createWriterFor(
        output, juce::AudioFormatWriterOptions{}.withSampleRate(rate).withNumChannels(2).withBitsPerSample(24));
    require(writer && writer->writeFromAudioSampleBuffer(rendered, 0, rendered.getNumSamples()),
            stem.toStdString() + ": cannot write WAV");
    require(p->exportMicrotonalMidi(directory.getChildFile(stem + ".mid"), 2).wasOk(),
            stem.toStdString() + ": cannot export MIDI");
    const auto& used = workspace.settings;
    return stem + ": " + (used.tuning.rational ? juce::String(microtonal::ratioText(used.tuning))
                                               : juce::String(used.tuning.divisions) + "-EDO") +
           ", tonic " + juce::String(used.tonic) + ", degrees above it [" +
           juce::String(microtonal::degreePaletteText(used)) + "], rule " +
           juce::String(static_cast<int>(used.grammar)) + ", " + juce::String(workspace.clip.count) +
           " melody notes ending on degree " +
           juce::String(workspace.clip.notes[size_t(workspace.clip.count - 1)].pitch % used.tuning.divisions) + ", " +
           juce::String(workspace.chords.count) + " chord tones\n" + chordLine(workspace);
}
} // namespace

void renderListeningSet(const juce::File& directory) {
    if (directory.createDirectory().failed())
        throw std::runtime_error("cannot create listening directory");
    juce::String notes("Stage 1 listening set: melody and chords in a duet, seed 7, 4 bars, 96 BPM, played twice.\n"
                       "MIDI files use MPE. \"today\" uses the rules that existed before stage 1; \"stage1\"\n"
                       "uses rule 3, \"Scale and tonic\", with a catalog scale and tonic. Its chords are the\n"
                       "templates of step 5 (B and C with Colour 100 %), named below each variant.\n\n");
    for (const auto& c : listeningCases()) {
        notes += juce::String(c.id) + " - " + c.description + "\n";
        notes += "  " + renderVariant(directory, c, "today", c.today);
        if (c.stage1)
            notes += "  " + renderVariant(directory, c, "stage1", c.stage1);
        std::cout << c.id << " rendered\n";
    }
    if (!directory.getChildFile("README.txt").replaceWithText(notes))
        throw std::runtime_error("cannot save listening notes");
}
