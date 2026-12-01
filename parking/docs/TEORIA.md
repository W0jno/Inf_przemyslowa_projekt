# Teoria: co jest czym

Ten dokument tłumaczy pojęcia potrzebne do zrozumienia projektu. Każde pojęcie ma ten sam układ: **definicja**, **przykład z życia**, **gdzie w projekcie** i (jeśli pasuje) **fragment kodu** z projektu.
Przykłady oznaczone *(ilustracja)* są teoretyczne i nie pochodzą z uruchomienia programu.

---

## 1. Proces, PID, proces rodzic i dziecko

**Definicja.** Proces to uruchomiony program: kod, własna pamięć, otwarte pliki i stan rejestrów. Każdy proces ma unikalny numer **PID** (*process identifier*). Proces, który utworzył inny proces, to jego **rodzic**, a nowy proces to **dziecko**; dziecko zna PID rodzica (`getppid()`).

**Przykład z życia.** Kierownik zmiany (rodzic) zatrudnia trzech bramkarzy i jednego kontrolera (dzieci). Każdy ma swój identyfikator pracownika (PID).

**Gdzie w projekcie.** `bin/parking` uruchamia P0 (rodzic), który tworzy 4 dzieci: bramkę wjazdową 1, bramkę wjazdową 2, bramkę wyjazdową i kontroler. `./bin/admin procesy` pokazuje ich PID-y:

```
Bramka wjazdowa 1  PID 33256   obsłużono 2     AKTYWNA
...
Kontroler          PID 33259   zdarzeń   10    AKTYWNY
```

---

## 2. `fork()`

**Definicja.** `fork()` tworzy kopię bieżącego procesu. Od tej chwili działają dwa procesy wykonujące ten sam kod od miejsca po `fork()`. Funkcja **wraca dwa razy**: w rodzicu zwraca PID dziecka (> 0), a w dziecku zwraca `0`. Dziecko dostaje kopię pamięci rodzica (zmienne, stos, sterta) oraz kopie deskryptorów plików.

**Copy-on-write.** System nie kopiuje pamięci od razu: rodzic i dziecko współdzielą strony „tylko do odczytu”, a dopiero przy pierwszym zapisie do strony jądro robi jej prywatną kopię. Dlatego `fork()` jest szybki.

**Dlaczego zwykłe zmienne NIE są współdzielone.** Po `fork()` każdy proces ma **własną** kopię. Jeśli dziecko zrobi `licznik++`, rodzic tego nie zobaczy. Do wymiany danych potrzebna jest pamięć współdzielona (pkt 5). Wyjątek: pamięć zmapowana z `MAP_SHARED` przed `fork()` pozostaje wspólna, i dzięki temu działa nasz wskaźnik `sh`.

**Przykład z życia.** Kserujesz zeszyt koledze: od tej chwili każdy pisze w swoim egzemplarzu i nie widzi notatek drugiego. Wspólna tablica w klasie (pamięć współdzielona) jest jedna dla wszystkich.

**Gdzie w projekcie.** `src/parking.c` (`main`, 4 dzieci), `src/klient.c` (`burst`, N dzieci).

```c
pids[i] = fork();                /* dziecko dostaje kopię pamięci P0, ale sh wskazuje na MAP_SHARED */
if (pids[i] == 0) {
    signal(SIGINT, SIG_DFL);     /* dziecko nie dziedziczy obsługi Ctrl+C: sprząta tylko P0 */
    if (i < 3) {                 /* jedyny zapis PID, przed startem pętli – bez blokady */
        sh->gates[i].pid = getpid();
        gate_loop(sh, i);
    ...
```

---

## 3. `wait`/`waitpid`, proces zombie, proces sierota

