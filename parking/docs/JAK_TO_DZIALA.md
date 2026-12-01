# Jak to działa i jak to wytłumaczyć

Dokument dla zespołu na obronę: jak działa **ten konkretny** projekt, co pokazać i co powiedzieć. Teoria ogólna (czym jest semafor, data race itd.) jest w [`TEORIA.md`](TEORIA.md). Wszystkie przykładowe wyjścia pochodzą z prawdziwego uruchomienia.

---

## 1. Projekt w 3 zdaniach

> Zbudowaliśmy w C system sterujący parkingiem: program główny przez `fork()` uruchamia dwie bramki wjazdowe, bramkę wyjazdową i kontroler, które komunikują się przez pamięć współdzieloną. Bramki wjazdowe działają jednocześnie na tym samym liczniku miejsc, więc chronimy go semaforem i sprawdzamy oraz zapisujemy stan w jednej sekcji krytycznej. Bez tego, co pokażemy na żywo, dwie bramki wpuszczają auta na to samo miejsce. Klienci przekazują żądania bramkom przez kolejki producent–konsument, kontroler pilnuje spójności danych, a administrator może blokować bramki i zmieniać pojemność.

---

## 2. Mapa procesów

```
                         ./bin/parking
                     ┌──────────────────┐
                     │  P0 (parking.c)  │   shm_create, fork ×4, pause, sprzątanie
                     └────────┬─────────┘
        ┌──────────────┬──────┴───────┬────────────────┐      fork() ×4
        ▼              ▼              ▼                ▼
  ┌───────────┐  ┌───────────┐  ┌────────────┐  ┌──────────────┐
  │ Bramka 1  │  │ Bramka 2  │  │ Bramka wyj.│  │  Kontroler   │
  │ gate.c    │  │ gate.c    │  │ gate.c     │  │ controller.c │
  └───────────┘  └───────────┘  └────────────┘  └──────────────┘
     pobierają z in_q (wspólna)  pobiera z out_q    odbiera z ev_q
     wszystkie trzy bramki wkładają zdarzenia do ev_q

  ┌──────────────────────────────────────────────────────────────┐
  │           pamięć współdzielona /dev/shm/parking_shm          │
  │  stan parkingu · liczniki · historia · in_q · out_q · ev_q   │
  │  sloty odpowiedzi · wszystkie semafory                       │
  └──────────────────────────────────────────────────────────────┘
         ▲ shm_attach                          ▲ shm_attach
  ┌──────┴────────────────┐            ┌───────┴───────────┐
  │ ./bin/klient          │            │ ./bin/admin       │
  │ wkłada do in_q/out_q  │            │ osobny program    │
  │ --burst: N × fork()   │            │ (ocena 4)         │
  └───────────────────────┘            └───────────────────┘
```

| Proces | Plik | Funkcja | Rola | Producent / konsument |
|---|---|---|---|---|
| P0 | `src/parking.c` | `main` | tworzy pamięć i semafory, `fork` ×4, czeka na Ctrl+C, sprząta | – |
| Bramka wjazdowa 1 | `src/gate.c` | `gate_loop(sh, 0)` | pobiera z `in_q`, wpuszcza / odrzuca | konsument żądań, producent zdarzeń |
| Bramka wjazdowa 2 | `src/gate.c` | `gate_loop(sh, 1)` | jak wyżej, ta sama kolejka `in_q` | konsument żądań, producent zdarzeń |
| Bramka wyjazdowa | `src/gate.c` | `gate_loop(sh, 2)` | pobiera z `out_q`, usuwa auto z listy | konsument żądań, producent zdarzeń |
| Kontroler | `src/controller.c` | `controller_loop` | historia, ekran, niezmienniki | konsument zdarzeń |
| Klient | `src/klient.c` | `main`, `request`, `burst` | jedno żądanie albo odczyt stanu | producent żądań |
| Admin | `src/admin.c` | `main`, `show_*` | podgląd i zmiany stanu | – |

---

## 3. Mapa pamięci współdzielonej (`shared_t` w `include/common.h`)

