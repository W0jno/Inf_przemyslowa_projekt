# Inteligentny system zarządzania parkingiem samochodowym

## 1. Opis problemu

System zarządzania parkingiem samochodowym o ograniczonej liczbie miejsc parkingowych. Parking posiada dwie niezależne bramki wjazdowe oraz jedną bramkę wyjazdową.

Zadaniem systemu jest kontrolowanie, które samochody znajdują się na parkingu, obsługa wjazdów i wyjazdów oraz zapobieganie przekroczeniu maksymalnej liczby dostępnych miejsc.

Program główny (P0) tworzy pamięć współdzieloną i uruchamia cztery procesy potomne: dwie bramki wjazdowe, bramkę wyjazdową oraz kontroler parkingu. Łącznie w systemie działa więc pięć procesów. Dodatkowo dostępny jest osobny program klienta, który wysyła żądania wjazdu i wyjazdu oraz odczytuje stan parkingu.

Procesy komunikują się przez pamięć współdzieloną, a dostęp do wspólnych danych synchronizowany jest za pomocą semaforów umieszczonych w tej pamięci.

## 2. Aktorzy

- **Program główny (P0)** – tworzy pamięć współdzieloną i semafory, uruchamia procesy potomne funkcją `fork()`. Po zakończeniu pracy (Ctrl+C) zatrzymuje procesy potomne, odbiera ich status (`waitpid()`) i usuwa pamięć współdzieloną.
- **Bramka wjazdowa nr 1 (proces 1)** – pobiera żądania wjazdu ze wspólnej kolejki wjazdowej, sprawdza dostępność miejsc i wpuszcza lub odrzuca samochód.
- **Bramka wjazdowa nr 2 (proces 2)** – działa tak samo jak bramka nr 1 i pobiera żądania z tej samej kolejki. Obie bramki rywalizują o te same żądania i te same miejsca parkingowe.
- **Bramka wyjazdowa (proces 3)** – pobiera żądania wyjazdu z kolejki wyjazdowej, usuwa samochód z listy zaparkowanych i zwalnia miejsce.
- **Kontroler parkingu (proces 4)** – odbiera zdarzenia od bramek, prowadzi historię, wyświetla stan parkingu i sprawdza poprawność danych.
- **Klient** – osobny program. Jedno uruchomienie to jedno żądanie: wjazd, wyjazd albo odczyt stanu. Klient czeka na odpowiedź bramki i wypisuje wynik.
- **Administrator** – operator systemu zarządzający parkingiem przez osobny program (rozszerzenie na ocenę 4).

## 3. Obiekty

**Parking:**
- Pojemność (maksymalna liczba miejsc): domyślnie 10
- Liczba zajętych miejsc: 0 – pojemność
- Lista zaparkowanych samochodów (numery rejestracyjne)
- Wartości wyliczane (nieprzechowywane):
  - liczba wolnych miejsc = pojemność − zajęte,
  - stan: PEŁNY, gdy zajęte ≥ pojemność, w przeciwnym razie DOSTĘPNY.

Przechowywane są tylko dane źródłowe, ponieważ każde dodatkowe pole przechowywane osobno mogłoby się rozsynchronizować z pozostałymi.

**Bramki (wjazdowe i wyjazdowa):**
- Stan: {AKTYWNA, ZABLOKOWANA} – bramkę może zablokować administrator
- Liczba obsłużonych żądań
- Identyfikator procesu (PID)

**Kontroler parkingu:**
- Stan: {AKTYWNY, BŁĄD}
- Liczba zarejestrowanych zdarzeń
- Historia ostatnich 20 zdarzeń (bufor cykliczny)

**Żądanie:**
- Typ: {WJAZD, WYJAZD}
- Numer rejestracyjny samochodu
- Status: {OCZEKUJE, W TRAKCIE, ZREALIZOWANE, ODRZUCONE}
- Powód odrzucenia: {PARKING PEŁNY, AUTO JUŻ NA PARKINGU, BRAK AUTA NA PARKINGU}
- Numer slotu odpowiedzi – miejsce w pamięci współdzielonej, w którym bramka zostawia wynik dla klienta

