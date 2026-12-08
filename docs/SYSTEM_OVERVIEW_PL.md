# Genetic Composer — co robi i jak działa

Ten dokument przedstawia projekt **Genetic Composer** (wersja 2.10) osobom, które nie znają jego kodu. Każdy rozdział zaczyna się od intuicji, a potem podaje szczegóły: konkretne algorytmy, wzory i liczby wzięte bezpośrednio z kodu źródłowego. Kto chce tylko zrozumieć ideę, może czytać pierwsze akapity rozdziałów. Kto chce wiedzieć, „jak to jest naprawdę zrobione”, znajdzie to w dalszej części każdego z nich.

![Główne okno Genetic Composer](../images/ui-v2.png)

---

## 1. W jednym akapicie

Genetic Composer to wtyczka do programów muzycznych (DAW) obsługujących formaty VST3 lub AU, np. Studio One, która **komponuje frazy MIDI**: riffy, motywy, melodie, progresje akordów i całe kompozycje złożone z sekcji. Użytkownik nie pisze nut. Opisuje, jaką muzykę chce dostać: tonację, metrum, gęstość, synkopy, napięcie, ruch melodii. Program przeszukuje ogromną przestrzeń możliwych fraz **algorytmem genetycznym** i zwraca **12 różnych propozycji**. Najciekawsze można przypiąć, „skrzyżować” i rozwijać dalej. Na koniec wystarczy przeciągnąć wynik jako plik MIDI na ścieżkę z dowolnym instrumentem.

Kilka cech wyróżnia projekt:

- **Nie jest to sieć neuronowa.** Główny silnik jest jawnym, sterowalnym algorytmem optymalizacji. Każdą ocenę można rozłożyć na nazwane składniki (przycisk *Explain score*). Opcjonalny lokalny model AI to tylko dodatkowe źródło pomysłów.
- **Działa w pełni offline i deterministycznie.** To samo ziarno losowości (seed) i te same ustawienia dają ten sam wynik.
- **Obsługuje nietypowe metra** (7/8, 11/8, 7/16, własne grupowania typu `2+2+3`) i **mikrotonowość**: ćwierćtony w 12-TET oraz komponowanie melodii i akordów w dowolnych strojach równomiernie temperowanych (2–72 stopni na oktawę) i strojach opartych na proporcjach liczbowych.
- **Jest bezpieczny dla pracy na żywo.** Wątek audio nigdy nie czeka na obliczenia i nie alokuje pamięci. Wyszukiwanie zostawia co najmniej dwa rdzenie procesora wolne dla DAW.

---

## 2. Podstawowe pojęcia

| Pojęcie | Znaczenie w tym projekcie |
| --- | --- |
| **MIDI** | Zapis muzyki jako zdarzeń „nuta włączona/wyłączona” z wysokością (0–127) i siłą uderzenia (*velocity*, 1–127). Nie zawiera dźwięku, tylko instrukcje dla instrumentu. |
| **DAW, VST3, AU** | DAW to program do produkcji muzyki. VST3 i AU to formaty wtyczek. Genetic Composer jest instrumentem z wyjściem MIDI, a także osobną aplikacją (Standalone). |
| **Ćwierćnuta** | Podstawowa jednostka czasu w silniku. Takt 4/4 ma 4 ćwierćnuty, takt 7/8 ma 3,5. |
| **Metrum i grupowanie** | Liczba i rodzaj miar w takcie oraz sposób ich łączenia w akcenty, np. 7/8 jako 2+2+3. |
| **Skala, tonacja** | Zbiór dozwolonych wysokości (np. C-dur, d-moll dorycki, pentatonika). |
| **Akord, progresja** | Współbrzmienie kilku dźwięków i ich następstwo w czasie (np. `Cm:4 Fm:2 G7:2`; liczba to długość w ćwierćnutach). |
| **12-TET** | Standardowy strój: oktawa podzielona na 12 równych półtonów. |
| **Cent** | Setna część półtonu. Oktawa ma 1200 centów, ćwierćton 50. |
| **EDO** | *Equal Division of the Octave*: oktawa podzielona na N równych kroków (np. 19-EDO, 31-EDO). |
| **Pitch bend, MPE** | Sposoby przesyłania „krzywych” wysokości przez MIDI. MPE daje każdej nucie osobny kanał, więc każda może mieć inny strój. |

---

## 3. Jak się z tego korzysta (w skrócie)

1. Wybierasz tonację, skalę, długość, metrum i **typ frazy**: Riff, Motif albo Melody.
2. Ustawiasz **charakter**: gęstość, pauzy, synkopowanie, ruch melodii, napięcie.
3. Klikasz **Generate melody bank**. W tle rusza algorytm genetyczny, a po chwili dostajesz 12 wariantów.
4. Odsłuchujesz je (wbudowany prosty syntezator), **przypinasz** dobre i klikasz **Evolve selected**: wybrany wariant staje się rodzicem kolejnego pokolenia.
5. Możesz blokować pojedyncze nuty, zaznaczyć fragment do poprawienia, dobrać akordy, dopasować melodię do nowych akordów, zbudować sekcje kompozycji.
6. Przeciągasz wynik na ścieżkę w DAW albo eksportujesz go do pliku `.mid`.

Interfejs ma trzy główne karty: **Melody** (melodia), **Chords** (akordy) i **Compose** (rozwijanie motywu w kompozycję). Menu **System** w nagłówku wybiera strój następnego generowania; Compose działa w 12-TET. Interfejs działa po polsku i po angielsku.

---

## 4. Architektura systemu

### 4.1. Warstwy

System ma dwie wyraźnie rozdzielone warstwy:

1. **Silniki muzyczne**: czysty C++17, bez zależności od frameworka wtyczek. Da się je kompilować i testować bez JUCE.
   - `ComposerEngine`: algorytm genetyczny melodii, funkcja oceny, metrum, skale, narzędzia edycji.
   - `ChordGenerator` + `HarmonicSearch`: generowanie, harmonizowanie i rozkładanie akordów.
   - `MelodyAdaptation`: dopasowanie istniejącej melodii do nowych akordów.
   - `CompositionTools`: tryb Compose (motyw, rodziny wariantów, model preferencji).
   - `PhraseShaping`: deterministyczne zmiany typu „gęściej / rzadziej / więcej synkop”.
   - `MicrotonalEngine`: osobny silnik dla strojów EDO i proporcji.
2. **Wtyczka (JUCE 8)**: procesor audio, interfejs, odtwarzanie, MIDI, zapis stanu, presety, Undo/Redo, most do opcjonalnego AI.

### 4.2. Wątki i przepływ danych

```mermaid
flowchart LR
    UI["Interfejs<br/>wątek komunikatów"] -- "ustawienia, edycje" --> P["Procesor<br/>dokument, Undo, parametry"]
    P -- "zlecenie wyszukiwania" --> S["Wątek wyszukiwania<br/>+ pula wątków oceniających"]
    S -- "12 wyników + statystyki" --> P
    P -- "migawka do odtwarzania<br/>try-lock, bez czekania" --> A["Wątek audio<br/>MIDI + podgląd dźwięku"]
    A --> D["DAW / syntezator"]
```

