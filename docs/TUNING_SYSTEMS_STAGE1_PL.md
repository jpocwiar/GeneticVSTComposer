# Systemy strojenia: plan etapu 1 (moduł ogólny)

Status: **przyjęty i zakończony 8 grudnia 2026** (bez opcjonalnego kroku 7, patrz niżej). Punkt wyjścia: etap 0 zapisany w commicie `f8d76c2` na gałęzi `new_version`. Plan etapu 0: [TUNING_SYSTEMS_PLAN_PL.md](TUNING_SYSTEMS_PLAN_PL.md).

## Stan realizacji

| Krok | Stan |
| --- | --- |
| 0. Siatka i zestaw odsłuchowy | zrobiony: 30 przypadków wzorców obecnych reguł, `plugin_tests listening <katalog>` |
| 1. Teoria stroju | zrobiony, bez odczytu nazwy z powrotem na stopień (przechodzi do kroku 6) |
| 2. Moduł ogólny | zrobiony |
| 3. Tonika i skale | zrobiony |
| 4. Reguła „Skala i tonika” | zrobiony; wagi sprzed odsłuchu, wzorce reguły 3 zapisane |
| 5. Akordy przybliżane przez strój | zrobiony; 53-EDO: możliwość 2 (skale 5-limitowe), próg 20 c bez zmian |
| 6. Nazwy wszędzie i teksty | zrobiony |
| 7. Strój z generatora | nie robiony: średniotonowe ¼ i ⅓ przecinka z planu są w 31- i 19-EDO z dokładnością do 1,2 c |
| 8. Sprzątanie | zrobiony, poza pluginval (do uruchomienia ręcznie) |

Różnice wobec planu, które wyszły w trakcie:

- **Katalog MOS (D9).** Filtr jest ostrzejszy niż „L/s ≤ 4”:
  - L/s ≤ 4 tylko dla łańcucha kwint, dla innych generatorów ≤ 3;
  - najwyżej 2/3 stopni stroju, poza łańcuchem 5 i 7 kwint;
  - własność Myhilla, czyli każdy interwał skali ma najwyżej dwa rozmiary;
  - najwyżej 8 rodzin spoza łańcucha kwint.
- **Kolejność rodzin MOS:**
  1. łańcuch kwint;
  2. rodziny nazwane;
  3. pozostałe według średniego konsonansu.

  Rodziny z jednym odmiennym krokiem (1L ns, nL 1s) są na końcu. Prawie równe (L/s < 1,5) odpadają, nazwana porcupine 7L1s zostaje.
- **Nazwy rodzin MOS:** mavila to *Antidiatonic*, neutralna 3L4s to *Mosh*, dochodzi *Smitonic* 4L3s. Tryby MOS pokazują wzór kroków. Tryby diatoniczne i tak są w grupie zachodniej. Dwie rodziny o tej samej nazwie (np. dwie pentatoniki w 53-EDO) pokazują w menu generator, np. 22\53.
- **Szereg harmoniczny:** alikwoty 8–15, bo 16 to oktawa 8.
- **Zmiana stroju:** skala zostaje, jeśli nowy strój ma ją w katalogu (dur z 19- do 31-EDO). Tonika przechodzi na najbliższy stopień nowego stroju, a nie wraca do 0. Punkty wyjścia z panelu Strój / MIDI ustawiają tonikę 0.
- **Własne stopnie** nie są zapisywane jako id skali, bo opisuje je sama paleta. Stan zapisuje `scale` tylko dla skali z katalogu, która zgadza się z paletą.
- **Nazwy w 12-EDO:** moduł ogólny pisze je tak jak w pozostałych EDO (E♭ w c-moll). JUCE używa samych krzyżyków. Klawisze są te same.
- ***Fit to scale* w innym stroju:**
  - dociąga częstotliwość po transpozycji do najbliższego dźwięku skali; przy remisie wybiera niższy;
  - działa tylko wtedy, gdy fraza jest w tym samym stroju co bieżąca skala;
  - obejmuje odtwarzanie i eksport melodii; akordy zostają bez zmian, jak w 12-TET.
- **Przycisk stroju** na karcie Melodia stoi tam, gdzie w 12-TET jest przełącznik Microtones. Tonika i Skala zajmują miejsce Root i Scale.
- **Karta Akordy w innym stroju** ma od kroku 6 Tonikę i Skalę jak karta Melodia, także w stroju z proporcji (tonika reguły 3 jest wtedy proporcją). Stara lista palet (wszystkie / 5 / 7 z kwint) zniknęła. Pole proporcji z przyciskiem Zastosuj jest wiersz niżej.
- **Wagi reguły 3 (przed odsłuchem).** Harmoniczność to średnia ważona czterech części:

  | Część | z akordami | bez akordów |
  | --- | --- | --- |
  | konsonans HE | 0,30 | 0,35 |
  | hierarchia | 0,25 | 0,30 |
  | ruch po skali | 0,25 | 0,35 |
  | dźwięki akordu | 0,20 | — |

  Gdy grają akordy, konsonans to po połowie interwały melodii i interwały do brzmiących dźwięków akordu. W hierarchii mocne części taktu liczą się z wagą 1, a słabe z wagą 0,25. Zamknięcie daje 1 za ostatni dźwięk na tonice, a w przeciwnym razie połowę stabilności ostatniego stopnia. Ma wagę 15 zamiast 10, bo tonika jest celem reguły. Pozostałe składniki sumy są jak w starych regułach.
- **Nowe dźwięki w regule 3** (mutacja i populacja startowa):
  - pierwszy dźwięk i 30 % mocnych części taktu to stopień stabilny, losowany z wagą stabilność²;
  - z pozostałych 80 % to krok po skali, a reszta to losowy stopień skali.

  Stare reguły losują jak dotąd.
