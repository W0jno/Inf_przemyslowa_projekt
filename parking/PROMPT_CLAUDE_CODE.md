# Zadanie dla Claude Code: „Inteligentny system zarządzania parkingiem” w C

Jesteś doświadczonym programistą C i systemów POSIX oraz dobrym nauczycielem. Masz od zera zbudować kompletny, działający projekt studencki: **system zarządzania parkingiem** oparty na procesach (`fork`), pamięci współdzielonej, semaforach i problemie producent–konsument. Projekt robi 3-osobowa grupa (**Filip Wojno, Kacper Zawada, Alan Mniedlo**), która musi go **rozumieć i umieć wytłumaczyć** prowadzącemu.

Oprócz kodu tworzysz trzy dokumenty:

- `README.md` – jak uruchomić, używać i testować,
- `docs/TEORIA.md` – teoria: co jest czym (semafor, data race itd.),
- `docs/JAK_TO_DZIALA.md` – jak działa ten konkretny projekt i jak go wytłumaczyć.

Kod ma być **prosty, czytelny i dobrze skomentowany po polsku**.

---

## 0. Dokument z Etapu I (oddany prowadzącemu, źródło prawdy)

Poniższy dokument grupa oddała prowadzącemu na Etapie I. Projekt MUSI być z nim zgodny:

- każdy aktor i każdy obiekt z dokumentu ma odpowiednik w kodzie,
- nazwy stanów i wartości w komunikatach programów są **dokładnie takie jak w dokumencie** (np. `AKTYWNA`, `ZABLOKOWANA`, `PARKING PEŁNY`, `ODMOWA`),
- zakresy wartości są zgodne z dokumentem (numer rejestracyjny 1–11 znaków, pojemność 1–50, kolejki do 16 żądań, historia do 20 zdarzeń, czas `HH:MM:SS`).

Jeśli dalsza część tej instrukcji jest w czymś sprzeczna z dokumentem Etapu I, wygrywa dokument Etapu I; odstępstwo opisz w raporcie końcowym. W etapie 1 pracy zapisz ten dokument **bez zmian** do `docs/ETAP1.txt`.

W `docs/JAK_TO_DZIALA.md` dodaj tabelę *aktor / obiekt z Etapu I → gdzie w kodzie (plik, struktura, funkcja)*, żeby na obronie dało się pokazać, że projekt realizuje to, co zostało zgłoszone.

```text
Filip Wojno, Kacper Zawada, Alan Mniedlo - parking

Identyfikator grupy: __________

Opis problemu:
System sterujący parkingiem samochodowym o ograniczonej liczbie miejsc. Parking ma dwie niezależne bramki wjazdowe oraz jedną bramkę wyjazdową. Kierowca podjeżdżający do bramki zgłasza chęć wjazdu lub wyjazdu, a system rozpoznaje samochód po numerze rejestracyjnym. Samochód zostaje wpuszczony tylko wtedy, gdy na parkingu jest wolne miejsce i nie stoi już na nim samochód o tym samym numerze rejestracyjnym. W przeciwnym razie żądanie zostaje odrzucone. Wyjazd zwalnia miejsce, o ile samochód faktycznie znajduje się na parkingu. Gdy wszystkie miejsca są zajęte, parking przechodzi w stan PEŁNY. Obie bramki wjazdowe pracują jednocześnie i korzystają z tego samego licznika miejsc, dlatego dostęp do wspólnych danych musi być synchronizowany. Bez synchronizacji dwie bramki mogłyby wpuścić dwa samochody na ostatnie wolne miejsce. Kontroler parkingu rejestruje wszystkie zdarzenia i sprawdza spójność danych. Operator może zatrzymać system, a administrator może blokować bramki i zmieniać pojemność parkingu. System zostanie zrealizowany w języku C jako zbiór procesów (fork) komunikujących się przez pamięć współdzieloną i synchronizowanych semaforami.

Aktorzy:
kierowca przy bramce wjazdowej (żądanie wjazdu), wartości: typ żądania {WJAZD}, numer rejestracyjny [tekst 1..11 znaków]
kierowca przy bramce wyjazdowej (żądanie wyjazdu), wartości: typ żądania {WYJAZD}, numer rejestracyjny [tekst 1..11 znaków]
kierowca - zapytanie o stan parkingu, wartości: typ żądania {STAN}, odpowiedź: zajęte miejsca [0..50], wolne miejsca [0..50], stan parkingu {DOSTĘPNY, PEŁNY}
bramka wjazdowa nr 1 i nr 2 (informacja zwrotna), wartości: wynik {ZREALIZOWANE, ODRZUCONE}, powód odrzucenia {PARKING PEŁNY, AUTO JUŻ NA PARKINGU}, numer bramki {1, 2}, wolne miejsca po operacji [0..50]
bramka wyjazdowa (informacja zwrotna), wartości: wynik {ZREALIZOWANE, ODRZUCONE}, powód odrzucenia {BRAK AUTA NA PARKINGU}, wolne miejsca po operacji [0..50]
bramki - zdarzenia dla kontrolera, wartości: typ zdarzenia {WJAZD, WYJAZD, ODMOWA}, numer rejestracyjny [tekst 1..11 znaków], bramka {1, 2, 3}, czas zdarzenia [00:00:00..23:59:59]
kontroler parkingu (wynik kontroli spójności danych), wartości: {OK, BŁĄD}
operator polecenia: shutdown (zatrzymanie systemu sterującego)
administrator polecenia (rozszerzenie projektu): zablokowanie bramki {1, 2, 3}, odblokowanie bramki {1, 2, 3}, zmiana pojemności parkingu [1..50], podgląd {STAN, HISTORIA, PROCESY}

Obiekty:
parking - pojemność: [1..50] (domyślnie 10), liczba zajętych miejsc: [0..50], liczba wolnych miejsc: [0..pojemność], stan: {DOSTĘPNY, PEŁNY}, lista zaparkowanych samochodów: [0..50] numerów rejestracyjnych
bramka wjazdowa nr 1 - stany: {AKTYWNA, ZABLOKOWANA}, liczba obsłużonych żądań: [0..∞)
bramka wjazdowa nr 2 - stany: {AKTYWNA, ZABLOKOWANA}, liczba obsłużonych żądań: [0..∞)
bramka wyjazdowa - stany: {AKTYWNA, ZABLOKOWANA}, liczba obsłużonych żądań: [0..∞)
kontroler parkingu - stany: {AKTYWNY, BŁĄD}, liczba zarejestrowanych zdarzeń: [0..∞), historia ostatnich zdarzeń: [0..20] wpisów
kolejka żądań wjazdu - liczba oczekujących żądań: [0..16]
kolejka żądań wyjazdu - liczba oczekujących żądań: [0..16]
żądanie - stany: {OCZEKUJE, W TRAKCIE, ZREALIZOWANE, ODRZUCONE}
```

