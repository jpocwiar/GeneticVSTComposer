# Systemy strojenia jako moduły teorii: plan etapu 0

Status: **propozycja do akceptacji**. Gałąź bazowa: `new_version` (commit `bc78d12`).

## Kontekst i kierunek

Dziś wtyczka ma dwa osobne światy: zwykły tryb (12-TET z opcjonalnymi ćwierćtonami) i kartę **Microtonal** (dowolne EDO i proporcje). Docelowo ma być jeden interfejs, w którym wybiera się **system**, a system to **strój + moduł teorii**. Moduł dostarcza katalog skal, hierarchię dźwięków, słownik akordów (albo brak akordów), reguły przebiegu i miarę konsonansu. Wspólne pozostają algorytm genetyczny, rytm, metrum, bank, pady, transport, eksport i struktura pracy.

Kolejność całego projektu:

| Etap | Zakres |
| --- | --- |
| **0** | Architektura. Obecne dwa silniki stają się dwoma modułami we wspólnej powłoce. Bez nowej muzyki. |
| 1 | Moduł ogólny: temperacje regularne, skale MOS, akordy przybliżane przez strój, entropia harmoniczna. Zastępuje tymczasowy moduł mikrotonowy. Plan: [TUNING_SYSTEMS_STAGE1_PL.md](TUNING_SYSTEMS_STAGE1_PL.md). |
| 2+ | Moduły tradycji, każdy zakończony odsłuchem: maqam/makam (24/53-EDO), 31-EDO Fokkera, 22-EDO Erlicha, 19-EDO, strój naturalny Partcha, raga, gamelan. |

Ten dokument opisuje wyłącznie **etap 0**.

## Cel etapu 0

1. Jedna powłoka: jeden zestaw kart, padów, rolki, transportu, eksportu i historii zmian. Karta Microtonal znika.
2. Przełącznik **System**, a pod nim dwa moduły:
   - **Tonalność zachodnia (12-TET)**: obecny zwykły silnik, bez zmian w środku;
   - **moduł mikrotonowy**: obecny silnik z karty Microtonal, obsługuje pozostałe stroje (EDO, proporcje), tymczasowo do etapu 1.

   Nazwy modułów są wewnętrzne. W selektorze widać stroje, nie moduły.
3. Interfejs modułu teorii, na którym oprą się etapy 1+.

Twarde warunki:

- **12-TET identyczne co do bitu**: te same banki dla tych samych ziaren, te same bajty MIDI na wyjściu i w eksporcie.
- **Stare sesje się wczytują** (stan w wersjach 2–8, rozszerzenie MicrotonalWorkspace v1/v2).
- **Żadna funkcja nie znika**: lista kontrolna trybu mikrotonowego jest na końcu dokumentu.

## Czego etap 0 nie robi

- Nie dodaje nowych teorii ani skal.
- Nie zmienia wnętrza silnika 12-TET. Założenia 12-TET w `ComposerEngine`, `ChordGenerator`, `HarmonicSearch`, `RiffFamily` i `CompositionTools` zostają, bo **to jest teoria tego modułu**.
- Nie zmienia funkcji oceny trybu mikrotonowego.
- Obecne „Mikrotony” i „Tuning” w trybie zachodnim (ćwierćtony, Maqam Rast/Bayati/Saba, neutralny blues) zostają bez zmian. Zastąpi je moduł maqamowy w etapie 2.

## Stan obecny

| Obszar | Zwykły tryb | Tryb mikrotonowy (karta Microtonal) |
| --- | --- | --- |
| Typ nuty | `composer::Note`: klawisz MIDI + `cents` (±50) | `microtonal::Event`: stopień stroju |
| Typ klipu | `composer::Clip` | `microtonal::Clip` (własny strój, Hz bazowe, polifonia) |
| Bank, historia | `Document` + `undoStack` | `MicrotonalWorkspace` + `microUndo` |
| Ustawienia | parametry APVTS (automatyzowane) | `microtonal::Settings` w stanie dokumentu |
| Playback | `voices[128]` indeksowane klawiszem MIDI | 15 niezależnych głosów MPE (`processMicrotonalBlock`) |
| Wyjście MIDI | `noteOnTuned`: nuty + bend/MPE dla centów | `midiPitch`: Hz → klawisz + bend |
| Interfejs | `PianoRoll`, `VariationButton`, panele Melody/Chords/Compose | `DegreeRoll`, `MicrotonalVariationPad`, `MicrotonalComposerPanel` |
| Stan | węzły `Clip`, `Comparison`, `CompositionWorkspace`… (wersja 7/8) | węzeł `MicrotonalWorkspace` (rozszerzenie v2) |

