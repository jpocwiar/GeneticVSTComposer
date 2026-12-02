# Genetic Composer 2.10.0

A JUCE instrument for composing and evolving MIDI phrases. Generate twelve alternatives, keep an idea, develop it and take the melody and chords into your track.

**Practical controls:** Character now starts with Density, Rests, Syncopation, independent Pitch movement and Tension; More controls holds the combined biases. Edit region offers deterministic **Preview change** actions, with Keep/Discard and Undo. Compose section Energy changes activity/accents and Contrast changes departure from the source. Microtonal generation accepts selected degree palettes and chooses alternatives by contour/rhythm diversity. See the [workflow in English and Polish](docs/PRACTICAL_CONTROLS.md).

Pre-release fixes: **Chord MIDI** keeps playing when **Internal sound** is off. The **UI** button beside the language selector offers remembered scaling and Fit screen across all four workspaces (minimum window 870 × 630); Grouping, phrase labels and the footer no longer overlap. **Pitch movement** now has an independent control; the existing Dynamics parameter handles rhythmic variety. Playback forwards long SysEx without an owning copy and keeps its private MIDI work buffer preallocated; the host must still provide capacity for additional generated MIDI events. The reported audio tail now includes the audition reverb. State restore keeps large workspaces on the heap and has a regression test on a 512 KiB host thread stack. Validation rebuilds current sources and tests the exact AU factory without installation; the external system `auval` subtest is explicitly excluded from that process-local check. Packaging derives its version from CMake, rebuilds before staging, checks bundle versions and records relative binary checksums and source provenance.

Version **2.10.0** adds **Compose / Komponuj**: remember a motif's relative rhythm and contour, develop it into related ideas, and compare Development / Response / Contrast families. Lead, Bass, Riff and Arpeggio roles and optional drum/bass MIDI references guide creative generation. Explicit A/B choices train small per-role ranking models stored locally in the project. Build up to eight independent sections with editable notes, names, lengths, harmony, energy and contrast; reorder, audition and export the complete melody/chord composition. Motifs, references, preferences and sections support Undo and DAW/bank persistence. An optional local symbolic AI provider supplies extra proposals. See the [composing workflow, in English and Polish](docs/COMPOSING.md) and [optional AI setup](docs/AI_MIDI.md).

Version **2.9.0** groups beats inside the meter (quarters in 4/4, a 2-and-3 pattern in x/8, or a typed pattern such as `2+2+3`). **Host** follows the DAW time signature when one is available. **Capture phrase** records incoming MIDI into the selected variation. Arrangement can preview A A' B A'', AAAB, ABAC or Call / Response. **Each loop** evolves the phrase when playback wraps, using the Evolution amount, and leaves pinned variations in place. The internal audition adds a little reverb (dry when the mix is zero, and dry for older sessions that have no reverb setting). MIDI export writes a `RHYTHMS_GROUPS` text event and chord-name markers, including slash bass such as `C/E`.

This release also makes beats and accents follow the meter: 6/8 and 12/8 count dotted quarters, 7/8 groups 2+2+3, and new notes are louder on bar starts and beats than between them. A phrase can now enter after a short rest, and **Riff ½ bar / 1 bar / 2 bars** set the length of the repeated riff cell. Preset progressions with pentatonic, whole-tone, blues and chromatic scales take their chords from the parent major or minor scale, so IV in C is F. Similarity compares notes by onset: slot 1 always holds the search's best phrase, and a bank skips phrases more than 85% alike whenever the search found enough distinct ones. Pinning a variation or capturing A during a search no longer discards its result, and nothing is searched when every slot is pinned. Swing now moves note ends with their starts, so swung notes no longer overlap the next note. **Chords for this melody** on Chords fits a chord sequence to the selected melody, and **Explain score** in the generation options lists the fitness terms of the displayed phrase. The search leaves two processor cores free for the host. A session with non-finite parameter values restores their defaults. The Polish interface uses correct plural forms.