| Pole | Co oznacza | Kto zapisuje | Kto czyta | Semafor |
|---|---|---|---|---|
| `capacity` | pojemność parkingu (1..50, domyślnie 10) | P0 (start), admin `pojemnosc` | bramki, kontroler, klient, admin | `parking_mutex` |
| `occupied` | liczba zajętych miejsc | bramki | kontroler, klient `stan`, admin | `parking_mutex` |
| `plates[50][12]` | lista zaparkowanych aut, `""` = wolna pozycja | bramki | bramki (duplikaty), kontroler (liczenie), admin `stan` | `parking_mutex` |
| `gates[i].state` | `AKTYWNA` / `ZABLOKOWANA` | admin `blokuj/odblokuj` | bramka `i`, kontroler, admin | `parking_mutex` |
| `gates[i].served` | liczba obsłużonych żądań | bramka `i` | kontroler, admin `procesy` | `parking_mutex` |
| `gates[i].pid` | PID procesu bramki | proces bramki (raz, zaraz po `fork`, w `parking.c`) | admin `procesy` | zapis jednorazowy przed pętlą |
| `parking_mutex` | blokada stanu parkingu (wartość 1); wyłączana przez `NO_LOCK` | – | – | – |
| `admitted` | ile aut wpuszczono od startu | bramki wjazdowe | kontroler (niezmiennik) | `stats_mutex` |
| `departed` | ile aut wypuściło od startu | bramka wyjazdowa | kontroler (niezmiennik) | `stats_mutex` |
| `events` | liczba zarejestrowanych zdarzeń | kontroler | kontroler, admin | `stats_mutex` |
| `history[20]` | bufor cykliczny ostatnich 20 zdarzeń | kontroler | kontroler (ekran), admin `historia` | `stats_mutex` |
| `hist_count` | ile wpisów historii jest ważnych (0..20) | kontroler | kontroler, admin | `stats_mutex` |
| `ctrl_state` | `AKTYWNY` / `BŁĄD` | kontroler | kontroler, admin `procesy` | `stats_mutex` |
| `ctrl_pid` | PID kontrolera | proces kontrolera (raz, zaraz po `fork`, w `parking.c`) | admin `procesy` | zapis jednorazowy przed pętlą |
| `stats_mutex` | blokada liczników i historii (wartość 1); nigdy nie wyłączana | – | – | – |
| `in_q.buf/head/tail` | kolejka żądań wjazdu (16) | klient (`tail`), bramki 1 i 2 (`head`) | j.w. | `in_q.mutex` |
| `in_q.empty` / `in_q.full` | wolne miejsca (16) / czekające żądania (0) | klient / bramki | – | – |
| `out_q.*` | kolejka żądań wyjazdu (16), te same 3 semafory | klient, bramka wyjazdowa | j.w. | `out_q.mutex` |
| `ev_q.*` | bufor zdarzeń bramki → kontroler (20), `empty` = 20, `full` = 0 | bramki (`tail`), kontroler (`head`) | j.w. | `ev_q.mutex` |
| `replies[32]` | slot odpowiedzi: status, powód, bramka, wolne po operacji | klient (`OCZEKUJE`), bramka (`W TRAKCIE`, wynik) | klient | kolejność wyznacza `reply_ready[i]` |
| `slot_used[32]` | czy slot jest zajęty przez klienta | klient | klient | `slots_mutex` |
| `reply_ready[32]` | budzi klienta w slocie `i` (wartość 0) | bramka (`post`) | klient (`wait`) | – |
| `slots` | ilu klientów jeszcze może czekać (32) | klient | klient | – |
| `slots_mutex` | blokada tablicy `slot_used` (1) | – | – | – |

Wolnych miejsc i stanu `PEŁNY`/`DOSTĘPNY` **nie przechowujemy**: wyliczają je `free_spots()` i `park_state_str()` w `common.h`. Każde dodatkowe pole mogłoby się rozsynchronizować z licznikiem.

---

## 4. Droga żądania krok po kroku

### Wjazd: `./bin/klient wjazd SZ12345`

Stan początkowy: parking pusty, obie bramki wjazdowe śpią w `req_pop` na `in_q.full = 0`.

