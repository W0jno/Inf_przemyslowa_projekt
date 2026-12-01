/*
 * controller.c – kontroler parkingu (4. proces potomny P0).
 * Konsument zdarzeń od bramek: prowadzi historię, co 0,5 s rysuje ekran stanu
 * i sprawdza niezmienniki (kontrola spójności OK / BŁĄD). Wykrywa skutki data race
 * w wersji NO_LOCK. Jedyny proces, który pisze na ekran terminala parkingu.
 */
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include "common.h"

#define GREEN "\033[32m"
#define RED   "\033[31m"
#define RESET "\033[0m"

static char err_msg[128];   /* opis pierwszej wykrytej niezgodności (pamięć prywatna kontrolera) */

/* Wypisuje tekst na zielono (bad = 0) albo na czerwono (bad = 1). */
static void put(const char *s, int bad)
{
    printf("%s%s" RESET, bad ? RED : GREEN, s);
}

/* Pętla kontrolera (nigdy nie wraca): odbiór zdarzeń → kontrola → ekran → 0,5 s snu. */
void controller_loop(shared_t *sh)
{
    static const char *gate_name[3] = { "Bramka wjazdowa 1:", "Bramka wjazdowa 2:", "Bramka wyjazdowa: " };
    for (;;) {
        event_t e;
        while (ev_try_pop(&sh->ev_q, &e)) {      /* odbierz wszystkie oczekujące zdarzenia */
            sem_wait(&sh->stats_mutex);          /* historię czyta też admin; bez blokady zobaczyłby pół wpisu */
            sh->history[sh->events % HISTORY] = e;   /* bufor cykliczny: najstarszy wpis nadpisany */
            sh->events++;
            if (sh->hist_count < HISTORY) sh->hist_count++;
            sem_post(&sh->stats_mutex);
        }

        /* Spójny odczyt: bramki zmieniają occupied, plates i admitted/departed w jednej sekcji
         * parking_mutex, więc pod obiema blokadami (kolejność parking → stats) widzimy zawsze
         * stan „przed” albo „po” operacji, nigdy w połowie. */
        PARKING_LOCK(sh);
        sem_wait(&sh->stats_mutex);
        int cap = sh->capacity, occ = sh->occupied, fr = free_spots(sh), listed = 0;
        const char *pstate = park_state_str(sh);
        for (int i = 0; i < MAX_SPOTS; i++)
            listed += sh->plates[i][0] != '\0';
        long diff = sh->admitted - sh->departed;
        /* Niezmienniki: zajęte == aut na liście oraz zajęte == wpuszczone − wypuszczone.
         * (zajęte ≤ pojemność celowo nie: admin może legalnie zmniejszyć pojemność.) */
        if ((occ != listed || occ != diff) && sh->ctrl_state != CTRL_ERROR) {
            sh->ctrl_state = CTRL_ERROR;         /* BŁĄD zostaje na stałe, żeby nie zniknął z ekranu */
            snprintf(err_msg, sizeof err_msg, "BŁĄD: zajęte=%d, aut na liście=%d, wpuszczone-wypuszczone=%ld",
                     occ, listed, diff);
        }
        int bad = sh->ctrl_state == CTRL_ERROR;
        gate_t g[3];
        memcpy(g, sh->gates, sizeof g);
        event_t hist[HISTORY];
        memcpy(hist, sh->history, sizeof hist);
        long nev = sh->events;
        int n = sh->hist_count < 8 ? sh->hist_count : 8;
        sem_post(&sh->stats_mutex);
        PARKING_UNLOCK(sh);

        /* Rysowanie z lokalnej kopii, już bez blokad (printf jest wolny). */
        char now[9];
        fmt_time(time(NULL), now);
        printf("\033[H\033[2J PARKING                                    %s\n", now);
        printf(" Zajęte: %d/%d   Wolne: %d   Stan: ", occ, cap, fr);
        put(pstate, fr == 0);
        for (int i = 0; i < 3; i++) {
            printf("\n %s  ", gate_name[i]);
            put(g[i].state == GATE_BLOCKED ? "ZABLOKOWANA" : "AKTYWNA", g[i].state == GATE_BLOCKED);
            printf("  (obsłużono %d)", g[i].served);
        }
        printf("\n Kontroler:          ");
        put(bad ? "BŁĄD" : "AKTYWNY", bad);
        printf("   Kontrola spójności: ");
        put(bad ? "BŁĄD" : "OK", bad);
        if (bad) printf("\n " RED "%s" RESET, err_msg);
        printf("\n ──────────────────────────────────────────────\n");
        for (int k = n; k > 0; k--)              /* 8 ostatnich zdarzeń, najnowsze na dole */
            print_event(&hist[(nev - k) % HISTORY]);
        fflush(stdout);                          /* stdout może być plikiem (log) – wymuś zapis */
        usleep(500000);
    }
}