Mapowanie poleceń z dokumentu na programy:

| Etap I | Program |
|---|---|
| żądanie WJAZD / WYJAZD | `./bin/klient wjazd <nr>`, `./bin/klient wyjazd <nr>` |
| zapytanie STAN | `./bin/klient stan` |
| operator: shutdown | Ctrl+C w terminalu `./bin/parking` (lub `kill -INT <PID>`) |
| administrator: zablokowanie / odblokowanie bramki | `./bin/admin blokuj <1-3>`, `./bin/admin odblokuj <1-3>` |
| administrator: zmiana pojemności | `./bin/admin pojemnosc <1-50>` |
| administrator: podgląd STAN / HISTORIA / PROCESY | `./bin/admin stan`, `./bin/admin historia`, `./bin/admin procesy` |
| kontroler: wynik kontroli {OK, BŁĄD} | linia `Kontrola spójności: OK` / `Kontrola spójności: BŁĄD (...)` na ekranie kontrolera |

---

## 1. Najważniejsze zasady (obowiązują w całym zadaniu)

- **Zakres: ocena 3 i ocena 4** z sekcji 2.6. Komunikacji sieciowej (ocena 5) NIE implementujesz, tylko opisujesz ją w README jako możliwe rozszerzenie.
- **Prostota ponad perfekcję.** Cel: kod programu (`include/*.h` + `src/*.c`, razem z komentarzami) **poniżej 600 linii**. Pisz zwięźle i bez powtórzeń, wspólny kod wyciągaj do funkcji w `shm.c`. Jeśli wymagane komentarze (sekcja 1.1) nie zmieszczą się w limicie, **nie usuwaj funkcji ani wymaganych komentarzy**: dokończ projekt i podaj liczbę linii w raporcie końcowym.
- **Nie pisz zabezpieczeń na przypadki brzegowe.** Zakładamy, że użytkownik wie, co robi. NIE sprawdzaj wyników wywołań systemowych (`fork`, `mmap`, `sem_init`, `ftruncate` itd.) i NIE waliduj danych wejściowych (numer rejestracyjny przycinasz tylko do rozmiaru bufora przez `snprintf`). Jedyny wyjątek: `klient` i `admin` przy `shm_open` bez `O_CREAT` sprawdzają wynik i wypisują `Parking nie jest uruchomiony (najpierw ./bin/parking)`, bo bez tego program kończy się niezrozumiałym `Segmentation fault`.
- **Nie implementuj testów.** Żadnego katalogu `tests/`, programów testowych, skryptów ani celu `make test`. Sposób testowania ręcznego (gotowe polecenia) opisujesz w README. Sam weryfikujesz działanie tymi poleceniami w trakcie pracy, ale nie zapisujesz ich jako plików.
- **Dodawaj tylko to, co jest w tej specyfikacji.** Żadnych wątków, bazy danych, plików konfiguracyjnych, zapisu stanu na dysk, ncurses ani zewnętrznych bibliotek.
- **Tylko procesy, nie wątki.**
- **Platforma: Linux lub WSL.** Nienazwane semafory POSIX w pamięci współdzielonej nie działają na macOS.
- Kompilacja: `gcc -std=gnu11 -Wall -Wextra -pthread`, linkowanie z `-pthread -lrt`. **Zero ostrzeżeń.**
- Identyfikatory w kodzie po angielsku, komunikaty programów, komentarze i dokumentacja **po polsku**.

### 1.1 Komentarze w kodzie (wymagane)

Komentarze mają pozwolić osobie, która widzi kod pierwszy raz, zrozumieć, **jak to działa i dlaczego**. Teoria ogólna (czym jest semafor w ogóle) trafia do `docs/TEORIA.md`, a w kodzie wystarczy krótkie odwołanie, np. `/* producent–konsument, patrz docs/TEORIA.md */`.

1. **Nagłówek każdego pliku** (3–6 linii): co robi plik, który proces wykonuje ten kod, który wymóg projektu realizuje.
2. **Nad każdą funkcją** (1–3 linie): co robi, co zwraca, czy wymaga trzymania blokady.
3. **Przy każdym `sem_wait`/`sem_post`:** krótko, *co chroni* i *co by się stało bez tej blokady*, np. `/* bez blokady dwie bramki mogłyby sprzedać ostatnie miejsce dwóm autom */`.
4. **Przy każdym kluczowym fragmencie logiki** (sprawdzenie miejsca, `fork`, przydział slotu, sprawdzanie niezmienników, sprzątanie): 1–2 linie, co się dzieje krok po kroku.
5. **Przy każdym polu struktury `shared_t`:** kto je zapisuje, kto czyta, który semafor je chroni.
6. NIE komentuj oczywistości typu `i++; /* zwiększ i */`.

---

## 2. Specyfikacja projektu

### 2.1 Opis problemu

Parking o ograniczonej liczbie miejsc ma dwie niezależne bramki wjazdowe i jedną bramkę wyjazdową. System kontroluje, które samochody stoją na parkingu, obsługuje wjazdy i wyjazdy oraz nie dopuszcza do przekroczenia liczby miejsc.