- **Explain score** w regule 3 pokazuje „Dźwięki akordu” tylko wtedy, gdy fraza gra z akordami. Bez akordów jest 7 składników, z akordami 8.
- **Pomiar czasu GA.** `plugin_tests budget-audit` mierzy teraz wszystkie cztery reguły w 19-EDO na skali durowej. Suma czterech budżetów audytu 2.6:

  | Reguła | melodia | akordy |
  | --- | --- | --- |
  | proste proporcje | 7540 ms | 3961 ms |
  | stopnie skali | 7773 ms | 4071 ms |
  | szereg harmoniczny | 7697 ms | — |
  | skala i tonika | 7906 ms | 4094 ms |

  Reguła 3 jest wolniejsza od proporcji o 4,9 % (melodia) i 3,4 % (akordy), a od stopni skali o 1,7 % i 0,6 %. Budżet +10 % jest zachowany. Szum między przebiegami sięga kilku procent.
- **Zestaw odsłuchowy nie miał stałego ziarna.** Procesor losuje ziarno każdej generacji ze źródła zainicjowanego zegarem, więc „seed 7” z kroku 0 nie działał, a dwa przebiegi dawały różne frazy. `Processor::setSearchSeed` ustala to źródło. Od kroku 5 zestaw jest powtarzalny, a wersje „dziś” i „etap 1” mają te same ziarna.
- **Akordy reguły 3 (krok 5).** Są zawsze szablonami z D14. Prymy leżą na stopniach skali, a typ wybiera jakość:

  | Typ | preferencja przy Kolorze 0 | przy Kolorze 100 % |
  | --- | --- | --- |
  | dur, moll | 1 | 0,7 |
  | subminor, supermajor | 0,8 | 0,8 |
  | sus4 / sus2 | 0,5 / 0,4 | 0,6 |
  | 4:5:6:7 | 0,3 | 1 |
  | maj7, m7 | 0,2 / 0,3 | 0,9 |
  | neutralny | 0,2 | 0,8 |

  Pomiędzy wartości są liniowe. Preferencję mnoży:
  - konsonans HE akordu (0,7 + 0,3 · średni konsonans par);
  - błąd przybliżenia (1 − 0,3 · błąd / 20 c);
  - zgodność ze skalą: 1, gdy wszystkie dźwięki są w skali; Kolor, gdy jeden jest poza nią; 0, gdy więcej.

  Goła kwinta 2:3 nie jest akordem tej reguły. Szablon musi się mieścić w liczbie głosów, a nadmiarowe głosy dublują jego dźwięki.
- **Szukanie akordów w regule 3:**
  - krzyżowanie wymienia całe akordy;
  - mutacja akordu przesuwa prymę o jeden lub dwa stopnie skali (45 %), zmienia typ na tej samej prymie (35 %) albo przenosi jeden głos o oktawę (20 %);
  - po mutacji głosy przechodzą na szablon: wspólne dźwięki zostają, brakujący dźwięk bierze najbliższy głos.
- **Rozwiązanie.** Z Resolve ostatni akord stoi na tonice: ze skali i bez sus, jeśli tonika ma taki szablon. Jeśli tonika nie ma żadnego szablonu, tonika wchodzi do akordu jak w starych regułach. Tak jest w G: na D diatoniki naturalnej jest wilcza kwinta 40/27 i tercja 32/27, więc fraza kończy się akordem G z D w basie.
- **Rezerwa (D14)** obowiązuje przy dwóch głosach albo gdy szablony ze skali są na mniej niż trzech stopniach lub są tylko jednego typu. sus2 i sus4 liczą się jako jeden typ, bo C sus2 ma te same dźwięki co G sus4. Karta Akordy pisze wtedy pod przyciskami odtwarzania, że akordy powstają z co drugiego stopnia skali.
- **Etykiety nie zależą od przewrotu.** `identifyChord` sprawdza każdą prymę, a przy dwóch odczytach wygrywa wcześniejszy szablon (C–D–G to zawsze G sus4). Dzięki temu Revoice zachowuje etykietę. Wykres na karcie Akordy pokazuje symbole: C, Dm, vE7 (4:5:6:7), Dsub, a bez nazw liter „3/2 maj”. Pełna nazwa jest w linii wybranego dźwięku.
- **Melodia na akordach w regule 3** w 60 % nut ze stabilnych stopni bierze dźwięk brzmiącego akordu.
- **Czas GA akordów w regule 3** jest o 5–10 % krótszy niż w regule 1, bo naprawy wymaga tylko akord zmieniony mutacją.
- **53-EDO (przypadek E): wybrana możliwość 2.** Skala „Major” z katalogu to łańcuch kwint, czyli diatonika pitagorejska: tercja 81/64 odbiega od 5/4 o 21,5 c, więc w skali nie było żadnego 4:5:6 i 53-EDO przechodziło na rezerwę. Katalog ma teraz w grupie zachodniej trzy skale 5-limitowe: durową (C D vE F G vA vB), molową naturalną (C D ^Eb F G ^Ab ^Bb) i molową harmoniczną (C D ^Eb F G ^Ab vB). Są tylko w EDO z kwintą diatoniczną, w których przecinek syntoniczny ma co najmniej jeden krok (`splitsComma`): z listy menu w 22- i 53-EDO, poza nią m.in. w 41-EDO. Przypadek E używa skali durowej 5-limitowej i gra vA moll, F dur, C dur. Odrzucone możliwości: zostawić dur pitagorejski albo dopuścić w akordzie dźwięk o krok od skali (melodia grałaby wtedy E na tle vE).
- **Próg 20 c a 19-EDO.** 7/4 w 19-EDO odbiega o 21 c, więc 4:5:6:7 tam nie ma. Zestaw nie ma przypadku, który by to rozstrzygał, bo A gra trzema głosami. Próg zostaje na 20 c, chyba że odsłuch powie inaczej.
- **Krok 6: nazwy.**
  - Pola Własne stopnie przyjmują nazwy nut stroju zamiast numerów, w dowolnej kolejności, razem z toniką, np. `C D vE F G vA vB` w 53-EDO. Liczby działają jak dotąd.
  - Rolka Melodii w gęstych strojach (31-, 53-EDO) podpisuje wiersze skali, gdy najmniejszy krok skali daje co najmniej 10 px; w innym razie tylko wiersze toniki. Nuty są wtedy za niskie na podpis, więc nazwa jest w nagłówku klikniętej nuty.
  - Wykres karty Akordy podpisuje wiersze nazwami nut tak samo, od toniki następnej generacji, gdy akordy są w jej stroju. Bez nazw literowych zostają numery stopni. Numer przy oktawie nie nachodzi już na sąsiedni.
  - Linia pod statystykami karty Akordy wymienia rodzaje akordów stroju z największym błędem w centach (`maj 6.0 c   min 6.0 c   h7 6.0 c …`); podpowiedź ma pełne nazwy. W stroju z proporcji błąd jest najmniejszy po wszystkich prymach.