**Definicja.** Gdy dziecko się kończy, jądro zachowuje jego kod wyjścia, dopóki rodzic go nie odbierze funkcją `wait()` / `waitpid()`. Zakończone, ale nieodebrane dziecko to **zombie** (`<defunct>` w `ps`): nie działa, ale zajmuje wpis w tablicy procesów. **Sierota** to dziecko, którego rodzic zakończył się wcześniej; przejmuje je proces `init`/`systemd`, który sam robi `wait`.

**Przykład z życia.** Zombie to pracownik, który skończył zmianę, ale nikt nie podpisał mu karty wyjścia, więc formalnie wciąż figuruje na liście. Sierota to pracownik, którego kierownik odszedł; dyrekcja (init) przejmuje go i podpisze mu kartę.

**Gdzie w projekcie.** P0 po Ctrl+C robi `waitpid` każdego z 4 dzieci (`src/parking.c`). `klient --burst` robi `waitpid` każdego z N dzieci i z kodu wyjścia (`WEXITSTATUS`) liczy wpuszczonych (`src/klient.c`).

```c
for (int i = 0; i < n; i++) {        /* waitpid każdego dziecka – inaczej zostałyby zombie */
    waitpid(-1, &st, 0);
    admitted += WEXITSTATUS(st);
}
```

---

## 4. Sygnały: `SIGINT`, `SIGTERM`, `sigaction`, handler ustawiający flagę

**Definicja.** Sygnał to asynchroniczne powiadomienie wysłane do procesu przez jądro lub inny proces. `SIGINT` wysyła terminal po Ctrl+C, a `SIGTERM` to grzeczna prośba o zakończenie (domyślnie wysyła ją `kill`). Domyślna reakcja na oba to zakończenie procesu. `sigaction()` pozwala zamiast tego ustawić własną funkcję obsługi (**handler**). Handler może zostać wywołany w dowolnym momencie, nawet w środku `printf`, więc wolno w nim robić tylko bardzo proste rzeczy. Najbezpieczniej: ustawić flagę typu `volatile sig_atomic_t` i obsłużyć resztę w normalnym kodzie.

**Przykład z życia.** Dzwonek alarmowy w szkole: nauczyciel nie przerywa zdania w połowie, tylko zapamiętuje „był alarm”, kończy zdanie i dopiero wtedy wyprowadza klasę.

**Gdzie w projekcie.** `src/parking.c`: handler `on_sigint` ustawia `stop = 1`, a pętla `while (!stop) pause();` budzi się i P0 sprząta. Dzieci przywracają domyślną obsługę (`SIG_DFL`), więc Ctrl+C (wysyłany do całej grupy procesów terminala) po prostu je kończy, a P0 dodatkowo wysyła im `SIGTERM` (gdy zamykamy przez `kill -INT <PID P0>`).

```c
static void on_sigint(int sig)
{
    (void)sig;
    stop = 1;
}
...
struct sigaction sa = { .sa_handler = on_sigint };
sigaction(SIGINT, &sa, NULL);        /* bez SA_RESTART: pause() wraca po sygnale */
```

---

## 5. Pamięć współdzielona: `shm_open`, `ftruncate`, `mmap`, `MAP_SHARED`, `/dev/shm`, `shm_unlink`

**Definicja.** Pamięć współdzielona to obszar RAM widoczny jednocześnie w kilku procesach; zapis jednego procesu jest od razu widoczny dla pozostałych. W POSIX:
- `shm_open("/parking_shm", O_CREAT|O_RDWR, 0600)` tworzy lub otwiera nazwany obiekt pamięci; w Linuksie to plik w `/dev/shm` (system plików w RAM),
- `ftruncate(fd, rozmiar)` ustala jego rozmiar (nowy obiekt ma 0 bajtów),
- `mmap(..., MAP_SHARED, fd, 0)` mapuje go do przestrzeni adresowej procesu; `MAP_SHARED` oznacza, że zapisy trafiają do wspólnego obiektu, a nie do prywatnej kopii,
- `shm_unlink` usuwa nazwę; pamięć znika, gdy ostatni proces zrobi `munmap`.

