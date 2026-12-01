# Inteligentny system zarządzania parkingiem

**Autorzy:** Filip Wojno, Kacper Zawada, Alan Mniedlo
**Identyfikator grupy:** `__________`
**Dokument z Etapu I:** [`docs/ETAP1.txt`](docs/ETAP1.txt) (źródło prawdy), rozszerzony opis: [`docs/OPIS_PROJEKTU.md`](docs/OPIS_PROJEKTU.md)

System sterujący parkingiem o ograniczonej liczbie miejsc, napisany w C jako zbiór procesów Linuksa. Program główny (P0) tworzy pamięć współdzieloną i przez `fork()` uruchamia cztery procesy: dwie bramki wjazdowe, bramkę wyjazdową i kontroler. Bramki wjazdowe pracują jednocześnie na tym samym liczniku miejsc, więc dostęp do wspólnych danych synchronizują nienazwane semafory POSIX umieszczone w pamięci współdzielonej. Osobny program `klient` wysyła żądania wjazdu i wyjazdu (problem producent–konsument), a `admin` blokuje bramki, zmienia pojemność i pokazuje stan. Projekt pokazuje też na żywo data race (`make nolock`) i jego eliminację.

Dalsza lektura: [`docs/TEORIA.md`](docs/TEORIA.md) (teoria: semafor, data race, producent–konsument…) oraz [`docs/JAK_TO_DZIALA.md`](docs/JAK_TO_DZIALA.md) (jak działa ten projekt i jak go wytłumaczyć na obronie).

---

## 1. Spełnienie wymagań

| Wymaganie | Jak spełnione | Plik / funkcja |
|---|---|---|
| Pamięć współdzielona | Cały stan systemu to jedna struktura `shared_t` w obiekcie `/parking_shm` (`shm_open` + `ftruncate` + `mmap(MAP_SHARED)`). Klient i admin dołączają się do niej. | `include/common.h` (`shared_t`), `src/shm.c` (`shm_create`, `shm_attach`, `shm_destroy`) |
| Data race i jego eliminacja | 3 miejsca wyścigu (ostatnie miejsce, wjazd+wyjazd naraz, wspólna kolejka). Sprawdzenie i zapis stanu parkingu w **jednej** sekcji krytycznej pod `parking_mutex`, kolejki pod własnymi mutexami. Demonstracja: `make nolock` + `klient --burst 30`. | `src/gate.c` (`gate_loop`), `include/common.h` (`PARKING_LOCK`), `src/shm.c` (`req_pop`) |
| Przechowywane dane | Parking (pojemność, zajęte, lista aut), bramki (stan, obsłużone, PID), kontroler (stan, liczba zdarzeń, historia 20), liczniki `admitted`/`departed`, kolejki, sloty odpowiedzi. Wolne miejsca i stan PEŁNY/DOSTĘPNY są wyliczane. | `include/common.h` |
| Producent–konsument | Klient → bramki: kolejki żądań `in_q`, `out_q` (16 miejsc). Bramki → kontroler: bufor zdarzeń `ev_q` (20 miejsc). Klasyczne trzy semafory `empty`/`full`/`mutex`. | `src/shm.c` (`req_push`, `req_pop`, `ev_push`, `ev_try_pop`) |
| Procesy (`fork`) | P0 tworzy 4 dzieci; `klient --burst N` tworzy N procesów. Po zakończeniu `waitpid` każdego dziecka, więc nie zostają procesy zombie. | `src/parking.c` (`main`), `src/klient.c` (`burst`) |
| Sygnały i sprzątanie | Ctrl+C → flaga → `SIGTERM` do dzieci, `waitpid`, `sem_destroy`, `shm_unlink`. | `src/parking.c` |
| Panel administratora (ocena 4) | `admin stan/historia/procesy/blokuj/odblokuj/pojemnosc`, wszystkie zmiany pod `parking_mutex`. | `src/admin.c` |

## 2. Wymagania systemowe

- **Linux** albo **WSL** (Windows). Na macOS projekt nie zadziała: nienazwane semafory POSIX w pamięci współdzielonej (`sem_init` z `pshared = 1`) nie są tam obsługiwane.
- `gcc` i `make`.

```bash
sudo apt install build-essential     # Ubuntu / Debian / WSL
sudo dnf install gcc make            # Fedora
```

## 3. Kompilacja i uruchomienie krok po kroku