- **Wątek wyszukiwania** działa przez cały czas życia wtyczki i można go anulować. Anulowanie nie niszczy poprzedniego banku.
- **Ocenianie jest równoległe.** Pula `min(rdzenie − 3, 7)` wątków pomocniczych plus wątek wyszukiwania ocenia całą populację. Wynik nie zależy od kolejności wątków, więc pozostaje deterministyczny.
- **Wątek audio** dostaje gotową „migawkę” danych o stałym rozmiarze. Próbuje przejąć krótką blokadę (*try-lock*). Jeśli się nie uda, gra dalej poprzednią kompletną migawkę. Nigdy nie czeka na interfejs ani na wyszukiwanie.
- **Ochrona przed nieaktualnymi wynikami.** Każdy dokument ma numer rewizji. Jeśli użytkownik zmienił coś w trakcie wyszukiwania, stary wynik nie nadpisze nowszych zmian.

---

## 5. Jak muzyka jest zapisana w pamięci

Wszystkie algorytmy pracują na prostych strukturach:

- **Note (nuta)**: początek i długość w ćwierćnutach, klawisz MIDI (`pitch`), niezależny **offset w centach** (od −50 do +50), velocity i flaga **blokady**. Zablokowana nuta przetrwa każdą operację bez zmian.
- **Clip (fraza)**: do **512** nut posortowanych po czasie, długość (do 128 ćwierćnut), metrum, grupowanie, siatka rytmiczna (ósemki, szesnastki, trzydziestodwójki), seed, rodzina (w trybie Compose).
- **Bank**: 12 fraz, czyli 12 slotów na warianty.
- **Harmony**: do 64 akordów; każdy ma początek, długość, prymę, jakość (17 rodzajów, od triady durowej po maj9 i mM7) i opcjonalny bas (`C/E`).

Rzeczywista wysokość nuty używana w ocenie to `100 × pitch + cents`, czyli liczba centów. Dzięki temu „E” i „E obniżone o ćwierć tonu” są dla algorytmu różnymi dźwiękami, a odległości mierzy się dokładnie.

---

## 6. Serce systemu: algorytm genetyczny melodii

### 6.1. Intuicja

Algorytm genetyczny naśladuje ewolucję biologiczną:

1. Tworzymy **populację** wielu losowych (ale sensownie losowanych) fraz.
2. Każdą frazę **oceniamy** funkcją *fitness*: liczbą mówiącą, jak dobrze fraza spełnia życzenia użytkownika i reguły muzyczne.
3. Lepsze frazy mają większą szansę zostać **rodzicami**.
4. Dzieci powstają przez **krzyżowanie** (fragment jednej frazy plus fragment drugiej) i **mutacje** (drobne losowe zmiany).
5. Powtarzamy to przez wiele **pokoleń**. Populacja stopniowo „dryfuje” w stronę fraz o wysokiej ocenie.

Siła tego podejścia: nie trzeba umieć *napisać* dobrej melodii. Wystarczy umieć *ocenić* kandydatkę, a ewolucja znajdzie frazy dobrze ocenione.

### 6.2. Pełny przebieg

```mermaid
flowchart TD
    A["Populacja początkowa<br/>nowe frazy albo mutacje rodzica"] --> B["Naprawa ograniczeń<br/>i równoległa ocena fitness"]
    B --> M["Co 10 pokoleń: migracja<br/>najlepszy z sąsiedniej wyspy zastępuje najsłabszego"]
    M --> C{"Ostatnie<br/>pokolenie?"}
    C -- "nie" --> E["Elita: najlepszy osobnik wyspy<br/>przechodzi bez zmian"]
    E --> F["Selekcja turniejowa<br/>najlepszy z 4 losowych"]
    F --> G["Krzyżowanie, domyślnie 90%"]
    G --> H["Mutacje: wysokość, rytm,<br/>velocity, mikrotony"]
    H --> B
    C -- "tak" --> R["Wybór 12 różnorodnych wyników"]
```

### 6.3. Budżet obliczeniowy

| Tryb | Populacja | Pokolenia | Liczba ocen |
| --- | ---: | ---: | ---: |
| Quick | 64 | 40 | 2 624 |
| Balanced | 128 | 100 | 12 928 |
| Deep | 256 | 300 | 77 056 |
| Własny | 16–512 | 1–2000 | `populacja × (pokolenia + 1)` |

Wykonuje się **każde** zamówione pokolenie, chyba że użytkownik anuluje wyszukiwanie. Karta *Search* pokazuje rzeczywiste liczby: pokolenia, oceny, krzyżowania, najlepszy i średni fitness, czas.

### 6.4. Model wyspowy

Populacja licząca co najmniej 64 osobniki dzieli się na **4 wyspy**. Każda ewoluuje osobno, z własnym ziarnem losowości wyliczonym z ziarna frazy i numeru wyspy. Wyspy chronią różnorodność: każda może dojść do innego „pomysłu” zamiast zbiegać się do jednego.

- **Elityzm**: najlepszy osobnik każdej wyspy przechodzi do następnego pokolenia bez zmian, więc najlepszy wynik nigdy się nie pogarsza.
- **Migracja**: co 10 pokoleń najsłabszy osobnik wyspy jest zastępowany kopią lidera sąsiedniej wyspy (wyspy tworzą pierścień). Kopia ma już ocenę, więc nie zwiększa liczby obliczeń.
- **Adaptacyjna mutacja**: jeśli najlepszy wynik wyspy nie poprawi się przez 8 pokoleń, siła mutacji rośnie 1,5-krotnie. Po poprawie wraca do normy.

### 6.5. Populacja początkowa: jak powstaje „losowa, ale sensowna” fraza

Nowa fraza nie jest szumem. Generator idzie od lewej do prawej i dla każdej pozycji:

- **losuje długość nuty** w okolicach docelowej długości (zależnej od gęstości). Zwykle wyrównuje ją do uderzeń metrum, a z prawdopodobieństwem równym celowi synkop pozwala jej wypaść poza puls;
- **decyduje o pauzie** z prawdopodobieństwem ustawionym kontrolką *Rests*;
- **wybiera wysokość** jako mały krok (−2…+2) od poprzedniej nuty. Czasem pozwala na szerszy skok (częściej przy dużej różnorodności i „dziwności”). Jasność (*Valence*) przechyla kierunek ruchu w górę lub w dół. Potem wysokość jest zwykle dociągana do skali, a na mocnych częściach taktu z dużym prawdopodobieństwem do dźwięku aktualnego akordu;
- **nadaje velocity** zależną od akcentu metrycznego: `80 + 6 × poziom ± 6`, gdzie poziom to 3 na początku taktu, 2 na uderzeniu, 1 na podziale i 0 gdzie indziej. Dzięki temu „raz” jest głośniejszy od nut pomiędzy uderzeniami;
- może **zacząć frazę od krótkiej pauzy** (przedtaktu), z prawdopodobieństwem `0,12 + 0,3 × cel synkop`.

Przy typie *Melody* wysokości są dodatkowo przyciągane do łuku `sin(π · t / długość)`, a ostatnia nuta trafia na prymę akordu (kadencja).

### 6.6. Krzyżowanie

