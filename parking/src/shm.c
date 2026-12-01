/*
 * shm.c – tworzenie/dołączanie pamięci współdzielonej, kolejki producent–konsument,
 * sloty odpowiedzi. Kod wspólny: linkowany do parking (P0, bramki, kontroler),
 * klient i admin. Realizuje wymogi: pamięć współdzielona, semafory, producent–konsument.
 */
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>
#include "common.h"

/* Inicjalizuje semafory jednej kolejki; pshared = 1, bo korzystają z nich różne procesy. */
static void queue_init(sem_t *mutex, sem_t *empty, sem_t *full, int size)
{
    sem_init(mutex, 1, 1);
    sem_init(empty, 1, size);   /* wolne miejsca w buforze */
    sem_init(full, 1, 0);       /* gotowe elementy do pobrania */
}

/* P0: tworzy i zeruje pamięć, ustawia pojemność domyślną i wszystkie semafory. Zwraca wskaźnik. */
shared_t *shm_create(void)
{
    int fd = shm_open(SHM_NAME, O_CREAT | O_RDWR, 0600);
    ftruncate(fd, sizeof(shared_t));
    /* MAP_SHARED: zmiany widzą wszystkie procesy, także dzieci po fork() */
    shared_t *sh = mmap(NULL, sizeof(shared_t), PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    close(fd);
    memset(sh, 0, sizeof(*sh));
    sh->capacity = DEFAULT_CAPACITY;
    sem_init(&sh->parking_mutex, 1, 1);
    sem_init(&sh->stats_mutex, 1, 1);
    queue_init(&sh->in_q.mutex, &sh->in_q.empty, &sh->in_q.full, QSIZE);
    queue_init(&sh->out_q.mutex, &sh->out_q.empty, &sh->out_q.full, QSIZE);
    queue_init(&sh->ev_q.mutex, &sh->ev_q.empty, &sh->ev_q.full, EVQ_SIZE);
    sem_init(&sh->slots, 1, NSLOTS);
    sem_init(&sh->slots_mutex, 1, 1);
    for (int i = 0; i < NSLOTS; i++)
        sem_init(&sh->reply_ready[i], 1, 0);
    return sh;
}

/* klient/admin: dołącza do istniejącej pamięci. Jedyne sprawdzenie błędu w projekcie (sekcja 1). */
shared_t *shm_attach(void)
{
    int fd = shm_open(SHM_NAME, O_RDWR, 0600);
    if (fd < 0) {
        printf("Parking nie jest uruchomiony (najpierw ./bin/parking)\n");
        exit(2);
    }
    shared_t *sh = mmap(NULL, sizeof(shared_t), PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    close(fd);
    return sh;
}

/* P0 przy zamykaniu: niszczy semafory, odmapowuje i usuwa pamięć z /dev/shm. */
void shm_destroy(shared_t *sh)
{
    sem_t *all[] = { &sh->parking_mutex, &sh->stats_mutex, &sh->slots, &sh->slots_mutex,
                     &sh->in_q.mutex, &sh->in_q.empty, &sh->in_q.full,
                     &sh->out_q.mutex, &sh->out_q.empty, &sh->out_q.full,
                     &sh->ev_q.mutex, &sh->ev_q.empty, &sh->ev_q.full };
    for (size_t i = 0; i < sizeof(all) / sizeof(all[0]); i++)
        sem_destroy(all[i]);
    for (int i = 0; i < NSLOTS; i++)
        sem_destroy(&sh->reply_ready[i]);
    munmap(sh, sizeof(shared_t));
    shm_unlink(SHM_NAME);
}

/*
 * Producent (klient) wkłada żądanie. Kolejność: empty → mutex → zapis → mutex → full.
 * sem_wait(empty) MUSI być przed sem_wait(mutex): gdyby producent wziął mutex i zasnął
 * na pełnej kolejce, konsument nie dostałby mutexu, by coś zabrać → zakleszczenie.
 */
void req_push(req_queue_t *q, const request_t *r)
{
    sem_wait(&q->empty);             /* czekaj na wolne miejsce w kolejce (pełna → śpij) */
    sem_wait(&q->mutex);             /* bez tego dwóch klientów zapisałoby ten sam tail */
    q->buf[q->tail] = *r;
    q->tail = (q->tail + 1) % QSIZE;
    sem_post(&q->mutex);
    sem_post(&q->full);              /* budzi śpiącą bramkę: jest nowe żądanie */
}

/* Konsument (bramka) pobiera żądanie; śpi na full, gdy kolejka pusta (bez zużycia CPU). */
void req_pop(req_queue_t *q, request_t *r)
{
    sem_wait(&q->full);              /* czekaj na żądanie */
    sem_wait(&q->mutex);             /* bez tego dwie bramki odczytałyby ten sam head (wyścig nr 3) */
    *r = q->buf[q->head];
    q->head = (q->head + 1) % QSIZE;
    sem_post(&q->mutex);
    sem_post(&q->empty);             /* zwolniło się miejsce dla kolejnego klienta */
}

/* Producent (bramka) wkłada zdarzenie dla kontrolera; ten sam schemat co req_push. */
void ev_push(ev_queue_t *q, const event_t *e)
{
    sem_wait(&q->empty);             /* pełny bufor → bramka czeka, aż kontroler odbierze */
    sem_wait(&q->mutex);             /* bez tego dwie bramki nadpisałyby swoje zdarzenia */
    q->buf[q->tail] = *e;
    q->tail = (q->tail + 1) % EVQ_SIZE;
    sem_post(&q->mutex);
    sem_post(&q->full);
}

/* Konsument (kontroler) bez czekania: zwraca 1 i zdarzenie albo 0, gdy bufor pusty. */
int ev_try_pop(ev_queue_t *q, event_t *e)
{
    if (sem_trywait(&q->full) != 0)  /* nie blokuje: kontroler i tak musi odświeżać ekran */
        return 0;
    sem_wait(&q->mutex);             /* chroni head przed równoczesnym dostępem */
    *e = q->buf[q->head];
    q->head = (q->head + 1) % EVQ_SIZE;
    sem_post(&q->mutex);
    sem_post(&q->empty);             /* budzi bramkę czekającą na miejsce w buforze */
    return 1;
}

/* Wypisuje jedno zdarzenie: czas, typ, numer, bramka (+ powód odmowy). Używają kontroler i admin. */
void print_event(const event_t *e)
{
    char t[9];
    fmt_time(e->time, t);
    printf(" %s  %-7s %-11s ", t, ev_str(e->type), e->plate);
    if (e->gate == 3) printf("bramka wyjazdowa"); else printf("bramka %d", e->gate);
    if (e->type == EV_REJECT) printf(" (%s)", reason_str(e->reason));
    printf("\n");
}

/* Cała droga klienta: slot → żądanie do kolejki → czekanie na odpowiedź. Zwraca odpowiedź. */
reply_t send_request(shared_t *sh, req_type_t type, const char *plate)
{
    request_t r = { .type = type };
    snprintf(r.plate, PLATE_LEN, "%s", plate);   /* przycięcie do 11 znaków */

    sem_wait(&sh->slots);            /* max NSLOTS klientów naraz; reszta czeka na wolny slot */
    sem_wait(&sh->slots_mutex);      /* bez tego dwóch klientów wybrałoby ten sam slot */
    while (sh->slot_used[r.slot])    /* semafor slots gwarantuje, że wolny slot istnieje */
        r.slot++;
    sh->slot_used[r.slot] = 1;
    sem_post(&sh->slots_mutex);

    sh->replies[r.slot].status = ST_WAITING;      /* OCZEKUJE */
    req_push(type == REQ_IN ? &sh->in_q : &sh->out_q, &r);
    sem_wait(&sh->reply_ready[r.slot]);           /* śpi, aż bramka wpisze wynik i zrobi post */
    reply_t rep = sh->replies[r.slot];

    sem_wait(&sh->slots_mutex);      /* zwolnienie slotu też pod blokadą tablicy slot_used */
    sh->slot_used[r.slot] = 0;
    sem_post(&sh->slots_mutex);
    sem_post(&sh->slots);
    return rep;
}