- **Palety „5 / 7 stopni z kwint” zostają w katalogu.** Stara lista karty Akordy dawała w 7 strojach (10-, 15-, 20-, 25-, 30-EDO: równa pentatonika; 13- i 18-EDO: 7 kwint o trzech wielkościach kroku) palety, których katalog D9 nie ma, bo nie są MOS. Katalog dodaje je jako grupę `fifths` („5 stopni z kwint”, „7 stopni z kwint”), tylko tam, gdzie żadna skala katalogu nie ma tych stopni. Test sprawdza wszystkie EDO 2–72, żeby żadna paleta nie zniknęła.
- **Teksty kroku 6:** przewodnik (rozdział 9, EN i PL), `README.md`, `SYSTEMS.md`, `SYSTEM_OVERVIEW_PL.md`, `PRACTICAL_CONTROLS.md`. Dochodzą tłumaczenia dwóch komunikatów wyboru skali i podpowiedzi *Fit to scale*, która w obu językach była dotąd po angielsku. Podpowiedzi samej rolki (`PianoRoll`) były po angielsku już przed etapem 1 i tak zostają.
- **Zrzuty:** `images/ui-tuned-melody.png` i `ui-tuned-chords.png` w obu rozmiarach (31-EDO, d-moll na Melodii, D-dur na Akordach) oraz nowy `ui-microtonal-controls.png` (Melodia po polsku). `plugin_tests microtonal-lab <katalog>` robi je razem z resztą zrzutów; generacja do zrzutów działa tylko wtedy, gdy katalog jest podany, i jest cofana.
- **Zestaw odsłuchowy** jest wygenerowany od nowa po kroku 6 (`plugin_tests listening <katalog>`): E gra teraz w skali durowej 5-limitowej.
- **Zamknięcie bez odsłuchu (kroki 4 i 5).** Etap zamykamy bez odsłuchu zestawu A–H. Wagi reguły 3 i preferencje akordów zostają takie, jak w tabelach wyżej, a próg D14 zostaje na 20 c. Wzorce reguły 3 są w `golden_tests` jako `micro/scale-tonic/…`: osiem przypadków zestawu A–H, każdy z melodią, oceną z częściami harmoniczności, akordami z etykietami, melodią na akordach i revoice. Jeśli odsłuch coś zmieni, wagi stroi się jak każdą zamierzoną zmianę: zmieniają się tylko te wzorce, a wzorce reguł 0–2 muszą zostać.
- **Krok 7 nie jest robiony.** Stroje, które miał dodać, różnią się od dostępnych EDO (z menu albo jako własne EDO) mniej, niż da się usłyszeć:

  | Temperacja | kwinta | EDO | kwinta EDO | różnica kwinty | różnica dźwięku 6 kwint od toniki |
  | --- | --- | --- | --- | --- | --- |
  | średniotonowa ¼ przecinka | 696,58 c | 31 | 696,77 c | 0,20 c | 1,2 c |
  | średniotonowa ⅓ przecinka | 694,79 c | 19 | 694,74 c | 0,05 c | 0,3 c |
  | średniotonowa ⅕ przecinka | 697,65 c | 43 | 697,67 c | 0,02 c | 0,1 c |
  | średniotonowa 2/7 przecinka | 695,81 c | 50 | 696,00 c | 0,19 c | 1,1 c |

  Dwunastodźwiękowa średniotonowa z wilkiem to w 31-EDO Własne stopnie z łańcucha od E♭ do G♯. Nowy rodzaj `pitch::Tuning` zmieniłby format stanu (starsze wersje nie wczytałyby sesji) i rozgałęzienia `rational` w około 50 miejscach, a niczego słyszalnego by nie dodał. Wraca, jeśli będzie potrzebny dowolny generator, np. z tradycji w etapie 2.
- **Krok 8.**
  - Aliasy `microtonal::` na typy i funkcje stroju (`Tuning`, `Ratio`, `RatioMatch`, `cents`, `parseRatios`, `ratioText`, `sameTuning`, `approximateRatio`, `valid`, `maxDegrees`) i `microtonal::Event` są usunięte. Kod używa `pitch::` i `composer::Note`. Zostaje `microtonal::Clip`, bo to nie alias: niesie domyślne wartości dawnego banku mikrotonowego (7-EDO od C3, siatka ósemkowa), na których opiera się odczyt starych sesji.
  - `MicrotonalEngine` zostaje pod tą nazwą i w przestrzeni `microtonal`. Zmiana na `GeneralEngine` dotknęłaby około 380 miejsc w 25 plikach bez zmiany działania. Moduł nazywa się `general`, a `SYSTEMS.md` mówi, że jego silnikiem jest `MicrotonalEngine`.
  - `SYSTEMS.md` opisuje moduł ogólny, a `DEVELOPMENT.md` opisuje `PitchTheory`, `pitch_theory_tests`, zestaw odsłuchowy i wzorce reguły 3 (167 przypadków silnika, 145 wtyczki).
  - **pluginval nie jest uruchomiony.** Zabezpieczenie sesji nie pozwoliło uruchomić pobranego `pluginval.exe`. Komenda do uruchomienia ręcznie:

    ```sh
    pluginval.exe --strictness-level 10 --validate "build/GeneticComposer_artefacts/Release/VST3/Genetic Composer.vst3"
    ```