- **Jednopunktowe na siatce rytmicznej**: losowany jest punkt cięcia. Dziecko dostaje nuty pierwszego rodzica sprzed cięcia i nuty drugiego rodzica po nim. Wymienia się więc rytm *i* wysokości całych fragmentów.
- **Tryb chroniony**: gdy fraza ma zablokowane nuty, włączone *Keep rhythm* albo działa tryb „melodia na zadanym rytmie”, rytm się nie zmienia. Wymieniane są tylko wysokości, centy i velocity odblokowanych nut z drugiej połowy frazy.
- Przy ewolucji przypięte warianty mogą dołączyć jako **dodatkowi partnerzy do krzyżowania** (w połowie przypadków partner pochodzi z tej puli).

### 6.7. Mutacje

Każda nuta z prawdopodobieństwem równym sile mutacji może dostać:

- **nową wysokość**, proponowaną tą samą regułą co przy tworzeniu frazy;
- **nową velocity**: przesunięcie o 35% w stronę akcentu metrycznego plus losowe ±8;
- **zmianę długości** o jeden krok siatki;
- **nowy gen mikrotonowy** (jeśli mikrotony są włączone, patrz rozdział 9).

Dodatkowo raz na dziecko może zajść **jedna mutacja rytmiczna** (prawdopodobieństwo `2 × siła mutacji`):

| Operator | Działanie |
| --- | --- |
| Wstawienie | nowy początek nuty w dowolnym miejscu siatki (z pauzy albo z przedłużenia poprzedniej nuty) |
| Usunięcie | nuta zamienia się w pauzę; dotyczy też pierwszej nuty, więc fraza może wejść po pauzie |
| Przesunięcie | początek nuty przesuwa się o krok siatki w przód lub w tył |
| Połączenie | dwie sąsiednie nuty stają się jedną dłuższą |
| Kopia fragmentu | krótki fragment (razem z pauzami) kopiowany jest w inne miejsce frazy, co tworzy powtórzenia i motywy |

Osobno zachodzi też **podział**: długa nuta może się rozpaść na dwie.

Siła mutacji wynosi **0,25** przy nowej frazie oraz `0,4 × Change amount` przy ewolucji wybranego rodzica.

### 6.8. Naprawa ograniczeń przed oceną

Po krzyżowaniu i mutacji, a przed oceną, każdy potomek przechodzi deterministyczną naprawę:

- nuty są sortowane i przycinane do długości frazy;
- jeśli fraza ma własne akordy i zerowe napięcie, na każdej zmianie akordu musi zaczynać się nuta (operator „artykulacji harmonii”);
- przy edycji zaznaczonego zakresu przywracane są wszystkie nuty spoza zakresu i nuty zablokowane, **co do bajtu** identyczne z rodzicem;
- nieprawidłowe mikrotony są usuwane (nigdy dodawane);
- w Riffie i Motywie kopie komórki są odbudowywane (rozdział 8).

Ocenę dostaje więc zawsze dokładnie ta fraza, którą użytkownik potem usłyszy.

### 6.9. Wybór 12 wyników

Najlepsze frazy z końcowej populacji często są do siebie bardzo podobne. Wybór działa tak:

1. Najpierw liderzy wysp, od najlepszego. **Slot 1 zawsze zawiera najlepszą znalezioną frazę.**
2. Potem reszta rankingu, z pominięciem fraz podobnych do już wybranych w więcej niż **85%**.
3. Jeśli różnych fraz zabraknie, puste sloty dostają ocenione frazy *najmniej podobne* do już wybranych. Silnik nigdy nie dorabia nieocenionych mutacji.

**Podobieństwo** to odsetek nut dopasowanych jeden do jednego według czasu początku (±0,01 ćwierćnuty), klawisza i centów, liczony względem dłuższej frazy. Dopasowanie idzie po czasie, a nie po numerze nuty, więc jedna wstawiona nuta nie „rozjeżdża” porównania reszty frazy.

Przypięte sloty nigdy nie są nadpisywane.

---

## 7. Funkcja oceny (fitness): co znaczy „dobra fraza”

### 7.1. Zasada konstrukcji

Fitness to **suma nazwanych składników**. Prawie każdy z nich ma postać:

> `− waga × | zmierzona cecha frazy − cel wynikający z ustawień |`

To kluczowa idea projektu: **kontrolki w interfejsie nie są efektami nakładanymi na wynik. Przesuwają cele funkcji oceny** i wpływają na sposób losowania propozycji. Kiedy przesuwasz *Density* w górę, algorytm nie dopisuje nut, tylko zaczyna szukać fraz z większą liczbą nut.

Przycisk **Explain score** pokazuje rozbicie oceny wyświetlanej frazy; składniki sumują się dokładnie do wyniku.

![Explain score: rozbicie oceny na składniki](../images/ui-search-score.png)

### 7.2. Składniki

| Składnik | Co mierzy | Waga i cel |
| --- | --- | --- |
| **Scale fit** | udział nut w skali (albo w aktualnym akordzie) | −6 × odchylenie od `1 − 0,25 × Tension` |
| **Chord tones** | udział nut akordowych | −3; cel 1 przy zerowym napięciu, inaczej 0,8 / 0,75 / 0,6 (Riff / Motif / Melody) minus `0,25 × Tension` |
| **Density** | liczba nut | −3,5 × względna odległość od `długość × (1 − Rests) / docelowa długość nuty` |
| **Rests** | udział ciszy | −2 × odległość od ustawienia *Rests* |
| **Offbeats** | udział nut poza uderzeniami metrum | −1,5 × odległość od celu synkop |
| **Rhythmic variety** | rozrzut `log2(długości nut)` | −0,8 × odległość od `1,1 × Rhythmic variety` |
| **Interval size** | średni koszt interwałów (tabela niżej) | mnożnik `1,8 − 0,4 × Diversity − 0,6 × Weirdness` |
| **Small steps** | udział kroków ≤ 250 centów | premia +0,65 × udział |
| **Melodic motion** | średni interwał | −odległość od `60 + 440 × Pitch movement` centów / 300 |
| **Pitch variety** | liczba różnych wysokości | −1,5 × odległość od `0,35 + 0,6 × Diversity` |
| **Repeated pitches** | powtórzenia tej samej wysokości pod rząd | kara powyżej progu zależnego od różnorodności |
| **Stable beats** | dźwięki akordowe na mocnych częściach taktu | premia +0,75 × udział |
| **Range** | rozpiętość frazy w półtonach | cel `4 + 6 × ruch + 8 × energia` |
| **Register** | średnia wysokość | cel: środek zakresu (lub pozycja roli instrumentu) przesunięty przez jasność i energię |
| **Contour direction** | udział ruchów w górę | cel `0,3 + 0,4 × Valence` |
| **Consonance** | relacja każdej nuty do prymy akordu | waga `0,2 + 0,8 × Valence` |
| *Riff* | powtórzenia komórki; skok na granicy pętli | premia za powtórzenie, kara za skok > kwarta przy powrocie do początku |
| *Motif* | powrót tematu; kontrast środka | premia za powrót, cel kontrastu 0,3 oktawy, cel powtarzalności 0,5 |
| *Melody* | łuk konturu; kadencja | środek wyżej od krańców o ok. 0,32 oktawy; ostatnia nuta blisko prymy akordu |
| *Mikrotony* | udział, rozwiązania | cel 14% czasu brzmienia; premia za rozwiązane, duża kara za nierozwiązane |
| *Ewolucja* | podobieństwo do rodzica | −3 × odległość od `1 − Change amount` |
| *Compose* | tożsamość motywu, gesty, kontekst, rola, preferencje | rozdział 11 |

