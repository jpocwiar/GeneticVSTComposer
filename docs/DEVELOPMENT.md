# Development

## Structure

This section describes version **2.10**. The 2.7 notes below remain the previous baseline. The dated sections below retain the implementation and validation history of 2.0–2.6. See [GA_ARCHITECTURE.md](GA_ARCHITECTURE.md) for the current chromosome, phrase construction, fitness terms, interval-cost tables and control mappings.

- `ComposerEngine.{h,cpp}` is a JUCE-independent, deterministic genetic search. The old `genetic`, `mingus` and `notes_generator` files live in `legacy/reference/` and are not compiled by CMake. The current engine uses a full population, tournament selection, crossover and mutation. Populations of 64 or more run as four islands, each keeping one unchanged elite; smaller populations use one island. The phrase-type feature does not replace the search with a preset lookup.
- `Clip` holds up to 512 sorted note events in quarter-note units. Each note carries pitch, velocity, duration, a lock flag and a cents offset (±50 around its key; `sanitise` respells larger offsets onto a nearer key). Each of twelve slots also carries phrase length, meter, grid, favourite status and seed. Fitness and similarity use the actual pitch, `100 * pitch + cents`.
- `Settings::phraseType` selects Riff, Motif or Melody independently of the Full melody / Rhythm only / Melody on rhythm operation. Riff repeats a one-bar cell, or the whole clip when shorter; Motif builds a returning short theme with variation and contrast; Melody develops the full phrase. Riff/Motif copies are constructed and updated before scoring, so fitness sees the entire phrase, harmonic changes and the last-to-first loop interval. Existing note locks and protected rhythmic templates take precedence over restructuring a parent.
- Microtonal cents are genes evaluated inside the search. `microEnabled` enables short passing-note proposals; `tuning` chooses their palette without replacing the selected Scale. A generated unlocked microtonal note must be short, lie inside the phrase and resolve to a nearby 12-TET anchor. Constraint repair can remove invalid offsets but does not add random cents after fitness evaluation. A result need not contain microtones when no useful valid passing note exists. Fresh generation with Micro OFF has zero cents; evolution clears unlocked offsets while preserving locked notes. Toggling Micro alone never rewrites the bank.
- Generation runs on a persistent, cancellable search thread. Fitness is cached once per individual per generation and scored in parallel; every requested generation runs unless cancelled. Final alternatives come from evaluated candidates rather than unscored filler mutations. Results replace only unpinned slots. A content revision check prevents an old worker from overwriting newer edits or restored state. Search statistics include actual evaluations, crossovers and evaluations of candidates containing nonzero cents.
- Microtonal MIDI is produced at note-on from stored offsets. Pitch bend mode sends RPN 0 for the Bend range at playback start and a bend before each note on channel 1. MPE declares a 15-member lower zone at ±48 and allocates the longest-idle member channel; voices retain their channel for note-off, panic and bypass. Leaving microtonal output centres bends and clears the MPE zone. Export uses the same encoding; import with Micro enabled reads onset bends using RPN 0 and MPE ranges. Micro OFF preserves stored cents but renders and exports plain 12-TET.
- The processor owns the document, bounded undo history and APVTS parameters. Document snapshots include the bank, custom harmony, its exact voiced chord clip and the groove reference. The captured A comparison is persistent but separate from undo history; an unaccepted arrangement/combination draft is transient. Closing the editor leaves the session and processor-owned worker intact.
- UI/worker writes publish fixed-size playback data through a short spin-lock handoff. The audio callback uses `ScopedTryLockType`; if publication is busy it retains the previous complete snapshot. The callback does not acquire the UI/document mutex.
- Playback tracks note lifetimes across callbacks and handles incoming MIDI at its sample offsets. Note-offs use the actual emitted pitches and channels. Selection/A-B requests can wait until the melody loop wraps, then release old notes and activate the replacement; editing and audible selections remain separate. MIDI triggers switch immediately. Host PPQ drives Follow DAW playback and detects discontinuities; local preview uses host tempo when available, otherwise the preview tempo.
- Melody playback and export share swing, gate and **Fit to scale**. Fit defaults OFF and, when enabled, remains effective with custom harmony. It snaps the MIDI key to the selected Root/Scale after live transposition and preserves existing cents while Micro is enabled; it never invents microtones. This is a performance projection of subsequent note starts, not a bank edit or a retuning of already-held notes. Borrowed chord tones can therefore change when Fit is explicitly enabled. Imported material is not quantized; ordinary note editing uses the clip grid.
- `ChordGenerator.{h,cpp}` remains JUCE-independent and separate from the melody GA. A phrase planner chooses cadence destinations and optional related-key sections. `HarmonicSearch.h` performs a stochastic beam search (width 12) over complete progressions, combining authored character palettes, common-tone/function preferences, repetition costs and a smoothed interval-context prior trained on UCI Bach Choral Harmony. The prior has 2,890 collapsed root/family transitions from 5,665 events in 60 chorales, with no stored source templates. `chordCharacter` selects Balanced / Pop / Jazz / Modal / Cinematic. Three independent amounts control movement (Originality), vocabulary (`chordColour`, default 0.45) and brightness (`chordMood`, default 0.5). Colour at or below 0.1 gates out suspensions and extensions in every profile; ninths require above 0.55. High Originality opens every chromatic root, reduces the corpus/consonance bias and rewards larger circle-of-fifths distances, including semitone motion, while the requested tonic ending remains fixed. Mood biases minor/diminished versus major/warmer chord families without switching the shared scale or bypassing Colour. The new amounts append after previous parameters, preserving IDs/order/ranges and state schema 6. Missing values restore to defaults, never the previous session's amounts. Changing controls does not rewrite stored chords or melodies; Generate reads them, while Revoice only reads inversions/register. `HarmonyModelData.h` is generated offline by `scripts/train-harmony-model.py`; builds and plugin use need no network/Python. See [data provenance and held-out validation](../data/harmony/README.md). Voicing uses dynamic programming over six central starting inversions and includes the last-to-first transition. Custom chord events carry quarter-note timing and root/quality. Text is parsed before commit; a failed parse leaves the document intact. MIDI chord estimation remains heuristic and editable.
- `ChordComposerPanel` is embedded in the editor's **Chords** page beside **Melody**, with Play below each piano roll. New chords only activates custom harmony without replacing melody slots. Melody from these chords spans the exact harmony length; New chords + melody creates both. Subsequent Generate/Evolve uses active harmony. Revoice changes only the voiced clip. Chord MIDI export preserves its exact notes/timings and uses ordinary 12-TET channel-1 notes, bypassing melody swing, gate, Fit and MPE. Chord-only audition also uses this exact source and emits chord MIDI; starting it preserves the DAW tempo and starting host transport returns to melody playback.
- **With chords** (`auditionChords`) adds the voiced chord clip to the internal monitor while the melody plays. `chordVoices` is independent of melody `voices`, so same-pitch collisions and melody pitch bends/MPE cannot release or detune accompaniment notes. Outgoing chord notes are a separate option, `chordMidiOut`, off by default: they use MIDI channel 16 and stay off while MPE occupies channels 2–16. Melody and chord file exports remain separate, and **Melody + chords** writes both as MIDI type 1. Disabling internal sound releases the accompaniment, and re-enabling it chases the currently held chord. `audibleChords()` identifies solo chord playback, while `audibleChordLayer()`, `chordVisualState()` and `chordPlayPosition()` also describe combined preview.
- The accompaniment has an independent continuous `accompanimentBeat` clock. It advances while the melody runs even with With chords OFF, and wraps only when scheduling against the chord clip's own length. A short riff looping does not restart a longer progression; enabling the layer mid-bar chases the correct held chord. Playback/source activation resets the local clock, while Follow DAW anchors it to absolute PPQ on start/seek. Chord changes restart layer scheduling at the current harmonic position. Melody notes remain the stored phrase; the accompaniment does not additionally reharmonize them during playback.
- Region operations affect unlocked note onsets in `[start, end)`. They do not apply a blanket microtonal retuning: changed pitches become 12-TET anchors, and retained offsets must remain valid. Combination draws timing, pitches and velocities from selected phrases. Arrangement produces four segments and rejects capacity overflow. Both create drafts requiring acceptance before replacing a bank slot; export uses the displayed draft when present. Groove MIDI is a separate reference.
- `MelodyAdaptation.cpp` implements explicit **Adapt melody / Adapt range** after a harmony change. It uses the actual chord vocabulary (including borrowed/sixth/ninth chords), not a root/scale snap. A bounded pitch-candidate DP minimises original-pitch and interval distortion and includes fixed neighbours/loop closure. Long-note costs integrate the chord timeline, including repeated short harmonies. Short weak passing/neighbor notes may retain scale tones; existing cents survive only as valid passing notes with Micro enabled. A repair pass avoids newly introduced same-key overlaps with protected/held voices. Rhythm, velocity, note count, length, seed, meter/grouping and favourites are copied unchanged; only unlocked onsets in the current scope can change. It acts on the selected slot, including explicitly edited pinned slots, never regenerates the bank, rejects drafts/missing harmony, cancels stale workers, resets A comparison and publishes only changed results as one undo step. A no-op preserves revision/history. Saved clips/MIDI use the adapted pitches. Fit to scale remains an independent live projection; an active Fit produces an explicit status hint for borrowed tones. Melody/harmony length remain independent: harmonic context follows the stored melody onset positions modulo the harmony length.
- A time selection automatically sets a processor-owned, transient audition range tied to one melody slot. A separate spin-lock handoff updates the audio snapshot without incrementing the document revision or invalidating a search. Playback keeps absolute clip coordinates, filters raw onsets to `[start, end)`, caps rendered note lengths and releases voices at the boundary. Follow DAW maps PPQ into the range; chord-only audition uses its whole source. The main evolution action becomes **Optimise range**, and **Each loop** uses the same scope. Both run the same GA with full phrase/harmony context. Before every evaluation it restores protected events from the parent and admits only unlocked onsets inside the range, reserving capacity for protected notes. It commits the best evaluated candidate only to the captured slot, including pinned slots, with the existing cancellation/revision checks and undo history. Double-clicking the ruler, Ctrl/Cmd+A in the roll or **Whole phrase** below it clears the selection. Without a selection, evolution keeps its bank-generation behavior.
- `ComposerTheme` owns native control drawing; `ActivityDisplay` shows emitted MIDI onsets and the actual internal output peak, including release tails. Bounded note-velocity/source-index arrays and onset counters are published through lock-free atomics, with separate chord telemetry. Keys follow emitted pitches; note blocks track source events through transposition, Fit, swing and gate. The editor normally updates at 60 Hz, drops to 30 Hz with Motion OFF or the guide open, and polls at 10 Hz while hidden. Motion is editor-local, not an automation parameter.
- The editor includes a chapter-based Polish/English guide, reference import, scoped edits, draft acceptance and A/B controls. **Microtones** stays visible in the Composition heading with a distinct state indicator; **Tuning / MIDI** contains its palette and encoding controls. Compare/Clear A appear after capture, and Finish capture appears while recording. Export/drag actions use secondary styling. Percentage amount, Apply/Clear retuning and manual cents controls are no longer part of the UI. The additive monitor provides immediate audition sound. VST3/AU use an instrument format with stereo audio and MIDI output for the Studio One instrument workflow.