| # | Kto | Gdzie | Co się dzieje | Semafory po kroku |
|---|---|---|---|---|
| 1 | klient | `klient.c:main` → `shm.c:shm_attach` | `shm_open` bez `O_CREAT` + `mmap`; jeśli parking nie działa, komunikat i koniec | – |
| 2 | klient | `shm.c:send_request` | `snprintf` przycina numer do 11 znaków | – |
| 3 | klient | `send_request` | `sem_wait(slots)`: rezerwuje prawo do slotu | `slots` 32 → 31 |
| 4 | klient | `send_request` | pod `slots_mutex` szuka wolnego `slot_used[i]`, ustawia 1 | `slots_mutex` 1 → 0 → 1 |
| 5 | klient | `send_request` | `replies[slot].status = OCZEKUJE` | – |
| 6 | klient | `shm.c:req_push` | `sem_wait(in_q.empty)`, `sem_wait(in_q.mutex)`, zapis w `buf[tail]`, `tail++`, `sem_post(mutex)`, `sem_post(in_q.full)` | `empty` 16 → 15, `full` 0 → 1 |
| 7 | klient | `send_request` | `sem_wait(reply_ready[slot])`: **klient zasypia** | `reply_ready[slot]` = 0, klient śpi |
| 8 | bramka 1 | `gate.c:gate_loop` → `shm.c:req_pop` | budzi się na `in_q.full`, pod `in_q.mutex` czyta `buf[head]`, `head++`, `sem_post(in_q.empty)` | `full` 1 → 0, `empty` 15 → 16 |
| 9 | bramka 1 | `gate_loop` | `replies[slot].status = W TRAKCIE` | – |
| 10 | bramka 1 | `gate_loop` | `PARKING_LOCK`: wejście do sekcji krytycznej | `parking_mutex` 1 → 0 |
| 11 | bramka 1 | `gate_loop` | odczyt `occupied`, szukanie SZ12345 na liście i pierwszej wolnej pozycji; decyzja: nie ma go, jest miejsce, więc `RJ_NONE` | – |
| 12 | bramka 1 | `gate_loop` | `usleep(RACE_DELAY_US)` (2 ms): okno wyścigu, ale blokada jest zajęta, więc bramka 2 czeka | – |
| 13 | bramka 1 | `gate_loop` | zapis `plates[0] = "SZ12345"`, `occupied = 1`; pod `stats_mutex`: `admitted++` | `stats_mutex` 1 → 0 → 1 |
| 14 | bramka 1 | `gate_loop` | `served++`, `free_after = 9`, `PARKING_UNLOCK` | `parking_mutex` 0 → 1 |
| 15 | bramka 1 | `gate_loop` | wpisuje wynik do `replies[slot]` (`ZREALIZOWANE`, bramka 1, wolne 9), `sem_post(reply_ready[slot])` | `reply_ready[slot]` 0 → 1 |
| 16 | klient | `send_request` | budzi się (`reply_ready` 1 → 0), kopiuje odpowiedź, zwalnia slot pod `slots_mutex`, `sem_post(slots)` | `slots` 31 → 32 |
| 17 | klient | `klient.c:request` | wypisuje `ZREALIZOWANE: SZ12345 wjechał (bramka 1), wolne miejsca: 9/10`, kod wyjścia 1 | – |
| 18 | bramka 1 | `gate_loop` → `shm.c:ev_push` | **po** zwolnieniu `parking_mutex` wkłada zdarzenie `WJAZD SZ12345 bramka 1` do `ev_q` | `ev_q.empty` 20 → 19, `ev_q.full` 0 → 1 |
| 19 | kontroler | `controller.c:controller_loop` → `ev_try_pop` | przy najbliższym obiegu (≤ 0,5 s) odbiera zdarzenie i dopisuje je do `history` pod `stats_mutex`, `events++` | `ev_q.full` 1 → 0 |
| 20 | kontroler | `controller_loop` | pod `parking_mutex` + `stats_mutex` sprawdza niezmienniki (1 == 1 == 1 − 0) i rysuje ekran | – |

### Wyjazd: `./bin/klient wyjazd SZ12345`

Te same kroki, ale żądanie idzie do `out_q`, a obsługuje je bramka wyjazdowa (`gate_loop(sh, 2)`). W sekcji krytycznej bramka szuka numeru na liście: jeśli go znajdzie, czyści pozycję (`plates[i][0] = '\0'`), robi `occupied − 1` i `departed++`; jeśli nie, odpowiada `ODRZUCONE` z powodem `BRAK AUTA NA PARKINGU`.

### Stan: `./bin/klient stan`

Bez kolejki i bez bramki: klient dołącza do pamięci i pod `PARKING_LOCK` czyta `occupied`, `capacity` oraz wylicza wolne miejsca i stan. Blokada gwarantuje, że trzy liczby pochodzą z tej samej chwili.

### Komendy admina

| Komenda | Co robi | Blokady |
|---|---|---|
| `admin stan` | liczby + lista `plates[]` | `parking_mutex` |
| `admin historia` | wpisy z `history` od najstarszego | `stats_mutex` |
| `admin procesy` | PID, licznik, stan bramek + stan kontrolera | `parking_mutex` → `stats_mutex` |
| `admin blokuj N` / `odblokuj N` | `gates[N-1].state = ZABLOKOWANA / AKTYWNA`; bramka czyta stan na początku każdego obiegu pętli | `parking_mutex` |
| `admin pojemnosc N` | `capacity = N`; zmniejszenie poniżej `occupied` jest dozwolone (`free_spots` zwraca wtedy 0, stan `PEŁNY`) | `parking_mutex` |

---

## 5. Kontroler i niezmienniki

Kontroler co 0,5 s:
1. odbiera wszystkie zdarzenia z `ev_q` (`ev_try_pop` nie blokuje) i dopisuje je do historii,
2. pod `parking_mutex` + `stats_mutex` kopiuje dane i sprawdza dwa niezmienniki:
   - `occupied == liczba niepustych pozycji plates[]`,
   - `occupied == admitted − departed`,
3. rysuje ekran z lokalnej kopii, już bez blokad.

**Dlaczego dwa niezależne liczniki?** `occupied` to licznik, z którego bramki korzystają przy decyzjach, i to właśnie on psuje się przy wyścigu. `admitted`/`departed` to „druga księgowość”: zwiększane osobno, pod osobnym semaforem. Gdy w wersji `NO_LOCK` dwie bramki zgubią sobie zwiększenie `occupied` (lost update), `admitted` i tak policzy oba wjazdy i rozbieżność wyjdzie na jaw. Lista `plates[]` z kolei wykrywa nadpisanie numeru, a sprawdzenie listy w połączeniu z licznikiem wykrywa obie sytuacje.