Version **2.7.0** searches in islands, with one unchanged elite on each island. Populations of 64 or more use four islands; smaller populations stay on one. Scoring runs in parallel. Mutation rises when an island stops improving, and pinned variations can join Evolve as extra parents. New scales are Phrygian, Locrian, melodic minor, whole tone, blues and Phrygian dominant. New four-voice chords are m7b5, dim7, 6, m6, add9, 9 and maj9. Phrase and chord lengths add 3, 6, 12 and 16 bars. Humanize, off by default, shifts melody timing and velocity only in preview and export. **Melody + chords** writes a type 1 MIDI file. **Chord MIDI output**, off by default, sends chord voices on channel 16 and stays off while MPE uses channels 2–16. **EN/PL** changes the editor language and is stored locally, not as automation. Existing parameter IDs and automation ranges are unchanged.

Version **2.6.0** restores rhythmic insertion, rests, onset shifts and fragment copying inside the GA; exposes **Density**; and separates chord-only, melody-over-chords and combined generation. See the [reference comparison and reproducible measurements](docs/REFERENCE_AUDIT_2.6.md).

The interface has **Melody**, **Chords**, an independent **Microtonal** tab and **Compose**. Both conventional piano rolls have a triangular **Play** button directly below them. **With chords** on Melody and **Play together** on Chords preview the two parts through independent internal voices using the same selected sound preset; their MIDI exports remain separate.

Choose **Riff**, **Motif** or **Melody**, shape the search with the main Character controls, and optionally enable **Micro** for genetically chosen microtonal passing notes. **Fit to scale** is an independent live switch, off by default. Chord originality, inversions, A/B comparison, local edits, groove references, arrangements and the actual search budget remain available. Existing parameter IDs and the original meter/progression automation ranges are retained.

The **? Help** button opens the built-in Polish/English guide ([guide preview](images/ui-guide-pl.png)). **Motion** reduces decorative animation while retaining transport and meter readings.

![Genetic Composer interface](images/ui-v2.png)

[See the native interface during playback](images/ui-motion.gif).

## Make a phrase

1. Load **Genetic Composer** as an instrument. The included sound lets you audition immediately.
2. On **Melody**, choose Root, Scale, phrase length, meter and **Phrase type** (Riff with a ½-, 1- or 2-bar cell, Motif or Melody). **Generate melody bank** searches for twelve alternatives in the background; **Cancel search** keeps your previous bank.
3. New instances follow the DAW transport and meter. Press Play in the DAW to hear the selected variation at the song position. For local audition, press the triangular **Play** below the piano roll or double-click its card. Play enables the internal sound at the project tempo; choose **Soft keys**, **Sine** or **Warm organ** in the bottom toolbar. The square **Stop** ends preview. Starting the DAW takes over at the song position.
4. Beside **Play**, open **+ Add part...** and choose **Bass**, **Riff** or **Motif**. The genetic search scores the new part against the melody and existing parts, including muted ones. Each variation stores its own parts. Click a part name to edit its notes in the piano roll. **M** mutes the part and **S** solos it. **New take** regenerates the selected part. Locked notes survive. Drag the selected part's roll to export its MIDI, or use **Export...** for the mix with its mute settings. **Simple chord roots** gives an immediate pedal-style accompaniment.
5. Click **+** on a card to pin it. Pinned variations survive new generations.
6. **Evolve selected** uses the selected phrase as a parent. **Evolution** controls the amount of mutation; **Keep rhythm** preserves all starts and durations.
   Drag the bar-number ruler above the piano roll to focus on a section. Playback automatically loops that section and the main evolution action becomes **Optimise range**, changing only unlocked note onsets in the current variation. **Each loop** respects the same scope. Notes outside it, locked notes and other variations stay unchanged; Undo restores the result. Double-click the ruler or click **Whole phrase** below the piano roll to clear the selection. **Edit region** provides extra local transformations.
7. Drag the **piano roll** onto an instrument track, or use **Export...**. Export applies Swing, Gate and **Fit to scale** if enabled, and preserves phrase length, meter and velocity. Fit to scale also works with custom harmony: it can change borrowed chromatic chord tones, so leave it off to hear the generator's original pitches.

### Play a riff family

Select a phrase and click **Build family** above the bank. C keeps that theme. D thins the notes around a short rhythmic figure, E adds drive, F asks a question and G answers the end of F. A introduces the theme and B closes it. The black keys change the ending, regroup the meter, add an ostinato, fall or rise. Each key has a stored part. Pinned slots survive the search and Undo restores the previous bank.

