/*
 * admin.c – panel administratora (bin/admin), rozszerzenie na ocenę 4.
 * Osobny program dołączający do pamięci współdzielonej; jedno uruchomienie = jedna komenda:
 * stan, historia, procesy, blokuj/odblokuj bramkę, zmiana pojemności.
 * Wszystkie odczyty i zmiany stanu parkingu pod parking_mutex, historia pod stats_mutex.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "common.h"

static const char *gate_name[3] = { "Bramka wjazdowa 1", "Bramka wjazdowa 2", "Bramka wyjazdowa " };

/* admin stan: liczby i lista zaparkowanych aut – jeden spójny odczyt pod blokadą parkingu. */
static void show_state(shared_t *sh)
{
    PARKING_LOCK(sh);                    /* bez blokady lista mogłaby się zmienić w trakcie wypisywania */
    printf("Zajęte: %d/%d, wolne: %d, pojemność: %d, stan: %s\nZaparkowane samochody:\n",
           sh->occupied, sh->capacity, free_spots(sh), sh->capacity, park_state_str(sh));
    for (int i = 0, n = 0; i < MAX_SPOTS; i++)
        if (sh->plates[i][0] != '\0')
            printf(" %2d. %s\n", ++n, sh->plates[i]);
    PARKING_UNLOCK(sh);
}

/* admin historia: ostatnie (max 20) zdarzenia z bufora cyklicznego, od najstarszego. */
static void show_history(shared_t *sh)
{
    sem_wait(&sh->stats_mutex);          /* historię dopisuje kontroler; bez blokady pół-zapisany wpis */
    printf("Historia (ostatnie %d z %ld zdarzeń):\n", sh->hist_count, sh->events);
    for (int k = sh->hist_count; k > 0; k--)
        print_event(&sh->history[(sh->events - k) % HISTORY]);
    sem_post(&sh->stats_mutex);
}

/* admin procesy: PID, stan i liczba obsłużonych żądań bramek + stan kontrolera. */
static void show_procs(shared_t *sh)
{
    PARKING_LOCK(sh);                    /* kolejność parking → stats, jak w bramkach i kontrolerze */
    sem_wait(&sh->stats_mutex);
    for (int i = 0; i < 3; i++)
        printf("%s  PID %-7d obsłużono %-5d %s\n", gate_name[i], sh->gates[i].pid,
               sh->gates[i].served, sh->gates[i].state == GATE_BLOCKED ? "ZABLOKOWANA" : "AKTYWNA");
    printf("Kontroler          PID %-7d zdarzeń   %-5ld %s\n", sh->ctrl_pid,
           sh->events, sh->ctrl_state == CTRL_ERROR ? "BŁĄD" : "AKTYWNY");
    sem_post(&sh->stats_mutex);
    PARKING_UNLOCK(sh);
}

int main(int argc, char **argv)
{
    const char *cmd = argc > 1 ? argv[1] : "";
    if (argc == 2 && !strcmp(cmd, "stan"))     { show_state(shm_attach());   return 0; }
    if (argc == 2 && !strcmp(cmd, "historia")) { show_history(shm_attach()); return 0; }
    if (argc == 2 && !strcmp(cmd, "procesy"))  { show_procs(shm_attach());   return 0; }
    if (argc == 3 && (!strcmp(cmd, "blokuj") || !strcmp(cmd, "odblokuj"))) {
        shared_t *sh = shm_attach();
        int g = atoi(argv[2]) - 1;       /* 1..3 → indeks 0..2 */
        PARKING_LOCK(sh);                /* bramka czyta swój stan pod tą samą blokadą */
        sh->gates[g].state = !strcmp(cmd, "blokuj") ? GATE_BLOCKED : GATE_ACTIVE;
        PARKING_UNLOCK(sh);
        printf("%s: %s\n", gate_name[g], !strcmp(cmd, "blokuj") ? "ZABLOKOWANA" : "AKTYWNA");
        return 0;
    }
    if (argc == 3 && !strcmp(cmd, "pojemnosc")) {
        shared_t *sh = shm_attach();
        PARKING_LOCK(sh);                /* bez blokady bramka mogłaby sprawdzać miejsce przy starej pojemności */
        int old = sh->capacity;
        sh->capacity = atoi(argv[2]);    /* zmniejszenie poniżej zajętych dozwolone → stan PEŁNY */
        printf("Pojemność: %d -> %d, zajęte: %d, wolne: %d, stan: %s\n", old, sh->capacity,
               sh->occupied, free_spots(sh), park_state_str(sh));
        PARKING_UNLOCK(sh);
        return 0;
    }
    printf("Użycie: ./bin/admin <komenda>\n  stan | historia | procesy\n"
           "  blokuj <1-3> | odblokuj <1-3>\n  pojemnosc <1-%d>\n", MAX_SPOTS);
    return 0;
}