**Przykład z życia.** Tablica korkowa na korytarzu: każdy może do niej podejść, przeczytać i przypiąć kartkę. `shm_unlink` to zdjęcie tablicy ze ściany.

**Gdzie w projekcie.** `src/shm.c`: `shm_create` (P0), `shm_attach` (klient, admin), `shm_destroy` (P0 przy zamykaniu). Cała struktura `shared_t` (`include/common.h`) leży w tej pamięci.

```c
int fd = shm_open(SHM_NAME, O_CREAT | O_RDWR, 0600);
ftruncate(fd, sizeof(shared_t));
shared_t *sh = mmap(NULL, sizeof(shared_t), PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
```

---

## 6. Semafor: idea Dijkstry, `sem_wait`, `sem_post`, `sem_trywait`

**Definicja.** Semafor (E. Dijkstra, 1965) to licznik całkowity ≥ 0 z dwiema niepodzielnymi operacjami:
- **P** (*proberen*, „sprawdź”) = `sem_wait`: jeśli wartość > 0, zmniejsz ją o 1 i idź dalej; jeśli = 0, **uśpij proces**, aż ktoś zrobi V,
- **V** (*verhogen*, „zwiększ”) = `sem_post`: zwiększ wartość o 1 i obudź jeden czekający proces.

`sem_trywait` to P bez czekania: gdy wartość = 0, od razu zwraca błąd zamiast spać.
**Wartość semafora** oznacza liczbę dostępnych „zasobów” (wolnych miejsc, gotowych elementów, wejść do sekcji krytycznej). Semafor może mieć wartość 0, ale nigdy ujemną; czekający procesy tworzą kolejkę.

**Przykład z życia.** Przymierzalnia z 3 kabinami i tabliczką „wolne: 3”. Wchodzący zmniejsza liczbę, wychodzący zwiększa. Przy „0” kolejni stoją w kolejce, aż ktoś wyjdzie.

**Gdzie w projekcie.** Wszędzie tam, gdzie procesy dzielą dane albo czekają na siebie: `parking_mutex`, `stats_mutex`, kolejki (`mutex`, `empty`, `full`), sloty odpowiedzi (`slots`, `slots_mutex`, `reply_ready[i]`). Lista: `README.md` → sekcja 1 i `docs/JAK_TO_DZIALA.md` → sekcja 3.

```c
sem_wait(&sh->reply_ready[r.slot]);   /* klient śpi, aż bramka wpisze wynik */
...
sem_post(&sh->reply_ready[r.slot]);   /* bramka budzi klienta */
```

---

## 7. Semafor binarny i mutex: podobieństwa i różnice

**Definicja.** Semafor binarny ma wartości 0/1 (początkowo 1) i chroni sekcję krytyczną: `sem_wait` = zamknij, `sem_post` = otwórz. **Mutex** (*mutual exclusion*) służy do tego samego, ale ma **właściciela**: odblokować go może tylko wątek, który go zablokował (np. `pthread_mutex_t`). Semafor właściciela nie ma: `sem_post` może zrobić dowolny proces. To przydaje się do sygnalizacji (np. bramka robi `sem_post(reply_ready)`, na który czeka klient), ale łatwiej przez to o błąd.

**Przykład z życia.** Mutex to klucz do łazienki na stacji benzynowej: oddaje go ta osoba, która go wzięła. Semafor binarny to lampka „wolne/zajęte”, którą może przełączyć każdy.

**Gdzie w projekcie.** Jako mutexy (semafory binarne z wartością 1) używamy `parking_mutex`, `stats_mutex`, `in_q.mutex`, `out_q.mutex`, `ev_q.mutex`, `slots_mutex`. Jako czysta sygnalizacja (wartość 0) działa `reply_ready[i]`. Używamy semaforów, a nie `pthread_mutex`, bo pracujemy na procesach, a semafory POSIX z `pshared = 1` są do tego najprostsze.