Click **New answer** on G to regenerate that part, or select beats on the ruler and click **Change only here**. MIDI notes 48–59 latch their family parts. Press C to return to the theme and use the upper keys to transpose both melody and bass. **Switch at loop** queues key changes. Under **Phrase tools... → Live / MIDI**, choose **Bass from riff**, **Chord roots** or **Bass off** for the family. Select the bass part to change its style or use **New take** to replace it with a genetically generated part. Bass from riff leaves space at melodic rests and before accented entries. Chord roots sustains through to the next bass attack. Family MIDI and the internal monitor include the bass, emitted on channel 15. The MIDI export retains it alongside the riff.

## Compose harmony and export its chords

Select the main **Chords** tab. The existing **Chord composer...** shortcuts in Chord text also switch to this page. Its chord cards, piano roll, playback and MIDI export stay inside the plugin. Switching between Melody and Chords preserves playback.

![Chords tab with voiced chords and MIDI export](images/ui-chords.png)

1. Set the shared **Root / Scale** on either page and **Meter** on Melody. Chords has its own **Length**, defaulting to four bars; **Follow melody** explicitly links the lengths.
2. Choose **Harmonic character**: **Balanced**, **Pop**, **Jazz**, **Modal** or **Cinematic**. **Originality** controls surprising movement: familiar tonal relationships through mixture and related keys to remote chromatic roots and semitone shifts. **Chord colour** independently sets the vocabulary: triads at the low end, suspensions/sixths/sevenths above it, and ninths at high values. **Mood** goes from dark (minor/diminished/tense colours) to bright (major/warmer colours), with 50% neutral. Key, scale, colour and tonic resolution still apply; Mood does not silently change the scale. The generator plans entire phrases with questions and answers rather than repeating a four-chord template. **Harmonic rhythm** selects one change per two bars, per bar or per half-bar. **Resolve to tonic** closes the phrase on its tonic.
3. **New chords only** replaces harmony and keeps melodies. **Adapt melody** retunes the selected existing variation to the active chord events while preserving its note count, starts, durations, velocity, length and locks. It favours small pitch changes and the original contour, retains fitting passing notes, and considers changes under sustained notes. A melody time selection changes this action to **Adapt range**. Other variations and the exact chord voicings stay untouched; Undo restores the old melody over the new chords. **Melody from these chords** instead generates new melodies spanning the full harmony. **New chords + melody** creates both. The latter two return to Melody and enable With chords; pinned variations stay intact. **Generate melody bank** on Melody uses active harmony with the length set on Melody; **Evolve selected** develops the selected clip.
4. Choose **Smooth inversions**, **Root position** or **Open voicings**, adjust the preferred register, then press **Revoice**. This changes the chord notes' registers and inversions while keeping the chord sequence, timing and melody notes. A slash name such as `Cm/Eb` shows the actual bass note.
5. Press **Play** below the chord piano roll to hear the chords alone, or **Play together** to hear the selected melody with them. The same combined preview is available with **With chords + Play** on Melody. Drag the chord roll to a separate instrument track; **Export...** saves those exact voices. Drag the melody from Melody and align the two MIDI parts at the same song position.

The chord MIDI contains the displayed voices and their full chord durations, without the melody's Swing, Gate, Fit to scale or Humanize transformations. It is conventional **12-TET on MIDI channel 1**, with no tuning bends or MPE configuration, even when the melody uses Micro or MPE. **Melody + chords** writes the same voices on a second track in a type 1 file. **Chord MIDI output** can also send the held chord voices on channel 16 during playback; it is off by default and stays off while MPE uses channels 2–16. With that option off, accompaniment stays internal and outgoing melody MIDI does not include the chord notes. The chord preview uses its own internal 12-TET sound layer, so the melody's pitch bend or MPE cannot detune it. Typed custom chords and imported harmony can be voiced and exported from this page too.