Program główny (P0) tworzy pamięć współdzieloną i uruchamia cztery procesy potomne: dwie bramki wjazdowe, bramkę wyjazdową i kontroler parkingu. Łącznie działa więc pięć procesów. Osobny program `klient` wysyła żądania, a osobny program `admin` zarządza parkingiem (ocena 4).

### 2.2 Aktorzy

- **Program główny (P0, `bin/parking`)** – tworzy pamięć współdzieloną i semafory, uruchamia procesy potomne przez `fork()`. Po Ctrl+C kończy procesy potomne, odbiera ich status (`waitpid()`), niszczy semafory i usuwa pamięć (`shm_unlink()`).
- **Bramka wjazdowa nr 1 i nr 2** – pobierają żądania z **jednej wspólnej** kolejki wjazdowej, sprawdzają dostępność miejsc, wpuszczają lub odrzucają samochód. Rywalizują o te same żądania i te same miejsca.
- **Bramka wyjazdowa** – pobiera żądania z kolejki wyjazdowej, usuwa samochód z listy i zwalnia miejsce.
- **Kontroler** – odbiera zdarzenia od bramek, prowadzi historię, co ok. 0,5 s rysuje stan parkingu w konsoli i sprawdza niezmienniki.
- **Klient (`bin/klient`)** – jedno uruchomienie to jedno żądanie: wjazd, wyjazd albo odczyt stanu. Czeka na odpowiedź i wypisuje wynik. Ma też tryb `--burst N` do demonstracji wyścigu.
- **Administrator (`bin/admin`)** – osobny program działający na tej samej pamięci współdzielonej (ocena 4).

### 2.3 Dane

**Parking:** pojemność (domyślnie 10, maksymalnie `MAX_SPOTS` = 50), liczba zajętych miejsc, lista zaparkowanych samochodów (tablica numerów rejestracyjnych, pusty napis = wolna pozycja).
Liczba wolnych miejsc i stan (`PEŁNY` / `DOSTĘPNY`) są **wyliczane**, nie przechowywane (każde dodatkowe pole mogłoby się rozsynchronizować).

**Bramka:** stan `{AKTYWNA, ZABLOKOWANA}`, liczba obsłużonych żądań, PID.

**Kontroler:** stan `{AKTYWNY, BŁĄD}`, liczba zarejestrowanych zdarzeń, historia ostatnich 20 zdarzeń (bufor cykliczny), liczniki `admitted` (wpuszczone) i `departed` (wypuszczone).

**Żądanie:** typ `{WJAZD, WYJAZD}`, numer rejestracyjny, numer slotu odpowiedzi.

**Odpowiedź (slot):** status `{OCZEKUJE, W TRAKCIE, ZREALIZOWANE, ODRZUCONE}`, powód odrzucenia `{PARKING PEŁNY, AUTO JUŻ NA PARKINGU, BRAK AUTA NA PARKINGU}`, numer bramki, liczba wolnych miejsc po operacji.

**Zdarzenie:** czas, typ `{WJAZD, WYJAZD, ODMOWA}`, numer rejestracyjny, bramka, powód odmowy.

### 2.4 Zasada działania

1. P0 tworzy pamięć (`shm_open`, `ftruncate`, `mmap`), zeruje ją i inicjalizuje semafory.
2. P0 robi `fork()` trzech bramek i kontrolera, potem czeka (`pause()`) na Ctrl+C.
3. Klient rezerwuje wolny slot odpowiedzi, tworzy żądanie i wkłada je do kolejki (`OCZEKUJE`).
4. Wolna bramka pobiera żądanie (`W TRAKCIE`). Gdy kolejka jest pusta, bramka śpi na semaforze, nie zużywając procesora.
5. **Wjazd:** w **jednej** sekcji krytycznej bramka sprawdza, czy auta nie ma już na liście i czy jest wolne miejsce. Jeśli tak, wpisuje auto na pierwszą wolną pozycję listy, zwiększa licznik zajętych i `admitted`. W przeciwnym razie odrzuca żądanie z powodem.
6. **Wyjazd:** w jednej sekcji krytycznej bramka szuka auta na liście. Jeśli je znajdzie, czyści pozycję, zmniejsza licznik i zwiększa `departed`. W przeciwnym razie odrzuca żądanie.
7. Bramka zapisuje wynik w slocie i budzi klienta (`sem_post(reply_ready[slot])`). Klient wypisuje wynik, zwalnia slot i kończy działanie.
8. Bramka (już **po** zwolnieniu blokady parkingu) wkłada zdarzenie do bufora zdarzeń. Kontroler je odbiera i dopisuje do historii.
9. Kontroler sprawdza niezmienniki:
   - `zajęte == liczba aut na liście`,
   - `zajęte == admitted − departed`.

   Złamanie któregokolwiek ustawia stan `BŁĄD` i wyświetla niezgodność, np. `BŁĄD: zajęte=10, aut na liście=9, wpuszczone-wypuszczone=11`.

   (Uwaga: celowo NIE sprawdzamy `zajęte ≤ pojemność`, bo administrator może legalnie zmniejszyć pojemność poniżej liczby zaparkowanych aut.)
10. Ctrl+C: P0 wysyła `SIGTERM` do procesów potomnych, robi `waitpid` każdego, niszczy semafory, robi `shm_unlink` i wypisuje `Parking zamknięty, pamięć usunięta.`

### 2.5 Data race – miejsca i rozwiązanie

W projekcie są trzy miejsca wyścigu. Opisz je w kodzie krótko, a w dokumentacji szczegółowo, z tabelą krok po kroku:

1. **Ostatnie wolne miejsce.** Obie bramki wjazdowe odczytują `zajęte = 9` (przy 10 miejscach), obie znajdują tę samą wolną pozycję listy, obie wpuszczają auto i zapisują `10`. Na parkingu stoi 11 aut, licznik pokazuje 10, a numer jednego auta został nadpisany.
2. **Jednoczesny wjazd i wyjazd.** Bramka wjazdowa i wyjazdowa odczytują `5`, jedna zapisuje `6`, druga `4`. Na parkingu stoi 5 aut, a licznik pokazuje 4 (utracona aktualizacja).
3. **Wspólna kolejka.** Dwie bramki jednocześnie czytają `head`: to samo żądanie zostaje obsłużone dwa razy, a następne pominięte.

**Semafory** (wszystkie w pamięci współdzielonej, `sem_init(&s, 1, wartość)`):

| Semafor | Wartość początkowa | Chroni / zadanie |
|---|---|---|
| `parking_mutex` | 1 | `capacity`, `occupied`, `plates[]`, `gates[]`. **Wyłączany przez `NO_LOCK`.** |
| `stats_mutex` | 1 | `admitted`, `departed`, historia, stan kontrolera. Nigdy nie wyłączany: dzięki temu kontroler ma wiarygodne liczniki i wykrywa błędy wersji `NO_LOCK`. |
| `in_q.mutex`, `out_q.mutex` | 1 | `head`/`tail` kolejek żądań |
| `in_q.empty`, `out_q.empty` | `QSIZE` (16) | klient czeka, gdy kolejka jest pełna |
| `in_q.full`, `out_q.full` | 0 | bramka śpi, gdy nie ma żądań |
| `ev_q.mutex` / `empty` / `full` | 1 / `EVQ_SIZE` (20) / 0 | bufor zdarzeń bramki → kontroler |
| `slots` | `NSLOTS` (32) | najwyżej 32 klientów czeka naraz na odpowiedź |
| `slots_mutex` | 1 | tablica `slot_used[]` |
| `reply_ready[i]` | 0 | budzi klienta czekającego w slocie `i` |

**Kolejność blokad:** zawsze najpierw `parking_mutex`, potem `stats_mutex` (bramki i kontroler tak samo), żeby nie było zakleszczenia. Bramka wkłada zdarzenie do bufora **po** zwolnieniu `parking_mutex`. Gdyby trzymała blokadę parkingu i czekała na miejsce w pełnym buforze zdarzeń, a kontroler czekał na blokadę parkingu, nastąpiłoby zakleszczenie. Opisz to w komentarzu.

**Spójność odczytu kontrolera:** bramka aktualizuje `occupied`, `plates[]` i (pod `stats_mutex`) `admitted`/`departed` wewnątrz tej samej sekcji `parking_mutex`. Kontroler czyta je pod `parking_mutex` + `stats_mutex`. W wersji normalnej widzi więc zawsze spójny stan i nigdy nie zgłasza fałszywego błędu.

**Demonstracja wyścigu:**
- Makro `NO_LOCK` (cel `make nolock`) zamienia `PARKING_LOCK`/`PARKING_UNLOCK` na puste instrukcje. Pozostałe semafory działają dalej, żeby żądania nie ginęły i programy się nie zawieszały.
- Między sprawdzeniem a zapisem bramka zawsze wykonuje `usleep(RACE_DELAY_US)` (2000 µs). To sztuczne poszerzenie okna wyścigu; bez niego przy kilku żądaniach wyścig prawie nigdy nie wystąpi.
- `./bin/klient --burst N` tworzy `N` procesów (`fork`). Każdy wysyła wjazd z numerem `TEST001`, `TEST002`… Rodzic czeka na wszystkie (`waitpid`), zlicza wyniki z kodów wyjścia i wypisuje `Wpuszczone: X, odrzucone: Y`.

### 2.6 Zakres funkcji

**Ocena 3:**
- `bin/parking`: P0, 3 bramki, kontroler z ekranem stanu.
- `bin/klient wjazd <nr>`, `bin/klient wyjazd <nr>`, `bin/klient stan` (stan czytany bezpośrednio z pamięci pod `parking_mutex`, bez kolejki), `bin/klient --burst <N>`.
- Odrzucanie duplikatów i wyjazdu nieobecnego auta.
- Demonstracja data race (`make nolock`).
- Sprzątanie po Ctrl+C.

**Ocena 4 – `bin/admin <komenda>`** (każda komenda to jedno uruchomienie; wszystkie zmiany pod `parking_mutex`):
- `admin stan` – zajęte/wolne/pojemność i lista zaparkowanych aut,
- `admin historia` – ostatnie 20 zdarzeń,
- `admin procesy` – PID, stan i liczba obsłużonych żądań każdej bramki oraz stan kontrolera,
- `admin blokuj <1|2|3>` / `admin odblokuj <1|2|3>` – zablokowana bramka nie pobiera nowych żądań, więc przejmuje je druga bramka wjazdowa. Gdy obie bramki wjazdowe są zablokowane, żądania czekają w kolejce do odblokowania. (Bramka, która już czekała na semaforze w chwili blokady, może obsłużyć jeszcze jedno żądanie; opisz to jako znane uproszczenie.)
- `admin pojemnosc <N>` – zmiana pojemności (1 ≤ N ≤ `MAX_SPOTS`). Zmniejszenie poniżej liczby zajętych miejsc jest dozwolone; parking pozostaje `PEŁNY`, dopóki nie wyjedzie odpowiednia liczba aut.

**Ocena 5 (tylko opis w README, bez implementacji):** serwer TCP, który dla każdego połączenia robi `fork()`, wkłada żądanie do kolejki i odsyła odpowiedź przez gniazdo. Bramki i kontroler działają bez zmian.

---

## 3. Struktura repozytorium (utwórz dokładnie taką)