```bash
cd parking
make                # buduje bin/parking, bin/klient, bin/admin (bez ostrzeżeń)
```

Potrzebne są **trzy terminale** w katalogu `parking/`:

| Terminal | Polecenie | Co widać |
|---|---|---|
| 1 | `./bin/parking` | Ekran kontrolera odświeżany co 0,5 s (patrz niżej). Ctrl+C zamyka system. |
| 2 | `./bin/klient wjazd SZ12345` itd. | Wynik każdego żądania. |
| 3 | `./bin/admin stan` itd. | Panel administratora. |

Ekran kontrolera w terminalu 1 (prawdziwy zrzut, kolory ANSI pominięte):

```
 PARKING                                    14:31:40
 Zajęte: 1/10   Wolne: 9   Stan: DOSTĘPNY
 Bramka wjazdowa 1:  AKTYWNA  (obsłużono 1)
 Bramka wjazdowa 2:  ZABLOKOWANA  (obsłużono 1)
 Bramka wyjazdowa:   AKTYWNA  (obsłużono 1)
 Kontroler:          AKTYWNY   Kontrola spójności: OK
 ──────────────────────────────────────────────
 14:31:39  WJAZD   SZ12345     bramka 1
 14:31:39  WJAZD   ZS98765     bramka 2
 14:31:39  WYJAZD  ZS98765     bramka wyjazdowa
```

Po Ctrl+C w terminalu 1:

```
Parking zamknięty, pamięć usunięta.
```

Jeśli parking nie działa, klient i admin mówią to wprost:

```
$ ./bin/klient stan
Parking nie jest uruchomiony (najpierw ./bin/parking)
```

## 4. Użycie z przykładami

Wszystkie wyjścia poniżej pochodzą z prawdziwego uruchomienia.

### Klient

```
$ ./bin/klient
Użycie:
  ./bin/klient wjazd <nr>
  ./bin/klient wyjazd <nr>
  ./bin/klient stan
  ./bin/klient --burst <N>

$ ./bin/klient wjazd SZ12345
ZREALIZOWANE: SZ12345 wjechał (bramka 1), wolne miejsca: 9/10
$ ./bin/klient wjazd SZ12345
ODRZUCONE: SZ12345, powód: AUTO JUŻ NA PARKINGU (bramka 2), wolne miejsca: 9/10
$ ./bin/klient stan
Zajęte: 1/10, wolne: 9, stan: DOSTĘPNY
$ ./bin/klient wyjazd PO55555
ODRZUCONE: PO55555, powód: BRAK AUTA NA PARKINGU (bramka wyjazdowa), wolne miejsca: 9/10
$ ./bin/klient wyjazd SZ12345
ZREALIZOWANE: SZ12345 wyjechał (bramka wyjazdowa), wolne miejsca: 10/10
$ ./bin/klient --burst 30
Wpuszczone: 10, odrzucone: 20
```

Kod wyjścia `klient wjazd/wyjazd`: `1` = ZREALIZOWANE, `0` = ODRZUCONE (korzysta z tego `--burst`).
Numer rejestracyjny dłuższy niż 11 znaków jest przycinany do 11.

### Administrator

```
$ ./bin/admin
Użycie: ./bin/admin <komenda>
  stan | historia | procesy
  blokuj <1-3> | odblokuj <1-3>
  pojemnosc <1-50>

$ ./bin/admin stan
Zajęte: 5/10, wolne: 5, pojemność: 10, stan: DOSTĘPNY
Zaparkowane samochody:
  1. SZ11111
  2. SZ22222
  3. SZ33333
  4. WA11111
  5. WA22222

$ ./bin/admin historia
Historia (ostatnie 10 z 10 zdarzeń):
 14:30:33  WJAZD   SZ11111     bramka 1
 14:30:33  WJAZD   SZ22222     bramka 2
 ...
 14:30:42  ODMOWA  PO99999     bramka 2 (PARKING PEŁNY)
 14:30:42  WYJAZD  SZ11111     bramka wyjazdowa
 ...
 14:30:42  WJAZD   PO99999     bramka 1

$ ./bin/admin procesy
Bramka wjazdowa 1  PID 33256   obsłużono 2     AKTYWNA
Bramka wjazdowa 2  PID 33257   obsłużono 5     AKTYWNA
Bramka wyjazdowa   PID 33258   obsłużono 3     AKTYWNA
Kontroler          PID 33259   zdarzeń   10    AKTYWNY

$ ./bin/admin blokuj 2
Bramka wjazdowa 2: ZABLOKOWANA
$ ./bin/admin odblokuj 2
Bramka wjazdowa 2: AKTYWNA

$ ./bin/admin pojemnosc 3
Pojemność: 10 -> 3, zajęte: 5, wolne: 0, stan: PEŁNY
```