---

## 8. Semafor zliczający

**Definicja.** Semafor zliczający może mieć dowolną wartość ≥ 0 i liczy dostępne egzemplarze zasobu.

**Przykład z życia.** Parking podziemny z tablicą „wolnych miejsc: 37” przy wjeździe.

**Gdzie w projekcie.**
- `slots` (początkowo 32): najwyżej 32 klientów naraz czeka na odpowiedź; 33. czeka na wolny slot,
- `in_q.empty` / `out_q.empty` (16): liczba wolnych miejsc w kolejce,
- `in_q.full` / `out_q.full` (0): liczba żądań czekających na bramkę,
- `ev_q.empty` / `ev_q.full` (20 / 0): to samo dla bufora zdarzeń.

**Uwaga.** Same miejsca parkingowe też dałoby się zamodelować semaforem zliczającym zainicjowanym na pojemność (`sem_wait` przy wjeździe, `sem_post` przy wyjeździe). Nie robimy tak, bo bramka i tak musi atomowo sprawdzić listę aut (duplikaty), odrzucić żądanie zamiast czekać, a admin musi móc zmieniać pojemność. Dlatego mamy zwykły licznik `occupied` pod mutexem.

```c
sem_wait(&sh->slots);            /* max NSLOTS klientów naraz; reszta czeka na wolny slot */
```

---

## 9. Dlaczego semafory muszą leżeć w pamięci współdzielonej (`pshared = 1`)

**Definicja.** Nienazwany semafor POSIX (`sem_t`) to zwykła struktura w pamięci. Gdyby leżał w zwykłej zmiennej, po `fork()` każdy proces miałby **własną kopię** (pkt 2): bramka 1 zamykałaby swój semafor, a bramka 2 swój, więc nic by się nie synchronizowało. Dlatego wszystkie `sem_t` są polami `shared_t` w pamięci `MAP_SHARED`. Drugi argument `sem_init(&s, 1, wartość)`, czyli `pshared = 1`, mówi bibliotece, że semafor będzie używany przez różne **procesy**, a nie tylko wątki jednego procesu.

**Przykład z życia.** Lampka „zajęte” musi wisieć na wspólnych drzwiach, a nie na kopii drzwi w każdym mieszkaniu.

**Gdzie w projekcie.** `src/shm.c`, `shm_create` i `queue_init`:

```c
sem_init(&sh->parking_mutex, 1, 1);   /* pshared = 1, wartość 1 */
```

---

## 10. Sekcja krytyczna

**Definicja.** Fragment kodu, który korzysta ze wspólnych danych i w danej chwili może go wykonywać **najwyżej jeden** proces. Wejście chroni `sem_wait(mutex)`, wyjście `sem_post(mutex)`. Sekcja powinna być jak najkrótsza (nie wypisujemy w niej na ekran), ale musi obejmować **całą** operację, która ma być niepodzielna.

**Przykład z życia.** Jednoosobowa kabina bankomatu: w środku sprawdzasz saldo i wypłacasz, a nikt inny nie wypłaci w tym czasie z tego samego konta.

**Gdzie w projekcie.** `src/gate.c`, `gate_loop`: między `PARKING_LOCK(sh)` a `PARKING_UNLOCK(sh)` bramka sprawdza listę i licznik oraz zapisuje wynik.

---

## 11. Data race, race condition, operacja atomowa, `licznik++`

**Definicje.**
- **Data race** (wyścig danych): co najmniej dwa procesy/wątki **jednocześnie** sięgają do tej samej komórki pamięci, co najmniej jeden **zapisuje**, i nic (blokada, semafor) nie ustala kolejności tych dostępów.
- **Race condition** (sytuacja wyścigu): wynik programu zależy od tego, w jakiej kolejności system zaplanuje procesy. Data race to częsta przyczyna race condition, ale nie jedyna: można mieć race condition bez data race (np. każdy odczyt i zapis z osobna jest chroniony, ale „sprawdź” i „zapisz” są w dwóch osobnych sekcjach, patrz pkt 12).
- **Operacja atomowa:** wykonuje się w całości albo wcale; inny proces nie zobaczy stanu „w połowie”.