```
parking/
├── .gitignore              # bin/, *.o
├── Makefile
├── README.md
├── PROMPT_CLAUDE_CODE.md   # ten plik (przenieś go tutaj)
├── docs/
│   ├── ETAP1.txt           # dokument z Etapu I, bez zmian (sekcja 0)
│   ├── OPIS_PROJEKTU.md    # opis projektu (patrz etap 1)
│   ├── TEORIA.md           # teoria: co jest czym
│   └── JAK_TO_DZIALA.md    # jak działa projekt i jak go wytłumaczyć
├── include/
│   └── common.h            # stałe, struktury, makra blokad, prototypy
└── src/
    ├── shm.c               # tworzenie/dołączanie pamięci, kolejki, sloty odpowiedzi
    ├── parking.c           # P0: main, fork, sygnały, sprzątanie
    ├── gate.c              # bramki: konsumenci żądań, producenci zdarzeń
    ├── controller.c        # kontroler: konsument zdarzeń, ekran, niezmienniki
    ├── klient.c            # program klienta (+ tryb --burst)
    └── admin.c             # panel administratora (ocena 4)
```

Binaria w `bin/`:
- `parking` = `parking.c` + `gate.c` + `controller.c` + `shm.c`,
- `klient` = `klient.c` + `shm.c`,
- `admin` = `admin.c` + `shm.c`.

---

## 4. Specyfikacja techniczna

### 4.1 `common.h`

```c
#define SHM_NAME         "/parking_shm"
#define DEFAULT_CAPACITY 10
#define MAX_SPOTS        50
#define PLATE_LEN        12
#define QSIZE            16
#define EVQ_SIZE         20
#define HISTORY          20
#define NSLOTS           32
#define RACE_DELAY_US    2000

typedef enum { REQ_IN, REQ_OUT } req_type_t;
typedef enum { ST_WAITING, ST_IN_PROGRESS, ST_DONE, ST_REJECTED } req_status_t;
typedef enum { RJ_NONE, RJ_FULL, RJ_ALREADY_IN, RJ_NOT_FOUND } reject_t;
typedef enum { EV_IN, EV_OUT, EV_REJECT } ev_type_t;
typedef enum { GATE_ACTIVE, GATE_BLOCKED } gate_state_t;
typedef enum { CTRL_ACTIVE, CTRL_ERROR } ctrl_state_t;

typedef struct { req_type_t type; char plate[PLATE_LEN]; int slot; } request_t;
typedef struct { req_status_t status; reject_t reason; int gate; int free_after; } reply_t;
typedef struct { time_t time; ev_type_t type; char plate[PLATE_LEN]; int gate; reject_t reason; } event_t;
typedef struct { gate_state_t state; int served; pid_t pid; } gate_t;

typedef struct { request_t buf[QSIZE];   int head, tail; sem_t mutex, empty, full; } req_queue_t;
typedef struct { event_t   buf[EVQ_SIZE]; int head, tail; sem_t mutex, empty, full; } ev_queue_t;

typedef struct {
    /* stan parkingu – parking_mutex */
    int  capacity, occupied;
    char plates[MAX_SPOTS][PLATE_LEN];
    gate_t gates[3];                 /* 0, 1 = wjazdowe, 2 = wyjazdowa */
    sem_t parking_mutex;
    /* liczniki, historia, kontroler – stats_mutex */
    long admitted, departed, events;
    event_t history[HISTORY]; int hist_count;
    ctrl_state_t ctrl_state; pid_t ctrl_pid;
    sem_t stats_mutex;
    /* kolejki producent–konsument */
    req_queue_t in_q, out_q;
    ev_queue_t  ev_q;
    /* sloty odpowiedzi */
    reply_t replies[NSLOTS];
    int     slot_used[NSLOTS];
    sem_t   reply_ready[NSLOTS], slots, slots_mutex;
} shared_t;
```

Makra:

```c
#ifdef NO_LOCK
#define PARKING_LOCK(sh)
#define PARKING_UNLOCK(sh)
#else
#define PARKING_LOCK(sh)   sem_wait(&(sh)->parking_mutex)
#define PARKING_UNLOCK(sh) sem_post(&(sh)->parking_mutex)
#endif
```

Możesz dodać pomocnicze funkcje do tekstów (np. `reason_str()`), jeśli skrócą kod.

### 4.2 `shm.c`

- `shared_t *shm_create(void)` – `shm_open(O_CREAT|O_RDWR, 0600)`, `ftruncate`, `mmap(MAP_SHARED)`, `memset 0`, `capacity = DEFAULT_CAPACITY`, `sem_init` wszystkich semaforów z tabeli 2.5.
- `shared_t *shm_attach(void)` – dla `klient`/`admin`: `shm_open` bez `O_CREAT` (jedyne sprawdzenie, patrz sekcja 1), `mmap`.
- `void shm_destroy(shared_t *sh)` – `sem_destroy` wszystkich, `munmap`, `shm_unlink`.
- `void req_push(req_queue_t *q, const request_t *r)` / `void req_pop(req_queue_t *q, request_t *r)` – klasyczny producent–konsument (`empty` → `mutex` → zapis → `mutex` → `full`; odwrotnie przy pobieraniu). W komentarzu: dlaczego `sem_wait(empty)` musi być **przed** `sem_wait(mutex)` (odwrotna kolejność = zakleszczenie przy pełnej kolejce).
- `void ev_push(ev_queue_t *q, const event_t *e)` / `int ev_try_pop(ev_queue_t *q, event_t *e)` – to samo dla zdarzeń; `ev_try_pop` używa `sem_trywait(full)` i zwraca 0, gdy bufor jest pusty.
- `reply_t send_request(shared_t *sh, req_type_t type, const char *plate)` – cała droga klienta: `sem_wait(slots)`, znalezienie wolnego slotu pod `slots_mutex`, `replies[slot].status = ST_WAITING`, `req_push` do właściwej kolejki, `sem_wait(reply_ready[slot])`, skopiowanie odpowiedzi, zwolnienie slotu, `sem_post(slots)`.

### 4.3 `gate.c`