### Additions in 2.6

`chordLength` is appended: Follow melody / 1 bar / 2 bars / 4 bars / 8 bars, default 4 bars. Root, Scale and Meter remain shared. `Settings::lengthOverride` lets generation from the Chords page cover an exact custom sequence, including fractional bars. Existing automation IDs and state schema 5 remain unchanged. Density is visible again. Search counts and elapsed time remain visible after completion. Space previews the currently visible part.

The GA adds rhythm insertion/deletion/onset shifts/joins/fragment copying, a denser duration target, partial chord conformity on weak beats, and an excess-unison penalty. Two-chord resolved progressions use V–I rather than I–I. See [REFERENCE_AUDIT_2.6.md](REFERENCE_AUDIT_2.6.md) for reference execution and measurements.

### Additions in 2.8

State schema is **6**. Readers still accept schemas 2–5. A missing `auditionReverb` parameter restores as 0 so older projects stay dry; new instances default to 0.15. Grouping is a document property and is also stored on each clip. Schema 2–5 keep the meter’s default grouping.

`metricWeight` scores a bar start as 3, a group start as 2, a beat subdivision as 1, and everything else as 0. Default x/4 grouping is one group per quarter, so integer quarters stay strong. Default compound x/8 and x/16 grouping uses threes (6/8 is 3+3, 9/8 is 3+3+3); other x/8 and x/16 meters use twos and end with a three when needed. Explicit grouping overrides those defaults for generation, analysis, accents and melody harmonisation. Evolve copies the parent clip’s grouping.

The audio callback publishes the host time signature and, while **Host** is on, a 30 Hz timer applies it. **Capture phrase** writes note on/off and PPQ into a fixed 65536-event ring with no allocation; finishing an empty capture does not replace the bank. **Each loop** only sets an atomic request on the loop boundary. The same timer calls `generate(true)` with the current Evolution amount and selects the best unpinned slot. Pinned slots are still skipped.

Audition reverb is an 8-line FDN after the internal voice sum and before the output tanh. It is bypassed when the smoothed mix is 0, and it never touches outgoing MIDI. The FDN is prepared in `prepareToPlay`.

Chord text accepts slash bass (`C/E`) and common quality aliases on the existing quality indices, plus `mM7` where the minor-major seventh cannot be mapped. MIDI export writes `RHYTHMS_GROUPS:` at tick 0 and type-6 chord-name markers. Import prefers those markers over inferred harmony, and melody/groove import restores the grouping.

| Parameter ID | Role / values | Default |
| --- | --- | --- |
| `hostMeter` | Apply the host time signature on the message thread | Off |
| `capturePhrase` | Record incoming notes instead of using them as triggers | Off |
| `evolveEachLoop` | Evolve when the playback loop wraps | Off |
| `auditionReverb` | Internal monitor reverb mix, 0–1 | 0.15 (0 when restoring an older session) |

`riffCell` is appended after all existing parameters: One bar / Half bar / Two bars, default One bar. The Phrase type menu combines it with `phraseType` as Riff ½ bar, Riff 1 bar, Riff 2 bars, Motif and Melody; like the length and scale menus it is not a ComboBox attachment, so the original `phraseType` automation range is unchanged. State schema stays **6**.

