/*
 * gate.c – bramki: wjazdowe nr 1 i 2 (id 0, 1, wspólna kolejka in_q) oraz wyjazdowa (id 2, out_q).
 * Wykonywane przez 3 procesy potomne P0. Każda bramka jest konsumentem żądań
 * i producentem zdarzeń dla kontrolera. Tu znajduje się sekcja krytyczna parkingu,
 * czyli miejsce eliminacji data race (wyścigi nr 1 i 2, patrz docs/TEORIA.md).
 */
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include "common.h"

/* Pętla bramki (nigdy nie wraca). id: 0, 1 = wjazdowe, 2 = wyjazdowa. Nic nie wypisuje. */
void gate_loop(shared_t *sh, int id)
{
    req_queue_t *q = id < 2 ? &sh->in_q : &sh->out_q;
    for (;;) {
        PARKING_LOCK(sh);                /* stan bramki zmienia admin, więc czytamy pod blokadą */
        int blocked = sh->gates[id].state == GATE_BLOCKED;
        PARKING_UNLOCK(sh);
        if (blocked) {                   /* zablokowana: nie pobiera żądań, przejmuje je druga bramka */
            usleep(200000);
            continue;
        }

        request_t r;
        req_pop(q, &r);                  /* śpi na semaforze full, gdy kolejka jest pusta */
        sh->replies[r.slot].status = ST_IN_PROGRESS;   /* W TRAKCIE */

        /* SEKCJA KRYTYCZNA: sprawdzenie i zapis MUSZĄ być w jednej blokadzie. Bez niej dwie
         * bramki odczytałyby zajęte=9 i obie wpuściły auto na ostatnie miejsce (wyścig 1),
         * a wjazd i wyjazd naraz zgubiłyby jedną aktualizację licznika (wyścig 2). */
        PARKING_LOCK(sh);
        int occ = sh->occupied;          /* odczyt licznika – zapis dopiero po opóźnieniu */
        int found = -1, empty = -1;
        for (int i = 0; i < MAX_SPOTS; i++) {   /* szukamy auta i pierwszej wolnej pozycji listy */
            if (strcmp(sh->plates[i], r.plate) == 0) found = i;
            if (empty < 0 && sh->plates[i][0] == '\0') empty = i;
        }
        reject_t why;
        if (r.type == REQ_IN)            /* wjazd: auto nie może już stać na parkingu i musi być miejsce */
            why = found >= 0 ? RJ_ALREADY_IN : (occ >= sh->capacity || empty < 0) ? RJ_FULL : RJ_NONE;
        else                             /* wyjazd: auto musi być na liście */
            why = found < 0 ? RJ_NOT_FOUND : RJ_NONE;

        usleep(RACE_DELAY_US);           /* sztucznie poszerzone okno wyścigu (demo NO_LOCK) */

        if (why == RJ_NONE) {
            if (r.type == REQ_IN) {      /* wpisanie auta na wolną pozycję i zajęcie miejsca */
                snprintf(sh->plates[empty], PLATE_LEN, "%s", r.plate);
                sh->occupied = occ + 1;
            } else {                     /* wyczyszczenie pozycji i zwolnienie miejsca */
                sh->plates[found][0] = '\0';
                sh->occupied = occ - 1;
            }
            /* Liczniki kontrolera zmieniamy w tej samej sekcji parkingu (kolejność blokad:
             * parking → stats, jak w kontrolerze, więc nie ma zakleszczenia). Bez stats_mutex
             * dwie bramki mogłyby zgubić zwiększenie admitted. */
            sem_wait(&sh->stats_mutex);
            if (r.type == REQ_IN) sh->admitted++; else sh->departed++;
            sem_post(&sh->stats_mutex);
        }
        sh->gates[id].served++;
        int free_after = free_spots(sh);
        PARKING_UNLOCK(sh);

        /* Wynik do slotu klienta i pobudka. Po sem_post slot należy już do klienta. */
        reply_t *rep = &sh->replies[r.slot];
        rep->status = why == RJ_NONE ? ST_DONE : ST_REJECTED;
        rep->reason = why;
        rep->gate = id + 1;
        rep->free_after = free_after;
        sem_post(&sh->reply_ready[r.slot]);

        /* Zdarzenie wysyłamy PO zwolnieniu parking_mutex: gdyby bramka trzymała blokadę
         * i czekała na miejsce w pełnym buforze, a kontroler czekał na tę blokadę,
         * żaden by nie ruszył dalej (zakleszczenie). */
        event_t e = { .time = time(NULL), .gate = id + 1, .reason = why,
                      .type = why != RJ_NONE ? EV_REJECT : r.type == REQ_IN ? EV_IN : EV_OUT };
        snprintf(e.plate, PLATE_LEN, "%s", r.plate);
        ev_push(&sh->ev_q, &e);
    }
}