`void gate_loop(shared_t *sh, int id)` – `id` 0 i 1 to bramki wjazdowe (kolejka `in_q`), 2 to wyjazdowa (`out_q`). W nieskończonej pętli:
1. Jeśli bramka jest `GATE_BLOCKED` → `usleep(200000)` i `continue`.
2. `req_pop`, potem `replies[slot].status = ST_IN_PROGRESS`.
3. `PARKING_LOCK` → sprawdzenie → `usleep(RACE_DELAY_US)` → zapis (`plates`, `occupied`, pod `stats_mutex` `admitted`/`departed`), `gates[id].served++`, `free_after` → `PARKING_UNLOCK`.
4. Wypełnienie `replies[slot]`, `sem_post(reply_ready[slot])`.
5. `ev_push` zdarzenia (po zwolnieniu blokady parkingu, patrz 2.5).

Bramki **nic nie wypisują** na stdout (ekran należy do kontrolera).

### 4.4 `controller.c`

`void controller_loop(shared_t *sh)` – w nieskończonej pętli:
1. Odbiera wszystkie zdarzenia z `ev_q` (`ev_try_pop` w pętli) i dopisuje je do `history` (bufor cykliczny) pod `stats_mutex`, zwiększając `events`.
2. Pod `PARKING_LOCK` + `stats_mutex` kopiuje potrzebne dane, liczy auta na liście i sprawdza niezmienniki z 2.4 pkt 9. Ustawia `ctrl_state` (`CTRL_ERROR` zostaje już na stałe, żeby błąd nie zniknął z ekranu).
3. Czyści ekran (`\033[H\033[2J`) i rysuje stan, np.:

```
 PARKING                                    09:42:15
 Zajęte: 10/10   Wolne: 0   Stan: PEŁNY
 Bramka wjazdowa 1:  AKTYWNA  (obsłużono 7)
 Bramka wjazdowa 2:  AKTYWNA  (obsłużono 6)
 Bramka wyjazdowa:   AKTYWNA  (obsłużono 3)
 Kontroler:          AKTYWNY   Kontrola spójności: OK
 ──────────────────────────────────────────────
 09:42:13  WJAZD   SZ12345  bramka 1
 09:42:14  WYJAZD  ZS98765  bramka wyjazdowa
 09:42:15  ODMOWA  PO11111  bramka 2 (parking pełny)
```

   Pokazuje 8 ostatnich zdarzeń. W stanie błędu dodaje linię z niezgodnością. Kolory ANSI opcjonalnie: zielony dla `AKTYWNA`/`AKTYWNY`, czerwony dla `ZABLOKOWANA`/`BŁĄD`/`PEŁNY`.
4. `usleep(500000)`.

### 4.5 `parking.c` (P0)

1. `shm_create()`.
2. `fork()` × 3 → `gate_loop(sh, i)`; `fork()` → `controller_loop(sh)`. Dziecko zapisuje swój PID w `gates[i].pid` / `ctrl_pid`, a zaraz po `fork()` ustawia `signal(SIGINT, SIG_DFL)`.
3. `SIGINT` przez `sigaction` → flaga `stop`; pętla `while (!stop) pause();`.
4. Sprzątanie: `kill(pid, SIGTERM)` każdego dziecka, `waitpid` każdego, `shm_destroy()`, komunikat końcowy.

### 4.6 `klient.c`

- `klient wjazd <nr>` / `klient wyjazd <nr>` → `send_request`, wypisanie wyniku, np.
  `ZREALIZOWANE: SZ12345 wjechał (bramka 1), wolne miejsca: 9/10` albo
  `ODRZUCONE: samochód SZ12345 jest już na parkingu`.
  Kod wyjścia: 1 = zrealizowane, 0 = odrzucone (używany przez `--burst`).
- `klient stan` → `Zajęte: 3/10, wolne: 7, stan: DOSTĘPNY` (odczyt pod `PARKING_LOCK`).
- `klient --burst <N>` → patrz 2.5.
- Bez argumentów lub z nieznaną komendą → krótka instrukcja użycia.

### 4.7 `admin.c` (ocena 4)

Komendy z sekcji 2.6, każda jako jedno uruchomienie. Bez logowania. Bez argumentów → lista komend.

### 4.8 `Makefile`

Cele: `all` (domyślny, trzy binaria do `bin/`), `nolock` (`clean` + `all` z `-DNO_LOCK`), `clean`. Prosty, bez generowania zależności.

---

## 5. Dokumentacja

**Wszystkie przykłady wyjścia programów w dokumentacji muszą pochodzić z faktycznego uruchomienia** (możesz je skrócić `...`). Nie wymyślaj wyników. Wyjątek: przykłady czysto teoretyczne w `TEORIA.md` (np. `licznik++`) są ilustracją, a nie wynikiem programu; oznacz je tak.

### 5.1 `README.md` – uruchomienie, użycie, testowanie

1. **Nagłówek:** nazwa projektu, autorzy (Filip Wojno, Kacper Zawada, Alan Mniedlo), identyfikator grupy (`__________`), odnośnik do `docs/ETAP1.txt`. Potem **opis projektu** w 3–5 zdaniach.
2. **Spełnienie wymagań:** tabela *wymaganie → jak spełnione → plik/funkcja* (pamięć współdzielona, data race i jego eliminacja, przechowywane dane, producent–konsument, `fork`, panel administratora).
3. **Wymagania systemowe:** Linux/WSL, `gcc`, `make`; polecenie instalacji dla Ubuntu/Debian (`sudo apt install build-essential`).
4. **Kompilacja i uruchomienie krok po kroku:** terminal 1 `./bin/parking`, terminal 2 komendy klienta, terminal 3 admin; co powinno się pojawić.
5. **Użycie z przykładami:** każda komenda `klient` i `admin` z poleceniem i prawdziwym wyjściem.
6. **Jak testować (ręcznie)** – każdy scenariusz w formacie *cel → polecenia → oczekiwany wynik (prawdziwy) → co oznacza wynik niepoprawny*:
   1. podstawowy wjazd, wyjazd, stan,
   2. duplikat wjazdu i wyjazd nieobecnego auta → odrzucenie,
   3. zapełnienie parkingu: pętla 10 wjazdów, 11. → `PARKING PEŁNY`,
   4. `--burst 30` w wersji normalnej → dokładnie 10 wpuszczonych, kontroler `AKTYWNY`,
   5. `make nolock`, restart, `--burst 30` → więcej niż 10 wpuszczonych i kontroler `BŁĄD`; potem `make clean && make`,
   6. admin: blokada jednej bramki (żądania przejmuje druga), blokada obu (klient czeka), odblokowanie (klient dostaje odpowiedź),
   7. admin: zmniejszenie pojemności poniżej liczby aut → `PEŁNY` do czasu wyjazdów,
   8. procesy: `pstree -p $(pgrep -o -f bin/parking)` lub `ps -ef --forest | grep bin/parking` → P0 i 4 dzieci,
   9. pamięć: `ls -l /dev/shm/parking_shm` istnieje w trakcie działania i znika po Ctrl+C,
   10. brak zombie: po `--burst` i po zamknięciu `ps -ef | grep defunct` nic nie zwraca.

   Na końcu checklista przed obroną (scenariusz → ✔/✘).