Tryb mikrotonowy już korzysta ze zwykłego silnika jako planera rytmu (`rhythmSettings` → `composer::generate` w trybie Rhythm only). Kod specyficzny dla trybu mikrotonowego w procesorze i UI to ok. 2,5 tys. linii (`ProcessorMicrotonal.cpp`, `MicrotonalComposerPanel.cpp`, `MicrotonalVariationPad.h`), w dużej części zdublowany.

## Decyzje do akceptacji

**D1. Wysokość dźwięku = stopień stroju klipu.**
`Note.pitch` oznacza stopień w stroju, do którego należy klip. 12-TET to strój 12-EDO z bazą 8,1757989156 Hz (MIDI 0), więc stopień to po prostu klawisz MIDI i w 12-TET nic się nie zmienia. Pole `cents` zostaje jako infleksja używana przez obecne Mikrotony w 12-TET. Wyświetlanie: nazwy nut w 12-TET, stopień i centy w pozostałych systemach.
*Dlaczego nie same centy:* teoria pyta „czy to dźwięk akordu?” albo „o stopień wyżej”. W stroju naturalnym 5/4 i 81/64 dzieli 22 c, a pełnią inne funkcje.

**D2. Jeden typ klipu.**
`composer::Clip` dostaje strój, częstotliwość bazową i flagę polifonii. `microtonal::Clip`, `Event` i `Bank` znikają.

**D3. Jeden bank, system to ustawienie następnego generowania.** *(przyjęte)*
Zawsze jest 12 slotów. Wybór systemu, tak jak inne ustawienia, dotyczy tylko następnego generowania. Istniejące warianty niczego nie przeliczają: każdy klip pamięta swój system i tak brzmi. Jest jedna historia zmian, a akordy też są jedną sekwencją z własnym systemem.

Wynikają z tego trzy reguły:

- Działania na istniejącej frazie (Evolve, edycja regionu, Explain score, adaptacja do akordów) używają **systemu tej frazy**, a nie selektora.
- *Melody from chords* generuje w systemie akordów, tak jak dziś w trybie mikrotonowym. Melodia i akordy zagrają razem tylko w tym samym systemie, a niezgodność UI pokazuje wprost.
- „Przenieś do systemu…”, czyli uogólnione *Copy Melody into slot*, kopiuje frazę do slotu w innym systemie. Oryginał zostaje.

*Migracja:* stare sesje mają dwa banki, zwykły i mikrotonowy. Bankiem zostaje ten z trybu aktywnego przy zapisie. Drugi zostaje w sesji jako bank archiwalny z jednorazowym komunikatem: „Ta sesja ma też warianty z poprzedniej wersji: [Zamień] [Usuń]”.

**D4. System nie jest parametrem automatyzacji.**
Zmiana stroju w środku utworu przez automatykę nie ma sensu. System zapisuje się w stanie dokumentu. Wszystkie istniejące ID parametrów zostają bez zmian.

**D5. Wspólne suwaki charakteru i rytmu.** *(przyjęte, zrobione)*
Gęstość, synkopy, pauzy, dynamika, arousal, weirdness, różnorodność, siła ewolucji, swing, gate, humanize, metrum, grupowanie, siatka, długość, typ frazy i budżet wyszukiwania to jeden zestaw parametrów APVTS, wspólny dla wszystkich modułów i automatyzowany. Zmiana systemu ich nie rusza. Moduł ma własne tylko ustawienia wysokości: w 12-TET tonikę, skalę, progresję i jazziness, w module mikrotonowym strój, bazę, oktawy, paletę stopni, regułę i konsonans.
*Koszt:* sesje trybu mikrotonowego tracą przy migracji swoje osobne wartości tych suwaków i przejmują wartości z parametrów.
*Alternatywa:* osobne kopie w każdej przestrzeni. Nic nie ginie, ale wartości trybu mikrotonowego nie dają się automatyzować, a UI musi przepinać suwaki.

**D6. Interfejs modułu jest minimalny.**
Wyciągam go z dwóch istniejących silników i nie projektuję na zapas. Dopracuję go w etapie 2, gdy pojawi się trzeci, naprawdę inny moduł (maqam bez akordów).

**D7. Klawiatura: jeden klawisz = jeden krok systemu.** *(propozycja)*
Dziś klawisze 48–59 wybierają sloty, a klawisz od 60 w górę transponuje o (klawisz − 60) półtonów. Uogólnienie: klawisz od 60 w górę transponuje o (klawisz − 60) **kroków systemu frazy**. W 31-EDO klawisz 72 to +12 z 31 kroków (465 c). W 12-TET nic się nie zmienia. Uzupełnienia:

- To samo mapowanie obowiązuje przy nagrywaniu frazy z klawiatury (capture): klawisz 60 + k to stopień k.
- *Fit to scale* dociąga wynik do palety stopni frazy, więc daje transpozycję w obrębie skali w każdym systemie.
- W strojach z proporcji kroki są nierówne, więc przesunięcie indeksu zmieniałoby interwały frazy. Transpozycja mnoży tam częstotliwości przez proporcję stopnia k, co zachowuje kształt frazy.
- UI pokazuje, co daje klawisz, np. „78: +18 kroków · 697 c ≈ kwinta”.
- Zakres: 68 klawiszy (60–127) to tylko w górę. W 53-EDO wystarcza na 1,3 oktawy, w 72-EDO na mniej niż oktawę. Późniejsza opcja: import mapowania klawiatury Scala (`.kbm`), standardu syntezatorów mikrotonowych.
- Pady 48–59 działają tak samo w każdym systemie. Rodziny riffów zostają w 12-TET, dopóki moduł ich nie wspiera.

## Architektura po etapie 0

```mermaid
flowchart TD
    UI["Powłoka UI<br/>karty, pady, rolka, transport, eksport"] --> P["Procesor<br/>system następnego generowania, jeden bank, jedna historia"]
    P --> B["Bank: 12 klipów + akordy<br/>każdy klip pamięta swój system"]
    P --> MW["Moduł Western12<br/>ComposerEngine, ChordGenerator, RiffFamily…"]
    P --> ML["Moduł mikrotonowy<br/>MicrotonalEngine"]
    MW --> S["Wspólne: planer rytmu, metrum, GA"]
    ML --> S
    P --> PB["Jeden playback i eksport<br/>Hz ze stroju → klawisz + bend / MPE"]
```

Interfejs (C++17, bez JUCE, `TheoryModule.h`):

```cpp
namespace theory {
enum class Feature { melody, evolve, melodyOnChords, chords, revoiceChords, harmonizeMelody, adaptMelody,
                     regionEdit, phraseAdjust, riffFamily, bass, compose, aiIdeas, explainScore, passingMicrotones };
struct SystemChoice { std::string id, name; pitch::Tuning tuning; double baseHz; };
struct Chords { composer::Harmony symbols; composer::Clip voiced; };  // symbols tylko tam, gdzie teoria nazywa akordy
class Module {
  public:
    virtual std::string_view id() const = 0;                 // "western12", "microtonal"
    virtual bool supports(Feature) const = 0;
    virtual bool owns(const pitch::Tuning&, double baseHz) const = 0;
    virtual std::vector<SystemChoice> systems() const = 0;
    virtual std::vector<composer::Clip> generateMelody(const Request&, const MelodyContext&,
                                                       const std::atomic<bool>& cancelled, const Progress&) const = 0;
    virtual Chords generateChords(const Request&, const std::atomic<bool>&, const Progress&) const = 0;
    virtual Chords revoice(const Chords&, const Request&) const = 0;
    virtual std::vector<composer::FitnessTerm> explain(const composer::Clip&, const Request&,
                                                       const composer::Clip* chords) const = 0;
};
const Module& moduleFor(const composer::Clip&);  // 12-TET → zachodni, każdy inny poprawny strój → mikrotonowy
}
```

Interfejs zawiera tylko to, co robią oba moduły (D6). Funkcje jednego modułu (edycje regionu, `adjustPhrase`, Riff family, Compose, harmonizacja, adaptacja) zostają bezpośrednimi wywołaniami silnika, a powłoka sprawdza je przez `supports()`. `Request` łączy na razie ustawienia obu silników. Po wspólnych suwakach (D5, krok 4) będzie miał wspólną część i ustawienia wysokości modułu. UI wyszarza funkcje, których moduł nie wspiera, z podpowiedzią „Dostępne w 12-TET”.

## Kroki

Każdy krok to osobny commit (lub seria) z kompletem zielonych testów. Rozmiar: S/M/L względem siebie.

### Krok 0: siatka bezpieczeństwa (S/M)

Zanim cokolwiek się zmieni:

- **Test wzorcowy silnika** (`tests/GoldenTests.cpp`, ctest `golden`): stały zestaw ustawień × ziaren. Obejmuje wszystkie typy fraz, harmonię domyślną i własną, Riff family, Compose develop, edycje regionu, `adjustPhrase`, `generateHarmony`/`voiceHarmony`/`harmonizeMelody` oraz silnik mikrotonowy dla kilku strojów. Zapisuje skrót wszystkich pól wyników.
- **Test wzorcowy MIDI**: bajty eksportów (melodia, akordy, bas, kompozycja, ćwierćtony z bendem i MPE, tryb mikrotonowy mono i MPE) oraz zdarzenia z `processBlock` dla stałego scenariusza odtwarzania.
- **Sesje-fixtures**: zapisane stany v2–v8 i z MicrotonalWorkspace v1/v2. Test wczytania i ponownego zapisu.
- Silnik używa `std::uniform_int_distribution`, który daje różne wyniki w MSVC i libc++, dlatego pliki wzorcowe są **osobne dla każdej platformy** (`tests/golden/windows-msvc.txt`, `tests/golden/macos-clang.txt`). Generuje się je na commicie bazowym.

Kryterium: komplet testów i nowe wzorce przechodzą na obecnym kodzie.

### Krok 1: wspólny typ stroju (S)

- Nowe `TuningSystem.h/.cpp` (namespace `pitch`, bez JUCE). Trafiają tam z `microtonal::` `Ratio`, `Tuning`, `cents`, `frequency`, `parseRatios`, `ratioText`, `sameTuning` i `approximateRatio`. Do czasu kroku 2 `microtonal::` używa aliasów.
- `pitch::standard12()` i `frequency(tuning, baseHz, degree, cents)`.
- Jedna funkcja Hz → (klawisz MIDI, bend) dla obu ścieżek wyjścia. Zastępuje `midiPitch` z trybu mikrotonowego i obliczenia w `noteOnTuned`.
- Test: `frequency(standard12, k) == 440·2^((k−69)/12)` dla k = 0…127.

Kryterium: wzorce bez zmian.

### Krok 2: jeden typ klipu (M)

- `composer::Clip` dostaje `pitch::Tuning tuning` (domyślnie 12-TET), `double baseHz` (domyślnie MIDI 0) i `bool polyphonic`.
- Walidacja (`sanitise`, odczyt stanu) zależy od stroju. 12-TET działa jak dziś (0–127). W pozostałych strojach stopień musi być ≥ 0, a częstotliwość w zakresie MIDI.
- `samePlayback` i `similarity` uwzględniają strój.
- W stanie strój zapisuje się tylko wtedy, gdy nie jest 12-TET, więc sesje 12-TET pozostają bajt w bajt takie same.
- `MicrotonalEngine` przechodzi na `composer::Clip` (`Event` → `Note`, `degree` → `pitch`). Testy trybu mikrotonowego przechodzą tę samą mechaniczną zmianę (`MicrotonalEngineTests`, `MicrotonalLabTests`).
- Pomiar: klip rośnie o ok. 600 B, bo strój ma 72 proporcje. Sprawdzę czas GA tym samym probe'em co w audycie 2.6. Jeśli spowolnienie będzie zauważalne, stroje trafią do niezmiennego rejestru tylko do dopisywania, a klip będzie trzymał indeks. Taki rejestr jest bezpieczny dla wątku audio.

Kryterium: wzorce 12-TET bez zmian, testy trybu mikrotonowego zielone, fixtures się wczytują.

### Krok 3: interfejs modułu i dwa moduły (M)

- `TheoryModule.h` oraz rejestr modułów (`modules`, `findModule`, `moduleFor`).
- `WesternModule.cpp` opakowuje `composer::generate` (z rodzicem i partnerami krzyżowania), `generateHarmony` + `voiceHarmony`, ponowny voicing i `fitnessBreakdown`. **Sam wrapper, zero zmian w środku.**
- `MicrotonalModule.cpp` opakowuje `generate` (z rodzicem albo akordami), `generateChords`, `revoiceChords` i `evaluate` z `MicrotonalEngine`. Wyjaśnienie wyniku rozkłada `evaluate` na składniki, które sumują się do wyniku.
- Każdy moduł deklaruje swoją listę wspieranych funkcji.
- Test `theory_modules`: każdy wynik modułu jest pole w pole równy bezpośredniemu wywołaniu silnika.

Kryterium: wzorce bez zmian.

### Krok 4: jeden bank i jedna historia w procesorze (L)

- Jeden `Document` według D3: bank 12 klipów, każdy z własnym systemem, i jedna sekwencja akordów. Ustawienia wysokości trybu mikrotonowego (strój, baza, paleta, reguła) przechodzą do dokumentu jako ustawienia modułu.
- Jedna historia zmian. Znikają `undoMicrotonal`/`redoMicrotonal` i osobny `MicrotonalWorkspace`.
- Jeden typ zadania wyszukiwania: `SearchJob` dostaje ID modułu, a `performMicrotonalSearch` zamienia się w ścieżkę modułu mikrotonowego. Generowanie bierze system z selektora, a działania na istniejącej frazie biorą system z frazy.
- `setMicrotonalMode` zamienia się w `setNextSystem(module, system)`.
- Wspólne suwaki według D5.
- Stan w wersji 9: system następnego generowania, system zapisany przy każdym klipie (tylko gdy nie jest 12-TET), ustawienia modułów i bank archiwalny z migracji. Odczyt wersji 2–8 migruje według D3.