**Harmonic character**, **Originality**, **Chord colour**, **Mood**, rhythm and resolution affect the next **New chords only** or **New chords + melody**; voicing and register apply on **Revoice** or a new chord generation. A bounded stochastic beam search combines a phrase plan, learned interval-context transitions, harmonic-function preferences, common tones and repetition costs. The compact prior is trained on [UCI Bach Choral Harmony](https://doi.org/10.24432/C5B61F), by Radicioni & Esposito (2014), **CC BY 4.0**. Its 60 chorales inform tonal transitions; the genre profiles are authored rules, not genres learned from Bach. [Data, license, training and held-out validation](data/harmony/README.md) are reproducible and included in the repository. The plugin runs entirely offline. Melody keeps its separate genetic search. Voicing optimisation includes the last-to-first transition of the playback loop.

Reproducible chord-only listening examples and separate MIDI files can be generated with `plugin_tests render-harmony <absolute-output-directory>`. `plugin_tests render-harmony-controls <absolute-output-directory>` compares low/middle/high values of each amount, changing one control at a time. They use fixed seeds and the same internal sound; settings and chord names accompany the WAVs.

**Chords for this melody** fits a new chord sequence to the selected melody using Originality, harmonic rhythm and Resolve. It favours chords containing the longest and metrically strongest notes, preserves the melody, and supports Undo.

Harmony is limited to 64 chord events and 128 quarter-note beats. At very dense harmonic rhythms, neighbouring steps are grouped to fit 64 events while retaining the full phrase. Pentatonic, whole-tone and blues scales use their parent major/minor chord vocabulary; the chromatic scale uses major, and Saba uses minor for conventional chord output.

Generated harmony and exact voiced notes are included in **Undo/Redo**, saved banks and DAW project state. Reopening a session restores the chosen voicings rather than recomputing them from the current controls.

## Develop a phrase in context

The workflow tabs sit next to the piano roll. **Edit region** operates on the selected part of a phrase; **Harmony** and **Groove** keep references separately from your melody. **Arrange** and **Combine** produce an auditionable draft before changing the bank. **Microtones** is always visible in the Composition panel; **Tuning / MIDI** holds its [palette and MIDI settings](#microtonal-riffs-optional). Comparison controls appear after capturing A; Finish capture appears while recording.

- **Edit region:** drag across the bar-number ruler to choose a range, or choose **Whole phrase**. **Simplify**, **More movement**, **Answer** and **Resolve** transform unlocked notes whose starts are inside the range. Notes outside it and locked notes are preserved. Use Undo to compare with the previous edit.
- **A/B:** press **Capture A** before editing. **Hear A / Hear B** compares that snapshot with the current variation or draft; **Clear A** removes the reference and its outlines. With **Switch at loop** enabled, selecting another card or changing A/B waits for the next loop boundary. The editing target changes immediately; the playing/queued indicators show what is currently audible. Incoming MIDI keys still trigger immediately at their MIDI timestamps.
- **Harmony:** enter chords with durations in quarter-note beats, for example `Cm:4 Fm:2 G7:2`, then choose **Apply chords**. **Import harmony MIDI** estimates chords from a separate MIDI reference; review and correct the resulting chord text before generating. The chord strip shows the active progression. Custom harmony repeats over the phrase and overrides the built-in progression. **Clear** returns to the selected built-in progression.
- **Groove:** choose **Import groove MIDI** or select a variation and press **Use selected**. Set **Timing** and **Velocity**, then **Apply groove** to the target variation. Timing transfers relative timing deviations; velocity transfers an accent pattern. Locked notes remain unchanged. The velocity lane below the piano roll supports direct click/drag editing with **Edit notes** on of an unlocked note's velocity.
- **Arrange:** **Preview arrangement** creates A–A′–B–A″ from the selected motif: the original, a developed variant, an answer and a resolving ending. The result is four times the source length. Sources over 32 quarter-note beats or 128 notes are rejected; the final result must also fit 512 notes.
- **Combine:** select source variations for **Rhythm**, **Pitches** and **Accents**, then choose **Preview combination**. Rhythm supplies starts and durations; pitch and accent sources are mapped across that rhythm, including when their note counts differ.

Arrangement and combination drafts can be played and exported immediately. **Keep preview** replaces the selected variation and creates an undo step; **Discard** leaves the committed bank intact. Editing is paused while a draft awaits that decision. Unaccepted drafts are not included in saved banks or DAW project state.

To export one section of an arrangement, select its range on the piano-roll ruler and use **Export range**. The resulting MIDI starts at zero, clips notes crossing the selection boundaries, and preserves the selected duration.

## Edit and bring your own ideas

- Enable **Edit notes** for optional manual editing; then click an empty piano-roll cell to add a note; drag a note to change pitch and time.
- Drag a note's right edge to resize it. Right-click or Delete removes an unlocked note.
- Shift-click or press **L** to lock a note. Locked notes appear in amber and survive evolution unchanged.
- Arrow up/down moves a selected, unlocked note by a semitone. Mouse wheel scrolls the visible pitch range.
- Import or drop a `.mid` / `.midi` file to replace the selected variation. Multiple tracks are merged; polyphonic notes are retained. Import accepts musical tick-based MIDI, up to 512 notes and 128 quarter-note beats. Oversize phrases are reported as truncated.
- **Melody on rhythm** generates pitches on the selected phrase's existing rhythm. **Rhythm only** generates a single-pitch rhythm.
- **Undo / Redo** restores up to 24 document edits, including melody changes, custom harmony, exact chord voicings and groove references. It does not undo parameter automation or A/B capture.
- **Save as...** saves a named bank preset in your personal library. The preset menu at the top shows the current name and lists your saved banks; choose one to restore it. **Ctrl/Cmd+S** (or **Save changes to current preset** in the menu) updates the current preset; **Ctrl/Cmd+Shift+S** saves another version. Saving under an existing name asks before replacing it. Each preset includes the committed bank, parameters, custom harmony, exact chord voicings, groove reference, captured A snapshot, the independent Microtonal workspace, and Compose sections, motif, MIDI references and per-role learned preferences. The name and complete state also travel with your DAW project. A saved DAW-following form or section can resume with the host transport. Temporary auditions and unaccepted previews are excluded.
- **Open...** opens an existing `.genetic` file; **Save as...** adds its contents to your library. **Export bank file...** in the preset menu writes a portable `.genetic` copy. **Open presets folder** reveals the library (`%APPDATA%/Genetic Composer/Presets` on Windows, `~/Library/Genetic Composer/Presets` on macOS). Existing bank files remain compatible. Factory **Starting points...** are in the same menu and still change generation settings only.

## Meter, harmony and genetic search

**Meter** is editable: choose one of 27 presets or type a signature such as `11/8`, `7/16` or `3/2`. Numerators 1–32 and denominators 1, 2, 4, 8, 16, 32 are accepted. New generation uses it; Evolve and Melody on rhythm retain the source meter. A phrase is limited to 128 quarter-note beats, so long meters can require fewer bars. Invalid text leaves the prior setting intact.

**Harmony** provides 25 scale-relative progressions plus Scale only, including short vamps, a circle sequence and a twelve-bar I/IV/V pattern. Each degree lasts one bar; the whole sequence repeats. Major/minor chord qualities follow the selected scale. Choose **Custom chords...** for named chords and durations, e.g. `Cm:4 Ab:4 Eb:4 Bb:4`, or **Chord composer...** to generate a progression and export its voiced chords. Selecting a preset clears custom harmony.

**Options** next to **Generate melody bank** opens the search budget and statistics.

| Mode | Population | Generations |
| --- | ---: | ---: |
| Quick | 64 | 40 |
| Balanced | 128 | 100 |
| Deep | 256 | 300 |
| Custom budget | 16–512 | 1–2000 |

Tournament selection, one unchanged elite per island, probabilistic one-point crossover (90% by default), and mutation run for every requested generation. Crossover exchanges phrase sections, including rhythm; locked events and rhythmic templates use pitch/velocity crossover to preserve timing. The generation options report generations, evaluations, crossover operations, best/mean fitness and elapsed time. The initial population is also scored, giving `population × (generations + 1)` evaluations. Cancel keeps the old bank. **Explain score** lists each fitness term of the displayed phrase under the current settings; the terms add up to its score ([Search with Explain score](images/ui-search-score.png)).

This is a rewritten engine with a different fitness function, not the original `genetic.cpp` restored verbatim. The old implementation used 128 individuals, 100 generations and 90% crossover, but repeatedly recomputed population-dependent fitness in selection and sorting. This engine caches fitness per generation and chooses diverse final results. It can finish quickly without skipping generations; higher fitness or a longer run is not a guarantee of musical quality.

## Musical controls

**Phrase type** controls the structure of a new idea:

| Type | Intended shape |
| --- | --- |
| Riff | A short cell of half a bar, one bar or two bars, repeated and adapted to the current chords |
| Motif | A recognisable idea with controlled variations |
| Melody | A freer line with development and an ending |

The main view presents five musical axes and Change amount. More controls exposes the remaining biases. Character controls guide the next search; Preview change edits the selected phrase/range before committing it.

| Control | What it changes |
| --- | --- |
| Density | Target note activity; energy and rests also influence the final count |
| Rests | Target silence between notes; existing `space` automation |
| Syncopation | Preference for weaker metric positions, following the actual grouping |
| Pitch movement | Small steps through larger intervals; independent `melodicMotion` automation |
| Tension | Non-chord/chromatic freedom; existing `tension` automation. Leave Fit to scale off to retain it |
| Change amount | Distance from the selected parent when evolving; existing `mutation` automation |
| More: Pitch variety / Rhythmic variety | Pitch vocabulary and note-length variety; existing Diversity / Dynamics parameters |
| More: Brightness bias / Energy macro / Surprise macro | Combined biases for contour/register, activity/register, and weak positions/leaps; existing Valence / Arousal / Weirdness parameters |
| Fit to scale | Live pitch quantisation to Scale during playback and export, after transposition; off by default |
| Swing / Gate | Playback and exported timing, without rewriting the editable notes |
| Low / High note | Register for new generation |
| Quick / Balanced / Deep | Population size and number of search generations |

**Fit to scale** remains usable with custom chords. It changes the base semitone pitch and preserves the genetic melody's per-note microtonal offsets. It does not rewrite the bank. Enable it for a scale-constrained result; disable it to retain borrowed or chromatic notes exactly as generated.

Built-in harmony degrees are interpreted in the selected scale (minor modes produce the corresponding minor-scale chords). Custom chord symbols specify their own root and quality. The simple monitor is for auditioning, not a replacement for a production synthesizer. Turn **Internal sound** off when routing the generated MIDI elsewhere.

In the conventional melody bank, incoming MIDI notes **48–59** hold-trigger the twelve variations. Notes **60–127** transpose the phrase, with 60 as the untransposed reference. Octave names differ between DAWs; these numeric note values are authoritative. Releasing one trigger does not stop another still-held trigger. With Follow DAW enabled, both key-triggered and manual auditions use project tempo while the transport is stopped. **Stop all / Esc** releases generated notes; turn Follow DAW off to keep playback stopped while the host continues running.

Shortcuts: **Space** play/stop, **Cmd/Ctrl+Z** undo, **Cmd/Ctrl+Shift+Z** redo, **Esc** stop all. Hover over controls for hints or open **? Help** for the chapter-based guide. These are local, built-in instructions and do not require a browser or network connection.

## Compose in other tunings

Open **Microtonal** (**Mikrotonowe** in Polish) for **Melody** and **Chords** in EDO or rational tuning. This workspace has its own bank of twelve melody variations, chord sequence, settings, search, fitness and Undo/Redo. Meter, beat grouping, note grids and rhythm planning reuse the conventional generator's rules. Root, Scale, Fit and semitone transposition do not define microtonal pitches. You can browse Melody and Chords within this workspace during playback.

- To start with a playable example, select **19-EDO / seven scale degrees**, open **Chords**, then choose **New chords + melody** and **Play together**. The palette and the rules apply to both layers. Other starting points include 31-EDO with harmonic-series scoring, just diatonic tuning, and a harmonic seventh with the exact ratios 4:5:6:7.
- **Copy Melody into slot** maps the selected conventional bank phrase into the current tuning, palette and octave range, retaining note timing, meter, velocity and locks. The transfer is undoable. The destination must be unpinned and free of locked notes.
- Open **Live** to see all twelve variations. Choose **Play melody**, **Play chords** or **Play together**. Clicking the active transport button stops playback. You can move between Live, Melody and Chords while listening. Chords solo uses the shared chord sequence. In a duet the pads switch the melody over those chords. An empty or incompatible slot leaves the current performance and any queued switch intact. The playing pad shows the loop progress. [View the Live panel in Polish](images/ui-microtonal-live-pl.png).
- Click a pad, use the number row (1–9, 0, -, =) with the editor focused, or enable **MIDI pads 48–59** and send a note-on. MIDI 48 selects slot 1 and 59 selects slot 12. This mapping is off by default. While stopped, a pad prepares the melody choice. DAW Play resumes the last source, including chords solo. Releasing it leaves playback running. **Switch at loop** queues the latest valid choice for the end of the sounding loop. Select the sounding slot to cancel it, or turn the switch off for immediate changes.
- You can change variations, pin a phrase, or adjust Swing and Gate during generation. The search finishes with the current pins protected. Changing its tuning, degree palette or other generation inputs cancels the outdated search.
- Choose **7-EDO**, **8-EDO** or another preset, or set **Degrees / octave** to any integer from 2 to 72. Degree `d` in `N`-EDO has frequency `baseHz * 2^(d/N)`. Even divisions smaller than twelve are valid; no semitone quantization is applied.
- For just intonation, select **Exact ratios**, enter increasing fractions, for example `1/1 9/8 7/6 5/4 4/3 3/2 7/4`, and press **Apply**. Supply 2-72 fractions, starting at `1/1` and below `2/1`; the octave repeats automatically. Ratios retain their exact rational definition.
- Set **Meter**, **Grouping**, length in bars (or explicit quarter-note beats), **Grid**, base Hz and octave range. The melody view has **Riff / Motif / Melody**, **Full melody / Rhythm only / Melody on rhythm**, the character controls and **Rhythm / playback** with Keep rhythm, swing, gate, humanize, Host meter and Evolve each loop. Search exposes population, generations and crossover. **Generate melody bank** fills unpinned slots; click to select a variation and Shift-click to pin it. Evolve retains the source's meter and length. Keep rhythm and Melody on rhythm protect timing; Shift-clicked locked notes retain all their stored fields. With Edit notes on, double-click to add or remove an unlocked event.
- Click an event in the degree roll to inspect its `degree\\EDO` notation or exact fraction and octave, cents from the base, frequency and a simple-ratio approximation. Each saved sequence owns its tuning, so changing settings does not relabel or retune previous results.
- **Simple ratio preference** rewards proximity to low-integer frequency ratios. Degree diversity, movement, loop closure and repeated-note penalties keep this from reducing to a single repeated tone. This is a heuristic for harmonic sounds; timbre and listening context also affect consonance. See [the objective and its limits](docs/MICROTONAL_LAB.md).
- **Chords** provides New chords only, Melody from chords, New chords + melody, Revoice, solo Play and Play together. Set an independent chord length, harmonic rhythm (per bar, half bar or beat groups), long-short shape, 2-6 voices, close/open/voice-leading voicing, originality, colour, brightness and Resolve to base. The chord search scores actual simultaneous frequency ratios, register, spacing and movement between chords. It does not use the conventional major/minor chord vocabulary. Melody from chords takes the exact chord tuning, meter and length and evaluates the melody against those voices.
- **Play**, tempo, **Internal sound** and **Follow DAW** belong to this workspace. **Export MIDI** and dragging the degree roll encode the generated pitches using channel-1 pitch bends at +/-2 semitones for monophonic melodies, or MPE at +/-48 semitones. Chords and combined playback use MPE so each simultaneous voice retains its own tuning, including voices sharing a MIDI key. Match the receiving instrument's range. Internal playback uses double-precision frequencies; MIDI has the usual 14-bit bend resolution. Exports include meter and grouping metadata.

The workspace, variations, pins, locks, chords, settings and active mode are saved inside the DAW project and **Save bank** files. Older microtonal laboratory sessions migrate their sequence into the first variation. Microtonal Undo/Redo is separate from the conventional melody/chord document.

## Microtonal riffs (optional)

The **Microtones** switch in the Composition panel is always visible and off by default. **Tuning / MIDI** contains the palette, encoding and bend range. With Microtones off, the melody uses ordinary 12-tone pitches. With it on, microtonal offsets are genes in the search: the algorithm places short passing notes, evaluates their duration and resolution, and can change them through crossover and mutation. It does not simply retune every occurrence of a pitch class after generation.

The colour selector supplies quarter-tone inflections, Rast, Bayati, Saba, neutral blues or 24-EDO colours. These provide possible inflections for passing notes; they do not replace the main **Scale** or promise a complete traditional maqam performance. The Scale selector remains available. There is no microtone amount slider, blanket Apply/Clear operation or manual cents shortcut in the interface.

The [genetic architecture and interval-cost tables](docs/GA_ARCHITECTURE.md) explain how actual cents, short resolutions, repetition and the loop boundary contribute to fitness, and how the three phrase types draw from the reference project.

Use **Generate melody bank** or **Evolve selected** to explore these colours. Violet notes sit between piano-roll rows: `E4-50` is E4 lowered by 50 cents. **Play** previews the exact pitches. **Fit to scale** can quantise their base pitches while preserving those offsets. The chords remain in 12-TET on their independent internal sound layer, including during **With chords** or **Play together** preview.

![Micro switch, colour and MIDI settings](images/ui-microtonal.png)

MIDI 1.0 has no microtonal note numbers, so the tab offers two encodings:

- **Pitch bend (mono)**, the default, sends every note on channel 1, each preceded by a pitch-bend message. It works with almost any synth for single-line riffs. Set the synth's pitch-bend range to match **Bend** (±2 by default); playback start also sends it as RPN 0. Where notes overlap, a new bend also moves the previous note and its release.
- **MPE** sends each note on its own member channel, 2–16, after an MPE configuration message for a 15-channel lower zone at the standard ±48 per-note range. Use it with MPE synths, for overlapping notes or long releases. In Studio One, choose **Enable MPE** in the receiving instrument's menu.

**Export** and dragging the piano roll write the same setup and bends. With **Micro** on, **Import MIDI** turns the bend on each note's channel at its onset into the note's offset; bend ranges come from RPN 0 or an MPE configuration message, otherwise ±2 is assumed. Switching **Micro** off returns to plain 12-TET MIDI: bends are centred and an MPE zone is cleared.

Notes store their offset per note, within ±50 cents of a MIDI key. E and E half-flat share key 64, so overlapping notes on that key still retrigger. Bend changes within a note are not imported.

## Studio One / Studio Pro

[Instrukcja instalacji i pracy po polsku](docs/STUDIO_ONE_PL.md).

The VST3 identifies as an **instrument with MIDI output**, so load it from Instruments, not the native Note FX section.

The most direct workflow is to audition a phrase, then drag its MIDI to an instrument track containing your chosen sound. For live routing, create a second instrument track and select Genetic Composer as its instrument MIDI input where your host version exposes it; enable monitoring on the receiving track and disable Internal sound in Genetic Composer. The exact input-menu presentation varies by host version. Drag/export is available independently of live routing.

## Build

Requires a C++17 compiler and CMake 3.22+. JUCE is pinned to **8.0.13**. The root CMake project is the supported build entry point; the old generated Visual Studio files are legacy artifacts.

On macOS, with Apple's Command Line Tools installed:

```sh
./scripts/build-macos.sh
```

The script downloads JUCE and, if needed, CMake into the ignored `.deps` directory. It does not install anything globally. Outputs:

```text
build/GeneticComposer_artefacts/Release/VST3/Genetic Composer.vst3
build/GeneticComposer_artefacts/Release/AU/Genetic Composer.component
build/GeneticComposer_artefacts/Release/Standalone/Genetic Composer.app
```

Copy the VST3 bundle to `~/Library/Audio/Plug-Ins/VST3/` and rescan instruments in Studio One, or run `./scripts/install-macos.sh`, which replaces any installed copy (`--build` builds first, `--au` also installs the AU). AU goes in `~/Library/Audio/Plug-Ins/Components/`. Builds use the current machine architecture; a universal macOS build can be requested with `./scripts/build-macos.sh '-DCMAKE_OSX_ARCHITECTURES=arm64;x86_64'`.

On Windows, from a Visual Studio 2022 developer terminal:

```sh
cmake -S . -B build -A x64
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --output-on-failure
```

Supply `-DJUCE_SOURCE_DIR=/path/to/JUCE` to use an existing checkout. A network connection is required on the first configure otherwise. Engine tests can run without JUCE: `cmake -S . -B build-engine -DCOMPOSER_BUILD_PLUGIN=OFF`, then build and run CTest.

## Development and validation

See [architecture and validation](docs/DEVELOPMENT.md). The original research, bibliography and v1 documentation remain in [the legacy document](docs/LEGACY.md). The new instrument has a distinct plugin identifier and does not replace v1 inside old projects (v1 did not serialize its generated melodies).

The source is MIT licensed; JUCE has its own licensing terms. Local builds are development builds. Distribution signing, notarization and host/platform qualification remain release tasks.