**Kolejki żądań** (bufory cykliczne w pamięci współdzielonej):
- Kolejka wjazdowa – wspólna dla obu bramek wjazdowych
- Kolejka wyjazdowa – obsługiwana przez bramkę wyjazdową
- Pojemność każdej kolejki: np. 16 żądań

**Zdarzenie:**
- Czas, typ {WJAZD, WYJAZD, ODMOWA}, numer rejestracyjny, bramka

## 4. Zasada działania

1. Program główny tworzy obszar pamięci współdzielonej (`shm_open()`, `ftruncate()`, `mmap()`) i inicjalizuje w nim semafory.
2. Program główny uruchamia cztery procesy potomne funkcją `fork()` i czeka na sygnał zakończenia.
3. Klient rezerwuje wolny slot odpowiedzi, tworzy żądanie i umieszcza je w odpowiedniej kolejce (status OCZEKUJE).
4. Wolna bramka pobiera żądanie z kolejki (status W TRAKCIE). Gdy kolejka jest pusta, bramka czeka na semaforze, nie zużywając procesora.
5. **Wjazd:** bramka w sekcji krytycznej sprawdza, czy samochodu nie ma już na parkingu i czy jest wolne miejsce. Jeśli tak, dopisuje samochód do listy i zwiększa licznik zajętych miejsc.
6. Jeśli parking jest pełny albo samochód już na nim stoi, żądanie zostaje odrzucone z odpowiednim powodem.
7. **Wyjazd:** bramka w sekcji krytycznej szuka samochodu na liście. Jeśli go znajdzie, usuwa go i zmniejsza licznik zajętych miejsc, w przeciwnym razie odrzuca żądanie.
8. Bramka zapisuje wynik w slocie odpowiedzi i budzi klienta (`sem_post()`). Klient wypisuje wynik i kończy działanie.
9. Bramka umieszcza zdarzenie w buforze zdarzeń, a kontroler je pobiera i dopisuje do historii.
10. Kontroler co sekundę odświeża ekran ze stanem parkingu i sprawdza niezmienniki:
    - zajęte ≤ pojemność,
    - zajęte = liczba samochodów na liście.

    Złamanie któregokolwiek z nich przełącza kontroler w stan BŁĄD i powoduje wypisanie komunikatu.
11. Po naciśnięciu Ctrl+C program główny kończy procesy potomne, odbiera ich status (`waitpid()`), niszczy semafory i usuwa pamięć współdzieloną (`shm_unlink()`).

## 5. Problem data race

Sytuacja wyścigu (data race) występuje, gdy co najmniej dwa procesy jednocześnie korzystają z tych samych danych, co najmniej jeden z nich je modyfikuje, a nic nie ustala kolejności tych dostępów. W projekcie występują trzy takie miejsca.

### 5.1 Ostatnie wolne miejsce (dwie bramki wjazdowe)

Parking posiada 10 miejsc, z czego 9 jest zajętych.

1. Bramka nr 1 odczytuje liczbę zajętych miejsc: 9.
2. Bramka nr 2 również odczytuje liczbę zajętych miejsc: 9.
3. Obie bramki stwierdzają, że dostępne jest jeszcze jedno miejsce, i obie znajdują na liście tę samą wolną pozycję.
4. Obie wpuszczają samochód, wpisują jego numer w tę samą pozycję listy i zapisują nową wartość licznika: 10.
5. Na parkingu stoi 11 samochodów, licznik wskazuje 10, a numer jednego z samochodów został nadpisany. Gdy ten samochód będzie chciał wyjechać, system odpowie „brak auta na parkingu”.

### 5.2 Jednoczesny wjazd i wyjazd (utracona aktualizacja)

Na parkingu stoi 5 samochodów.

1. Bramka wjazdowa odczytuje licznik: 5.
2. Bramka wyjazdowa odczytuje licznik: 5.
3. Bramka wjazdowa zapisuje 6.
4. Bramka wyjazdowa zapisuje 4.
5. Jeden samochód wjechał, a drugi wyjechał, więc na parkingu nadal stoi 5 samochodów, ale licznik wskazuje 4. System „widzi” wolne miejsce, którego nie ma.