Kryterium: fixtures, round-trip zapisu i odczytu, wzorce.

**Stan po kroku 4 (zrobione):**

- Bank `bank[12]` jest jedynym bankiem, a każdy klip niesie strój. Widok mikrotonowy (`microtonalSnapshot`, pady, eksport) czyta ten sam bank. `undoMicrotonal`/`redoMicrotonal` to już tylko `undo`/`redo`, więc historia jest jedna.
- Sekwencja akordów jest jedna (`chordClip`). Akordy w innym stroju nie trafiają do zachodniego duetu ani do eksportu 12-TET.
- `setMicrotonalMode` zostaje do kroku 6 jako przełącznik systemu następnego generowania. Ewolucja frazy w innym stroju idzie do modułu tej frazy (D3), niezależnie od trybu.
- Stan w wersji 9: `Clip` z `PitchSpace` tylko poza 12-TET, węzeł `ArchivedBank` z migracji. Migracja z v2–8 i Microtonal v1/v2 zostawia bank aktywnego trybu, a drugi bank trafia do archiwum, jeśli coś w nim było.
- API archiwum dla banera z kroku 6: `hasArchivedBank`, `archivedBankSnapshot`, `swapArchivedBank` (Zamień) i `discardArchivedBank` (Usuń). Obie operacje są w historii.
- Zachodnie narzędzia odmawiają pracy na frazie w innym stroju z komunikatem „Available in 12-TET. This phrase uses another tuning system.”. Dotyczy to harmonizacji, adaptacji, edycji regionu, Shape, aranżacji, motywu, Compose, AI, preferencji, Riff family, warstw i basu. Groove i kombinacja rytmu z akcentami działają w każdym systemie. Kombinacja odmawia tylko wtedy, gdy rytm i wysokości pochodzą z różnych systemów. `fitnessBreakdown` dla frazy w innym stroju pochodzi z modułu tej frazy.
- Wzorzec wtyczki nagrany ponownie. Zmieniły się dokładnie oczekiwane przypadki:
  - fixtures 12-TET: tylko widok i eksport mikrotonowy, bo pokazują teraz wspólny bank;
  - fixtures mikrotonowe: `doc/bank`, `doc/chords` i eksporty zachodnie, bo bank trzyma teraz frazy mikrotonowe.

  Bajty banku, odtwarzania i MIDI 12-TET są identyczne. Widok mikrotonowy, odtwarzanie i eksport mikrotonowy sesji mikrotonowych też są identyczne, więc migracja nic nie gubi.
- **Przeniesione do kroku 6:** wspólne suwaki (D5), bo wymagają scalenia paneli. Do tego czasu każdy moduł czyta własne ustawienia, jak opisuje `theory::Request`.

### Krok 5: jeden playback (L, najwyższe ryzyko)

- Głosy przydzielane są według brzmiącej nuty, a nie klawisza MIDI. Każdy głos pamięta wysłany klawisz i kanał, jak dzisiejszy `MicroVoice`. Częstotliwość oscylatora pochodzi ze stroju.
- `processMicrotonalBlock` wchodzi do głównej ścieżki: duet melodii z akordami, przełączanie na końcu pętli, pady MIDI 48–59 i rząd cyfr, metrum z hosta, ewolucja w każdej pętli.
- Wyjście: 12-TET bez centów daje zwykłe nuty jak dziś. Pozostałe przypadki dają bend mono albo MPE, też jak dziś.
- Transpozycja klawiszami i capture według D7.
- Wątek audio bez alokacji i blokad: muszą przejść testy `realtime` i `AllocationGuard`.
- Plan awaryjny: jeśli scalenie okaże się zbyt ryzykowne, oba odtwarzacze zostają za wspólną fasadą, a krok 6 idzie dalej bez czekania.

Kryterium: wzorzec MIDI 12-TET identyczny, testy playbacku trybu mikrotonowego i testy realtime zielone.

**Stan po kroku 5 (zrobione, wariant pośredni):**