**Dlaczego osobny `stats_mutex`, którego `NO_LOCK` nie wyłącza?** Gdyby liczniki kontrolne były chronione tą samą blokadą co parking, wyłączenie jej zepsułoby też liczniki i kontroler nie miałby z czym porównać. Osobny, zawsze działający semafor daje wiarygodny punkt odniesienia.

**Dlaczego w wersji normalnej nie ma fałszywych alarmów?** Bramka zmienia `occupied`, `plates[]` i (pod `stats_mutex`) `admitted`/`departed` w **jednej** sekcji `parking_mutex`. Kontroler czyta je pod obiema blokadami, więc zawsze widzi stan sprzed operacji albo po niej, nigdy z połowy. Sprawdzone testem: 3 rundy po 24 równoległe wjazdy i wyjazdy + `--burst 30` = 102 zdarzenia, kontroler `AKTYWNY`, `Kontrola spójności: OK`.

**Dlaczego BŁĄD jest trwały?** Wyścig może trwać ułamek sekundy. Gdyby stan wracał do OK, błąd mógłby zniknąć z ekranu, zanim ktoś go zobaczy. Opis pierwszej niezgodności zostaje na ekranie.

---

## 6. Demonstracja data race na żywo

| Krok | Polecenie | Co pokazać | Co powiedzieć |
|---|---|---|---|
| 1 | `make clean && make`, terminal 1: `./bin/parking` | pusty ekran, `Kontrola spójności: OK` | „To wersja z semaforami.” |
| 2 | terminal 2: `./bin/klient --burst 30` | `Wpuszczone: 10, odrzucone: 20` | „30 procesów naraz walczy o 10 miejsc. Wpuszczonych dokładnie 10, bo sprawdzenie i zapis są w jednej sekcji krytycznej.” |
| 3 | ekran kontrolera | `Zajęte: 10/10`, `AKTYWNY`, `OK`, obie bramki wjazdowe mają obsłużone żądania (np. 20 i 10) | „Obie bramki pracowały równolegle na tej samej kolejce, a dane są spójne.” |
| 4 | terminal 1: Ctrl+C; `make nolock`; `./bin/parking` | w wyjściu `make` jest `-DNO_LOCK` | „Teraz `PARKING_LOCK` to pusta instrukcja. Kolejki dalej są chronione, żeby żadne żądanie nie zginęło.” |
| 5 | `./bin/klient --burst 30` | `Wpuszczone: 20, odrzucone: 10` (liczba się zmienia, ale zawsze > 10) | „Na 10 miejscach wpuściliśmy 20 aut. Bramki czytały ten sam licznik i tę samą wolną pozycję.” |
| 6 | ekran kontrolera | `BŁĄD`, linia z niezgodnością | „Kontroler to wykrył: licznik mówi 10, a wpuszczonych minus wypuszczonych jest 20.” |
| 7 | `./bin/admin stan` | 10 numerów, brakuje m.in. TEST001 | „Numery części aut zostały nadpisane: te auta stoją, ale system o nich nie wie.” |
| 8 | Ctrl+C, `make clean && make` | – | „Wracamy do wersji poprawnej.” |

**Prawdziwe wyjścia.** Wersja z blokadą:

```
$ ./bin/klient --burst 30
Wpuszczone: 10, odrzucone: 20
$ ./bin/klient stan
Zajęte: 10/10, wolne: 0, stan: PEŁNY

 PARKING                                    14:28:18
 Zajęte: 10/10   Wolne: 0   Stan: PEŁNY
 Bramka wjazdowa 1:  AKTYWNA  (obsłużono 20)
 Bramka wjazdowa 2:  AKTYWNA  (obsłużono 10)
 Bramka wyjazdowa:   AKTYWNA  (obsłużono 0)
 Kontroler:          AKTYWNY   Kontrola spójności: OK
 ──────────────────────────────────────────────
 14:28:17  ODMOWA  TEST023     bramka 2 (PARKING PEŁNY)
 ...
 14:28:17  ODMOWA  TEST030     bramka 2 (PARKING PEŁNY)
```

Wersja `NO_LOCK`:

```
$ ./bin/klient --burst 30
Wpuszczone: 20, odrzucone: 10
$ ./bin/klient stan
Zajęte: 10/10, wolne: 0, stan: PEŁNY

 PARKING                                    14:28:26
 Zajęte: 10/10   Wolne: 0   Stan: PEŁNY
 Bramka wjazdowa 1:  AKTYWNA  (obsłużono 15)
 Bramka wjazdowa 2:  AKTYWNA  (obsłużono 15)
 Bramka wyjazdowa:   AKTYWNA  (obsłużono 0)
 Kontroler:          BŁĄD   Kontrola spójności: BŁĄD
 BŁĄD: zajęte=10, aut na liście=10, wpuszczone-wypuszczone=20
 ──────────────────────────────────────────────
 14:28:26  ODMOWA  TEST024     bramka 1 (PARKING PEŁNY)
 ...

$ ./bin/admin stan
Zajęte: 10/10, wolne: 0, pojemność: 10, stan: PEŁNY
Zaparkowane samochody:
  1. TEST002
  2. TEST004
  3. TEST006
  4. TEST008
  5. TEST010
  6. TEST012
  7. TEST013
  8. TEST016
  9. TEST018
 10. TEST020
$ ./bin/admin procesy
...
Kontroler          PID 32542   zdarzeń   30    BŁĄD
```