Velocity celowo **nie** jest częścią oceny. Pomiary pokazały, że dodatkowy niezależny cel tylko „zaszumia” selekcję wysokości i rytmu: udział zwycięzców z poprawnymi przejściami mikrotonowymi spadł z 98/100 do ok. 89/100. Akcenty wynikają więc z reguły tworzenia i mutacji velocity.

### 7.3. Koszt interwału melodycznego

Koszt zależy od rzeczywistej odległości w centach, niezależnie od kierunku. Wartości pośrednie są interpolowane liniowo:

| Interwał | 0 | ćwierćton | półton | cały ton | tercja mała | kwarta | tryton | kwinta | seksta wielka | oktawa |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| centy | 0 | 50 | 100 | 200 | 300 | 500 | 600 | 700 | 900 | 1200 |
| koszt | 0,03 | 0,06 | 0,10 | 0,22 | 0,40 | 0,83 | **1,15** | **1,05** | 1,55 | 2,0 |

Powyżej oktawy koszt rośnie kwadratowo: `2 + 3x + x²`, gdzie `x` to liczba oktaw ponad pierwszą. Wnioski: małe kroki są tanie, kwinta jest nieco tańsza od trytonu, a skoki o kilka oktaw są bardzo drogie. Liczy się też interwał **ostatnia → pierwsza nuta**, bo fraza zwykle gra w pętli.

### 7.4. Relacja do prymy akordu

Osobny składnik ocenia, jak każda nuta brzmi względem prymy aktualnego akordu (tu oktawa nie ma znaczenia):

| Odległość od prymy [półtony] | 0 | 1 | 2 | 3 | 4 | 5 | 6 | 7 | 8 | 9 | 10 | 11 |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| Koszt | 0 | 0,9 | 0,6 | 0,2 | 0,15 | 0,1 | 1,0 | 0 | 0,3 | 0,2 | 0,7 | 0,8 |

Pryma i kwinta są najbardziej stabilne, a sekunda mała, tryton i septyma wielka najbardziej napięte. Mikrotony są interpolowane między wierszami.

---

## 8. Typy fraz: Riff, Motif, Melody

Typ frazy zmienia samą **konstrukcję chromosomu**, a nie tylko nazwę presetu.

**Riff.** Komórka o długości ½, 1 albo 2 taktów. Ewolucja (krzyżowanie i mutacje) zmienia tylko pierwszą komórkę. Przed każdą oceną jest ona kopiowana na całą frazę, a kopie są **transponowane zgodnie z ruchem prymy akordów** i dopasowywane do harmonii. Ocena widzi więc całą frazę, łącznie z przejściami między kopiami i powrotem do początku pętli.

**Motif.** Krótka komórka (najwyżej pół taktu i najwyżej ¼ frazy). Fraza ma budowę **A – A′ – B – A**:

1. **A**: temat;
2. **A′**: wariant, w którym druga połowa komórki idzie o cały ton wyżej;
3. **B**: kontrast, czyli lustrzane odbicie konturu wokół pierwszej nuty przesunięte o tercję wielką;
4. **A**: powrót tematu.

Fitness nagradza powrót tematu i kontrast środka.

**Melody.** Swobodna linia bez wymuszonego powtarzania. Preferuje łuk (środek wyżej niż krańce), małe kroki, ograniczone powtórzenia i zakończenie na dźwięku docelowym harmonii. To preferencje funkcji oceny, a nie sztywne reguły.

---

## 9. Metrum, akcenty i mikrotony w zwykłym trybie

### 9.1. Metrum

Funkcja `metricWeight` przypisuje każdemu momentowi w takcie poziom akcentu: **3** na początku taktu, **2** na początku grupy (uderzeniu), **1** na podziale uderzenia, **0** gdzie indziej. Domyślne grupowania:

- metra proste (x/4, x/2): każda ćwierćnuta (półnuta) to uderzenie;
- metra złożone (6/8, 9/8, 12/8): uderzenia co trzy ósemki;
- pozostałe x/8 i x/16: grupy po dwie z trójką na końcu (7/8 = 2+2+3, 5/8 = 2+3);
- użytkownik może wpisać dowolne grupowanie, np. `3+2+2`; opcja *Host* przejmuje metrum z DAW.

Ta sama mapa akcentów służy do generowania velocity, oceny synkop, przyciągania do akordów na mocnych częściach taktu i dobierania akordów do melodii.

### 9.2. Mikrotony jako geny

Po włączeniu przełącznika **Microtones** offset w centach staje się genem: krzyżuje się, mutuje i jest oceniany. Nie jest to „przestrojenie” gotowej melodii. Paleta (ćwierćtony, Rast, Bayati, Saba, neutralny blues, 24-EDO) określa dozwolone odchylenia.

Nuta mikrotonowa jest poprawna tylko jako **krótka nuta przejściowa**:

- trwa najwyżej `min(0,5, siatka)` ćwierćnuty;
- nie jest pierwszą ani ostatnią nutą frazy;
- jej offset należy do wybranej palety;
- jedna z dwóch następnych nut jest zwykłą nutą 12-TET (**kotwicą**), odległą o najwyżej 250 centów;
- kotwica zaczyna się po niej, nie później niż pół ćwierćnuty po jej końcu.

Fitness celuje w **ok. 14% czasu brzmienia** nut mikrotonowych, nagradza poprawnie rozwiązane przejścia i mocno karze nierozwiązane. Poprawne przejście dostaje 0,75 „punktu akordowego”, jeśli prowadzi do dźwięku akordu. Na piano rollu nuty mikrotonowe są fioletowe i opisane np. `E4-50` (E4 obniżone o 50 centów).

---

## 10. Harmonia: cztery algorytmy

Część harmoniczna **nie używa algorytmu genetycznego**. Lepiej sprawdzają się tu metody przeszukiwania sekwencji: przeszukiwanie wiązkowe (*beam search*) i programowanie dynamiczne.

![Karta akordów](../images/ui-chords.png)

### 10.1. Generowanie progresji: plan + stochastyczny beam search

**Krok 1: plan frazy.** Najpierw powstaje szkic, nie gotowe akordy:

- **rytm harmoniczny**: akord co 2 takty, co takt albo co pół taktu, równo lub w układzie długi-krótki;
- **wejście** na tonice (Pop, Jazz i Cinematic mogą wejść na pokrewnej funkcji);
- **cele kadencyjne** na końcach 3- lub 4-taktowych zdań: „pytanie” zatrzymuje się na V albo vi, w trybie modalnym na VII lub IV;
- przy wyższej oryginalności **chwilowa modulacja** do pokrewnej tonacji w środkowej części frazy;
- przy *Resolve*: ostatni akord to tonika, przedostatni to dominanta albo, zależnie od charakteru, subdominanta (kadencja plagalna) lub ♭VII (kadencja „backdoor”).

**Krok 2: kandydaci.** Dla każdej pozycji budowana jest pula akordów, której zakres otwierają kolejne kontrolki:

- zawsze: triady na stopniach skali;
- **Chord colour**: septymy, seksty, zawieszenia (sus2/sus4); powyżej 0,55 także nony;
- **Originality**: powyżej 0,25 akordy zapożyczone z równoległej tonacji, powyżej 0,45 dominanty wtrącone, powyżej 0,65 chromatyczne podejścia półtonowe, powyżej 0,7 dowolna pryma chromatyczna.