- Główny odtwarzacz gra frazę w każdym stroju. Stopień zamienia się na najbliższy klawisz i bend (`startClipNote`). Melodia idzie na jednym kanale z bendem, a akordy albo wybór MPE na kanałach MPE. Dotyczy to też podglądu akordów, A/B, pętli zaznaczenia, padów 48–59 i ewolucji w każdej pętli.
- D7: klawisze od 60 przesuwają frazę o kroki jej stroju (`pitch::transposedFrequency`). W strojach z proporcji transpozycja mnoży przez proporcję stopnia, a oktawy składają wynik do zakresu MIDI.
- Capture do frazy w innym stroju czyta klawisz 60 + k jako stopień k. Klawisze poniżej 60 pomija.
- Warstwy frazy, bas i akompaniament akordami zostają przy 12-TET. Fraza w innym stroju gra bez nich.
- Odtwarzacz trybu mikrotonowego zostaje za fasadą (`microtonalMode`) dla duetu melodii z akordami w innym stroju i dla dzisiejszej karty. Krok 6 włącza go tylko dla *Play together* w innym stroju.
- Testy: klawisze i bendy 19-EDO i stroju z proporcji, transpozycja D7, capture i brak alokacji w wątku audio. Oba wzorce są bez zmian.
- **Zostaje na później:** *Fit to scale* do palety stopni (D7) i wspólne ustawienia swing, gate i humanize (D5). Fraza w innym stroju używa dziś parametrów głównego odtwarzacza.

### Krok 6: interfejs (L)

- W nagłówku pojawia się selektor **System** z listą strojów: 12-TET, EDO (dzisiejsza lista i własny podział), proporcje i dzisiejsze presety.
- Karty Melody / Chords / Compose:
  - **Melody:** panel wysokości dostarcza moduł, panele charakteru, rytmu i wyszukiwania są wspólne;
  - **Chords:** panel dostarcza moduł (zachodni `ChordComposerPanel` albo kontrolki akordów z trybu mikrotonowego);
  - **Compose:** wyszarzony z wyjaśnieniem, gdy moduł go nie wspiera.
- `PianoRoll` dostaje tryb pasów stopni z `DegreeRoll`. Opisy: nazwy nut w 12-TET, stopień i centy w innych systemach.
- Wspólne pady (`VariationButton`) pokazują strój. Przyciski Play melody / chords / together z karty Microtonal mapują się na wspólny transport.
- Znikają karta Microtonal, `MicrotonalComposerPanel` i `MicrotonalVariationPad`. Przycisk „Compose in EDO or ratios” przełącza system.
- Tłumaczenia EN/PL (`InterfaceText`), teksty przewodnika (`guide_en/pl.txt`), zrzuty ekranu w obu rozmiarach edytora.

Kryterium: testy UI zaktualizowane i zielone. Zrzuty ekranu przeglądasz Ty.

**Stan po kroku 6 (zrobione, wariant pośredni):**

- Karta Microtonal zniknęła. Jej miejsce zajmuje selektor **System** w nagłówku (`system-selector`): 12-TET, lista EDO modułu (7–53) i „Inne stroje...”, który otwiera pełne ustawienia stroju (własne EDO, proporcje, presety). 12-TET pokazuje karty Melodia, Akordy i Komponuj. Inny strój pokazuje stronę modułu z melodią i akordami, na którą prowadzą też karty Melodia i Akordy. Komponuj jest wtedy wyszarzone z podpowiedzią „Dostępne w 12-TET.”.
- Pasek archiwum pod nagłówkiem: „Ta sesja ma też warianty z poprzedniej wersji.” z przyciskami [Zamień] [Usuń]. Obie operacje są w historii.
- `PianoRoll` rysuje frazę w innym stroju na wysokości brzmienia (wiersz klawisza i centy). Edycja nut jest wtedy zablokowana, żeby klawisz nie zastąpił stopnia. Blokady nut działają.
- Pady podpisują system frazy w innym stroju (np. „19-EDO”).
- Teksty EN/PL dla nowych elementów i komunikatów, przewodnik (`guide_en/pl.txt`) opisuje jeden bank, menu System, D7 i archiwum.
- Testy: selektor System, przejścia między stronami, pasek archiwum (Zamień, Usuń, Cofnij). Zrzuty ekranu w obu rozmiarach powstają jak dotąd (`plugin_tests microtonal-lab <katalog>`, `plugin_tests presets <katalog>`).
- **Zostaje na później:** wspólne panele charakteru i rytmu (D5); scalenie `MicrotonalComposerPanel` z kartami Melodia i Akordy oraz usunięcie `MicrotonalVariationPad`; pasy stopni z `DegreeRoll` i nazwy stopni w głównym `PianoRoll`; wyszarzanie zachodnich narzędzi przy frazie w innym stroju (dziś odmawiają komunikatem); podpis klawisza transpozycji D7 w UI. *Wszystko to zrobione w dokończeniu poniżej.*