Jak czytać ten wynik (interpretacja; dokładny przebieg zależy od planisty i zmienia się między uruchomieniami): bramki pracowały niemal w parach. Obie odczytywały ten sam licznik (np. 0) i tę samą wolną pozycję (np. 0), czekały 2 ms i zapisywały: jedna `TEST001` na pozycję 0, druga `TEST002` na tę samą pozycję, obie `occupied = 1`. Stąd 20 wpuszczonych przy liczniku 10, a na liście zostały głównie numery parzyste, czyli te zapisane jako drugie. Niezmiennik `zajęte == lista` tu przechodzi (10 = 10), bo licznik i lista zepsuły się tak samo. Błąd wykrywa dopiero niezależny licznik `admitted`. To dobry argument, po co są dwa niezmienniki.

---

## 7. Przewodnik po plikach

### `include/common.h`
- **Zawartość:** stałe (`MAX_SPOTS`, `QSIZE`, `RACE_DELAY_US`…), typy wyliczeniowe stanów, struktury `request_t`, `reply_t`, `event_t`, `gate_t`, kolejki, `shared_t`, makra `PARKING_LOCK/UNLOCK`, pomocnicze `free_spots`, `park_state_str`, `reason_str`, `ev_str`, `fmt_time`, prototypy.
- **Na co zwrócić uwagę:** komentarz przy każdym polu `shared_t` (kto pisze, kto czyta, jaki semafor) i `#ifdef NO_LOCK`.
- **Jak to powiedzieć:** „Cały stan systemu to jedna struktura, która leży w pamięci współdzielonej. Pola są pogrupowane według semafora, który je chroni. Makro `PARKING_LOCK` pozwala jednym przełącznikiem kompilacji wyłączyć blokadę i pokazać wyścig.”

### `src/shm.c`
- **Zawartość:** `shm_create`, `shm_attach`, `shm_destroy`, `req_push/req_pop`, `ev_push/ev_try_pop`, `print_event`, `send_request`.
- **Na co zwrócić uwagę:** `sem_init(..., 1, ...)` (pshared), kolejność `empty` → `mutex`, `sem_trywait` w kontrolerze, cała droga klienta w `send_request`.
- **Jak to powiedzieć:** „To wspólna biblioteka wszystkich programów. Kolejki to klasyczny producent–konsument na trzech semaforach. Klient rezerwuje slot odpowiedzi, wkłada żądanie i śpi na swoim semaforze, aż bramka go obudzi.”

### `src/parking.c`
- **Zawartość:** `main` P0, handler `on_sigint`.
- **Na co zwrócić uwagę:** `fork()` w pętli i `exit(0)` po pętli dziecka, `signal(SIGINT, SIG_DFL)` w dziecku, `pause()`, kolejność sprzątania (`kill` → `waitpid` → `shm_destroy`).
- **Jak to powiedzieć:** „P0 tworzy pamięć i cztery procesy, potem śpi. Po Ctrl+C handler ustawia tylko flagę, a P0 kończy dzieci, odbiera ich status, żeby nie było zombie, i dopiero wtedy usuwa semafory i pamięć.”

### `src/gate.c`
- **Zawartość:** `gate_loop`, wspólna dla trzech bramek (różnią się `id` i kolejką).
- **Na co zwrócić uwagę:** sekcja krytyczna od `PARKING_LOCK` do `PARKING_UNLOCK`; odczyt `occ` przed `usleep`, zapis po; zdarzenie wysyłane po zwolnieniu blokady.
- **Jak to powiedzieć:** „To serce projektu. Sprawdzenie, czy jest miejsce i czy auta już nie ma, oraz wpisanie auta są w jednej sekcji krytycznej. Celowo czekamy 2 ms między sprawdzeniem a zapisem, żeby wyścig był widoczny, kiedy blokadę wyłączymy.”

### `src/controller.c`
- **Zawartość:** `controller_loop`, `put` (kolory).
- **Na co zwrócić uwagę:** spójny odczyt pod dwiema blokadami w ustalonej kolejności, trwały `CTRL_ERROR`, rysowanie z kopii poza blokadą, `fflush`.
- **Jak to powiedzieć:** „Kontroler odbiera zdarzenia, prowadzi historię i co pół sekundy sprawdza dwa niezmienniki. Jeśli któryś jest złamany, przechodzi w BŁĄD i pokazuje rozbieżność.”