- **Do obejrzenia przy strojeniu wag.** Przy 16 taktach GA reguł 1 i 3 prawie nie poprawia populacji startowej: reguła 1 z 85,35 do 85,35, reguła 3 z 81,7 do 82,8. Przy 4 taktach poprawa jest wyraźna (88 → 98). Reguła 1 zachowuje się tak samo przed etapem 1.

## Kontekst

Po etapie 0 jest jedna powłoka, jeden bank i przełącznik System. Każdy strój inny niż 12-TET obsługuje tymczasowy moduł mikrotonowy. Zna strój, paletę stopni i trzy reguły (proste proporcje, stopnie skali, szereg harmoniczny), ale nie ma nazwanych skal, toniki, nazw nut ani nazwanych akordów. W 12-TET wybiera się tonikę i jedną z 16 skal. W 19- czy 31-EDO można dziś wybrać tylko „wszystkie stopnie”, „5 albo 7 stopni z kwint” albo wpisać stopnie ręcznie.

Temperowane stroje mają własne skale i własne nazwy nut. Część to skale znane z 12-TET, które w innym stroju brzmią inaczej, a część w 12-TET nie istnieje. Etap 1 je dodaje.

## Cel etapu 1

1. **Tonika i skala** w każdym EDO, tak jak w 12-TET. Katalog skal powstaje ze stroju (D9).
2. **Nazwy nut** w EDO, które na to pozwalają (D11), na rolce, w polach i w nagłówku.
3. **Akordy przybliżane przez strój**, nazwane, z błędem w centach (D14).
4. **Entropia harmoniczna** jako miara konsonansu w nowej regule „Skala i tonika” (D12, D13).
5. Moduł ogólny zastępuje moduł mikrotonowy (D8).

Twarde warunki:

- **12-TET identyczne co do bitu**: wzorce silnika, wtyczki i MIDI bez zmian w każdym kroku.
- **Stare sesje i presety w innym stroju**: te same klipy i to samo odtwarzanie. Generowanie z zapisaną regułą daje te same wyniki dla tego samego ziarna.
- **Nic z listy kontrolnej etapu 0 nie znika.**

## Czego etap 1 nie robi

- Nie dodaje tradycji: maqamu, ragi, gamelanu ani tradycyjnych notacji (półkrzyżyki, komy w 53-EDO). To etap 2.
- Nie zmienia modułu zachodniego ani Mikrotonów w 12-TET.
- Nie włącza w innych strojach zachodnich narzędzi: Compose, Riff family, edycji fragmentu, basu i warstw. Jedyny wyjątek to *Fit to scale*, zaległy z D7.
- Liczy entropię harmoniczną tylko dla dwudźwięków. Wersja dla trójdźwięków może przyjść później.
- Nie robi z toniki i skali w innym stroju parametrów automatyzacji, bo lista zależy od stroju (jak D4).

## Stan obecny

| Obszar | 12-TET (moduł zachodni) | Inne stroje (moduł mikrotonowy) |
| --- | --- | --- |
| Skale | 16 stałych (`scaleIntervals`), parametr Scale | paleta stopni: wszystkie, 5 lub 7 z kwint (`setGeneratedPalette`), własne |
| Tonika | parametr Root (C–B) | brak, stopień 0 to Podstawa / Hz |
| Nazwy nut | C♯4 | numer stopnia; nagłówek rolki pokazuje centy, Hz i najbliższą proporcję |
| Akordy | funkcje harmoniczne, symbole (`composer::Harmony`) | bez nazw; co drugi stopień palety albo alikwoty z tolerancją 35 c |
| Konsonans | reguły zachodnie | `approximateRatio`: najbliższa proporcja p/q (q ≤ 16), Gauss 35 c, kara za złożoność |
| Hierarchia dźwięków | tonika, dźwięki akordu na mocnych częściach taktu | tylko zakończenie na stopniu 0 (`closure`) |
| Do skali | tak | nie |

Ocena melodii (`Objective::score` w `MicrotonalEngine.cpp`) to 60·konsonans·harmoniczność + 30·różnorodność + 25·ruch + 10·zamknięcie − 22·powtórzenia + 8·akcenty. Reguły różnią się tylko harmonicznością. Reguła jest zawsze zapisywana w stanie (`pitchGrammar`), a odczyt przyjmuje dziś tylko 0–2.

## Decyzje do akceptacji

Numeracja jest wspólna z etapem 0 (D1–D7).

**D8. Moduł ogólny rozszerza obecny silnik.** *(przyjęte)*
`MicrotonalEngine` zostaje silnikiem modułu ogólnego i dostaje tonikę, skale, nową regułę i słownik akordów. `MicrotonalModule` staje się `GeneralModule` (id `general`). Id modułu nie trafia do stanu, więc zmiana nazwy jest bezpieczna. Trzy obecne reguły zostają z tym samym kodem.
*Dlaczego:* tylko wtedy stare sesje generują dokładnie to samo, a lista kontrolna etapu 0 zostaje nietknięta.
*Alternatywa:* nowy silnik od zera. Byłby czystszy, ale wszystkie funkcje i wzorce trzeba by odtworzyć, a stare reguły brzmiałyby inaczej.

**D9. Katalog skal: generowany ze stroju i nazwany.** *(przyjęte)*
Lista skal EDO ma cztery grupy:

1. **Skale zachodnie przez zapis.** Czternaście skal z 12-TET zapisanych literami, np. moll harmoniczna C D E♭ F G A♭ B. Zapis wyznacza stopnie w każdym EDO z kwintą diatoniczną (D11). W 31-EDO wychodzi moll harmoniczna średniotonowa, a w 22-EDO superpitagorejska. Na tym polega różnica między temperacjami. Chromatyczna to wszystkie stopnie. Całotonowa jest tylko tam, gdzie 6 dzieli liczbę stopni. Saba zostaje dla modułu maqamowego.
2. **Skale MOS** (*moment of symmetry*). Łańcuch generatora z okresem oktawy albo jej części (pół oktawy w 22-EDO daje pajarę) ma dokładnie dwa rozmiary kroków, duży L i mały s.
   - Filtr: 5–12 dźwięków, s ≥ 1, L/s ≤ 4.
   - Kolejność: średni konsonans interwałów skali (D12), bez powtórzeń z grupy 1.
   - Nazwy: wzór kroków (5L2s, LLsLLLs) oraz znana nazwa, jeśli istnieje: diatoniczna, pentatoniczna, chromatyczna 7L5s, dekatoniczna pajara 2L8s, porcupine 7L1s, oneirotonic 5L3s, mavila 2L5s, neutralna 3L4s.
   - Tryby to obroty skali. W 5L2s mają zwykłe nazwy (jońska … lokrycka).
3. **Szereg harmoniczny**: alikwoty 8–16 zaokrąglone do stroju. Działa w każdym stroju.
4. **Własne stopnie**: dzisiejsza paleta wpisywana ręcznie.

Paleta stopni zostaje jedyną reprezentacją, którą widzi silnik. Skala to nazwa i przepis na paletę. Dzisiejsze „5 stopni z kwint” i „7 stopni z kwint” to pentatonika i diatonika z grupy 2 z dokładnie tymi samymi stopniami (test w kroku 1).
*Alternatywa A:* tylko MOS. Działa w każdym EDO, ale brakuje moll harmonicznej i innych skal znanych z 12-TET.
*Alternatywa B:* ręcznie dobrana lista dla 12/17/19/22/24/31/53. Ładniejsze nazwy, ale nic dla pozostałych EDO i dużo ręcznej pracy.

**D10. Tonika to stopień stroju.** *(przyjęte)*
Tonika wybiera stopień 0…n−1, od którego zaczyna się skala, czyli paleta to skala przesunięta o tonikę. Podstawa / Hz nadal ustala wysokość stopnia 0, więc zmiana toniki nie przestraja frazy. Zakończenie frazy (`closure`) i rozwiązanie akordów (`resolve`) celują w tonikę zamiast w stopień 0. Domyślna tonika to 0, więc stare sesje nie zmieniają się ani o bit. Tonika i skala trafiają do stanu modułu tylko wtedy, gdy różnią się od domyślnych.

**D11. Nazwy nut: zapis „ups and downs” tam, gdzie strój ma kwintę diatoniczną.** *(przyjęte)*

- **Kiedy litery.** Kwinta EDO to `round(n·log2 1,5)` kroków. Gdy leży od 4\7 oktawy (685,7 c) włącznie do 3\5 (720 c) wyłącznie, nazwy pochodzą z koła kwint: litery C–B, ♯ i ♭ (krzyżyk = 7 kwint − 4 oktawy) oraz ^ i v, czyli jeden krok stroju w górę i w dół. Z listy menu dotyczy to 7-, 12-, 17-, 19-, 22-, 24-, 31- i 53-EDO. Przykłady:
  - 31-EDO między C i D: ^C, C♯, D♭, vD;
  - 24-EDO: ^C to ćwierćton nad C;
  - 22-EDO: tercja 5/4 to vE, bo E z czterech kwint to tercja pitagorejska, o krok wyższa (8 zamiast 7 kroków).
- **Pisownia enharmoniczna** zależy od toniki i skali, jak znaki przykluczowe: w F-dur B♭, nie A♯. Najwyżej dwa ^ lub v i dwa ♯ lub ♭.
- **Pozostałe EDO** (8, 9, 10, 13 i własne bez takiej kwinty) mają numery stopni, jak dziś. **Stroje z proporcji** pokazują proporcję do stopnia 0, np. 5/4.
- **Kotwica.** Stopień 0 dostaje nazwę najbliższej nuty 12-TET dla Podstawy: domyślne 130,81 Hz to C3, a 440 Hz to A4. Oktawy numeruje się jak w 12-TET. Gdy podstawa leży między nutami, pole Podstawa pokazuje odchyłkę w centach.
- **Interwały** dostają nazwy z tego samego zapisu, np. vM3, czyli tercja wielka o krok niższa. Używa ich podpis transpozycji D7 i nagłówek rolki.
- 12-TET bez zmian.

*Alternatywa:* osobna tradycyjna notacja dla każdego EDO (półkrzyżyki w 24 i 31, komy w 53). Ta należy do modułów tradycji w etapie 2. „Ups and downs” to jedna reguła dla wszystkich EDO.

**D12. Konsonans: entropia harmoniczna w nowej regule.** *(przyjęte)*
HE(c) = −Σ pⱼ ln pⱼ, gdzie pⱼ ∝ exp(−(c − cⱼ)² / 2s²) / √(nⱼ·dⱼ) dla proporcji nⱼ/dⱼ z nⱼ·dⱼ ≤ 10 000 i s = 17 c (1 %). Konsonans = (HEmax − HE) / (HEmax − HEmin), od 0 do 1. Tabela 0–2400 c co 1 c jest liczona raz, a większe interwały składa się o oktawę. Konsonans akordu to średnia z par dźwięków.
*Dlaczego:* to ciągła, sprawdzona miara bez ręcznie dobranych progów. `approximateRatio` wybiera jedną najbliższą proporcję, więc jego wynik skacze na granicach, a szerokość 35 c jest dobrana ręcznie.
Stare trzy reguły zostają przy `approximateRatio`, żeby generowały to samo (D8).

**D13. Nowa reguła „Skala i tonika”, domyślna dla nowych sesji.** *(przyjęte)*
Harmoniczność w nowej regule składa się z czterech części:

- konsonans HE interwałów melodii i względem brzmiących dźwięków akordu;
- hierarchia: stabilność stopnia to konsonans HE interwału od toniki; mocne części taktu wolą stabilne stopnie, a słabe dopuszczają resztę skali;
- ruch po skali: krok o jeden stopień skali jest premiowany, jak w regule Stopnie skali;
- dźwięki akordu (D14) na mocnych częściach taktu, gdy fraza gra z akordami.

Różnorodność, ruch, powtórzenia i akcenty zostają bez zmian, a zamknięcie celuje w tonikę (D10). Explain score pokazuje te składniki osobno. Zapisane sesje zachowują swoją regułę, bo `pitchGrammar` zawsze jest w stanie. Nowa sesja i strój wybrany pierwszy raz dostają „Skala i tonika” ze skalą diatoniczną, jeśli strój ją ma.
*Koszt:* starsze wersje wtyczki nie wczytają stanu modułu z nową regułą.

**D14. Akordy: proporcje przybliżone przez strój.** *(przyjęte)*
Słownik szablonów: 2:3 (kwinta), 4:5:6 (dur), 10:12:15 (moll), 4:5:6:7 (septyma naturalna), 8:10:12:15 (maj7), 10:12:15:18 (m7), 6:7:9 (subminor), 14:18:21 (supermajor), 18:22:27 (neutralny), 6:8:9 (sus4), 8:9:12 (sus2).

- **EDO.** Każda liczba pierwsza 2, 3, 5, 7 i 11 dostaje `round(n·log2 p)` kroków (val stroju), a szablon przechodzi przez to mapowanie. Akordy są wtedy spójne: tercja wielka plus mała to zawsze kwinta. Szablon jest dostępny, gdy żaden interwał nie odbiega o więcej niż 20 c.
- **Stroje z proporcji.** Każdy dźwięk liczy się od każdej prymy osobno do najbliższego stopnia, z tym samym progiem.
- **Akordy skali.** Na każdym stopniu skali działają szablony, których wszystkie dźwięki należą do palety, jak `harmonicScale` w 12-TET. Suwak Kolor dopuszcza szablony spoza skali i bardziej złożone (4:5:6:7, neutralny).
- **Nazwa.** Nazwa prymy (D11) i typ, np. „vE 4:5:6:7” albo „D subminor”.
- **Rezerwa.** Gdy skala ma mniej niż dwa typy akordów na co najmniej trzech stopniach (np. 13-EDO), akordy powstają jak dziś z co drugiego stopnia skali, a karta Akordy mówi o tym wprost.

Przykłady:

- 12-EDO nie ma 4:5:6:7, bo septyma jest o 31 c za wysoka.
- 31-EDO ma 4:5:6:7 = {0, 10, 18, 25}; największy błąd to tercja mała 6/5, o 6 c za nisko.
- 17-EDO nie ma dur 4:5:6 (5/4 o 33 c za nisko), ale ma subminor, supermajor i neutralny.
- 19-EDO ma 7/4 o 21 c za nisko, czyli tuż za progiem. Odsłuch w kroku 5 rozstrzyga, czy próg zostaje.

**D15. Strój z generatora w centach.** *(przyjęte: osobno, na koniec)*
Temperacja regularna, np. średniotonowa ¼ przecinka (kwinta 696,58 c), nie jest ani EDO, ani strojem z proporcji. Wymaga nowego rodzaju `pitch::Tuning` (okres i generator w centach, liczba dźwięków), więc dotyka stanu, walidacji klipu i odtwarzania. Proponuję go jako krok 7 z osobną decyzją po odsłuchu kroków 3–6. Do tego czasu temperacje są dostępne przez EDO, które je wspierają: średniotonowa w 19 i 31, superpitagorejska w 17 i 22, pajara w 22.

## Architektura po etapie 1

```mermaid
flowchart TD
    UI["Karty Melodia i Akordy, rolka<br/>Tonika, Skala, nazwy nut"] --> P["Procesor"]
    P --> MW["Moduł zachodni (12-TET)<br/>bez zmian"]
    P --> MG["Moduł ogólny<br/>każdy inny strój"]
    MG --> PT["PitchTheory<br/>skale MOS i zachodnie, nazwy nut,<br/>entropia harmoniczna, akordy z proporcji"]
    MG --> E["MicrotonalEngine<br/>reguły 0–2 bez zmian, reguła 3"]
```

Nowe pliki `PitchTheory.h/.cpp` (namespace `pitch`, bez JUCE). Do interfejsu modułu dochodzi tylko to, czego UI potrzebuje od obu modułów:

```cpp
namespace pitch {  // PitchTheory.h
enum class ScaleGroup { western, mos, harmonic, all };
struct Scale { std::string id, family, name, pattern; ScaleGroup group; int mode; std::vector<int> degrees; };  // stopnie od toniki, z 0
struct ChordLabel { int root = 0, type = -1; double errorCents = 0; };
}
namespace theory {
// Module:
virtual std::vector<pitch::Scale> scales(const pitch::Tuning&) const = 0;
virtual std::string pitchName(const pitch::Tuning&, double baseHz, int degree, int tonic) const = 0;
// Chords: std::vector<pitch::ChordLabel> labels;  // moduł ogólny; zachodni ma composer::Harmony
}
```

Moduł zachodni zwraca swoje 16 skal i zwykłe nazwy. Używa ich test zgodności, a jego Root i Scale zostają parametrami APVTS. Do `microtonal::Settings` dochodzi tylko `int tonic = 0`. Id skali żyje w stanie modułu dla UI.

## Zestaw odsłuchowy

Ten sam zestaw służy w każdym kroku, który zmienia muzykę. Każdy przypadek ma wersję „dziś” (dzisiejsza reguła i paleta) i „etap 1”, z tymi samymi ziarnami.