Bramki numerujemy jak w dokumencie Etapu I: `1`, `2` to bramki wjazdowe, `3` to wyjazdowa.

## 5. Jak testować (ręcznie)

Przed każdym scenariuszem uruchom w terminalu 1 świeży `./bin/parking` (Ctrl+C i ponownie), żeby parking był pusty. Każdy scenariusz ma układ: **cel → polecenia → oczekiwany wynik (prawdziwy) → co oznacza wynik niepoprawny**.

### Scenariusz 1: podstawowy wjazd, wyjazd, stan
- **Cel:** żądanie przechodzi drogą klient → kolejka → bramka → odpowiedź.
- **Polecenia:** `./bin/klient wjazd SZ12345`, `./bin/klient stan`, `./bin/klient wyjazd SZ12345`, `./bin/klient stan`
- **Oczekiwany wynik:**
  ```
  ZREALIZOWANE: SZ12345 wjechał (bramka 1), wolne miejsca: 9/10
  Zajęte: 1/10, wolne: 9, stan: DOSTĘPNY
  ZREALIZOWANE: SZ12345 wyjechał (bramka wyjazdowa), wolne miejsca: 10/10
  Zajęte: 0/10, wolne: 10, stan: DOSTĘPNY
  ```
- **Wynik niepoprawny:** klient wisi, czyli bramka nie pobiera żądań albo nie robi `sem_post(reply_ready)`; złe liczby oznaczają błąd w logice bramki.

### Scenariusz 2: duplikat wjazdu i wyjazd nieobecnego auta
- **Cel:** odrzucanie żądań niezgodnych ze stanem parkingu.
- **Polecenia:** `./bin/klient wjazd SZ12345` (dwa razy), `./bin/klient wyjazd PO55555`
- **Oczekiwany wynik:**
  ```
  ZREALIZOWANE: SZ12345 wjechał (bramka 1), wolne miejsca: 9/10
  ODRZUCONE: SZ12345, powód: AUTO JUŻ NA PARKINGU (bramka 2), wolne miejsca: 9/10
  ODRZUCONE: PO55555, powód: BRAK AUTA NA PARKINGU (bramka wyjazdowa), wolne miejsca: 9/10
  ```
- **Wynik niepoprawny:** drugi wjazd zrealizowany, czyli bramka nie przeszukuje listy `plates[]`.

### Scenariusz 3: zapełnienie parkingu
- **Cel:** 11. auto nie wjedzie na parking z 10 miejscami.
- **Polecenia:**
  ```bash
  for i in $(seq 1 10); do ./bin/klient wjazd AUTO$i; done
  ./bin/klient wjazd AUTO11
  ./bin/klient stan
  ```
- **Oczekiwany wynik:**
  ```
  ZREALIZOWANE: AUTO1 wjechał (bramka 1), wolne miejsca: 9/10
  ZREALIZOWANE: AUTO2 wjechał (bramka 2), wolne miejsca: 8/10
  ...
  ZREALIZOWANE: AUTO10 wjechał (bramka 2), wolne miejsca: 0/10
  ODRZUCONE: AUTO11, powód: PARKING PEŁNY (bramka 1), wolne miejsca: 0/10
  Zajęte: 10/10, wolne: 0, stan: PEŁNY
  ```
  Widać też, że żądania obsługują na zmianę obie bramki wjazdowe (wspólna kolejka).
- **Wynik niepoprawny:** AUTO11 wpuszczone, czyli brak sprawdzenia `occupied >= capacity`.

### Scenariusz 4: `--burst 30` w wersji z blokadą
- **Cel:** 30 procesów naraz walczy o 10 miejsc; semafory nie dopuszczają do przepełnienia.
- **Polecenia:** `./bin/klient --burst 30`, `./bin/klient stan`
- **Oczekiwany wynik:**
  ```
  Wpuszczone: 10, odrzucone: 20
  Zajęte: 10/10, wolne: 0, stan: PEŁNY
  ```
  Ekran kontrolera: `Kontroler: AKTYWNY   Kontrola spójności: OK`.