### 5.3 Wspólna kolejka wjazdowa

Obie bramki jednocześnie odczytują początek kolejki (`head`). To samo żądanie zostaje obsłużone dwa razy, a kolejne zostaje pominięte, więc jego klient czeka w nieskończoność. Analogicznie dwóch klientów jednocześnie dopisujących żądanie na koniec kolejki (`tail`) może nadpisać nawzajem swoje żądania.

### Rozwiązanie

Zastosowanie semaforów POSIX umieszczonych w pamięci współdzielonej (`sem_init()` z parametrem `pshared = 1`). Semafor poza pamięcią współdzieloną nie zadziała, ponieważ po `fork()` każdy proces miałby własną kopię.

| Semafor | Wartość początkowa | Zadanie |
|---|---|---|
| `parking_mutex` | 1 | chroni licznik, listę samochodów i stany bramek |
| `in_mutex`, `out_mutex` | 1 | chronią `head` i `tail` kolejek żądań |
| `in_empty`, `out_empty` | pojemność kolejki | klient czeka, gdy kolejka jest pełna |
| `in_full`, `out_full` | 0 | bramka czeka, gdy nie ma żądań |
| `ev_mutex`, `ev_empty`, `ev_full` | 1, 20, 0 | bufor zdarzeń między bramkami a kontrolerem |
| `reply_ready[i]` | 0 | budzi klienta czekającego na wynik w slocie `i` |
| `slots` + `slots_mutex` | liczba slotów, 1 | przydział slotów odpowiedzi klientom |

Przed sprawdzeniem stanu parkingu proces bramki musi zająć semafor `parking_mutex`. Dopiero wtedy odczytuje stan, sprawdza dostępność miejsca i aktualizuje dane. Po zakończeniu operacji zwalnia semafor, dzięki czemu kolejny proces może bezpiecznie wykonać swoje zadanie.

Kluczowe jest to, że **sprawdzenie i zapis muszą znajdować się w jednej sekcji krytycznej**. Osobne zablokowanie odczytu i osobne zablokowanie zapisu nie wystarczy, ponieważ inny proces może wykonać swoją operację pomiędzy nimi.

### Demonstracja

- `make nolock` kompiluje wersję z wyłączoną blokadą `parking_mutex` (makro `NO_LOCK`). Kolejki pozostają chronione, aby żądania nie ginęły.
- Między sprawdzeniem a zapisem bramka wykonuje `usleep(RACE_DELAY_US)` (np. 2 ms). Poszerza to okno wyścigu; bez tego przy pojedynczych żądaniach wyścig praktycznie nie występuje.
- `./klient --burst 30` tworzy 30 procesów (`fork()`), z których każdy jednocześnie wysyła żądanie wjazdu z innym numerem rejestracyjnym.
- **Wersja z semaforami:** wpuszczonych zostaje dokładnie 10 samochodów, pozostałe 20 żądań zostaje odrzuconych, kontroler pozostaje w stanie AKTYWNY.
- **Wersja `NO_LOCK`:** wpuszczonych zostaje więcej niż 10 samochodów, a kontroler przechodzi w stan BŁĄD i wypisuje niezgodność, np. `BŁĄD: zajęte=10, aut na liście=9`.

## 6. Przykład działania

Poniższe wyniki są przykładowe; dokładna treść komunikatów zależy od implementacji.

**Klient:**

```
$ ./klient wjazd SZ12345
ZREALIZOWANE: SZ12345 wjechał (bramka 1), wolne miejsca: 9/10

$ ./klient wjazd SZ12345
ODRZUCONE: samochód SZ12345 jest już na parkingu

$ ./klient wyjazd PO55555
ODRZUCONE: brak samochodu PO55555 na parkingu

$ ./klient stan
Zajęte: 1/10, wolne: 9, stan: DOSTĘPNY
```

**Ekran kontrolera:**