| # | Strój | Skala, tonika, akordy | Czego słuchać |
| --- | --- | --- | --- |
| A | 19-EDO | diatoniczna, C | dur z niższą tercją (379 c) i węższą kwintą; fraza kończy się na tonice |
| B | 31-EDO | diatoniczna, akordy 4:5:6:7 | septyma naturalna bez dudnień, wyraźnie niższa niż w 12-TET |
| C | 22-EDO | pajara 2L8s, akordy 4:5:6:7 | dziesięć dźwięków w oktawie, a akordy czyste |
| D | 17-EDO | diatoniczna superpitagorejska | subminor, supermajor i neutralne zamiast dur i moll |
| E | 53-EDO | diatoniczna, akordy 4:5:6 | tercja 5/4 (vE) praktycznie czysta |
| F | 13-EDO | oneirotonic 5L3s | brak przybliżonych proporcji, akordy z rezerwy; obco, ale spójnie |
| G | diatonika naturalna (proporcje) | tonika D | wilcza kwinta D–A 40/27 (680 c) słyszalna, zgodnie z oczekiwaniem |
| H | 12-EDO od C3 | diatoniczna, C | kontrola: prosty dur jak w 12-TET |

## Kroki

Każdy krok kończy się kompletem zielonych testów. Kroki, które zmieniają muzykę, kończą się też odsłuchem zestawu. Rozmiar: S/M/L względem siebie.

### Krok 0: siatka i zestaw odsłuchowy (S/M) *(zrobiony)*

- Wzorce silnika dla obecnych reguł: trzy reguły × palety (wszystkie, 5 i 7 z kwint, własna) × 19-EDO, 31-EDO i proporcje; melodia, melodia na akordach, akordy i revoice. Kroki 1–3 nie mogą ich zmienić.
- Tryb `plugin_tests listening <katalog>` renderuje zestaw odsłuchowy do WAV (wbudowany syntezator) i MIDI, wersje „dziś” i „etap 1” obok siebie.

Kryterium: nowe wzorce przechodzą na obecnym kodzie, zestaw się renderuje.

### Krok 1: teoria stroju bez UI (M) *(zrobiony)*

`PitchTheory.h/.cpp`:

- kwinta EDO, val, mapowanie proporcji na kroki;
- MOS: wyliczanie, wzór kroków, tryby, filtr i kolejność z D9;
- skale zachodnie przez zapis (D9);
- nazwy nut i interwałów z D11 oraz odczyt nazwy z powrotem na stopień;
- tabela entropii harmonicznej (D12) z pomiarem czasu budowy: budżet 20 ms, w przeciwnym razie tabela w pliku źródłowym;
- słownik akordów z D14.

Testy (`pitch_theory`):

- 12-EDO: czternaście skal przez zapis równa się `scaleIntervals`, nazwy równają się nazwom 12-TET;
- MOS: tryb joński 5L2s w 12-EDO to dur, 19-EDO L=3 s=2, 31-EDO L=5 s=3, 22-EDO L=4 s=1, 53-EDO L=9 s=4, 9-EDO 2L5s (mavila), 22-EDO pajara 2L8s z okresem pół oktawy;
- `setGeneratedPalette` dla 5 i 7 daje pentatonikę i diatonikę z katalogu;
- nazwy: 31-EDO C ^C C♯ D♭ vD D, 24-EDO ^C; zapis i odczyt dają ten sam stopień we wszystkich EDO z menu;
- HE: minima lokalne przy 1/1, 2/1, 3/2, 4/3 i 5/4 (±3 c), HE(3/2) < HE(5/4) < HE(6/5), HE(550 c) > HE(5/4);
- akordy: przykłady z D14.

Kryterium: wzorce bez zmian, bo nic jeszcze nie używa nowego kodu.

### Krok 2: moduł ogólny przejmuje stroje (S) *(zrobiony)*

- `GeneralModule` zastępuje `MicrotonalModule` (D8). `moduleFor` zostaje bez zmian.
- `Settings.tonic`; stan modułu zapisuje `tonic` i `scale` tylko przy wartościach innych niż domyślne.
- `scales()` i `pitchName()` w obu modułach.

Kryterium: wzorce silnika i wtyczki bez zmian. Fixtures i presety z Dokumentów (`check-sessions`) wczytują się i zapisują identycznie.

### Krok 3: tonika i skale (M/L) *(zrobiony)*

- Silnik: paleta wynika ze skali i toniki, a `closure` i `resolve` celują w tonikę.
- Karta Melodia w innym stroju: obok pola Strój pojawiają się **Tonika** (nazwy z D11) i **Skala** (katalog z D9), w tym samym miejscu co Root i Scale w 12-TET. Lista palet z panelu Strój / MIDI wchodzi do Skali, a wpisywanie własnych stopni zostaje w panelu.
- Stara sesja bez zapisanej skali: paleta jest porównywana z katalogiem. Zgodna pokazuje nazwę skali, inna pokazuje „Własne stopnie”.
- *Fit to scale* dla frazy w innym stroju dociąga nuty do palety (zaległość D7).

Odsłuch: A, G i H z obecną regułą. Po zmianie toniki fraza kończy się na nowej tonice. W G inny tryb ma inne wielkości interwałów.
Kryterium: wzorce bez zmian przy tonice 0; testy toniki (zamknięcie, `resolve`, *Fit to scale*) i UI (wybór skali zmienia paletę, zapis i odczyt).

### Krok 4: reguła „Skala i tonika” (L) *(zrobiony)*

- Tabela HE i stabilność stopni od toniki w `Objective`, liczone raz na strój jak dzisiejsze `affinity`. Wagi z D13.
- Akordy w tej regule do kroku 5: dzisiejszy dobór z co drugiego stopnia skali, oceniany przez HE.
- Explain score: Konsonans, Hierarchia, Ruch po skali, Zamknięcie, Różnorodność, Ruch, Powtórzenia i akcenty.
- Reguła domyślna dla nowych sesji (D13).
- Pomiar czasu GA probe'em z audytu 2.6, budżet +10 %.