- `metricLevel()` uses the same default accent map as `metricWeight()` and returns 3 at a bar start, 2 on a beat, 1 on a beat subdivision and 0 elsewhere. Compound x/8 and x/16 meters (numerator divisible by 3 and above 3) beat in dotted units; other x/8 and x/16 meters group twos and end with a three, so 7/8 is 2+2+3 and every 7/16 bar starts on a downbeat. Offbeats, the strong-beat chord pull in proposals, stable-beat credit and the fitting of riff copies use it instead of whole quarter notes. 4/4, 3/4 and 2/4 behave as before.
- Preset progression degrees go through `harmonicScale()`, now shared with `ChordGenerator`: pentatonic, chromatic and whole-tone scales use major degrees, blues and Saba natural minor. Before, `scale[degree % size]` made IV in C a G for pentatonic scales, F# for blues and whole tone and D# for chromatic.
- `similarity()` matches notes one-to-one by onset (±0.01 beat), key and cents. The index comparison it replaces fell from 0.94 to 0.06 when one note was inserted, so the 0.85 duplicate filter let near-identical phrases through (42 pairs in 48 Quick banks) and the Evolution distance misread inserted or removed notes. Final selection puts island leaders first in score order, so slot 1 is the global best; when fewer than twelve phrases pass the filter, the remaining slots take the evaluated candidates least similar to those already chosen.
- Velocity is still not a fitness term. A metric accent term was tried first: it gave consistent accents, but it lowered the share of seed-varied Motif winners with valid microtonal passing notes in the seed-41 listening configuration from 98/100 to about 89/100, because a separable objective adds selection noise. Instead, new notes start at `80 + 6 × metricLevel ± 6`, and a velocity mutation moves 35% towards that value and adds ±8. Generated notes on beats are then 8–10 velocity steps louder than notes between beats (0–3 before), with 97/100 microtonal winners.
- Fresh phrases may begin with a rest of up to an eighth note, with probability `0.12 + 0.3 × offbeat target`, and the delete and shift rhythm operators may act on the first note. Before, 575 of 576 generated phrases started exactly on beat 1.
- Scoring uses one pool per search: `min(cores − 3, 7)` helper threads plus the search thread score every island in one pass. Before, up to eight threads were started for every island in every generation; on this machine that alone cost about 74 ms of a 520 ms Deep search. At least two cores stay free for the host.
- `fitnessBreakdown()` returns the named terms of `fitnessScore()`, which add up to it. **Explain score** on the Search tab shows the total and the five largest terms of the displayed phrase under the current settings; its tooltip lists every term.
- `harmonizeMelody()` chooses chords for a melody by dynamic programming over diatonic triads, a major V in minor and, with Originality, sevenths (from 0.2), parallel-mode chords (from 0.35) and applied dominants (from 0.5). Each step weighs melody notes by sounding time and metric level; transitions favour falling fifths, V–I and resolved applied dominants; Resolve rewards a tonic ending. **Chords for this melody** on Chords applies it as an undoable harmony change and leaves the melody unchanged.
- The base mutation of fresh searches stays 0.25. With the similarity fix in place, 0.18, 0.12 and 0.08 raised the mean best fitness of 60 Balanced runs from 0.056 to 0.139, 0.203 and 0.257, but raised mean bank similarity from 0.43 to 0.61 and lowered the microtonal Motif winners from 49/50 to 36/50: microtonal proposals are part of mutation.
- Processor: a separate content revision counts only document edits, so pinning a slot or capturing or clearing A no longer discards a finished search; its results fill the slots unpinned at that moment. A search does not start when every slot is pinned, and a commit never adds an empty undo step. Swing maps note ends as well as starts, so a swung offbeat is shortened instead of overlapping the next note. Restoring a session replaces NaN or infinite parameter values with defaults; the state fuzz test found that these reached the parameters before.
- The in-plugin guide moved to `JUCE/GeneticVSTComposer-JUCE/Resources/guide_en.txt` and `guide_pl.txt`, compiled as BinaryData; each chapter starts with a `## title` line. Polish interface fragments that follow a number take its plural form (1 nuta, 2 nuty, 5 nut), whole decimals lose `.0` and fractions use a comma. The `±48` tooltip is created with `fromUTF8`, which removes a debug assertion and garbled text in Release.

### Additions in 2.7

New parameters are appended after the 2.6 entries. State schema stays **5**. Readers still accept schemas 2–5.

| Parameter ID | Role / values | Default |
| --- | --- | --- |
| `humanize` | Melody timing and velocity variation in preview and export only | 0 |
| `extendedBars` | 0 use phrase length; 1 = 3, 2 = 6, 3 = 12, 4 = 16 bars | 0 |
| `extendedChordLength` | 0 use chord length; 1 = 3, 2 = 6, 3 = 12, 4 = 16 bars | 0 |
| `extendedScale` | 0 use Scale; 1–6 Phrygian, Locrian, melodic minor, whole tone, blues, Phrygian dominant | 0 |
| `chordRhythmShape` | Even / Long-short / Short-long | Even |
| `chordMidiOut` | Chord note-ons on channel 16; forced off in MPE | Off |

The phrase, chord-length and scale menus are not ComboBox attachments, so they do not remap the original automation ranges. Populations of 64 or more run as four islands with one elite each and a deterministic per-island seed. Migration every 10 generations copies a neighbour's scored best onto the worst individual and does not add an evaluation. `composer_probe` compiles `scripts/probe-musical-engine.cpp` against `composer_engine`, is excluded from the default build, and is not a CTest. CTest registers `engine`, `harmony`, `search`, `architecture`, `plugin`, `midi` and `playback`; 2.8 adds `fuzz`. Either test binary with no argument still runs every suite. The editor language is local to the editor and stored in a properties file, not in the plugin state.

### Parameters and state added in 2.5

New parameters are appended, preserving existing automation IDs, ordering and normalized ranges:

| Parameter ID | Role / values | Default |
| --- | --- | --- |
| `microEnabled` | Sole Micro ON/OFF switch for generation and playback projection | OFF |
| `phraseType` | 0 Riff / 1 Motif / 2 Melody | Riff |
| `auditionChords` | Internal accompaniment during melody playback | OFF |
| `dynamics` | Rhythmic-duration and pitch-range variation, not audio volume | 0.5 |
| `valence` | Consonance preference, register and upward movement | 0.5 |
| `arousal` | Note activity and register/range | 0.5 |
| `weirdness` | Offbeat preference and wider movement | 0.1 |

Diversity retains `diversity`; the UI names Jazziness, Pause amount and Evolution retain `tension`, `space` and `mutation`. Historical `density` and `syncopation` parameters still contribute to the engine's effective targets. Legacy `microtones` remains for state/automation compatibility but is ignored by generation/evolution; the processor's `applyMicrotones()` editing API has been removed. Low-level `retuneRegion`, `tuningScale` and `snapTuned` remain compatibility helpers, not the current generation or performance-snap path. At the processor boundary, `tuningIndex()` is 0 when Micro is OFF and `max(1, raw tuning)` when ON. In the direct engine API, `Settings::tuning == 0` with microtones enabled uses the 24-EDO palette.

State schema **5** stores the new parameters and the existing exact document, including cents and chord voicings. Readers accept schemas **2–5** and validate the complete document before committing it. Restoration stops transient audition/drafts and clears undo history. Migration rules are:

- For schemas 2–4, when `microEnabled` is absent, derive it from the old nonzero `tuning`. An explicit `microEnabled` value wins; missing pre-microtonal tuning stays OFF.
- For schemas before 5 with custom harmony, restore `snap` as OFF to preserve the former audible behavior, which silently bypassed Fit. Sessions without custom harmony retain their saved Fit setting.
- Missing parameters receive defaults instead of retaining values from the previously open session. Schema 3 harmony receives a reconstructed voicing; schemas 4–5 restore exact saved voicings. Schema 2 has no custom harmony.

## Tuning systems