**Dlaczego `licznik++` nie jest atomowe** *(ilustracja)*. Procesor wykonuje trzy kroki: odczyt z pamięci do rejestru → dodanie 1 → zapis do pamięci. Dwa procesy, licznik = 5:

| Czas | Proces A | Proces B | licznik w pamięci |
|---|---|---|---|
| t1 | odczyt → rejestr = 5 | | 5 |
| t2 | | odczyt → rejestr = 5 | 5 |
| t3 | rejestr + 1 = 6 | | 5 |
| t4 | zapis 6 | rejestr + 1 = 6 | 6 |
| t5 | | zapis 6 | **6** (powinno być 7) |

**Przykład z życia.** Dwie osoby jednocześnie poprawiają tę samą komórkę w arkuszu „liczba gości: 5” na 6, każda po wpuszczeniu jednego gościa. Wynik: 6 zamiast 7.

**Gdzie w projekcie.** Trzy miejsca wyścigu: ostatnie wolne miejsce, wjazd+wyjazd naraz (pkt 12) i wspólna kolejka (pkt 13). W `src/gate.c` odczyt `occ = sh->occupied` i zapis `sh->occupied = occ + 1` są celowo rozdzielone opóźnieniem `RACE_DELAY_US`, tak jak w tabeli powyżej. Bez blokady (`make nolock`) wyścig widać od razu.

---

## 12. „Sprawdź, potem działaj” (check-then-act) i utracona aktualizacja (lost update)

**Definicja.** **Check-then-act:** proces sprawdza warunek („jest wolne miejsce?”), a potem działa na jego podstawie („wpuszczam”). Jeśli między sprawdzeniem a działaniem inny proces zmieni stan, decyzja jest oparta na nieaktualnych danych. **Lost update:** dwa procesy odczytują tę samą wartość, każdy zapisuje swoją nową wersję, a druga nadpisuje pierwszą.
**Rozwiązanie:** sprawdzenie i zapis w **jednej** sekcji krytycznej. Osobne zablokowanie odczytu i osobne zablokowanie zapisu nie wystarczy.

**Przykład z życia.** Dwie kasy kina sprzedają ostatni bilet na to samo miejsce, bo obie zobaczyły je jako wolne.

**Wyścig 1 – ostatnie wolne miejsce** (pojemność 10, zajęte 9, bez blokady):

| Czas | Bramka wjazdowa 1 (auto A) | Bramka wjazdowa 2 (auto B) | occupied | plates[9] |
|---|---|---|---|---|
| t1 | odczyt: zajęte = 9 < 10, wolna pozycja = 9 | | 9 | "" |
| t2 | | odczyt: zajęte = 9 < 10, wolna pozycja = 9 | 9 | "" |
| t3 | zapis: plates[9] = A, occupied = 10 | | 10 | A |
| t4 | | zapis: plates[9] = B, occupied = 10 | 10 | **B** |
| t5 | odpowiedź: A wjechał | odpowiedź: B wjechał | **10** | **B** |

Na parkingu stoi 11 aut, licznik pokazuje 10, a numer A zniknął z listy. Gdy A będzie chciał wyjechać, usłyszy „BRAK AUTA NA PARKINGU”.

**Wyścig 2 – jednoczesny wjazd i wyjazd** (5 aut, bez blokady):

| Czas | Bramka wjazdowa | Bramka wyjazdowa | occupied |
|---|---|---|---|
| t1 | odczyt 5 | | 5 |
| t2 | | odczyt 5 | 5 |
| t3 | zapis 5 + 1 = 6 | | 6 |
| t4 | | zapis 5 − 1 = 4 | 4 |
| t5 | | | **4** (stoi 5 aut) |