### `src/klient.c`
- **Zawartość:** `request`, `burst`, `main`.
- **Na co zwrócić uwagę:** kod wyjścia 1/0 jako sposób przekazania wyniku do rodzica, `waitpid` + `WEXITSTATUS` w `burst`.
- **Jak to powiedzieć:** „Klient to producent żądań. Tryb `--burst` tworzy N procesów naraz, a wynik każdego odczytujemy z jego kodu wyjścia.”

### `src/admin.c`
- **Zawartość:** `show_state`, `show_history`, `show_procs`, `main` (blokuj, odblokuj, pojemnosc).
- **Na co zwrócić uwagę:** każda zmiana pod `parking_mutex`, historia pod `stats_mutex`.
- **Jak to powiedzieć:** „Admin to osobny program na tej samej pamięci. Zmienia tylko pola chronione blokadą parkingu, więc nie psuje pracy bramek.”

---

## 8. Scenariusz prezentacji (ok. 10 minut)

Przygotowanie: trzy terminale w `parking/`, wcześniej `make clean && make`.

| # | Kto | Czas | Polecenia / co pokazać |
|---|---|---|---|
| 1 | A | 0:30 | Projekt w 3 zdaniach (sekcja 1), mapa procesów (sekcja 2). |
| 2 | A | 1:00 | Terminal 1: `./bin/parking`. Terminal 2: `pstree -p $(pgrep -o -x parking)`, czyli P0 + 4 dzieci; `ls -l /dev/shm/parking_shm`. |
| 3 | A | 1:30 | `./bin/klient wjazd SZ12345`, `./bin/klient wjazd SZ12345` (duplikat), `./bin/klient wyjazd PO55555`, `./bin/klient stan`. Pokazać zdarzenia na ekranie kontrolera. |
| 4 | B | 1:00 | `include/common.h`: struktura `shared_t`, pola i semafory. `src/shm.c`: `req_push` (dlaczego `empty` przed `mutex`). |
| 5 | B | 2:00 | Demonstracja wyścigu (sekcja 6): `--burst 30` z blokadą (10, OK), `make nolock` (20, BŁĄD, `admin stan`), powrót `make clean && make`. |
| 6 | C | 1:00 | `src/gate.c`: sekcja krytyczna, okno `RACE_DELAY_US`, zdarzenie po zwolnieniu blokady. |
| 7 | C | 1:30 | Admin: `admin blokuj 1`, kilka wjazdów (obsługuje bramka 2), `admin procesy`, `admin pojemnosc 3`, `klient wjazd` → PARKING PEŁNY, `admin historia`. |
| 8 | A | 0:30 | Ctrl+C → `Parking zamknięty, pamięć usunięta.`, `ls /dev/shm/parking_shm` (brak), `ps -ef \| grep [d]efunct` (brak). |
| 9 | wszyscy | 1:00 | Pytania. |

---

## 9. Pytania na obronę z odpowiedziami

1. **Czym jest data race i gdzie występuje w projekcie?**
   To równoczesny dostęp kilku procesów do tych samych danych, z co najmniej jednym zapisem i bez synchronizacji. U nas w trzech miejscach: dwie bramki wjazdowe i ostatnie wolne miejsce; wjazd i wyjazd naraz (utracona aktualizacja licznika); dwie bramki czytające `head` wspólnej kolejki.

2. **Czym różni się mutex od semafora?**
   Mutex ma właściciela i tylko on go odblokowuje; służy wyłącznie do wzajemnego wykluczania. Semafor to licznik bez właściciela: `sem_post` może zrobić dowolny proces. Dlatego nadaje się też do sygnalizacji (`reply_ready`) i liczenia zasobów (`slots`, `empty`, `full`). Nasze „mutexy” to semafory z wartością początkową 1.

3. **Po co trzy semafory w kolejce?**
   `empty` liczy wolne miejsca (producent czeka, gdy kolejka jest pełna), `full` liczy żądania (bramka śpi, gdy kolejka jest pusta), a `mutex` chroni `head`/`tail`, żeby dwie bramki nie wzięły tego samego żądania, a dwóch klientów nie zapisało w to samo miejsce.

4. **Dlaczego semafory są w pamięci współdzielonej?**
   Bo po `fork()` zwykła zmienna jest kopiowana i każdy proces miałby swój semafor. Semafor musi być jeden, wspólny, i stąd `sem_init(&s, 1, ...)` z `pshared = 1` w obszarze `MAP_SHARED`.

5. **Co robi `fork()` i co dostaje dziecko?**
   Tworzy kopię procesu. Dziecko dostaje kopię pamięci (copy-on-write), deskryptorów i obsługi sygnałów, a `fork()` zwraca w nim 0 (w rodzicu PID dziecka). Mapowanie `MAP_SHARED` pozostaje wspólne, więc wskaźnik `sh` w dziecku wskazuje na tę samą pamięć.