The System menu in the header chooses the tuning of the next generation (`Processor::setTunedSystem`). The Melody and Chords pages stay in every system: in another tuning the editor swaps the Western pitch controls for the module's (tuning button, Tonic, Scale, rules, consonance, octaves, base; custom degrees, ratios and the MIDI output under Tuning / MIDI), and `MicrotonalChordPanel` replaces the Chords page with the same Tonic and Scale (`ScaleControls`). Compose is 12-TET only. The main player plays phrases in every tuning; the microtonal player (`isMicrotonalMode`) is engaged only for chords and the duet of the Chords page. All systems share one twelve-slot bank, one chord sequence and one undo history; each clip keeps its own tuning. The module stores only its pitch and chord settings; `microSettingsLocked()` overlays the shared parameters (character, rhythm, length, meter, grouping, grid, timing, tempo, Follow DAW, host meter, Evolve each loop, search budget, MIDI output) on them, and `setMicrotonalSettings` writes changed shared fields back as parameters. The module reuses the conventional rhythm search and shared meter/grouping helpers while evolving degrees and generating polyphonic chords with separate objectives. Theory modules are in `TheoryModule.h`: `western12` (`WesternModule.cpp`) and `general` (`GeneralModule.cpp`), which composes with `MicrotonalEngine`. The theory of a tuning is in `PitchTheory.{h,cpp}` (namespace `pitch`, no JUCE): the scale catalog (Western scales by spelling, MOS, degrees from fifths, harmonic series), ups-and-downs note names and their parser, chord templates mapped through the tuning's val, and the harmonic-entropy table. Tuning types are in `TuningSystem.h`. Rule 3, *Scale and tonic*, is the default rule of new sessions; rules 0–2 generate as before stage 1. See [tuning systems, representation, fitness, transport and validation](SYSTEMS.md) and the staged plan in [TUNING_SYSTEMS_PLAN_PL.md](TUNING_SYSTEMS_PLAN_PL.md). CTest adds `microtonal_engine` and `microtonal_lab` to the existing suites, covering odd meters, rhythm locks, polyphony with shared MIDI keys, bank pins, chord workflows and isolation from conventional parameters/data.

## Tests

`plugin_tests budget-audit` is an opt-in Release diagnostic for concerns about searches completing too quickly. It measures normal melody, microtonal melody and microtonal chords at 128 x 300, 128 x 600 and 512 x 300, plus a longer phrase. It asserts every generation report and exact fitness-evaluation budgets, and also checks 600 generations through the processor's settings/worker path. Output includes wall time and initial/final fitness. Time itself is never a pass/fail criterion; no artificial delays are inserted. The regular search and microtonal-engine suites also include 300-generation regression checks.

Run the configured suites with:

```sh
ctest --test-dir build -C Release --output-on-failure
```

These are coverage descriptions, not a final 2.5 release-validation record.

- **Golden references** pin the output of the engines and the plugin bit for bit. `golden_tests` compares 167 engine cases with `tests/golden/windows-msvc-x64.txt`, including rules 0–2 of the general module (`micro/rules/…`) and rule 3 with its chords (`micro/scale-tonic/…`). `plugin_tests golden-plugin tests/golden` loads the session fixtures in `tests/fixtures/sessions` and compares 145 document, playback and export hashes with `tests/golden/plugin-windows-msvc-x64.txt`. It also checks that saving a loaded fixture twice gives identical bytes. Both references exist only for Windows/MSVC x64, so other platforms skip them (exit code 77). After an intended change, check that the `CHANGED` list names only the expected cases. Then record the new reference with `plugin_tests golden-plugin <repo>/tests/golden --write`, or `golden_tests <dir> --write` for the engine reference.
- `tests/TheoryModuleTests.cpp` (CTest `theory_modules`) checks the module registry and routing, each module's feature list, and that every module call equals the direct engine call.
- `tests/PitchTheoryTests.cpp` (CTest `pitch_theory`) checks the EDO fifth and val, the Western scales against the 12-TET scales, MOS step sizes, that the former 5/7-from-fifths palettes are catalog scales, note names and their parsing in every listed EDO, harmonic entropy, the chord templates and *Fit to scale* in other tunings. `pitch_theory_tests catalog` prints the catalog of the listed EDOs.
- **Listening set.** `plugin_tests listening <absolute-dir>` renders the eight cases A–H of [TUNING_SYSTEMS_STAGE1_PL.md](TUNING_SYSTEMS_STAGE1_PL.md) as WAV (internal synthesizer) and MIDI, the rules before stage 1 next to rule 3, with the same seeds (`Processor::setSearchSeed`) and a `README.txt` describing each file. It is not part of CTest; use it after any change that alters what the general module generates.

- `tests/EngineTests.cpp` and `tests/SearchTests.cpp` cover valid pitches/timing, deterministic seeds, scale snapping across keys, exact locked events, protected rhythm, odd meters and short clips, custom harmony, cancellation, malformed notes, full search budgets, evaluation/crossover counts and elite preservation. Compatibility tests for the legacy tuning helpers remain separate from the current generation contract.
- `tests/MusicalArchitectureTests.cpp` checks cent-aware interval costs and octave-sized leaps, the last-to-first loop interval, changed fitness when only cents change, resolution constraints, microtonal candidates actually reaching evaluation, exact winner fitness after final selection, seed determinism, OFF/lock semantics, and independence from the legacy amount parameter. It also checks repeated Riff cells, Motif return/contrast, Melody contour and the actual influence of Dynamics, Valence, Arousal and Weirdness. Detailed rules are in [GA_ARCHITECTURE.md](GA_ARCHITECTURE.md).
- `tests/ChordGeneratorTests.cpp` checks model provenance and held-out prediction, structural diversity at zero Originality, independent colour/mood/movement trends over shared seeds, all eight control corners across every mode/profile and short form, per-character vocabulary differences, nonmechanical long phrases, seeded determinism, all-key transposition, originality/resolution, meters/capacity, three voicing styles and registers, pitch-class membership, unique tones, 12-TET notes, exact timing, slash names and movement reduction. `python scripts/train-harmony-model.py --check` verifies byte-identical regeneration. `plugin_tests render-harmony <absolute-output-directory>` writes five deterministic WAV/MIDI examples with source attribution and exact settings for listening; it checks non-silence and clipping, not subjective musical quality.
- `tests/PluginTests.cpp` and `tests/WorkflowTests.cpp` cover host-state/undo round trips, atomic invalid-state rejection, MIDI import/export, cross-block note-offs, sample timestamps, short MIDI triggers, host start/stop, custom harmony/groove references, scoped edits, draft preview/discard/accept/export, comparison persistence, arrangement limits and loop-aligned selection/A-B changes.
- `tests/MicrotonalTests.cpp` checks plain channel-1 output, RPN/bends and MPE member allocation, note-off ownership, panic/mode changes, internal oscillator frequency, MIDI round trips, Fit preserving cents without adding new offsets, schema-6 parameters and schema-2–5 migration, a nondestructive Micro toggle, and generation with Micro OFF despite a retained nonzero palette.
- `tests/ChordPluginTests.cpp` checks harmony/voicing undo and exact state restoration, conditioning melody generation on actual generated chords, atomic rejection of incompatible voicings, exact plain chord export despite melody performance/MPE settings, chord-only playback timestamps, and sample-accurate return to melody/MPE. Migration cases preserve historical Fit behavior with custom harmony.
- `tests/PlaybackArchitectureTests.cpp` compares outgoing MIDI byte-for-byte and sample-for-sample with accompaniment ON/OFF. It isolates the rendered chord signal to detect interference from melody bends in mono and MPE modes, including shared MIDI pitches. It checks chord telemetry, mid-bar chase, monitor/With chords toggles, stop/panic/clear/release, host seek/loop, Follow returning from solo chords, and a four-beat progression continuing beneath a one-beat riff. Live Fit is checked with custom harmony and transposition while preserving cents and the bank.
- `tests/ChordPanelTests.cpp` and `tests/UsabilityTests.cpp` exercise native actions, layout/gesture dispatch, Play beneath both rolls, in-editor Melody/Chords navigation without a new desktop window, read-only chord dragging, With chords preview, the explicit Micro switch and removal of blanket retuning actions. They also cover audition sounds, meter export and parameter compatibility; OS/DAW drop acceptance is not simulated.
- `tests/FuzzTests.cpp` (CTest `fuzz`) feeds seeded random input to the harmony and meter parsers, `sanitise`, `similarity`, `metricLevel`, region transforms, groove, combination, chord inference, harmonisation, voicing, the fitness breakdown and small complete searches. The sanitizer job runs it under ASan and UBSan.
- `tests/ProcessorRegressionTests.cpp` (plugin suite) checks that a search survives pins and A/B capture, that an all-pinned bank starts no search, that swung exports do not overlap, the phrase menu and its session storage, harmonisation and its undo, the fitness explanation and Polish plural forms. Its state fuzzing restores damaged bytes, hostile XML values, removed elements, oversize clips and non-finite parameter values, then processes audio.
- `tests/VisualTelemetryTests.cpp` checks emitted velocities and source-note identity through transposition/Fit/retriggers, swing/gate timing, actual audio peak, MIDI visibility with the monitor muted, release tails, short notes, panic, bypass and lifecycle resets.