System „widzi” wolne miejsce, którego nie ma.

**Gdzie w projekcie.** `src/gate.c`: cały blok od `PARKING_LOCK` do `PARKING_UNLOCK`. Prawdziwy wynik demonstracji w wersji `NO_LOCK` (`docs/JAK_TO_DZIALA.md`, sekcja 6): `Wpuszczone: 20, odrzucone: 10` przy 10 miejscach.

```c
PARKING_LOCK(sh);
int occ = sh->occupied;          /* odczyt licznika – zapis dopiero po opóźnieniu */
... sprawdzenie ...
usleep(RACE_DELAY_US);           /* sztucznie poszerzone okno wyścigu (demo NO_LOCK) */
... sh->occupied = occ + 1; ...
PARKING_UNLOCK(sh);
```

---

## 13. Problem producent–konsument, bufor cykliczny, schemat `empty`/`full`/`mutex`

**Definicja.** Producenci wytwarzają elementy i wkładają je do bufora o ograniczonym rozmiarze, a konsumenci je wyjmują. Trzeba zapewnić, że: producent czeka, gdy bufor jest pełny; konsument czeka, gdy bufor jest pusty; dwóch naraz nie modyfikuje bufora.
**Bufor cykliczny:** tablica `buf[N]` z indeksami `head` (skąd czyta konsument) i `tail` (gdzie pisze producent). Po dojściu do końca indeks wraca na początek: `tail = (tail + 1) % N`.
**Trzy semafory:**
- `empty` = N: liczba wolnych miejsc (producent robi `sem_wait(empty)`),
- `full` = 0: liczba gotowych elementów (konsument robi `sem_wait(full)`),
- `mutex` = 1: chroni `head`/`tail` i sam zapis do tablicy.

**Kolejność ma znaczenie.** Producent: `sem_wait(empty)` → `sem_wait(mutex)` → zapis → `sem_post(mutex)` → `sem_post(full)`. Gdyby zamienić kolejność (najpierw `mutex`, potem `empty`) i bufor byłby pełny, producent zasnąłby z zajętym mutexem. Konsument nie mógłby wtedy wejść, żeby coś zabrać, i powstałoby zakleszczenie.

**Przykład z życia.** Okienko w barze: kucharz (producent) stawia talerze na ladzie z 16 miejscami, kelnerzy (konsumenci) je zabierają. Gdy lada jest pełna, kucharz czeka; gdy pusta, czekają kelnerzy.

**Gdzie w projekcie.** Dwie pary producent–konsument (`src/shm.c`):
- klient (producent) → bramki (konsumenci): kolejki `in_q` (wspólna dla dwóch bramek wjazdowych) i `out_q`, funkcje `req_push` / `req_pop`,
- bramki (producenci) → kontroler (konsument): bufor `ev_q`, funkcje `ev_push` / `ev_try_pop`.

Wyścig 3 (wspólna kolejka): bez `mutex` dwie bramki mogłyby jednocześnie odczytać to samo `head`. To samo żądanie zostałoby obsłużone dwa razy, kolejne pominięte, a jego klient czekałby w nieskończoność.

```c
void req_push(req_queue_t *q, const request_t *r)
{
    sem_wait(&q->empty);
    sem_wait(&q->mutex);
    q->buf[q->tail] = *r;
    q->tail = (q->tail + 1) % QSIZE;
    sem_post(&q->mutex);
    sem_post(&q->full);
}
```

---

## 14. Zakleszczenie (deadlock) i warunki Coffmana

**Definicja.** Zakleszczenie to sytuacja, w której grupa procesów czeka na siebie nawzajem i żaden nie może ruszyć. Do zakleszczenia potrzebne są jednocześnie **4 warunki Coffmana**:
1. **wzajemne wykluczanie:** zasób może mieć tylko jeden proces,
2. **trzymanie i czekanie:** proces trzyma zasób i czeka na kolejny,
3. **brak wywłaszczania:** zasobu nie da się odebrać siłą,
4. **cykliczne czekanie:** A czeka na B, B czeka na A.