6. **Co to zombie i jak mu zapobiegamy?**
   Zombie to zakończony proces, którego kod wyjścia nie został odebrany przez rodzica. P0 robi `waitpid` każdego z 4 dzieci, a klient w trybie `--burst` każdego z N dzieci. `ps -ef | grep [d]efunct` nic nie pokazuje.

7. **Co się stanie, jeśli proces padnie, trzymając semafor?**
   Semafor zostanie zajęty na zawsze, a pozostałe procesy zawisną na `sem_wait`. Nienazwane semafory POSIX nie wykrywają śmierci właściciela. Rozwiązaniem byłby `pthread_mutex` z atrybutami `PTHREAD_PROCESS_SHARED` i `PTHREAD_MUTEX_ROBUST` (zwraca `EOWNERDEAD`) albo `sem_timedwait` z timeoutem. W projekcie pomijamy to dla prostoty; Ctrl+C i tak sprząta cały system.

8. **Dlaczego sprawdzenie i zapis są w jednej sekcji krytycznej?**
   Bo inaczej między sprawdzeniem „jest wolne miejsce” a zapisem „zajmuję je” druga bramka może zrobić to samo (check-then-act). Osobne blokowanie odczytu i zapisu niczego nie daje: każdy dostęp z osobna jest bezpieczny, ale decyzja opiera się na nieaktualnych danych.

9. **Po co `RACE_DELAY_US`?**
   Sekcja krytyczna trwa normalnie mikrosekundy, więc szansa, że dwie bramki trafią w nią naraz, jest znikoma i wyścig byłby niewidoczny. 2 ms między sprawdzeniem a zapisem sztucznie poszerzają okno, dzięki czemu w `NO_LOCK` wyścig pojawia się za każdym razem. W wersji z blokadą opóźnienie niczego nie psuje, tylko spowalnia bramkę.

10. **Dlaczego `NO_LOCK` nie wyłącza blokad kolejek?**
    Chcemy pokazać jeden konkretny wyścig, o miejsca parkingowe. Bez blokad kolejek żądania by ginęły lub były dublowane, klienci zawieszaliby się na swoich slotach i demonstracja by się nie udała. `stats_mutex` też działa, żeby kontroler miał wiarygodne liczniki do wykrycia błędu.

11. **Jak kontroler wykrywa błąd?**
    Sprawdza dwa niezmienniki: `zajęte == liczba aut na liście` oraz `zajęte == wpuszczone − wypuszczone`. Liczniki `admitted`/`departed` są chronione osobnym semaforem, więc nawet bez blokady parkingu są poprawne. W demo `NO_LOCK`: `zajęte=10`, `wpuszczone-wypuszczone=20`, więc BŁĄD.

12. **Dlaczego bramka wysyła zdarzenie po zwolnieniu blokady parkingu?**
    Żeby nie było zakleszczenia. Gdy bufor zdarzeń jest pełny, `ev_push` czeka, aż kontroler go opróżni. Gdyby bramka czekała, trzymając `parking_mutex`, a kontroler czekał na `parking_mutex`, by sprawdzić niezmienniki, oba stałyby w miejscu.

13. **Dlaczego procesy, a nie wątki?**
    Takie było założenie projektu (procesy, `fork`, pamięć współdzielona). Procesy są od siebie odizolowane: błąd w jednym nie psuje pamięci prywatnej drugiego, a współdzielone jest tylko to, co jawnie włożymy do `shared_t`. Klient i admin to i tak osobne programy, więc pamięć współdzielona między procesami była potrzebna w każdym przypadku.

14. **Co jeśli obie bramki wjazdowe są zablokowane?**
    Bramki nie pobierają żądań, więc żądania czekają w kolejce `in_q`, a klienci śpią na `reply_ready`. Po odblokowaniu bramka pobiera żądanie i klient dostaje odpowiedź (scenariusz 6 w README). Znane uproszczenie: bramka, która w chwili blokady już spała w `req_pop`, obsłuży jeszcze jedno żądanie.

15. **Dlaczego wolne miejsca i stan PEŁNY nie są przechowywane?**
    Bo dałoby się je wyliczyć z `capacity` i `occupied`. Każde dodatkowe pole trzeba by aktualizować razem z licznikiem i mogłoby się z nim rozsynchronizować. Wyliczamy je w `free_spots()` i `park_state_str()`.

---

## 10. Zgodność z dokumentem Etapu I

Tabela pokazuje, gdzie w kodzie znajduje się każdy aktor i obiekt z [`ETAP1.txt`](ETAP1.txt).

### Aktorzy