The plugin test executable accepts optional output paths after running its regressions:

```sh
build/plugin_tests_artefacts/Release/plugin_tests "$PWD/images/ui-v2.png"
```

`argv[1]` writes the actual JUCE editor and sibling captures, including compact layout, embedded Chords, Micro, Search (also with Explain score, `ui-search-score.png`), arrangement and the Polish guide pages. Add `argv[2]` for a directory containing 120 editor frames from four seconds of audio processing, suitable for playback at 30 fps. Explicit `refreshDisplay()` supports offscreen capture; the normal timer skips hidden editors.

The optional fourth command-line entry, **`argv[3]`** (the third output path after the executable), calls `renderMusicalExamples` from `tests/RenderMusicalExamples.cpp`:

```sh
build/plugin_tests_artefacts/Release/plugin_tests \
  "$PWD/images/ui-v2.png" "$PWD/build/ui-motion" "$PWD/build/musical-examples"
```

It generates reproducible Riff, Motif and Melody examples with seed 41 over `Cm:4 Fm:4 Ab:4 G7:4`. Each type produces a 48 kHz / 24-bit stereo `*-micro-with-chords.wav`, separate `*-melody-MPE.mid` and plain `*-chords.mid` files, plus printed note/microtone/repetition diagnostics. WAV uses the real internal melody/accompaniment playback path. These are listening and inspection artifacts, not a musical-quality assertion; they are not generated by ordinary CTest invocation.

Before a public release, qualify VST3/AU in each supported host, test routing and native file dragging, run pluginval, build Windows and Intel macOS, and sign/notarize distribution bundles. Local automated checks do not establish every host integration.

## Limits

- Twelve phrase slots, 512 events per slot, 128 quarter-note beats per imported phrase, 24 undo snapshots.
- Twenty-five predefined scale-relative progressions plus Scale only and up to 64 custom chord events. MIDI chord estimation is not a full harmonic analysis system; ambiguous/polyphonic material can need manual correction.
- Generated harmony is limited to 128 quarter-note beats. If the requested harmonic rhythm exceeds 64 events, adjacent steps are grouped without truncating the phrase; the minimum step is 0.125 beats. Each voicing contains three or four unique chord tones, so a generated chord clip uses at most 256 note events. Pentatonic scales use a parent major/minor vocabulary, chromatic uses major, and Saba uses minor for conventional 12-TET chord output.
- Arrangement expands a source fourfold: source length must be at most 32 quarter-note beats and source note count at most 128, with the final result also limited to 512 notes. A/B stores one reference snapshot; draft previews are not serialized.
- Imported polyphony is retained, but the generative model favours melodic lines. Same-pitch retriggers release the previous emitted note before retriggering.
- Internal synthesis is an audition aid, with no effects or patch editing.
- Swing and scale-snap automation affect subsequent note starts; active note-off tracking remains tied to already-emitted pitches.
- The piano roll displays the editable, unswung phrase. MIDI export includes the performance controls.
- Microtonal tunings are 24-EDO approximations. Pitch bend mode shares one bend between overlapping notes and release tails; MPE allows 15 simultaneous bends, after which notes share the longest-idle channel. Within the melody voice pool, a same-key retrigger replaces the previous note even when its cents differ. The independent internal chord layer can sustain the equal-tempered key alongside a microtonal melody note. Imported files without RPN 0 or an MPE configuration message are read at ±2, and only the bend at each onset is used.

## Version 2.0 baseline validation — 2026-10-20

The preceding 2.0 build was validated on macOS / Apple Silicon with Apple Clang 21, CMake 3.31.6 and JUCE 8.0.13. These results do not by themselves validate the new 2.1 workflow implementation:

- Release VST3, AU and Standalone bundles built successfully. Deployment target confirmed as macOS 11.0. Ad-hoc bundle signatures verified with `codesign --verify --deep --strict`.
- CTest engine and processor suites passed, including overlapping triggers, bypass releasing transposed notes, PPQ seeking, worker completion preserving favourites and stale-result rejection after editing.
- Engine suite passed AddressSanitizer and UndefinedBehaviorSanitizer.
- The final VST3 passed **pluginval strictness level 5**. The local transcript is `build/validation/pluginval-macos-arm64.txt`.
- Actual JUCE editor snapshots were inspected at default and compact (870 × 630) sizes: `images/ui-v2.png` and `images/ui-v2-compact.png`.

Live MIDI routing and native dragging inside Studio One/Studio Pro have not yet been manually verified. AU was built and signature-checked, but not separately qualified with auval. Windows and Intel macOS builds have not been executed locally; the CI workflow provides macOS/Windows build and test jobs. Public-release signing/notarization is not included.

## Local validation — 2.1.0 workflow build, 2026-10-20

- Release VST3, AU and Standalone rebuilt on Apple Silicon. All three bundle signatures passed `codesign --verify --deep --strict`.
- Both CTest suites passed, including the new workflow tests for reference imports, document undo/state, scoped edits, non-destructive drafts, exact range export, arrangement limits and absolute harmonic position, and loop-aligned A/B/variation switching in preview and host-follow playback.
- The current engine tests passed AddressSanitizer and UndefinedBehaviorSanitizer after the arrangement harmony fix.
- The final VST3 passed pluginval strictness level 5, including editor creation while processing and parameter automation. Transcript: `build/validation/pluginval-2.1-macos-arm64.txt`. Steinberg's separate VST3 validator was not configured.
- Actual editor snapshots were inspected at 1180 × 900 and 870 × 630, including the workflow tabs, arrangement preview and Polish in-plugin guide. Examples: `images/ui-v2.png`, `images/ui-arrangement.png`, `images/ui-guide-pl.png`, `images/ui-guide-compact.png`.
- Package: `dist/GeneticComposer-2.1.0-macOS-arm64.zip` (VST3, AU, Standalone and Polish manual).

Studio One live routing/native dragging still require manual host qualification. AU was built and signature-checked, not separately validated with auval. Windows/Intel builds and public distribution signing/notarization remain outside these local checks. Chord inference is heuristic; automated tests establish invariants and transport behavior, not musical preference.

## Local validation — 2.2.0 interface build, 2026-10-20

- Release VST3, AU and Standalone rebuilt on Apple Silicon; all three bundle signatures passed `codesign --verify --deep --strict`.
- Both CTest suites passed, including the previous workflow coverage and the new visual-telemetry checks. The musical engine and parameter IDs are unchanged.
- VST3 passed pluginval strictness level 5, including editor creation during processing and editor automation. Transcript: `build/validation/pluginval-2.2-macos-arm64.txt`. The separate Steinberg VST3 validator was not configured.
- Inspected actual native editor captures at default and compact sizes, plus a playback frame showing active note, key, playhead, variation and output indicators. `images/ui-motion.gif` is captured from the actual JUCE editor while processing audio, not a design mockup.
- Package: `dist/GeneticComposer-2.2.0-macOS-arm64.zip` contains VST3, AU, Standalone and the updated Polish manual.

Studio One routing/native dragging, AU validation, Windows/Intel builds and public signing/notarization have not been newly qualified by this UI update.

## Local validation — optional microtonal tunings, 2026-10-21