Wystarczy złamać jeden warunek. Najprostszy sposób to ustalić **stałą kolejność blokad** (łamie warunek 4).

**Przykład z życia.** Dwa samochody na wąskim moście jadące z przeciwnych stron: każdy czeka, aż drugi się cofnie.

**Gdzie w projekcie.**
- **Kolejność blokad:** zawsze najpierw `parking_mutex`, potem `stats_mutex` (bramka, kontroler i `admin procesy` robią to tak samo). Gdyby kontroler brał je w odwrotnej kolejności, bramka mogłaby trzymać `parking_mutex` i czekać na `stats_mutex`, a kontroler odwrotnie.
- **Zdarzenie wysyłane po zwolnieniu blokady:** bramka robi `ev_push` dopiero **po** `PARKING_UNLOCK`. Gdyby trzymała `parking_mutex` i czekała na miejsce w pełnym buforze zdarzeń, a kontroler (jedyny, który opróżnia bufor) czekał na `parking_mutex`, żaden by nie ruszył.
- **`empty` przed `mutex`** w kolejkach (pkt 13).

---

## 15. Zagłodzenie (starvation)

**Definicja.** Proces jest zagłodzony, gdy w nieskończoność nie dostaje zasobu, bo inni ciągle go wyprzedzają, choć system jako całość działa (to nie zakleszczenie).

**Przykład z życia.** Kierowca na podporządkowanej drodze, który nie może wyjechać, bo ruch na głównej nigdy się nie kończy.

**Gdzie w projekcie.** Semafory POSIX w Linuksie budzą czekających mniej więcej w kolejności przyjścia, a sekcje krytyczne są krótkie, więc zagłodzenie praktycznie nie występuje. Widać jednak, że planista nie dzieli pracy po równo. Przy mieszanym obciążeniu bramka 1 obsłużyła 62 żądania, a bramka 2 tylko 4 (`admin procesy` z testu obciążeniowego). Teoretycznie klient mógłby długo czekać na wolny slot (`slots`), gdyby inni wciąż go wyprzedzali.

---

## 16. Aktywne czekanie a blokowanie na semaforze

**Definicja.** **Aktywne czekanie** (*busy waiting*): proces w pętli sprawdza warunek (`while (!gotowe) ;`) i zużywa 100% procesora na nic. **Blokowanie:** proces woła `sem_wait`, jądro go usypia i nie dostaje on procesora, dopóki ktoś nie zrobi `sem_post`.

**Przykład z życia.** Aktywne czekanie to dzwonienie co 5 sekund do kuriera z pytaniem, czy już jedzie. Blokowanie to czekanie na dzwonek do drzwi.

**Gdzie w projekcie.** Bramki śpią na `sem_wait(&q->full)` w `req_pop`, gdy nie ma żądań, a klient śpi na `sem_wait(reply_ready[slot])`. P0 śpi w `pause()`. Kontroler celowo co 0,5 s budzi się sam (`usleep`), bo i tak musi odświeżać ekran; bufor zdarzeń czyta nieblokująco (`sem_trywait`). Zablokowana bramka sprawdza stan co 200 ms (`usleep(200000)`). To łagodna forma odpytywania, akceptowalna przy tak rzadkim sprawdzaniu.

---

## 17. Niezmiennik (invariant) i wykrywanie błędów przez kontroler

**Definicja.** Niezmiennik to warunek, który musi być prawdziwy zawsze, gdy nikt nie jest w trakcie zmiany danych (czyli poza sekcją krytyczną). Złamany niezmiennik dowodzi błędu w programie.

**Przykład z życia.** W kasie sklepu: gotówka w szufladzie = stan początkowy + suma paragonów. Jeśli się nie zgadza, ktoś się pomylił.