| Aktor / wartości z Etapu I | Gdzie w kodzie |
|---|---|
| kierowca przy bramce wjazdowej: `WJAZD`, numer 1..11 znaków | `./bin/klient wjazd <nr>`; `src/klient.c:main` → `shm.c:send_request(REQ_IN)`; `request_t.plate[PLATE_LEN=12]`, przycięcie `snprintf` |
| kierowca przy bramce wyjazdowej: `WYJAZD`, numer | `./bin/klient wyjazd <nr>`; `send_request(REQ_OUT)` → kolejka `out_q` |
| kierowca – zapytanie `STAN`: zajęte, wolne [0..50], `DOSTĘPNY`/`PEŁNY` | `./bin/klient stan`; `klient.c:main` (pod `PARKING_LOCK`), `common.h:free_spots`, `park_state_str` |
| bramka wjazdowa 1 i 2 – informacja zwrotna: `ZREALIZOWANE`/`ODRZUCONE`, powód `PARKING PEŁNY`/`AUTO JUŻ NA PARKINGU`, numer bramki {1, 2}, wolne po operacji | `reply_t` (`status`, `reason`, `gate`, `free_after`); wypełnia `gate.c:gate_loop`, wypisuje `klient.c:request`; teksty `common.h:reason_str` |
| bramka wyjazdowa – informacja zwrotna: wynik, powód `BRAK AUTA NA PARKINGU`, wolne po operacji | jak wyżej, `gate_loop(sh, 2)`, `RJ_NOT_FOUND` |
| bramki – zdarzenia dla kontrolera: `WJAZD`/`WYJAZD`/`ODMOWA`, numer, bramka {1, 2, 3}, czas `HH:MM:SS` | `event_t`; tworzy `gate.c:gate_loop` → `shm.c:ev_push`; wypisuje `shm.c:print_event` (`common.h:ev_str`, `fmt_time` z formatem `%H:%M:%S`) |
| kontroler – wynik kontroli spójności `{OK, BŁĄD}` | `controller.c:controller_loop`, linia `Kontrola spójności: OK` / `BŁĄD` + `BŁĄD: zajęte=…` |
| operator – `shutdown` | Ctrl+C w terminalu `./bin/parking` (lub `kill -INT <PID>`); `parking.c:on_sigint` → sprzątanie w `main` |
| administrator – zablokowanie / odblokowanie bramki {1, 2, 3} | `./bin/admin blokuj|odblokuj <1-3>`; `admin.c:main`, `gates[i].state` |
| administrator – zmiana pojemności [1..50] | `./bin/admin pojemnosc <N>`; `admin.c:main`, `capacity` |
| administrator – podgląd `STAN`, `HISTORIA`, `PROCESY` | `./bin/admin stan|historia|procesy`; `admin.c:show_state`, `show_history`, `show_procs` |

### Obiekty

| Obiekt / wartości z Etapu I | Gdzie w kodzie |
|---|---|
| parking – pojemność [1..50] (domyślnie 10) | `shared_t.capacity`, `DEFAULT_CAPACITY 10`, `MAX_SPOTS 50`; ustawia `shm.c:shm_create` |
| parking – liczba zajętych [0..50], wolnych [0..pojemność], stan `DOSTĘPNY`/`PEŁNY` | `shared_t.occupied`; wolne i stan wyliczane: `common.h:free_spots`, `park_state_str` |
| parking – lista zaparkowanych [0..50] numerów | `shared_t.plates[MAX_SPOTS][PLATE_LEN]` |
| bramka wjazdowa nr 1 / nr 2 / wyjazdowa – stany `AKTYWNA`/`ZABLOKOWANA`, liczba obsłużonych [0..∞) | `shared_t.gates[0..2]` (`gate_t`: `state` = `GATE_ACTIVE`/`GATE_BLOCKED`, `served`, `pid`); procesy `gate.c:gate_loop(sh, 0|1|2)` |
| kontroler parkingu – stany `AKTYWNY`/`BŁĄD` | `shared_t.ctrl_state` (`CTRL_ACTIVE`/`CTRL_ERROR`), proces `controller.c:controller_loop` |
| kontroler – liczba zarejestrowanych zdarzeń [0..∞) | `shared_t.events` |
| kontroler – historia ostatnich zdarzeń [0..20] | `shared_t.history[HISTORY=20]`, `hist_count` (bufor cykliczny) |
| kolejka żądań wjazdu [0..16] | `shared_t.in_q` (`req_queue_t`, `QSIZE 16`), `shm.c:req_push/req_pop` |
| kolejka żądań wyjazdu [0..16] | `shared_t.out_q` |
| żądanie – stany `OCZEKUJE`, `W TRAKCIE`, `ZREALIZOWANE`, `ODRZUCONE` | `req_status_t` w `replies[slot].status`: `ST_WAITING` (`shm.c:send_request`), `ST_IN_PROGRESS` (`gate.c` po `req_pop`), `ST_DONE` / `ST_REJECTED` (`gate.c`) |

### Elementy dodane ponad Etap I (wynikają z realizacji)

| Element | Po co |
|---|---|
| bufor zdarzeń `ev_q` (20) | kanał producent–konsument bramki → kontroler |
| sloty odpowiedzi `replies`, `slot_used`, `reply_ready`, `slots` | żeby klient dostał odpowiedź właśnie na swoje żądanie |
| liczniki `admitted`, `departed` + `stats_mutex` | niezależna kontrola spójności (niezmiennik) |
| `klient --burst N`, `make nolock` | demonstracja data race |