- **Wynik niepoprawny:** więcej niż 10 wpuszczonych albo `BŁĄD` oznacza, że sekcja krytyczna w `gate.c` nie obejmuje sprawdzenia i zapisu.

### Scenariusz 5: data race w wersji `NO_LOCK`
- **Cel:** pokazać, co się dzieje bez `parking_mutex`.
- **Polecenia:**
  ```bash
  make nolock                 # terminal 1: zatrzymaj parking (Ctrl+C), przebuduj
  ./bin/parking               # terminal 1
  ./bin/klient --burst 30     # terminal 2
  ./bin/admin stan
  ```
- **Oczekiwany wynik (prawdziwy, liczba może się różnić między uruchomieniami, ale jest > 10):**
  ```
  Wpuszczone: 20, odrzucone: 10
  ```
  Ekran kontrolera:
  ```
   Zajęte: 10/10   Wolne: 0   Stan: PEŁNY
   Bramka wjazdowa 1:  AKTYWNA  (obsłużono 15)
   Bramka wjazdowa 2:  AKTYWNA  (obsłużono 15)
   Bramka wyjazdowa:   AKTYWNA  (obsłużono 0)
   Kontroler:          BŁĄD   Kontrola spójności: BŁĄD
   BŁĄD: zajęte=10, aut na liście=10, wpuszczone-wypuszczone=20
  ```
  `admin stan` pokazuje 10 numerów, choć wjechało 20 aut (np. brak TEST001, TEST003…): ich numery zostały nadpisane.
- **Na koniec koniecznie:** `make clean && make` (powrót do wersji z blokadą).
- **Wynik niepoprawny:** dokładnie 10 wpuszczonych, czyli program nie został przebudowany przez `make nolock` (sprawdź, czy w wyjściu `make` jest `-DNO_LOCK`) albo nie zrestartowano `./bin/parking`.

### Scenariusz 6: blokowanie bramek (admin)
- **Cel:** zablokowana bramka nie obsługuje żądań; gdy obie są zablokowane, klient czeka.
- **Polecenia i prawdziwe wyjście:**
  ```
  $ ./bin/admin blokuj 1
  Bramka wjazdowa 1: ZABLOKOWANA
  $ ./bin/klient wjazd SZ11111
  ZREALIZOWANE: SZ11111 wjechał (bramka 1), wolne miejsca: 9/10      <- znane uproszczenie, patrz niżej
  $ ./bin/klient wjazd SZ22222
  ZREALIZOWANE: SZ22222 wjechał (bramka 2), wolne miejsca: 8/10
  $ ./bin/klient wjazd SZ33333
  ZREALIZOWANE: SZ33333 wjechał (bramka 2), wolne miejsca: 7/10
  $ ./bin/admin blokuj 2
  Bramka wjazdowa 2: ZABLOKOWANA
  $ ./bin/klient wjazd WA11111
  ZREALIZOWANE: WA11111 wjechał (bramka 2), wolne miejsca: 6/10      <- znane uproszczenie
  $ ./bin/klient wjazd WA22222 &
  (po 2 s klient WA22222 nadal czeka i nic nie wypisał)
  $ ./bin/admin odblokuj 2
  Bramka wjazdowa 2: AKTYWNA
  ZREALIZOWANE: WA22222 wjechał (bramka 2), wolne miejsca: 5/10
  $ ./bin/admin odblokuj 1
  Bramka wjazdowa 1: AKTYWNA
  ```
- **Znane uproszczenie:** bramka, która w chwili blokady już spała na semaforze kolejki (`req_pop`), obsłuży jeszcze **jedno** żądanie i dopiero potem zauważy blokadę. Dlatego po każdej blokadzie jedno żądanie może jeszcze przejść przez blokowaną bramkę. Kolejne przejmuje druga bramka, a przy obu zablokowanych czekają w kolejce.
- **Wynik niepoprawny:** zablokowana bramka obsługuje kolejne żądania, albo klient przy obu zablokowanych bramkach dostaje odpowiedź bez odblokowania.