**Gdzie w projekcie.** `src/controller.c` co 0,5 s pod `parking_mutex` + `stats_mutex` sprawdza:
- `zajęte == liczba aut na liście` (licznik zgadza się z listą `plates[]`),
- `zajęte == wpuszczone − wypuszczone` (`admitted − departed`; te liczniki są pod osobnym `stats_mutex`, który `NO_LOCK` nie wyłącza, więc są zawsze wiarygodne).

Celowo NIE sprawdzamy `zajęte ≤ pojemność`, bo admin może legalnie zmniejszyć pojemność poniżej liczby aut. Po złamaniu kontroler przechodzi na stałe w stan `BŁĄD`:

```
 Kontroler:          BŁĄD   Kontrola spójności: BŁĄD
 BŁĄD: zajęte=10, aut na liście=10, wpuszczone-wypuszczone=20
```

---

## Słowniczek

| Pojęcie | Jedno zdanie |
|---|---|
| Proces | Uruchomiony program z własną pamięcią i numerem PID. |
| PID | Unikalny numer procesu w systemie. |
| `fork()` | Tworzy kopię procesu; zwraca 0 w dziecku i PID dziecka w rodzicu. |
| Copy-on-write | Pamięć po `fork()` jest kopiowana dopiero przy pierwszym zapisie. |
| `waitpid()` | Rodzic odbiera kod wyjścia zakończonego dziecka. |
| Zombie | Zakończone dziecko, którego rodzic jeszcze nie odebrał przez `wait`. |
| Sierota | Dziecko, którego rodzic się zakończył; przejmuje je `init`. |
| Sygnał | Asynchroniczne powiadomienie procesu (np. `SIGINT` po Ctrl+C). |
| Handler | Funkcja wywoływana po nadejściu sygnału. |
| Pamięć współdzielona | Obszar RAM widoczny w kilku procesach naraz. |
| `MAP_SHARED` | Flaga `mmap`: zapisy trafiają do wspólnego obiektu, nie do prywatnej kopii. |
| Semafor | Licznik ≥ 0 z niepodzielnymi operacjami P (`sem_wait`) i V (`sem_post`). |
| Semafor binarny | Semafor o wartościach 0/1, używany jako blokada. |
| Mutex | Blokada wzajemnego wykluczania z właścicielem. |
| Semafor zliczający | Semafor liczący dostępne egzemplarze zasobu. |
| `pshared = 1` | Semafor używany przez różne procesy (musi leżeć w pamięci współdzielonej). |
| Sekcja krytyczna | Kod korzystający ze wspólnych danych, wykonywany przez najwyżej jeden proces naraz. |
| Data race | Równoczesny, niesynchronizowany dostęp do tych samych danych, w tym co najmniej jeden zapis. |
| Race condition | Wynik programu zależy od kolejności wykonania procesów. |
| Operacja atomowa | Wykonuje się w całości albo wcale, bez widocznych stanów pośrednich. |
| Check-then-act | Sprawdzenie warunku i działanie na jego podstawie; musi być w jednej sekcji krytycznej. |
| Lost update | Utrata zapisu, gdy dwa procesy nadpisują wartość odczytaną w tym samym czasie. |
| Producent–konsument | Wzorzec wymiany danych przez ograniczony bufor (`empty`, `full`, `mutex`). |
| Bufor cykliczny | Tablica z indeksami `head`/`tail` zawijanymi modulo rozmiar. |
| Deadlock | Procesy czekają na siebie nawzajem i żaden nie może ruszyć. |
| Warunki Coffmana | 4 warunki konieczne do zakleszczenia. |
| Starvation | Proces w nieskończoność nie dostaje zasobu, choć system działa. |
| Busy waiting | Czekanie w pętli zużywające procesor. |
| Niezmiennik | Warunek, który zawsze musi być prawdziwy poza sekcją krytyczną. |