**Krok 3: ocena kroku.** Każde przejście dostaje punkty za:

- **prawdopodobieństwo z korpusu Bacha** (opisane niżej): jego waga zależy od charakteru i maleje z oryginalnością;
- **odległość na kole kwintowym**: przy niskiej oryginalności preferowane są bliskie relacje, przy wysokiej odległe, łącznie z ruchem o półton;
- **wspólne dźwięki** z poprzednim akordem (ważniejsze w trybach Modal i Cinematic);
- **ruch funkcyjny** tonika → subdominanta → dominanta → tonika, jako miękka macierz preferencji;
- **rozwiązania**: dominanta wtrącona powinna rozwiązać się o kwintę w dół, sus na tej samej prymie;
- **Mood**: przesunięcie w stronę akordów molowych i zmniejszonych (ciemno) albo durowych i „ciepłych” (jasno);
- **kary**: za dźwięki spoza skali, za powtórzenia tego samego akordu, za kopiowanie 4-akordowego szablonu;
- **łuk napięcia**: kolor narasta ku środkowi frazy i rozluźnia się przy końcu.

**Krok 4: wyszukiwanie.** Przeszukiwanie wiązkowe o szerokości **12** idzie akord po akordzie i trzyma 12 najlepszych częściowych progresji. Do oceny każdego rozszerzenia dodawany jest **szum Gumbela** (`−log(−log u)`), którego siła rośnie z oryginalnością. Dzięki temu to samo ustawienie daje różne, ale wciąż sensowne progresje. Na końcu losowana jest jedna z 3 najlepszych pełnych ścieżek.

**Model z korpusu Bacha.** Plik `HarmonyModelData.h` jest generowany skryptem `scripts/train-harmony-model.py` z publicznego zbioru *UCI Bach Choral Harmony* (Radicioni i Esposito, 2014, licencja CC BY 4.0): 60 chorałów, 5 665 zdarzeń, 2 890 zmian akordów. Model jest mały i przejrzysty: przewiduje **interwał następnej prymy i rodzinę akordu** (dur / moll / zmniejszony) na podstawie rodziny obecnego akordu i poprzedniego interwału prymy. Jest więc niezależny od transpozycji, a przy rzadkich kontekstach wraca do modelu pierwszego rzędu (*back-off*) z wygładzaniem. Na 9 odłożonych chorałach perplexity wynosi **36** dla losowego wyboru, **8,43** dla modelu pierwszego rzędu i **7,82** dla modelu kontekstowego. Model nie przechowuje żadnych fragmentów chorałów. Profile Pop, Jazz, Modal i Cinematic to **reguły napisane ręcznie**, a nie style wyuczone z Bacha.

### 10.2. Rozkład akordów (voicing): programowanie dynamiczne

Gdy akordy są już wybrane, trzeba zdecydować, **które konkretne dźwięki** zagrać (oktawy, przewroty). Dla każdego akordu powstają kandydaci: wszystkie przewroty w kolejnych oktawach w zakresie ±2 oktaw od preferowanego rejestru, a w stylu *Open* także układ „drop-2”. Algorytm Viterbiego minimalizuje:

- **koszt położenia**: `0,045 × (średnia wysokość − preferowany środek)²`;
- **koszt ruchu głosów**: dla każdego głosu `d + 0,12d² + 0,5 × max(0, d − 5)` półtonów. Małe ruchy są tanie, duże skoki bardzo drogie;
- **przejście ostatni → pierwszy akord** (z wagą 0,8), bo progresja gra w pętli. Aby to było możliwe, DP uruchamia się od 6 najbardziej centralnych rozkładów pierwszego akordu.

Akordy z basem (`Cm/Eb`) dostają wskazany dźwięk na dole.

### 10.3. „Chords for this melody”: harmonizacja istniejącej melodii

Dla każdego kroku rytmu harmonicznego i każdego kandydata (triady diatoniczne; z rosnącą oryginalnością także septymy, akordy zapożyczone i dominanty wtrącone) liczone jest dopasowanie do melodii. Każda nuta waży tyle, ile brzmi w tym kroku, razy `1 + 0,35 × poziom akcentu`. Nuta akordowa daje +1, nuta skali bez akordu −0,3, nuta obca −0,9. Programowanie dynamiczne łączy to z preferencjami ruchu (kwinta w dół, V→I, rozwiązane dominanty wtrącone), toniką na początku i opcjonalnie na końcu. Melodia pozostaje nietknięta.

### 10.4. „Adapt melody”: dopasowanie melodii do nowych akordów

Odwrotny problem: akordy się zmieniły i melodia ma do nich pasować, **zachowując rytm, liczbę nut, velocity i kontur**. Dla każdej odblokowanej nuty kandydatami są wysokości w promieniu oktawy. Programowanie dynamiczne minimalizuje:

- **przesunięcie** względem oryginału (`0,7|Δ| + 0,12Δ²`, plus 0,6 za każdą zmianę);
- **niedopasowanie harmoniczne**: dla długich nut liczone jest, jaką część czasu brzmienia dźwięk należy do akordów (także gdy nuta trwa przez kilka zmian), z karą do 18 punktów;
- **zniekształcenie konturu**: zmiana wielkości interwału, z karą +2 za odwrócenie kierunku ruchu; przy pauzie dłuższej niż ćwierćnuta waga jest mniejsza.

Krótkie nuty przejściowe i ozdobniki na słabych częściach taktu mogą zostać nutami skali spoza akordu. Wynik jest jedną operacją Undo.

---

## 11. Compose: od motywu do kompozycji

Karta **Compose** przenosi pracę z poziomu pojedynczej frazy na poziom utworu.

![Compose: pomysły i rozwijanie motywu](../images/ui-compose-ideas.png)

### 11.1. Motyw i jego tożsamość

Użytkownik zaznacza fragment i klika **Keep selected motif**. System zapamiętuje nie konkretne nuty, lecz **względne interwały i proporcje rytmiczne** (do 12 nut), czyli to, po czym ucho rozpoznaje motyw także po transpozycji.

**Tożsamość motywu** (`motifIdentity`) przesuwa okno po frazie i szuka miejsca najlepiej odpowiadającego motywowi. Porównuje kolejne interwały (65% wagi) i znormalizowane odstępy między początkami nut (35%).

### 11.2. Trzy rodziny wariantów

W trybie Compose algorytm genetyczny ma **3 wyspy, każda z innym zadaniem**:

| Rodzina | Cel podobieństwa do motywu (przy sile `s`) |
| --- | --- |
| **Development** (rozwinięcie) | `0,65 + 0,35s`: blisko motywu |
| **Response** (odpowiedź) | `0,45 + 0,35s`: wyraźnie spokrewniona |
| **Contrast** (kontrast) | `0,25 + 0,30s`: daleka, ale nie obca |

Wyspy mają dodatkowe operatory rozwijania motywu: sekwencję, przesunięcie konturu, odwrócenie wokół pierwszej nuty, wydłużenie i skrócenie rytmu, fragmentację i kadencję.

**Archiwum jakości i różnorodności.** Podczas wyszukiwania działa archiwum w stylu MAP-Elites: **81 przegródek** = 3 rodziny × 3 poziomy gęstości × 3 kierunki konturu (w dół / płasko / w górę) × 3 poziomy synkopowania. Każda przegródka pamięta najlepszą frazę, jaką kiedykolwiek widziała, także z wcześniejszych pokoleń. Z tej puli wybierane są po **4 frazy z każdej rodziny**. Przy wyborze liczy się ocena plus premia `1,5 × (1 − podobieństwo do już wybranych)`.

