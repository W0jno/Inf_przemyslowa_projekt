/*
 * parking.c – program główny P0 (bin/parking).
 * Tworzy pamięć współdzieloną i semafory, uruchamia przez fork() 3 bramki i kontroler,
 * czeka na Ctrl+C (operator: shutdown), potem kończy dzieci, odbiera ich status
 * (waitpid – brak zombie) i usuwa pamięć. Wymogi: fork, pamięć współdzielona, sprzątanie.
 */
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/wait.h>
#include <unistd.h>
#include "common.h"

static volatile sig_atomic_t stop = 0;

/* Handler SIGINT: tylko ustawia flagę (w handlerze wolno robić niewiele, patrz TEORIA.md). */
static void on_sigint(int sig)
{
    (void)sig;
    stop = 1;
}

int main(void)
{
    struct sigaction sa = { .sa_handler = on_sigint };
    sigaction(SIGINT, &sa, NULL);        /* bez SA_RESTART: pause() wraca po sygnale */

    shared_t *sh = shm_create();
    pid_t pids[4];
    for (int i = 0; i < 4; i++) {
        pids[i] = fork();                /* dziecko dostaje kopię pamięci P0, ale sh wskazuje na MAP_SHARED */
        if (pids[i] == 0) {
            signal(SIGINT, SIG_DFL);     /* dziecko nie dziedziczy obsługi Ctrl+C: sprząta tylko P0 */
            if (i < 3) {                 /* jedyny zapis PID, przed startem pętli – bez blokady */
                sh->gates[i].pid = getpid();
                gate_loop(sh, i);
            } else {
                sh->ctrl_pid = getpid();
                controller_loop(sh);
            }
            exit(0);                     /* pętle nie wracają; exit chroni przed dalszym forkowaniem */
        }
    }

    while (!stop)                        /* śpi bez zużycia CPU, aż przyjdzie SIGINT */
        pause();

    /* Sprzątanie: SIGTERM do dzieci, waitpid każdego (inaczej zostałyby zombie),
     * dopiero potem niszczymy semafory i usuwamy pamięć – nikt już z nich nie korzysta. */
    for (int i = 0; i < 4; i++)
        kill(pids[i], SIGTERM);
    for (int i = 0; i < 4; i++)
        waitpid(pids[i], NULL, 0);
    shm_destroy(sh);
    printf("\nParking zamknięty, pamięć usunięta.\n");
    return 0;
}