### Scenariusz 7: zmniejszenie pojemności poniżej liczby aut
- **Cel:** parking pozostaje `PEŁNY`, dopóki nie wyjedzie odpowiednio dużo aut.
- **Polecenia i prawdziwe wyjście** (na parkingu 5 aut):
  ```
  $ ./bin/admin pojemnosc 3
  Pojemność: 10 -> 3, zajęte: 5, wolne: 0, stan: PEŁNY
  $ ./bin/klient wjazd PO99999
  ODRZUCONE: PO99999, powód: PARKING PEŁNY (bramka 2), wolne miejsca: 0/3
  $ ./bin/klient wyjazd SZ11111
  ZREALIZOWANE: SZ11111 wyjechał (bramka wyjazdowa), wolne miejsca: 0/3
  $ ./bin/klient wyjazd SZ22222
  ZREALIZOWANE: SZ22222 wyjechał (bramka wyjazdowa), wolne miejsca: 0/3
  $ ./bin/klient stan
  Zajęte: 3/3, wolne: 0, stan: PEŁNY
  $ ./bin/klient wyjazd SZ33333
  ZREALIZOWANE: SZ33333 wyjechał (bramka wyjazdowa), wolne miejsca: 1/3
  $ ./bin/klient stan
  Zajęte: 2/3, wolne: 1, stan: DOSTĘPNY
  $ ./bin/klient wjazd PO99999
  ZREALIZOWANE: PO99999 wjechał (bramka 1), wolne miejsca: 0/3
  ```
  Kontroler cały czas pokazuje `Kontrola spójności: OK`: niezmiennik `zajęte ≤ pojemność` celowo nie jest sprawdzany.
- **Wynik niepoprawny:** ujemna liczba wolnych miejsc albo `BŁĄD` kontrolera.

### Scenariusz 8: drzewo procesów
- **Polecenia:** `pstree -p $(pgrep -o -x parking)` lub `ps -ef --forest | grep bin/parking`
- **Oczekiwany wynik:** P0 i 4 dzieci (3 bramki + kontroler):
  ```
  parking(33446)-+-parking(33448)
                 |-parking(33449)
                 |-parking(33450)
                 `-parking(33451)
  ```
- **Wynik niepoprawny:** więcej procesów oznacza, że dziecko wróciło z pętli i forkuje dalej; mniej znaczy, że któreś dziecko się zakończyło.

### Scenariusz 9: pamięć współdzielona
- **Polecenia:** `ls -l /dev/shm/parking_shm` w trakcie działania i po Ctrl+C.
- **Oczekiwany wynik:**
  ```
  -rw-------. 1 user user 4712 Dec  1 14:30 /dev/shm/parking_shm
  (po Ctrl+C)
  ls: cannot access '/dev/shm/parking_shm': No such file or directory
  ```
- **Wynik niepoprawny:** plik zostaje po zamknięciu, czyli `shm_unlink` się nie wykonało. Po awarii (np. `kill -9`) można go usunąć ręcznie: `rm /dev/shm/parking_shm`.

### Scenariusz 10: brak procesów zombie
- **Polecenia:** po `./bin/klient --burst 30` i po zamknięciu parkingu: `ps -ef | grep [d]efunct`
  (nawiasy `[d]` sprawiają, że `grep` nie znajduje sam siebie).
- **Oczekiwany wynik:** brak wyników.
- **Wynik niepoprawny:** procesy `<defunct>`, czyli rodzic nie zrobił `waitpid` dzieci.

### Checklista przed obroną

| # | Scenariusz | ✔/✘ |
|---|---|---|
| 1 | Wjazd, wyjazd, stan | ✔ |
| 2 | Duplikat wjazdu, wyjazd nieobecnego auta | ✔ |
| 3 | Zapełnienie, 11. auto → PARKING PEŁNY | ✔ |
| 4 | `--burst 30` → dokładnie 10, kontroler AKTYWNY | ✔ |
| 5 | `make nolock` → > 10 wpuszczonych, kontroler BŁĄD; powrót `make clean && make` | ✔ |
| 6 | Blokada jednej / obu bramek, odblokowanie | ✔ |
| 7 | Pojemność poniżej liczby aut → PEŁNY do wyjazdów | ✔ |
| 8 | `pstree`: P0 + 4 dzieci | ✔ |
| 9 | `/dev/shm/parking_shm` istnieje i znika po Ctrl+C | ✔ |
| 10 | Brak zombie | ✔ |

## 6. Struktura plików

```
parking/
├── .gitignore              # ignoruje bin/ i *.o
├── Makefile                # cele: all (domyślny), nolock, clean
├── README.md               # ten plik
├── PROMPT_CLAUDE_CODE.md   # specyfikacja, według której powstał projekt
├── docs/
│   ├── ETAP1.txt           # dokument z Etapu I (bez zmian)
│   ├── OPIS_PROJEKTU.md    # rozszerzony opis projektu
│   ├── TEORIA.md           # teoria: proces, fork, semafor, data race, deadlock…
│   └── JAK_TO_DZIALA.md    # jak działa projekt, droga żądania, pytania na obronę
├── include/
│   └── common.h            # stałe, struktura shared_t, makra PARKING_LOCK, prototypy
└── src/
    ├── shm.c               # pamięć współdzielona, kolejki producent–konsument, sloty odpowiedzi
    ├── parking.c           # P0: fork 4 dzieci, Ctrl+C, sprzątanie
    ├── gate.c              # bramki: sekcja krytyczna wjazdu/wyjazdu
    ├── controller.c        # kontroler: historia, ekran, niezmienniki
    ├── klient.c            # klient: wjazd/wyjazd/stan, --burst
    └── admin.c             # panel administratora (ocena 4)