**Dokończenie kroku 6 i D5 (zrobione):**

- **D5.** Moduł mikrotonowy trzyma tylko ustawienia wysokości (strój, baza, oktawy, paleta stopni, reguła, konsonans) i ustawienia akordów. `microSettingsLocked()` nakłada na nie wspólne parametry: charakter, rytm, długość, metrum, grupowanie, siatkę, swing, gate, humanize, tempo, Follow DAW, metrum z hosta, ewolucję co pętlę, budżet wyszukiwania i wyjście MIDI. `setMicrotonalSettings` zapisuje zmienione wspólne pola z powrotem jako parametry. Koszt zgodny z D5: sesja przejmuje wartości parametrów, także wybór MPE (fixture `micro-ratios` miał MPE zapisane w module, a parametr wyjścia ma pitch bend).
- **Melodia w innym stroju.** Pole Strój zastępuje tonikę i skalę, Reguły melodii i harmonii zastępują progresję, Konsonans dochodzi do Charakteru, Oktawy i Podstawa / Hz ustalają rejestr. Panel Strój / MIDI ma punkty wyjścia, własne EDO, proporcje, paletę stopni i wyjście MIDI. „Kopiuj do tego stroju” zastępuje „Copy Melody into slot” i zapisuje kopię w następnym nieprzypiętym wariancie.
- **Akordy w innym stroju.** `MicrotonalChordPanel` (akordy, duet, eksport, przełącznik Pady MIDI 48–59 dla duetu). `MicrotonalComposerPanel` i `MicrotonalVariationPad` są usunięte.
- **Odtwarzacze.** Główny odtwarzacz gra frazy w każdym stroju. Odtwarzacz mikrotonowy (`isMicrotonalMode`) gra tylko akordy i duet z karty Akordy. Stan menu System to osobne `tunedSystem` (zapisywane jako `active`), więc wczytana sesja nie włącza odtwarzacza duetu. Duet gra dalej na karcie Melodia: karty wariantów pokazują grającą i kolejkowaną frazę, a główne Graj go zatrzymuje, także przy Follow DAW. Wspólny swing, gate lub humanize, który zrobiłby duet niegrywalnym, wraca do grającej wartości, a status wyjaśnia przyczynę.
- **PianoRoll.** Nuty frazy w innym stroju mają numer stopnia. Kliknięta nuta pokazuje w nagłówku zapis stopnia, centy od bazy, Hz i najbliższą prostą proporcję.
- **Zachodnie narzędzia.** Edycje fragmentu, kształt, aranżacja i dodawanie partii są wyszarzone dla frazy w innym stroju. Opis strony mówi, co działa tylko w 12-TET, a co w każdym stroju (pętla, eksport zakresu, Zachowaj rytm). Strona Na żywo / MIDI w innym stroju opisuje D7.
- **Teksty.** Tłumaczenia EN/PL nowych kontrolek, przewodnik (rozdział 9), `README.md`, `SYSTEMS.md`, `SYSTEM_OVERVIEW_PL.md`, `PRACTICAL_CONTROLS.md`, `DEVELOPMENT.md`. Nowy zrzut `images/ui-microtonal-controls.png`. Plik `images/ui-microtonal-live-pl.png` nie ma już odnośników.
- **Testy.** 20/20 w CTest. Wzorce golden: zmieniły się tylko `play/0` i `play/1` sesji `micro-19edo` i `micro-ratios`, bo frazę gra teraz główny odtwarzacz. 12-TET, eksport i dokument bez zmian. Presety z Dokumentów wczytują się, a zapis i odczyt dają identyczny stan.

### Krok 7: sprzątanie i dokumentacja (S)

- Usunięcie martwego kodu: zdublowanego transportu i typów `microtonal::`.
- Dokumentacja: `MICROTONAL_LAB.md` zamienia się w `SYSTEMS.md`. Aktualizacja `SYSTEM_OVERVIEW_PL.md`, `README.md` i `DEVELOPMENT.md`.
- pluginval na poziomie 10 i build CI na obu platformach.