```
 PARKING                                    09:42:15
 Zajęte: 10/10   Wolne: 0   Stan: PEŁNY
 Bramka wjazdowa 1:  AKTYWNA  (obsłużono 7)
 Bramka wjazdowa 2:  AKTYWNA  (obsłużono 6)
 Bramka wyjazdowa:   AKTYWNA  (obsłużono 3)
 Kontroler:          AKTYWNY
 ──────────────────────────────────────────────
 09:42:13  WJAZD   SZ12345  bramka 1
 09:42:14  WYJAZD  ZS98765  bramka wyjazdowa
 09:42:15  ODMOWA  PO11111  bramka 2 (parking pełny)
```

## 7. Wykorzystane mechanizmy systemu operacyjnego

- **Zarządzanie procesami (`fork()`, `waitpid()`)** – program główny tworzy cztery procesy potomne, a klient w trybie `--burst` tworzy wiele procesów jednocześnie. `waitpid()` zapobiega powstawaniu procesów zombie.
- **Pamięć współdzielona (`shm_open()`, `ftruncate()`, `mmap()`, `shm_unlink()`)** – przechowuje stan parkingu, kolejki żądań, bufor zdarzeń i sloty odpowiedzi. Klient i administrator dołączają do istniejącego obszaru przez `shm_open()`.
- **Semafory POSIX (`sem_init()`, `sem_wait()`, `sem_post()`, `sem_destroy()`)** – nienazwane semafory umieszczone w pamięci współdzielonej, chroniące wspólne dane i synchronizujące procesy.
- **Producent–konsument** – w projekcie występują dwie takie pary:
  - klient (producent) → bramki (konsumenci): kolejki żądań,
  - bramki (producenci) → kontroler (konsument): bufor zdarzeń.

  Obie korzystają z klasycznego schematu trzech semaforów: `empty`, `full` i `mutex`.
- **Sekcja krytyczna** – fragment kodu, który sprawdza i aktualizuje stan parkingu jako jedną, niepodzielną operację.
- **Sygnały (`SIGINT`)** – łagodne zakończenie pracy systemu i usunięcie zasobów.

## 8. Możliwości rozbudowy

### Ocena 3 – podstawowy system

- Program główny, cztery procesy potomne i osobny program klienta.
- Obsługa wjazdów, wyjazdów i odczytu stanu; lista zaparkowanych samochodów i odrzucanie duplikatów.
- Pamięć współdzielona i semafory zabezpieczające sekcje krytyczne.
- Implementacja problemu producent–konsument (kolejki żądań i bufor zdarzeń).
- Kontroler: historia zdarzeń, ekran stanu, sprawdzanie niezmienników.
- Demonstracja data race (`make nolock`, `./klient --burst`) i jego eliminacji.
- Poprawne zamykanie (Ctrl+C): brak procesów zombie, usunięta pamięć współdzielona.

### Ocena 4 – panel administratora

Osobny program `admin` korzystający z tej samej pamięci współdzielonej. Wszystkie zmiany wykonywane są pod ochroną `parking_mutex`.

- Podgląd liczby zajętych i wolnych miejsc oraz listy zaparkowanych samochodów.
- Historia wjazdów i wyjazdów.
- Blokowanie i odblokowywanie wybranych bramek. Zablokowana bramka nie pobiera żądań, więc obsługuje je druga bramka wjazdowa. Gdy obie bramki wjazdowe są zablokowane, żądania czekają w kolejce do czasu odblokowania.
- Zmiana maksymalnej pojemności parkingu. Zmniejszenie pojemności poniżej liczby zajętych miejsc jest dozwolone; parking pozostaje wtedy w stanie PEŁNY, dopóki nie wyjedzie odpowiednia liczba samochodów.
- Podgląd stanu poszczególnych procesów (PID, stan, liczba obsłużonych żądań).

### Ocena 5 – komunikacja sieciowa

- Serwer TCP/IP obsługujący połączenia klientów. Dla każdego połączenia serwer tworzy proces (`fork()`), który umieszcza żądanie w kolejce i odsyła odpowiedź przez gniazdo. Bramki i kontroler działają bez zmian.
- Możliwość połączenia z systemem z innego komputera.
- Zdalne wysyłanie żądań wjazdu i wyjazdu.
- Zdalne sprawdzanie dostępności miejsc parkingowych.
- Komunikacja za pomocą gniazd sieciowych (socket).