7. **Struktura plików:** drzewo z opisem każdego pliku.
8. **Podział zadań (3 osoby):**
   - Osoba A – procesy i klient: `parking.c`, `klient.c`; scenariusze 1–3, 8, 10,
   - Osoba B – pamięć i synchronizacja: `common.h`, `shm.c`, `NO_LOCK`; scenariusze 4, 5, 9,
   - Osoba C – logika: `gate.c`, `controller.c`, `admin.c`; scenariusze 6, 7.

   Do tego sugestia pracy na gałęziach `feature/...` i instrukcja wypchnięcia repo na GitHuba (`git remote add origin ...`, `git push -u origin main`).
9. **Możliwe rozszerzenie: ocena 5 (sieć)** – opis z sekcji 2.6.
10. **Ograniczenia:** brak trwałości danych, brak logowania administratora, brak sprawdzania błędów wywołań systemowych, uproszczenie przy blokowaniu bramki, sztuczne opóźnienie `RACE_DELAY_US`.
11. Odnośniki do `docs/TEORIA.md` i `docs/JAK_TO_DZIALA.md`.

### 5.2 `docs/TEORIA.md` – co jest czym w teorii

Dla każdego pojęcia ten sam układ:
- **Definicja** (2–4 zdania, prostym językiem),
- **Przykład z życia** (np. semafor = kolejka do przymierzalni z 3 kabinami),
- **Gdzie w projekcie** (plik i funkcja),
- **Fragment kodu** (kilka linii z projektu, jeśli pasuje).

Pojęcia (w tej kolejności):

1. Proces, PID, proces rodzic i dziecko.
2. `fork()`: co kopiuje, co zwraca w rodzicu i w dziecku, copy-on-write; dlaczego zwykłe zmienne po `fork()` NIE są współdzielone.
3. `wait`/`waitpid`, proces zombie, proces sierota.
4. Sygnały: `SIGINT`, `SIGTERM`, `sigaction`, handler ustawiający flagę.
5. Pamięć współdzielona: `shm_open`, `ftruncate`, `mmap`, `MAP_SHARED`, `/dev/shm`, `shm_unlink`.
6. Semafor: idea Dijkstry (operacje P/V), `sem_wait`, `sem_post`, `sem_trywait`, wartość semafora i co oznacza.
7. Semafor binarny i mutex: podobieństwa i różnice.
8. Semafor zliczający (np. `slots`, `empty`, `full`); wzmianka, że cały parking można by zamodelować semaforem zliczającym zainicjowanym na pojemność.
9. Dlaczego semafory muszą leżeć w pamięci współdzielonej i co oznacza `pshared = 1`.
10. Sekcja krytyczna.
11. Data race, wyścig (race condition) i różnica między nimi; operacja atomowa; dlaczego `licznik++` nie jest atomowe (odczyt → +1 → zapis), z tabelą krok po kroku.
12. Wzorzec „sprawdź, potem działaj” (check-then-act) i utracona aktualizacja (lost update) – na przykładach parkingu z sekcji 2.5, z tabelami czasowymi t1–t5.
13. Problem producent–konsument, bufor cykliczny (`head`, `tail`, modulo), schemat `empty`/`full`/`mutex`, dlaczego kolejność `sem_wait` ma znaczenie.
14. Zakleszczenie (deadlock): 4 warunki Coffmana w skrócie, przykład z projektu (kolejność blokad, zdarzenia wysyłane po zwolnieniu blokady).
15. Zagłodzenie (starvation).
16. Aktywne czekanie a blokowanie na semaforze.
17. Niezmiennik (invariant) i jak kontroler używa go do wykrywania błędów.

Na końcu: **słowniczek** (pojęcie → jedno zdanie).

### 5.3 `docs/JAK_TO_DZIALA.md` – jak działa projekt i jak go wytłumaczyć

1. **Projekt w 3 zdaniach** – co powiedzieć na start prezentacji.
2. **Mapa procesów:** diagram ASCII (P0 → 3 bramki + kontroler; klient i admin jako osobne programy) i tabela *proces → plik → funkcja → rola → producent czy konsument*.
3. **Mapa pamięci współdzielonej:** tabela *pole → co oznacza → kto zapisuje → kto czyta → który semafor chroni*.
4. **Droga żądania wjazdu krok po kroku:** od `./bin/klient wjazd SZ12345` do wypisania wyniku, z odwołaniami *plik:funkcja* i stanem semaforów w każdym kroku. Krótszy opis dla wyjazdu, `stan` i komend admina.
5. **Jak działa kontroler i niezmienniki:** dlaczego potrzebne są dwa niezależne liczniki i osobny `stats_mutex`.
6. **Demonstracja data race na żywo:** scenariusz krok po kroku (polecenia + co pokazać + co powiedzieć), wersja z blokadą i bez, prawdziwe wyjścia.
7. **Przewodnik po plikach:** dla każdego pliku: co w nim jest, najważniejsze funkcje, na co zwrócić uwagę przy tłumaczeniu, 2–3 zdania „jak to powiedzieć”.
8. **Scenariusz prezentacji (ok. 10 minut):** ponumerowane kroki z poleceniami, podział na 3 osoby zgodnie z README.
9. **Pytania na obronę z odpowiedziami (12–15):** m.in. czym jest data race i gdzie występuje w projekcie; mutex a semafor; po co trzy semafory w kolejce; czemu semafory w pamięci współdzielonej; co robi `fork()` i co dostaje dziecko; co to zombie i jak mu zapobiegamy; co jeśli proces padnie z zablokowanym semaforem; czemu sprawdzenie i zapis są w jednej sekcji krytycznej; po co `RACE_DELAY_US`; czemu `NO_LOCK` nie wyłącza blokad kolejek; jak kontroler wykrywa błąd; dlaczego bramka wysyła zdarzenie po zwolnieniu blokady; czemu nie wątki.