- Release VST3, AU and Standalone rebuilt on Apple Silicon without compiler warnings; all three bundle signatures passed `codesign --verify --deep --strict`.
- Both CTest suites passed, including the new engine checks and `tests/MicrotonalTests.cpp`. Deliberately breaking one expected MPE bend position made the suite fail, confirming the checks are live.
- With the tuning off, a probe comparing this engine with the previous commit produced byte-identical results for 120 combinations of seed, scale, mode, progression and parent (generation, evolution, all region actions, combination and groove). The earlier processor tests, which check exact MIDI events, pass unchanged.
- Engine tests passed AddressSanitizer and UndefinedBehaviorSanitizer.
- VST3 passed pluginval strictness level 5; its automation tests also randomise the new parameters during processing. Transcript: `build/validation/pluginval-microtonal-macos-arm64.txt`.
- The Micro tab was inspected in a capture of the actual editor at 1180 × 900.

Not yet verified: listening tests with external synths, pitch-bend and MPE routing in Studio One/Studio Pro, and whether Studio One keeps per-channel MPE data when a MIDI file is dragged in. AU was not separately validated with auval.


## Genetic search audit and workflow changes — 2.3.0, 2026-10-22

The original `genetic.cpp::run` uses local constants: population 128, generations 100, crossover 0.9. It recalculates population-dependent fitness in tournament selection and in the final sort comparator. The 2.2 engine was a rewrite: populations 40/72/112 and generations 20/40/72, cached fitness, two elites and pitch crossover; its fitness function is different from the original. Those smaller budgets and the changed scoring implementation explain the short runtime. Version 2.3 does not claim to restore the original engine verbatim.

- Preset budgets are now 64×40, 128×100 and 256×300. Custom budgets accept 16–512 individuals and 1–2000 generations; crossover defaults to 90%. Every requested generation runs unless cancelled. The initial population is also evaluated.
- One-point crossover exchanges phrase sections, including rhythm, on grid boundaries. Locked events, Keep rhythm and Melody on rhythm instead use pitch/velocity crossover to preserve exact timings. Mutation follows crossover. Two unchanged elites preserve the best fitness; tournament size is four.
- Search statistics report actual evaluated generations, population, cumulative evaluations/crossover operations, initial/best/mean fitness and elapsed time. Fitness is cached once per individual per generation, so evaluations equal population × (generations + 1). Crossovers count mating operations, including identical parents; they do not claim every operation changes notes. The final selection prioritises diverse alternatives and may mutate fillers, so not every exported variant has the winning score.
- A local Release probe, four bars, default settings, seed 42 on this Apple Silicon Mac measured: Quick 24.7 ms / 2,624 evaluations; Balanced 103.5 ms / 12,928 evaluations / 11,314 crossovers; Deep 579.2 ms / 77,056 evaluations. Balanced best fitness changed from −0.478083 to 0.385520. These are single-run illustrative timings, not performance guarantees or a direct benchmark against the old implementation.
- The original five meter and five progression choices keep their parameter IDs, order and normalized automation ranges. Additional choices use appended override parameters. Typed meter accepts 1–32 over 1/2/4/8/16/32; new phrase lengths above 128 quarter-note beats are rejected. The catalog has 27 meters and 25 progressions plus Scale only. Harmony parsing still supports named custom chords and durations.
- Audition explicitly enables the monitor, preserves Follow DAW and restores a zero monitor level to 65%. Three basic sounds retain the existing microtonal frequency path. Piano-roll dragging routes to the same MIDI file export as the Export command; simple clicks do not draw. The optional Edit notes switch preserves manual and microtonal editing. Ruler selection and Shift-click locks remain available.
- `SearchTests.cpp` verifies meter parsing/generation limits, every preset's scale degrees and repeats, real generation/evaluation/crossover counts across modes, monotonic elite fitness and cancellation. `UsabilityTests.cpp` checks automation range compatibility, state round trips, typed meter in exported MIDI, audible preview in all three sounds, and gesture dispatch without invoking an OS drag.


Local validation for 2.3.0: Release VST3/AU/Standalone builds and their ad-hoc signatures passed; both CTest suites passed, including legacy-state restoration with absent extension parameters. The engine suite passed AddressSanitizer and UndefinedBehaviorSanitizer. VST3 passed pluginval strictness 5 (`build/validation/pluginval-2.3-macos-arm64.txt`); the separate Steinberg validator was not configured. Actual editor captures were inspected at 1180×900 and 870×630, including Search statistics (`images/ui-search.png`, `images/ui-search-compact.png`). The bundled Polish/English guide includes chapter 10 on genetic search.

Package: `dist/GeneticComposer-2.3.0-macOS-arm64.zip`. Native file dropping and live routing inside Studio One still require manual host qualification; automated gesture tests cover dispatch and exported MIDI, not host acceptance. AU was built and signature-checked, not separately validated with auval. Windows/Intel builds and public-release signing/notarization were not performed for this update.

## Chord composition — 2.4.0, 2026-10-24

`generateHarmony` begins with scale-relative functional templates. Originality increases the probabilities of substitutions, diatonic seventh extensions and borrowed chords; at higher levels, a backwards pass inserts secondary dominants, leading-tone diminished chords or tritone substitutions aimed at the final form of the next chord. The first chord establishes the tonic, and Resolve fixes the final tonic chord. Random decisions use an explicitly converted `mt19937` stream, making generation reproducible for the same settings and seed. The processor supplies a fresh seed for each user request.

`voiceHarmony` enumerates closed inversions and octave placements, or root-position / open drop-2 candidates. Dynamic programming selects a sequence using a movement cost, extra penalties for large leaps and distance from the preferred register. Three-to-four-voice transitions match ordered voices while allowing a seventh to enter or leave. Every chord tone appears once. `voicedChordName` derives the slash bass from the actual exported notes.

Generate chords and Revoice create document undo steps; changing their controls alone does not alter existing notes. Main Root, Scale, Length and Meter supply generation context, without changing Root or the melody bank. Originality/rhythm/resolution are read on Generate chords; voicing/register are read on Generate chords or Revoice. Generate melody invokes the existing genetic worker with its configured budget and the active custom harmony. No epochs, crossover operations or mutation stages were removed by the harmony feature.

The APVTS parameter audit adds these parameters after the existing entries, preserving their IDs, order and ranges:

| Parameter ID | Display name | Range / choices | Default |
| --- | --- | --- | --- |
| `chordOriginality` | Chord originality | 0–1; UI 0–100% | 0.35 |
| `chordRhythm` | Chord rhythm | Two bars / One bar / Half bar | One bar |
| `chordVoicing` | Chord voicing | Smooth inversions / Root position / Open voicings | Smooth inversions |
| `chordCentre` | Chord register | MIDI 36–72, integer | 60 |
| `chordResolve` | Resolve chords to tonic | Off / On | On |

State schema **4** stores the exact chord clip alongside custom harmony, so reloading a session and undoing a chord change restore the original voicings even if the current voicing parameters differ. Readers accept schemas **2**, **3** and **4**. Schema 3's custom harmony receives a reconstructed conventional voicing because that format has no saved chord clip. Missing chord parameters receive their defaults; schema 2 retains its original bank/parameter compatibility. Audition is transient and stops on restore.

`tests/ChordGeneratorTests.cpp` covers deterministic seeds, transposition through all keys, 256 seeds at four originality levels, tonic resolution, every meter preset and short odd signatures, full-length capacity handling, and all three voicing styles at three registers. It checks pitch classes, unique chord tones, conventional tuning, exact note timing, root-position basses, open spans, slash names, repeatable voicing decisions and reduced movement on a test cadence.