**Podobieństwo muzyczne** (`musicalSimilarity`) to **DTW** (*dynamic time warping*) na maksymalnie 32 nutach. Koszt porównania dwóch nut to 50% różnicy wysokości względem pierwszej nuty (niezależne od transpozycji), 32% różnicy znormalizowanego czasu początku i 18% różnicy długości. DTW pozwala uznać za podobne frazy, które różnią się tempem rozwinięcia lub liczbą nut.

### 11.3. Dodatkowe składniki oceny w Compose

- **Musical gestures**: czy dźwięki obce i mikrotony się rozwiązują (krokiem, do dźwięku akordu), czy po dużym skoku melodia wraca krokiem w przeciwnym kierunku, czy występują antycypacje następnego akordu.
- **Track context**: opcjonalne referencje MIDI perkusji i basu. Fraza dostaje punkty za zgodność początków nut z uderzeniami perkusji, z docelowym stopniem zgodności zależnym od roli (bas 0,65, riff 0,5, arpeggio 0,35, prowadzenie 0,2). Interwały względem basu są nagradzane, jeśli są konsonansowe, i karane, jeśli są dysonansowe. Melodia nie powinna też wchodzić w niskim rejestrze na bas.
- **Instrument role**: bas preferuje niski rejestr i umiarkowaną rozpiętość, riff powtarzalność rytmu, arpeggio dźwięki akordu, prowadzenie środkowo-wysoki rejestr i małe kroki.

### 11.4. Uczenie się gustu użytkownika

Użytkownik może porównać dwa warianty i kliknąć **Prefer A to B**. System uczy się z tego **małego modelu preferencji**, osobnego dla każdej roli instrumentu i zapisywanego w projekcie (nie w chmurze):