---

## 6. Kolejność pracy (etapy, weryfikacja, commity)

Pracuj etapami. Po każdym etapie uruchom weryfikację, wypisz `✅ Etap N: <co zrobione, wynik weryfikacji>` i zrób commit.

1. **Repo i szkielet.** `mkdir parking && cd parking && git init -b main`, katalogi, `.gitignore`, `Makefile`, `common.h`, puste pliki z nagłówkami. Przenieś ten plik do `parking/` pod nazwą `PROMPT_CLAUDE_CODE.md`. Zapisz dokument z sekcji 0 bez zmian do `docs/ETAP1.txt` (UTF-8). Jeśli w katalogu startowym jest `opis_projektu_parking.md`, skopiuj go do `docs/OPIS_PROJEKTU.md`; jeśli nie, utwórz `docs/OPIS_PROJEKTU.md` na podstawie sekcji 2.
   Weryfikacja: `make` przechodzi. Commit: `Szkielet projektu`.
2. **Pamięć i kolejki.** `shm.c`. Weryfikacja: `make` bez ostrzeżeń. Commit.
3. **P0, bramki, kontroler.** `parking.c`, `gate.c`, `controller.c`. Weryfikacja: parking w tle, w logu widać ekran kontrolera, `ls /dev/shm` pokazuje `parking_shm`, po `kill -INT` znika. Commit.
4. **Klient.** `klient.c`. Weryfikacja: scenariusze 1–4 z sekcji 5.1. Commit.
5. **Demonstracja wyścigu.** Scenariusz 5. Wersja normalna MUSI dać dokładnie 10 wpuszczonych i stan `AKTYWNY`. Wersja `NO_LOCK` powinna dać więcej niż 10 i `BŁĄD`. Jeśli po 3 próbach `NO_LOCK` nie pokazuje wyścigu, możesz zwiększyć `RACE_DELAY_US` (wtedy commit zmiany). Zapisz prawdziwe wyjścia do dokumentacji.
6. **Panel administratora.** `admin.c`. Weryfikacja: scenariusze 6 i 7. Commit.
7. **Dokumentacja.** `README.md`, `docs/TEORIA.md`, `docs/JAK_TO_DZIALA.md` według sekcji 5, z prawdziwymi wyjściami. Commit.
8. **Kontrola końcowa:**
   - `make clean && make` bez ostrzeżeń,
   - `wc -l include/*.h src/*.c` (cel < 600),
   - scenariusze 8–10,
   - brak katalogu `tests/` i plików tymczasowych w repo,
   - każdy plik źródłowy ma nagłówek i komentarze zgodnie z 1.1,
   - każde pole `shared_t` jest opisane w `JAK_TO_DZIALA.md`, każde pojęcie z 5.2 jest w `TEORIA.md`,
   - każdy aktor i obiekt z dokumentu Etapu I ma wiersz w tabeli zgodności w `JAK_TO_DZIALA.md`, a nazwy stanów w komunikatach programów zgadzają się z dokumentem (`grep` po nazwach stanów w `src/`).

   Commit: `Wersja końcowa`.

### Zasady uruchamiania podczas pracy

- **NIGDY nie uruchamiaj `bin/parking` na pierwszym planie.** Zawsze `./bin/parking > /tmp/parking.log 2>&1 &`, zapamiętaj PID, a po teście `kill -INT <PID>` i sprawdź, czy `/dev/shm/parking_shm` zniknął.
- Klienta i admina uruchamiaj z `timeout 10` przed poleceniem.
- Przed startem upewnij się, że nie działa stara instancja (`pkill -f bin/parking` w katalogu projektu jest dozwolone).
- Scenariusz z blokadą obu bramek: klienta uruchom w tle (`&`), potem odblokuj bramkę i sprawdź, czy klient zakończył się z poprawnym wynikiem.

---

## 7. Warunki zatrzymania (zapytaj mnie, zanim…)

- …zainstalujesz cokolwiek w systemie (`sudo apt ...`). Jeśli brakuje `gcc` lub `make`, zatrzymaj się i powiedz, czego brakuje.
- …utworzysz zdalne repozytorium lub zrobisz `git push`. Repo ma być tylko lokalne.
- …usuniesz lub zmodyfikujesz cokolwiek poza katalogiem `parking/` (poza `/tmp/parking.log` i `/dev/shm/parking_shm`).
- …odejdziesz od tej specyfikacji (inna architektura, dodatkowe funkcje, implementacja sieci).
- Jeśli ten sam krok nie działa po **3 próbach** z tym samym błędem, zatrzymaj się i opisz problem, zamiast próbować dalej.

---

## 8. Raport końcowy

Na koniec wypisz:

1. listę plików z liczbą linii (`wc -l`) i sumą dla `include/` + `src/`,
2. wyniki scenariuszy 4 i 5 (liczba wpuszczonych, stan kontrolera w obu wersjach),
3. listę commitów (`git log --oneline`),
4. ewentualne odstępstwa od specyfikacji i od dokumentu Etapu I z uzasadnieniem (lub „brak”).