Local validation for 2.4.0: Release VST3, AU and Standalone built successfully. Both CTest suites passed (**2/2**), including the new chord engine, processor and panel tests. The engine suite passed with **AddressSanitizer and UndefinedBehaviorSanitizer** (**1/1**). VST3 passed **pluginval strictness 5**, including editor creation during processing and parameter automation; transcript: `build/validation/pluginval-2.4-macos-arm64.txt`. The separate Steinberg validator was not configured.

Processor regressions compare exact note-on/off samples through loop boundaries, voiced MIDI export with melody transforms and MPE enabled, immediate return to a microtonal melody via audition or a timestamped MIDI trigger, schema 4 round-trips, atomic rejection of inconsistent voicings, legacy schema 2/3 restoration, undo/redo, and generation conditioned by the actual generated chords. Panel tests exercise generation, revoicing, audition/stop and read-only piano-roll drag dispatch at 940 × 660 and 760 × 540. Actual captures were inspected at both sizes (`images/ui-chords.png`, `images/ui-chords-compact.png`), alongside the main Harmony tab. The built-in Polish/English guide includes chapter 11 for chord composition.

Native MIDI dropping and live routing inside Studio One still require manual host verification. The gesture tests check dispatch and the exported file, not the host's drop acceptance. AU was built but not separately qualified with auval; Windows/Intel builds and public signing/notarization were not performed.

The three 2.4.0 bundle signatures passed `codesign --verify --deep --strict`. Distribution archive: `dist/GeneticComposer-2.4.0-macOS-arm64.zip` (VST3, AU, Standalone and Polish manual); ZIP CRC and all three embedded bundle versions were verified.

## Musical architecture and integrated playback — 2.5.0, 2026-10-27

- Release VST3, AU and Standalone built on Apple Silicon. All three ad-hoc bundle signatures passed `codesign --verify --deep --strict`.
- Final CTest passed **2/2** in 1.90 seconds. Coverage includes cent-aware genetic scoring and inheritance, Riff/Motif/Melody construction, strict harmony with short non-chord microtonal passing notes, state migration, live Fit, in-editor navigation, independent chord audio and a longer progression continuing beneath a shorter looping riff.
- The final engine passed **AddressSanitizer and UndefinedBehaviorSanitizer**, **1/1**, in 2.01 seconds. A regression covers the actual seed-41 Motif example: correctly resolved passing notes receive partial harmonic credit, and the soft 14% microtonal target measures sounding duration rather than note count. The generated winner still exactly matches its reported fitness.
- The final VST3 passed **pluginval strictness 5**, including audio processing, host-state restoration, editor creation during playback and parameter/editor automation. Transcript: `build/validation/pluginval-2.5-macos-arm64.txt`. The separate Steinberg validator was not configured.
- Actual native editor captures were inspected at default and compact sizes, including Melody, embedded Chords, Micro, Search and the Polish guide. The playback GIF was rebuilt from 120 actual editor frames. The chord cards and timeline now share chord-name spelling.
- Reproducible WAV and separate melody/chord MIDI examples are in `dist/examples-2.5`. With the same seed 41 and harmony, the final Riff has 20 notes / 3 microtonal passing notes, Motif 24 / 6, and Melody 20 / 6. All passing notes satisfy the constraints; these artifacts support listening comparison, not a claim of objectively better music.

The distribution includes VST3, AU, Standalone, the Polish Studio One manual and `GA_ARCHITECTURE.md`. Studio One native MIDI dragging, external pitch-bend/MPE routing and musical listening evaluation still require manual host qualification. AU was built and signature-checked, not separately validated with auval. Windows/Intel builds and public-release signing/notarization were not performed.

Archives: `dist/GeneticComposer-2.5.0-macOS-arm64.zip` and `dist/GeneticComposer-2.5.0-examples.zip`. ZIP integrity checks passed; all three bundled products report 2.5.0, both manuals are present, and the examples contain three non-silent, unclipped WAVs and six MIDI files.


## Reference audit and generation workflow — 2.6.0, completed 2026-10-28

- Release VST3, AU and Standalone built successfully on Apple Silicon. Each bundle reports 2.6.0 and passes `codesign --verify --deep --strict` with its local ad-hoc signature.
- Final CTest passed **2/2** in 3.59 seconds. New cases cover density, rhythmic evolution with protected templates, resolved two-position progressions, full/fractional harmony lengths, all three chord-generation actions and Space on Chords.
- The engine passed **AddressSanitizer and UndefinedBehaviorSanitizer**, **1/1**, in 20.80 seconds.
- **pluginval was not run for 2.6.0.** Its requested unsandboxed launch was rejected by automatic approval review because of an account usage limit. Previous-version passes do not qualify this binary. No alternative launch was used to bypass that rejection.
- The actual final Melody, Chords and Search editor captures were inspected at the compact size; their controls and counters fit. Captures and the playback GIF were regenerated from the native editor. The Polish/English in-plugin guide documents the three generation actions and separate chord length.
- `dist/examples-2.6` contains six WAV previews (three phrase types, Micro OFF and ON) and nine separate MIDI files, generated reproducibly with seed 41. WAV samples were checked for non-silence and clipping; MIDI headers were checked. Functional MIDI round-trip/export coverage remains in the CTest suite. Source: `tests/RenderMusicalExamples.cpp`.
- The unmodified neighbouring Python generators were executed with six fixed cases. Controlled C++ before/after probes cover 72 cases. Raw measurements and caveats are in [REFERENCE_AUDIT_2.6.md](REFERENCE_AUDIT_2.6.md) and `docs/audit-2.6/`. Musical preference still requires listening; this is not a claim of an exact reference port.

Manual qualification inside Studio One (native MIDI dropping and external routing) is still outstanding. AU was built and signature-checked but not run through auval. Windows/Intel builds and public notarization were not performed.

Archives `dist/GeneticComposer-2.6.0-macOS-arm64.zip` and `dist/GeneticComposer-2.6.0-examples.zip` passed ZIP CRC checks. The plugin archive contains all three 2.6.0 products and the Polish manual, GA architecture and reference audit; the example archive contains six WAVs and nine MIDI files.

## Local validation — 2.8.0, 2026-11-07

- Release VST3, AU and Standalone 2.8.0 built on Apple Silicon with Apple Clang 21 and JUCE 8.0.13. All three ad-hoc bundle signatures passed `codesign --verify --deep --strict`; the AU reports version 2.8.0.
- CTest passed **8/8**: `engine`, `harmony`, `search`, `architecture`, `fuzz`, `plugin`, `midi` and `playback`.
- The engine suites passed **AddressSanitizer and UndefinedBehaviorSanitizer** (`-fno-sanitize-recover=undefined`), **5/5**.
- All eight suites passed a Debug **ThreadSanitizer** build, **8/8**, with no reports. The same build of the 2.7 code also had none.
- Search time, median of seven seeds on this 15-core machine, where both versions score with eight threads: Quick 28.7 → 16.0 ms, Balanced 114.4 → 75.2 ms, Deep 600.7 → 448.3 ms.
- The 2.8.0 VST3 passed **pluginval strictness 5**, including editor creation during processing, state, automation and bus layouts. Transcript: `build/validation/pluginval-2.8-macos-arm64.txt`.
- The 2.8.0 AU passed `auval -v aumu Gnc2 Gnco`, the command added to CI, after a temporary install into the user Components folder; the previously installed component was restored afterwards. Transcript: `build/validation/auval-2.8-macos-arm64.txt`. auval reports one warning that predates 2.8: Pause amount does not retain its maximum, 0.85, exactly.
- All captures in `images/` and the playback GIF (120 editor frames at 30 fps, 944 × 720) were regenerated from the native editor and inspected, with the new `ui-search-score.png`. `ui.png` remains the version 1 interface.
- A usability test expected sound within the first 1024 samples of audition, which a generated phrase opening with a rest no longer guarantees; it now listens for one beat. The full plugin test binary then passed 25 consecutive runs.