- każda fraza jest opisana **16 cechami**: gęstością, zajętością czasu, synkopami, zmiennością rytmu, rozpiętością, rejestrem, kierunkiem ruchu, powtarzalnością, udziałem małych kroków, średnim interwałem, zakresem dynamiki, ciszą, udziałem mikrotonów, zgodnością harmoniczną, jakością gestów i tożsamością motywu;
- model to **parowa regresja logistyczna** (model Bradleya–Terry'ego): prawdopodobieństwo, że A jest lepsze od B, wynosi `σ(w · (cechy_A − cechy_B))`;
- po każdym porównaniu wagi są aktualizowane jednym krokiem gradientu ze współczynnikiem uczenia malejącym jak `0,35 / √(1 + 0,02n)` i lekkim zanikiem wag (×0,999). Wagi są ograniczone do ±4;
- wpływ modelu na fitness rośnie stopniowo i osiąga pełną siłę dopiero po 12 porównaniach. Bez porównań wynosi zero.

Nic nie jest „po cichu” traktowane jako preferencja: liczą się tylko jawne wybory.

### 11.5. Sekcje

**Build sections from idea** tworzy cztery części: temat, rozwinięcie, kontrast i powrót. Każda sekcja (do 8) ma własną melodię, akordy, długość, nazwę, **Energię** i **Kontrast**:

- Energia zmienia aktywność rytmiczną (zagęszcza lub rozrzedza frazę) i siłę akcentów; 50% jest neutralne;
- Kontrast interpoluje wysokości między oryginałem a przekształconą wersją; powyżej 50% zmienia też rytm (więcej synkop).

Eksport kompozycji zapisuje plik MIDI typu 1 z osobnymi ścieżkami melodii i akordów oraz markerami z nazwami sekcji.

---

## 12. Komponowanie w innych strojach

Menu **System** wybiera strój następnego generowania. Bank 12 wariantów jest jeden, a każdy wariant pamięta strój, w którym powstał. W innym stroju karty Melody i Chords zostają, a moduł ogólny dostarcza im własne ustawienia wysokości: strój, podstawę, oktawy, tonikę, skalę, regułę melodii i harmonii oraz konsonans. Charakter, rytm, długość, metrum, tempo, wyjście MIDI i budżet wyszukiwania to wspólne, automatyzowalne parametry. Karta Chords w innym stroju ma własne akordy i odsłuch duetu. Jedna historia Undo obejmuje cały dokument.

**Tonika, skale i nazwy.** Teorię stroju liczy `PitchTheory` (bez JUCE):

- **katalog skal** powstaje ze stroju: skale zachodnie zapisane literami w każdym EDO z kwintą diatoniczną (zapis wyznacza stopnie, więc moll harmoniczna jest średniotonowa w 31-EDO i superpitagorejska w 22-EDO), durowa i molowe 5-limitowe z czystymi tercjami w 22-, 41- i 53-EDO, skale MOS (łańcuch jednego generatora o dwóch wielkościach kroku, np. pajara, porcupine), szereg harmoniczny i wszystkie stopnie;
- **tonika** to dowolny stopień, a skala jest paletą stopni nad toniką; własne stopnie wpisuje się numerami albo nazwami nut;
- **nazwy nut** w zapisie ups-and-downs: litery i znaki chromatyczne z łańcucha kwint, a ^ i v podwyższają i obniżają o jeden krok stroju (vE w 53-EDO to 5/4 nad C). Nazwy służą tylko do wyświetlania i wpisywania; nuty zapisują stopnie.

Zmiana stroju zachowuje skalę, jeśli nowy strój ją ma, a tonika przechodzi na najbliższy stopień.

![Karta Melody w 31-EDO: d-moll naturalna w regule Skala i tonika, z nazwami nut](../images/ui-microtonal-controls.png)

![Karta Chords w 31-EDO: D-dur, nazwane akordy i rodzaje akordów stroju](../images/ui-tuned-chords.png)

**Reprezentacja wysokości.** Nuty są zapisane jako **stopnie** stroju:

- **N-EDO** (N od 2 do 72): stopień `d` ma częstotliwość `baseHz × 2^(d/N)`;
- **strój wymierny** (*just intonation*): lista proporcji, np. `1/1 9/8 7/6 5/4 4/3 3/2 7/4`, powtarzana co oktawę.

Każda fraza pamięta swój strój, więc zmiana ustawień nie przestraja starych wyników.

**Dwa etapy wyszukiwania.**

1. **Rytm**: używany jest zwykły silnik genetyczny w trybie „tylko rytm”, z tym samym metrum, grupowaniem, gęstością i synkopami.
2. **Wysokości**: osobny algorytm genetyczny (selekcja turniejowa, krzyżowanie stopni, ograniczona mutacja, jedna elita) z własną funkcją oceny:

```
fitness = 60 × konsonans × afiniczność_proporcji
        + 30 × różnorodność + 25 × ruch + 10 × zamknięcie
        − 22 × udział_powtórzeń  (+ składnik akcentów metrycznych)
```

**Afiniczność proporcji** mierzy, jak blisko interwał jest prostej proporcji częstotliwości. Dla każdego interwału szukany jest ułamek `p/q` (z `q ≤ 16`) maksymalizujący:

```
exp(−½ × (błąd_w_centach / 35)²) / (1 + log2(p × q))
```

Licznik to tolerancja ok. 35 centów, a mianownik to kara za złożoność ułamka, inspirowana miarą Tenneya. Proste proporcje (3/2, 5/4) wygrywają ze złożonymi. 75% wagi mają kolejne interwały melodii (z pętlą), a 25% relacja do dźwięku bazowego. Pozostałe składniki zapobiegają degeneracji, bo sama afiniczność najchętniej powtarzałaby jeden dźwięk.

Powyższy wzór dotyczy reguły **Proste proporcje**. Reguła **Skala i tonika**, domyślna w nowych sesjach, daje frazie środek tonalny. Jej harmoniczność to średnia ważona czterech części: konsonansu mierzonego entropią harmoniczną, hierarchii (stabilność stopnia nad toniką, mocne części taktu z wagą 1, słabe z wagą 0,25), ruchu po skali i, gdy grają akordy, dźwięków akordu. Zamknięcie nagradza koniec na tonice.

**Akordy mikrotonowe** (2–6 głosów) są szukane osobnym algorytmem genetycznym. W starszych regułach ocenia on rzeczywiste proporcje między wszystkimi parami jednocześnie brzmiących głosów, ruch głosów, rejestr i rozstaw, bez szablonów akordów. W regule Skala i tonika każdy akord jest szablonem, który strój przybliża z błędem do 20 centów na każdym interwale: durowy 4:5:6, molowy, septymowy 4:5:6:7, wielki i mały septymowy, subminorowy, supermajorowy, neutralny, sus4 i sus2. Prymy leżą na stopniach skali, a Kolor przesuwa wybór od zwykłych akordów durowych i molowych w stronę septymowych i innych barw. Przy dwóch głosach albo gdy skala ma za mało takich akordów, akordy powstają z co drugiego stopnia skali. Wykres podpisuje akordy (C, Dm, vE7, Dsub), a karta wymienia rodzaje akordów stroju z błędem w centach.

Twórcy zaznaczają uczciwie, że proste proporcje to użyteczna heurystyka dla dźwięków harmonicznych, ale nie uniwersalna miara piękna. Barwa i kontekst mają znaczenie (zob. Harrison i in., *Nature Communications*, 2024).

---

## 13. Opcjonalny lokalny model AI

W Compose można włączyć **SkyTNT MIDI-Model** (ok. 938 MB wag ONNX, licencja Apache-2.0) jako dodatkowe źródło propozycji:

- model działa **lokalnie**, w osobnym procesie Pythona, na CPU, bez połączenia z siecią;
- dostaje do jednego taktu wybranej frazy i dopisuje kontynuację w stylu wybranej roli;
- wynik jest tylko **surowcem**: dalej obrabia go natywny silnik (harmonia, skala, blokady). AI nie ocenia jakości muzyki;
- proces ma limit czasu i jest zabijany przy anulowaniu. Błąd nie narusza banku;
- ścieżka do interpretera zapisana w projekcie jest tylko podpowiedzią. Otwarcie cudzego projektu nigdy nie uruchamia zapisanego w nim programu.

Instalacja: `./scripts/setup-ai-midi.sh` (szczegóły w [AI_MIDI.md](AI_MIDI.md)).

---

## 14. Odtwarzanie, dźwięk i MIDI w czasie rzeczywistym

- **Wbudowany podgląd dźwięku**: prosty syntezator addytywny z trzema barwami (*Soft keys*, *Sine*, *Warm organ*, czyli sinusoida z 0–2 harmonicznymi) i pogłos FDN z 8 liniami opóźniającymi. Pogłos dotyczy wyłącznie podglądu, nigdy wysyłanego MIDI.
- **Akordy w podglądzie** mają osobne głosy i osobny zegar, więc krótki riff zapętlony nad dłuższą progresją nie restartuje akordów, a strój melodii (pitch bend, MPE) ich nie rozstraja.
- **Wyzwalanie z klawiatury MIDI**: klawisze 48–59 odtwarzają 12 wariantów, a 60–127 transponują frazę (60 = bez transpozycji).
- **Follow DAW**: odtwarzanie podąża za transportem i pozycją utworu w DAW.
- **Swing, Gate, Humanize i Fit to scale** działają tylko przy odtwarzaniu i eksporcie. Nie przepisują zapisanych nut.
- **Mikrotony przez MIDI.** MIDI 1.0 nie ma „ćwierćtonowych” numerów nut, więc wysokość koduje się jako najbliższy klawisz plus pitch bend:
  - *Pitch bend (mono)*: kanał 1, zakres ±2 półtony, rozdzielczość ok. 0,024 centa;
  - *MPE*: każda nuta na osobnym kanale 2–16, zakres ±48 półtonów, rozdzielczość ok. 0,59 centa. Pozwala to na akordy mikrotonowe.
- **Bezpieczeństwo czasu rzeczywistego**: wątek audio nie alokuje pamięci (sprawdzają to testy z „strażnikiem alokacji”), nie czeka na blokady interfejsu, a bufor MIDI ma zarezerwowaną pojemność.
- **Capture phrase** nagrywa przychodzące MIDI do bufora kołowego na 65 536 zdarzeń bez alokacji.
- **Each loop** może uruchamiać ewolucję przy każdym powrocie pętli. Muzyka zmienia się wtedy powoli, w trakcie grania.

---

## 15. Narzędzia edycji i pracy z gotowym materiałem

| Narzędzie | Co robi |
| --- | --- |
| **Edit notes** | ręczne dodawanie, przesuwanie, skracanie, usuwanie i blokowanie nut |
| **Optimise range** | algorytm genetyczny działa tylko na zaznaczonym zakresie, a reszta frazy jest kontekstem |
| **Edit region** | *Simplify*, *More movement*, *Answer*, *Resolve* na zaznaczonym fragmencie |
| **Preview change** | deterministyczne zmiany: gęściej, rzadziej, więcej lub mniej synkop, większy lub mniejszy ruch; z podglądem i decyzją Zachowaj/Odrzuć |
| **Groove** | przeniesienie mikroprzesunięć czasowych i wzoru akcentów z innej frazy lub pliku MIDI |
| **Combine** | rytm z jednego wariantu, wysokości z drugiego, akcenty z trzeciego |
| **Arrange** | z motywu powstaje A–A′–B–A″ (albo AAAB, ABAC, pytanie-odpowiedź) |
| **Import MIDI** | wczytanie własnej frazy (także z pitch bendami jako mikrotonami) jako materiału do ewolucji |
| **Undo/Redo** | 24 kroki, obejmujące melodie, akordy, rozkłady i referencje |
| **Presety banków** | zapis całego stanu (12 wariantów, ustawienia, akordy, sekcje, preferencje) do pliku `.genetic` i w projekcie DAW |

---

## 16. Jakość, testy i determinizm

- **Determinizm**: każde losowanie korzysta z jawnego ziarna (generator Mersenne Twister). Ziarna wysp wynikają z ziarna frazy, więc wyniki można odtworzyć i badać.
- **17 zestawów testów** uruchamianych przez CTest. Obejmują m.in. budżet pokoleń i ocen, elityzm, anulowanie, metra (4/4, 6/8, 7/8, 7/16, 12/8), harmonię, blokady, mikrotony (np. czy zwycięzca rzeczywiście zawiera poprawne przejścia), podobieństwo, zapis i odczyt stanu, precyzję MIDI, brak alokacji w wątku audio i działanie na stosie wątku hosta o rozmiarze 512 KiB.
- **Fuzzing**: losowe dane podawane do parserów, przekształceń, harmonizacji i małych pełnych wyszukiwań.
- **Sanitizery**: silnik był sprawdzany narzędziami AddressSanitizer i UndefinedBehaviorSanitizer.
- **Przykłady odsłuchowe**: `plugin_tests render-harmony <katalog>` generuje pliki WAV i MIDI ze stałymi ziarnami, np. do porównań „niska / średnia / wysoka wartość kontrolki”.

### Przykłady decyzji podjętych na podstawie pomiarów

- **Podobieństwo po czasie, nie po indeksie.** Wcześniej jedna dodatkowa nuta obniżała podobieństwo niemal identycznych fraz z 0,94 do 0,06, więc filtr duplikatów przepuszczał bliźniacze warianty (42 pary w 48 bankach Quick). Dopasowanie po czasie początku usunęło problem.
- **Velocity poza oceną** (rozdział 7.2): reguła akcentowania daje nuty na uderzeniach średnio o 8–10 kroków velocity głośniejsze od pozostałych, bez pogarszania wyników mikrotonowych (97/100).
- **Wejście po pauzie.** Wcześniej 575 z 576 wygenerowanych fraz zaczynało się dokładnie na „raz”. Teraz operatory rytmu mogą usunąć lub przesunąć pierwszą nutę.
- **Jedna pula wątków na całe wyszukiwanie** zamiast tworzenia wątków w każdym pokoleniu oszczędza ok. 74 ms z 520 ms wyszukiwania Deep na maszynie testowej.

---

## 17. Ograniczenia, o których warto mówić otwarcie

- **Wyższy fitness to nie „lepsza muzyka”.** To lepsze dopasowanie do jawnych heurystyk i ustawień. Ostatnie słowo należy do słuchacza; służą temu bank wariantów, przypinanie i model preferencji.
- **Model harmonii z Bacha** opisuje statystykę chorałów, a nie popu czy jazzu. Style są regułami napisanymi ręcznie.
- **Konsonans proporcji** w innych strojach to heurystyka dla dźwięków harmonicznych. Nie modeluje barwy zewnętrznego syntezatora.
- **Palety mikrotonowe** (Rast, Bayati, Saba) dają materiał wysokościowy, a nie pełne wykonawstwo tradycji maqamowej.
- **Limity**: 512 nut i 128 ćwierćnut na frazę, 64 akordy, 8 sekcji.
- **Wbudowany dźwięk** służy do szybkiego odsłuchu. Do produkcji należy wysłać MIDI do własnego instrumentu.

---

## 18. Historia i inspiracje

- **Wersja 1** powstała jako projekt badawczy: wtyczka VST generująca krótkie linie melodyczne algorytmem genetycznym, z oceną opartą na regułach teorii muzyki. Koncepcja, przegląd literatury (m.in. GenJam, oceny statystyczne, LSTM jako funkcja fitness) i pierwotny kod są w [LEGACY.md](LEGACY.md) oraz w katalogu `legacy/reference/`.
- **Wersja 2** to przepisany od nowa silnik z inną funkcją oceny, buforowaniem ocen, modelem wyspowym i różnorodnym wyborem wyników.
- Zasady konstrukcji Riffu i Motywu (powtarzane komórki, fragmenty z pauzami, nagradzanie powracających fragmentów) pochodzą z pythonowego generatora ewolucyjnego z projektu *Synthesize-music-from-description*. Nie jest to dosłowny port: chromosom ma jawne początki i długości nut zamiast znaczników „pauza” i „przedłużenie”. Mikrotonowe geny są nowym elementem.
- Szczegółowe porównanie z pierwowzorem i pomiary przed/po: [REFERENCE_AUDIT_2.6.md](REFERENCE_AUDIT_2.6.md).

---

## 19. Technologie i licencje

| Element | Technologia / licencja |
| --- | --- |
| Silniki muzyczne | C++17, bez zależności zewnętrznych |
| Wtyczka i interfejs | JUCE 8.0.13; VST3, AU (macOS), Standalone |
| Budowanie | CMake 3.22+; skrypty dla macOS i Windows |
| Pogłos podglądu | biblioteka `reverb-core` (FDN), w katalogu `libs/` |
| Model harmonii | dane UCI Bach Choral Harmony, CC BY 4.0 |
| Opcjonalne AI | SkyTNT MIDI-Model, Apache-2.0; Python 3.9–3.12, ONNX Runtime |
| Kod projektu | MIT |

---

## 20. Mapa kodu (dla zainteresowanych)

| Plik | Zawartość |
| --- | --- |
| [ComposerEngine.cpp](../JUCE/GeneticVSTComposer-JUCE/Source/ComposerEngine.cpp) | algorytm genetyczny (`generate`), operatory (`fresh`, `cross`, `mutate`, `mutateRhythm`), funkcja oceny (`score`), metrum, skale, podobieństwo |
| [HarmonicSearch.h](../JUCE/GeneticVSTComposer-JUCE/Source/HarmonicSearch.h) | plan harmoniczny, kandydaci, ocena kroku, beam search |
| [ChordGenerator.cpp](../JUCE/GeneticVSTComposer-JUCE/Source/ChordGenerator.cpp) | rytm harmoniczny, voicing (DP), harmonizacja melodii (DP) |
| [HarmonyModelData.h](../JUCE/GeneticVSTComposer-JUCE/Source/HarmonyModelData.h) | wygenerowane liczniki przejść z korpusu Bacha |
| [MelodyAdaptation.cpp](../JUCE/GeneticVSTComposer-JUCE/Source/MelodyAdaptation.cpp) | dopasowanie melodii do akordów (DP) |
| [CompositionTools.cpp](../JUCE/GeneticVSTComposer-JUCE/Source/CompositionTools.cpp) | Compose: rozwijanie motywu, DTW, tożsamość, kontekst, model preferencji |
| [PhraseShaping.cpp](../JUCE/GeneticVSTComposer-JUCE/Source/PhraseShaping.cpp) | deterministyczne zmiany gęstości, synkop i ruchu |
| [MicrotonalEngine.cpp](../JUCE/GeneticVSTComposer-JUCE/Source/MicrotonalEngine.cpp) | stroje EDO i wymierne, afiniczność proporcji, GA melodii i akordów |
| [ProcessorPlayback.cpp](../JUCE/GeneticVSTComposer-JUCE/Source/ProcessorPlayback.cpp) | odtwarzanie, syntezator podglądu, MIDI na wyjściu |
| [AiMidiProvider.cpp](../JUCE/GeneticVSTComposer-JUCE/Source/AiMidiProvider.cpp) | most do lokalnego procesu AI |

Więcej szczegółów technicznych:

- [GA_ARCHITECTURE.md](GA_ARCHITECTURE.md): chromosom, operatory, tabele kosztów (po polsku);
- [DEVELOPMENT.md](DEVELOPMENT.md): architektura wtyczki i historia zmian;
- [COMPOSING.md](COMPOSING.md), [SYSTEMS.md](SYSTEMS.md), [PRACTICAL_CONTROLS.md](PRACTICAL_CONTROLS.md), [AI_MIDI.md](AI_MIDI.md): opisy poszczególnych modułów;
- [STUDIO_ONE_PL.md](STUDIO_ONE_PL.md): instalacja i praca w Studio One.