**Stan po kroku 7 (częściowo):** `MICROTONAL_LAB.md` to teraz `SYSTEMS.md`, z opisem jednego banku, schematu 9, migracji i D7. Odnośniki w `README.md`, `DEVELOPMENT.md` i `SYSTEM_OVERVIEW_PL.md` są poprawione. `DEVELOPMENT.md` opisuje wzorce golden i ich ponowne nagrywanie. Usunięty martwy `microClipState`. **Nie zrobione:** usunięcie typów `microtonal::` (zostają aliasy na `composer::Clip`; aliasy usunął krok 8 etapu 1, zostaje tylko `microtonal::Clip` z domyślnymi wartościami) i drugiego odtwarzacza, bo nadal obsługuje duet w innym stroju; pluginval; build CI na macOS i Linux. Wzorce golden istnieją tylko dla Windows/MSVC, a zadanie TSan w CI buduje tylko `engine_tests` i `plugin_tests`.

## Co zmienia się dla użytkownika

Etap 0 jest w większości niewidoczny i to celowe. Widać:

- jeden system kart zamiast osobnej karty Microtonal i przełącznik System;
- jedną rolkę, jedne pady i jeden transport;
- w innych strojach funkcje niezależne od teorii, które dziś są tylko w trybie zachodnim: porównanie A/B, Groove, zapis i odczyt banku jako presetu, eksport zakresu i pętla zaznaczonego fragmentu.

Muzycznie nic się nie zmienia. Szybki odsłuch po kroku 6 ma to potwierdzić.

## Ryzyka

| Ryzyko | Zabezpieczenie |
| --- | --- |
| Regresja w wątku audio (krok 5) | wzorzec MIDI, testy realtime i alokacji, plan awaryjny z fasadą |
| Wzorce zależne od platformy | osobne pliki dla MSVC i clang, generowane na commicie bazowym |
| Wolniejszy GA przez większy klip | pomiar probe'em z audytu 2.6, ewentualnie rejestr strojów |
| Migracja sesji | fixtures v2–v8 i Microtonal v1/v2, walidacja przed atomowym zatwierdzeniem jak dziś |
| Za wczesna abstrakcja modułu | interfejs minimalny (D6), poprawiony przy module maqamowym |

## Lista kontrolna trybu mikrotonowego (nic nie może zniknąć)

EDO 2–72 i stroje z proporcji, baza 20–1000 Hz, 1–3 oktawy. Paleta stopni i jej presety (wszystkie, 5 i 7 z kwint, własna). Trzy reguły (proste proporcje, stopnie skali, szereg harmoniczny). Presety systemów (19-EDO siedem stopni, 31-EDO szereg harmoniczny, diatonika naturalna, 4:5:6:7). *Copy Melody into slot*. Dwanaście wariantów z archiwum różnorodności, piny i blokady. Akordy: 2–6 głosów, voicing, oryginalność, kolor, jasność, rozwiązanie, rytm harmoniczny, kształt rytmu, revoice. *Melody from chords*, *New chords + melody*, *Play together*. *Switch at loop*, pady MIDI 48–59, rząd cyfr. Metrum z hosta, ewolucja w każdej pętli. Eksport z bendem ±2 i MPE ±48. Undo/redo. Keep rhythm i *Melody on rhythm*, Riff i Motif. Swing, gate, humanize. Populacja, pokolenia, krzyżowanie, ziarno.

**Sprawdzenie po dokończeniu kroku 6:**

- Strój, baza, oktawy, paleta i jej presety, reguły, presety systemów: Melodia (Strój, Reguły, Oktawy, Podstawa) i panel Strój / MIDI, a także karta Akordy. Test: `microtonal-lab` (19-EDO, 4:5:6:7, 8-EDO, proporcje, powrót do proporcji po niedokończonej edycji).
- *Copy Melody into slot*: „Kopiuj do tego stroju” na karcie Melodia.
- Dwanaście wariantów, archiwum różnorodności, piny, blokady: wspólny bank i karty wariantów. Edycja nut i blokady działają na wierszach stopni.
- Akordy z wszystkimi ustawieniami, revoice, *Melody from chords*, *New chords + melody*, *Play together*, eksport akordów i duetu: karta Akordy.
- *Switch at loop* i rząd cyfr: wspólne. Pady 48–59: główny odtwarzacz zawsze, duet po włączeniu przełącznika na karcie Akordy (domyślnie wyłączony, jak dotąd).
- Metrum z hosta, ewolucja co pętlę, swing, gate, humanize, Keep rhythm, *Melody on rhythm* (tryb źródła), Riff i Motif (typ frazy), populacja, pokolenia, krzyżowanie: wspólne parametry karty Melodia.
- Eksport z bendem ±2 i MPE ±48: wspólne wyjście MIDI. Undo/redo: jedna historia.
- Podgląd nuty (stopień, centy, Hz, proporcja): nagłówek piano rolla i wykres akordów.
- Ziarno: jak dotąd wynika z wyszukiwania i zapisuje się w klipie; osobnej kontrolki nie było ani w starym panelu, ani teraz.