Odsłuch: A–H, wersje „dziś” i „etap 1”. Oczekiwane: wyraźny środek tonalny, frazy domykają się na tonice, mniej przypadkowych skoków. H nie może brzmieć gorzej niż prosta melodia w 12-TET. Wagi stroimy po odsłuchu, przed krokiem 5.
Kryterium: wzorce starych reguł bez zmian. Wzorce nowej reguły zapisane po zaakceptowaniu odsłuchu.

### Krok 5: akordy przybliżane przez strój (L) *(zrobiony)*

- `generateChords` w nowej regule: prymy ze stopni skali, typy ze słownika D14 ważone konsonansem HE i Kolorem. Voicing, oryginalność, jasność i rytm harmoniczny działają jak dziś.
- `chordFit` w nowej regule dopasowuje akord do szablonów zamiast do stosu co drugiego stopnia. Melodia na akordach używa dźwięków akordu.
- `Chords.labels` z nazwami, wykres akordów pokazuje symbole. Revoice zachowuje typ akordu.
- Rezerwa z D14 z komunikatem na karcie Akordy.

Odsłuch: B, C, D, E i F w duecie z melodią. B: septymy naturalne bez dudnień. D: inny charakter niż dur i moll, ale spójny. F: rezerwa brzmi jak dziś. 19-EDO z 4:5:6:7 rozstrzyga, czy próg 20 c zostaje.
Kryterium: każdy akord z silnika ma etykietę zgodną ze swoimi dźwiękami, wzorce.

### Krok 6: nazwy wszędzie i teksty (M) *(zrobiony)*

- PianoRoll: wiersze i nuty z nazwami (D11), wiersze skali podświetlone, nagłówek klikniętej nuty z nazwą, stopniem, centami, Hz i proporcją.
- Podpis transpozycji D7 z nazwą interwału.
- Karta Akordy: typy akordów dostępne w stroju z błędem w centach.
- Teksty EN/PL (`InterfaceText`), przewodnik (rozdział 9), `README.md`, `SYSTEMS.md`, `SYSTEM_OVERVIEW_PL.md`, `PRACTICAL_CONTROLS.md`, zrzuty ekranu w obu rozmiarach edytora.

Przegląd: zrzuty i nazwy w 19-, 24-, 31- i 53-EDO przeglądasz Ty.
Kryterium: testy UI zielone, komplet tłumaczeń.

### Krok 7 (opcjonalny, D15): strój z generatora (M) *(nie robiony, patrz Stan realizacji)*

- `pitch::Tuning` dostaje rodzaj „generator”: okres, generator w centach i liczbę dźwięków, np. 12 albo 19 z łańcucha.
- „Inne stroje…”: średniotonowa ¼ i ⅓ przecinka oraz własny generator.
- Stan zapisuje nowy rodzaj tylko wtedy, gdy jest użyty. Starsze wersje go nie wczytają.
- Skale MOS i nazwy działają tak jak w EDO.

Odsłuch: średniotonowa ¼ przecinka z diatoniką i akordami 4:5:6 obok 31-EDO.

### Krok 8: sprzątanie (S) *(zrobiony, poza pluginval)*

- Usunięcie aliasów `microtonal::` (zaległe z kroku 7 etapu 0) i ewentualnie zmiana nazwy `MicrotonalEngine` na `GeneralEngine`.
- `SYSTEMS.md` opisuje moduł ogólny, a `DEVELOPMENT.md` opisuje `PitchTheory` i zestaw odsłuchowy.
- pluginval na poziomie 10 (zaległe z etapu 0).

## Co zmienia się dla użytkownika

- W 17-, 19-, 22-, 24-, 31- i 53-EDO są Tonika i Skala jak w 12-TET, nazwy nut na rolce i nazwane akordy.
- Dochodzą skale, których nie ma w 12-TET: pajara, porcupine, oneirotonic, neutralne i inne.
- Dochodzą akordy, których nie ma w 12-TET: septyma naturalna, subminor, supermajor i neutralny, tam gdzie strój je przybliża.
- Nowa domyślna reguła ma wyraźny środek tonalny. Stare reguły zostają w menu.
- *Fit to scale* działa w każdym stroju.
- W 12-TET nic się nie zmienia.

## Ryzyka

| Ryzyko | Zabezpieczenie |
| --- | --- |
| Zmiana brzmienia starych sesji | stare reguły bez zmian (D8, D12), wzorce z kroku 0, `check-sessions` na presetach |
| Za długa lub myląca lista skal | filtr i kolejność z D9, skale zachodnie na górze, znane nazwy |
| Nieczytelne ^ i v | podpowiedź z centami i proporcją, numery stopni w EDO bez kwinty diatonicznej |
| Wolniejszy GA | tabele liczone raz na strój, pomiar probe'em, budżet +10 % |
| Ubogi słownik akordów w nietypowych EDO | rezerwa z co drugiego stopnia skali z komunikatem |
| Źle dobrane wagi nowej reguły | zestaw odsłuchowy A/B, strojenie wag w kroku 4 przed krokiem 5 |
| Wchodzenie w tradycje | bez maqamu i tradycyjnych notacji; akord neutralny tylko jako szablon proporcji |
| Starsze wersje wtyczki | nie wczytają nowej reguły ani stroju z generatora; dotyczy tylko otwierania nowych sesji w starej wersji |

## Lista kontrolna zgodności

- 12-TET: wzorce silnika, wtyczki i MIDI bez zmian w każdym kroku.
- Presety z Dokumentów i fixtures: wczytanie, zapis i odczyt identyczne (`check-sessions`).
- Stare sesje w innym stroju: te same klipy i odtwarzanie; generowanie z regułami 0–2 identyczne dla tego samego ziarna (wzorce z kroku 0).
- Palety: „5 i 7 stopni z kwint” to pentatonika i diatonika z katalogu; własne stopnie i stroje z proporcji bez zmian.
- Import MIDI i capture (D7) bez zmian.
- Lista kontrolna etapu 0 w całości.
