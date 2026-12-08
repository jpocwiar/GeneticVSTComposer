# Practical musical controls

The main Character view exposes Density, Rests, Syncopation, Pitch movement and Tension. Change amount sets the distance from the selected parent for Evolve. More controls exposes pitch variety, rhythmic variety and the combined register/energy/surprise biases. Existing automation IDs and ranges remain available; `melodicMotion` is appended as an independent parameter.

![Main controls and directional preview, Polish interface](../images/ui-controls-pl.png)

Character changes guide the **next search**. Swing, Gate and Humanize change playback/export. To change the current notes, use **Edit region → Preview change**. Pick Denser, Sparser, More/Less syncopation or More/Less pitch movement; select a range on the bar ruler or leave the whole phrase active. Play the preview, then Keep preview or Discard. Keeping creates one undo step. Unaccepted previews are excluded from saved banks and project state.

These edits are deterministic and start from the committed source, so another preview of the same action gives the same result. Density changes split sustains or fill available grid cells, or remove weak interior events. Syncopation moves starts towards weaker/stronger positions in the clip's actual meter/grouping; unlocked durations may shorten to make room. Pitch movement changes interior intervals without changing timing. Locks and onsets outside the range are preserved. Keep rhythm and Melody on rhythm block timing edits; Rhythm only blocks pitch edits. If the grid, locks or existing pattern leave no valid change, the action reports that instead of creating an identical preview.

In Compose sections, Energy now changes note activity and accent strength on the next development; 50% is neutral. Contrast controls pitch departure from the source and introduces rhythmic departure above 50%. Zero Contrast with neutral Energy preserves the source before any explicit harmony adaptation. A captured opening motif and exact locks are protected, and Keep rhythm retains starts/durations while Energy can still change velocity. Sections use these controls directly rather than forwarding unused genetic-search settings to a fixed transformation.

In another tuning, Melody uses the same Character knobs; Consonance (the Simple ratios weight) takes the place of tonal Tension, and Rhythmic variety and the energy/surprise macros stay under More controls. The Degree palette under Tuning / MIDI accepts increasing octave-relative indices starting at 0, for example `0 3 6 8 11 14 17` in 19-EDO. Empty uses the entire tuning. It constrains the next melody and chord search; locked pitches remain exact even outside the palette. The indices refer to the selected EDO or ratio tuning, and do not retune existing clips. A smaller pitch space clears a palette that no longer fits. The palette is stored with the microtonal settings in DAW/bank state; older states default to all degrees.

Microtonal alternatives preserve the evaluated winner in slot 1, retain a bounded archive of distinct evaluated candidates during search and select alternatives by relative contour, rhythm and score. Similar transpositions are treated as the same contour. Diversity is bounded by what the search actually found; constrained or tiny searches can still return similar phrases.

![Melody in 19-EDO with seven selected degrees (Polish interface)](../images/ui-microtonal-controls.png)

## Validation

Release VST3, AU and Standalone build on macOS; all three local signatures pass `codesign --verify --deep --strict`. All 17 CTest suites pass, including control sensitivity, locks/ranges, draft keep/discard/Undo, degree palette generation/persistence, real-time allocations and the 512 KiB host stack check. The preset dialog test needs access to the macOS display. Tests establish implementation behavior; musical taste still depends on the listening context.

Run `plugin_tests control-previews <absolute-output-directory>` to regenerate native EN/PL captures, including 870 × 630 layouts. Tests use fixed seeds to check independent melodic movement and section Energy/Contrast rather than comparing unrelated random searches.

## Po polsku

Na głównym widoku Charakter są Gęstość, Pauzy, Synkopowanie, Ruch melodii i Napięcie. Zakres zmian dotyczy ewolucji wybranego pomysłu. Więcej ustawień pokazuje odmiany wysokości i rytmu oraz makra łączące kilka cech.

Pokrętła charakteru dotyczą następnego generowania. Swing, Gate i Humanizacja działają przy odsłuchu i eksporcie. Bieżącą frazę zmienisz przez **Edycja fragmentu → Odsłuchaj zmianę**: Gęściej, Rzadziej, Więcej/Mniej synkop lub Większy/Mniejszy ruch melodii. Zaznacz zakres na linijce albo zostaw całą frazę. Odsłuchaj, następnie Zachowaj podgląd lub Odrzuć. Zachowaną zmianę można cofnąć. Blokady i nuty poza zakresem są chronione.

Energia sekcji zmienia aktywność nutową i siłę akcentów, a Kontrast określa odejście od źródła. Przy neutralnej Energii 50% i Kontraście 0% źródło zostaje zachowane przed osobnym dopasowaniem do harmonii. Zachowaj rytm chroni czasy nut; energia nadal może zmieniać velocity.

W Mikrotonowych pole Używane stopnie pozwala wybrać paletę w obrębie stroju, np. `0 3 6 8 11 14 17` dla 19-EDO. Puste pole oznacza wszystkie stopnie. Wybór dotyczy następnego generowania melodii i akordów, zapisuje się w projekcie i zachowuje dokładne zablokowane nuty. To wybór materiału wysokościowego; charakter konkretnej tradycji muzycznej wymaga dodatkowych reguł frazowania.