```

Binaria (`bin/parking` = `parking.c + gate.c + controller.c + shm.c`, `bin/klient` = `klient.c + shm.c`, `bin/admin` = `admin.c + shm.c`) nie trafiają do repozytorium.

## 7. Podział zadań (3 osoby)

| Osoba | Zakres | Pliki | Scenariusze na obronie |
|---|---|---|---|
| A – procesy i klient | `fork`, `waitpid`, sygnały, sprzątanie, klient i `--burst` | `src/parking.c`, `src/klient.c` | 1, 2, 3, 8, 10 |
| B – pamięć i synchronizacja | `shared_t`, semafory, kolejki, `NO_LOCK` | `include/common.h`, `src/shm.c`, `Makefile` | 4, 5, 9 |
| C – logika | bramki, kontroler, niezmienniki, admin | `src/gate.c`, `src/controller.c`, `src/admin.c` | 6, 7 |

Praca na gałęziach (każdy na swojej, potem scalenie do `main`):

```bash
git checkout -b feature/procesy        # osoba A
git checkout -b feature/synchronizacja # osoba B
git checkout -b feature/logika         # osoba C
git add ... && git commit -m "..."
git checkout main && git merge feature/logika
```

Wypchnięcie repozytorium na GitHuba (najpierw utwórz puste repo na github.com):

```bash
git remote add origin https://github.com/<uzytkownik>/<repo>.git
git push -u origin main
```

## 8. Możliwe rozszerzenie: ocena 5 (sieć), niezaimplementowane

Serwer TCP (`socket`, `bind`, `listen`, `accept`) działałby jako dodatkowy proces przy pamięci współdzielonej. Dla każdego połączenia robiłby `fork()`, a dziecko odczytywałoby z gniazda żądanie (np. `WJAZD SZ12345`), wywoływało tę samą funkcję `send_request()` co klient (wkłada żądanie do kolejki i czeka na slot odpowiedzi) i odsyłało wynik przez gniazdo. Bramki i kontroler działają bez zmian, bo dla nich serwer to po prostu kolejny producent żądań. Dzięki temu z parkingiem można by się łączyć z innego komputera.

## 9. Ograniczenia

- **Brak trwałości danych:** stan żyje tylko w pamięci współdzielonej; po zamknięciu parkingu wszystko znika.
- **Brak logowania administratora:** każdy, kto może uruchomić `bin/admin`, ma pełne uprawnienia (pamięć ma prawa `0600`, więc tylko ten sam użytkownik).
- **Brak sprawdzania błędów wywołań systemowych** (`fork`, `mmap`, `sem_init`…) i walidacji danych (np. `admin blokuj 7`). Jedyny wyjątek: klient i admin wykrywają, że parking nie działa. Zakładamy, że użytkownik wie, co robi.
- **Uproszczenie przy blokowaniu bramki:** bramka śpiąca na semaforze kolejki w chwili blokady obsłuży jeszcze jedno żądanie (scenariusz 6).
- **Sztuczne opóźnienie `RACE_DELAY_US`** (2 ms) między sprawdzeniem a zapisem w bramce. Służy tylko do demonstracji wyścigu; w prawdziwym systemie by go nie było. Spowalnia bramkę do ok. 500 żądań/s.
- **Awaria procesu z zajętym semaforem:** jeśli bramka zginie (np. `kill -9`) w sekcji krytycznej, `parking_mutex` zostanie zajęty na zawsze i system stanie. Nienazwane semafory POSIX tego nie wykrywają (patrz pytania w `docs/JAK_TO_DZIALA.md`).
- **Tylko Linux/WSL.**