Manual qualification in Studio One, Windows and Intel builds, and signing/notarization for distribution were not performed.


## Integration validation — 2.9.0, 2026-11-07

The interrupted rebase of `1445b3a` onto `e593635` was resolved by integrating both feature sets into the current module layout. Playback changes live in `ProcessorPlayback.cpp`, state validation in `ProcessorState.cpp`, and the BinaryData guide in `ComposerGuide.cpp`; the obsolete inline copies were removed. Parameter IDs/ranges and state schema 6 are retained, with `riffCell` appended after the existing parameters.

- Conventional chord generation, melody adaptation, melody harmonisation and the independent Microtonal workspace remain available. The Chords action row includes both adaptation and harmonisation at normal and compact sizes.
- A single accent map covers meter defaults, explicit clip grouping, proposals, fitness, diagnostics and harmonisation. Regression cases cover compound 9/8, additive 7/16, explicit 3+2+2 and long simple meters.
- The shared scoring pool repairs harmonic boundaries and restores protected region events before scoring each candidate. Region edits retain their captured slot, locked notes and pins; pinning and A/B capture do not invalidate a running search. Whole-bank generation still preserves pinned slots and skips an all-pinned bank.
- Swing transforms note ends and starts consistently in preview/export. Session restore replaces non-finite parameters with defaults in the current state module.
- Release build: VST3, AU and Standalone on macOS Apple Silicon; all three bundle signatures pass `codesign --verify --deep --strict`.
- Release CTest: **11/11 PASS**, covering the engine, harmony/adaptation, search, architecture, fuzzing, processor/UI, MIDI, playback, realtime allocation checks and Microtonal workspace. Transcript: `build/validation/rebase-ctest-release.txt`.
- Engine-only Debug with AddressSanitizer and UndefinedBehaviorSanitizer: **6/6 PASS**. Transcript: `build/validation/rebase-ctest-sanitizers.txt`.
- VST3: **pluginval strictness 10 PASS**, including GUI, automation, state/background-state and parameter fuzzing. Transcript: `build/validation/rebase-vst3-2.9-console.txt`.
- Updated existing PNG previews from the integrated plugin. The normal/compact Chords screens and Search score view were inspected visually.


## Composition workspace — 2.10.0

`CompositionTools.{h,cpp}` adds relative contour/rhythm identity, bounded DTW musical similarity, deterministic Develop/Answer/Contrast/Finish operators, gesture quality, instrument roles and drum/bass context. The extra search is explicitly enabled by Compose controls. Legacy generation keeps a null creative context. Creative searches use three specialist populations and retain a bounded quality-diversity archive (up to 81 evaluated clips); twelve outputs comprise four development, four response and four contrast candidates before pinned-slot replacement. No unscored post-search transformations are used. Exact locks, Keep rhythm, scoped edits, capacity checks and cancellation stay authoritative.

A 16-feature bounded pairwise logistic ranker learns explicit A/B choices. Separate models are stored for Lead, Bass, Riff and Arpeggio in each project; no implicit export/listening telemetry is collected. Its influence grows gradually as comparisons accumulate. `Explain score` includes the creative terms.

`ProcessorComposition.cpp` owns a document workspace with a hook, MIDI references, preferences and up to eight independently editable sections. Each section retains its own melody (512 notes / 128 quarter-note beats), full harmony and exact chord voices. Section length/energy/contrast, note/harmony edits, add/remove/reorder and development are undoable. A shortened section cannot discard protected notes. `CompositionPlayback.cpp` publishes a fixed-capacity schedule allocated outside the callback. The complete composition can exceed one clip's capacity; preview schedules each section at its actual boundary and type-1 MIDI export accumulates all events with section/meter markers. The selected section loops; the whole composition plays once, or follows host position without falling back to another source at its end. Swing/Gate/Fit/Humanize are projected from stored notes during playback and export. MIDI/MPE cleanup, sustained-note chase, source switching and SysEx forwarding are covered by composition playback regressions.

State schema **7** adds the composition workspace and clip-family metadata; schemas **2–6** still restore with legacy behavior. Invalid composition data reject the complete restore before publication. Undo snapshots include composition data. Playback is transient and does not resume on restore.

The optional `AiMidiProvider` extracts an embedded Python bridge and runs checksum-pinned SkyTNT ONNX weights in a cancellable local process. The setup is explicit and isolated under `.deps/ai-midi`; normal use has no network calls. Neural MIDI is a seed for the native search, with the selected source's locked events restored before evaluation. Runtime execution paths come from local chooser/environment or trusted executable-relative development discovery; project-stored paths are hints only. See [AI_MIDI.md](AI_MIDI.md) and [COMPOSING.md](COMPOSING.md).

The Compose interface is embedded in the fourth main page, with EN/PL Ideas, Sections and Context / AI subpages. The independent Microtonal workspace retains its degree/ratio representation; Compose works with the conventional melody bank and its passing-note cents.


### Local validation — 2.10.0, 2026-11-07

- macOS Apple Silicon Release: VST3, AU and Standalone built; all three pass strict ad-hoc signature verification.
- CTest: **15/15 PASS**, including all previous suites, creative engine, AI protocol/lifecycle, section state/export/UI, and composition playback. `build/validation/composition-release-tests.txt`.
- Engine-only Debug with ASan/UBSan: all seven native suites pass, plus the Python protocol suite (**8/8 CTest PASS**). `build/validation/composition-asan-ubsan.txt`.
- VST3: **pluginval strictness 10 PASS**, including GUI, state/background-state, automation and parameter fuzzing. `build/validation/composition-pluginval-10.txt`.
- Python bridge protocol and MIDI round trips: **10/10 PASS** in the isolated AI runtime. Real ONNX inference passed for two-bar Lead and seeded three-bar 7/8 Bass; the native `plugin_tests ai-smoke` also exercises the complete AI-to-GA-to-bank path and verifies exact source locks and pinned slots. `build/validation/composition-ai-smoke.txt`.
- Composition regressions verify export above 512 total notes, sample-accurate section boundaries, finite audio, no callback allocations, sustained-note chase on host seek, stop/resume/end without source fallback, looping PPQ, live Swing/Gate/Fit and MIDI/MPE cleanup. UI tests cover EN/PL and normal/compact sizes; the three Compose views were inspected visually.
- A standalone engine benchmark of Balanced 128×100, four bars, seed 41 measured 105–119 ms for a 16-note hook and 134–139 ms for a 64-note hook on this machine, without external references or learned preferences. These are measured search timings, not guarantees for other systems/settings.

These checks establish implementation behavior and integration. Musical quality and the usefulness of the learned preference ranking still require listening and actual compositional choices.

### Bank preset integration — 2026-11-17

Merged the named-bank library from `0116e8b` with the Compose/AI work in `57c59ec`. The four main pages and preset controls remain available together; both editor-owned panels and the save dialog are released on close. State schema 7 retains preset identity alongside the complete composition document and backward-compatible bank loading.

- Release VST3, AU and Standalone built on macOS Apple Silicon; all three pass `codesign --verify --deep --strict`. Build log: `build/validation/merge-presets-build.txt`.
- CTest: **16/16 PASS**, including the new presets suite. Named save/load and overwrite restore Compose sections, exact notes, harmony, motif and learned preferences as well as the conventional and Microtonal workspaces. GUI regressions cover preset visibility across the workspaces and fourth-tab overlap at normal/compact sizes. Log: `build/validation/merge-presets-ctest.txt`.
- The save-dialog test requires access to WindowServer: the sandbox exposed no displays and JUCE crashed while locating the monitor. The complete suite passed when run with GUI access; the dialog and compact Compose/preset captures were inspected.
- VST3: **pluginval strictness 10 PASS**, including GUI, state, background-state, automation and parameter fuzzing. Log: `build/validation/merge-presets-pluginval-console.txt`.
