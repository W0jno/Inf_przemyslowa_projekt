/*
 * common.h – wspólne stałe, struktury pamięci współdzielonej i makra blokad.
 * Dołączany przez wszystkie programy: parking (P0, bramki, kontroler), klient, admin.
 * Realizuje wymóg: dane przechowywane w pamięci współdzielonej + semafory POSIX.
 * Teoria (semafor, sekcja krytyczna, producent–konsument): docs/TEORIA.md.
 */
#ifndef COMMON_H
#define COMMON_H

#include <semaphore.h>
#include <sys/types.h>
#include <time.h>

#define SHM_NAME         "/parking_shm"
#define DEFAULT_CAPACITY 10
#define MAX_SPOTS        50
#define PLATE_LEN        12      /* 11 znaków numeru + '\0' (Etap I: 1..11 znaków) */
#define QSIZE            16      /* pojemność kolejki żądań (Etap I: 0..16) */
#define EVQ_SIZE         20      /* pojemność bufora zdarzeń bramki → kontroler */
#define HISTORY          20      /* historia ostatnich zdarzeń (Etap I: 0..20) */
#define NSLOTS           32      /* ilu klientów może naraz czekać na odpowiedź */
#define RACE_DELAY_US    2000    /* sztuczne poszerzenie okna wyścigu, patrz gate.c */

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

/* Bufor cykliczny producent–konsument: head = skąd czyta konsument, tail = gdzie pisze producent. */
typedef struct { request_t buf[QSIZE];    int head, tail; sem_t mutex, empty, full; } req_queue_t;
typedef struct { event_t   buf[EVQ_SIZE]; int head, tail; sem_t mutex, empty, full; } ev_queue_t;

typedef struct {
    /* --- stan parkingu, chroniony przez parking_mutex --- */
    int  capacity;        /* zapisuje: P0 (start), admin; czytają: bramki, kontroler, klient, admin */
    int  occupied;        /* zapisują: bramki; czytają: kontroler, klient, admin */
    char plates[MAX_SPOTS][PLATE_LEN]; /* lista aut ("" = wolna pozycja); zapisują: bramki */
    gate_t gates[3];      /* 0, 1 = wjazdowe, 2 = wyjazdowa; state: admin, served/pid: bramki */
    sem_t parking_mutex;
    /* --- liczniki, historia i stan kontrolera, chronione przez stats_mutex --- */
    long admitted, departed; /* zapisują: bramki; czyta: kontroler (niezmiennik) */
    long events;             /* liczba zarejestrowanych zdarzeń; zapisuje: kontroler */
    event_t history[HISTORY]; int hist_count; /* bufor cykliczny; zapisuje kontroler, czyta admin */
    ctrl_state_t ctrl_state; pid_t ctrl_pid;  /* zapisuje kontroler; czyta admin */
    sem_t stats_mutex;
    /* --- kolejki producent–konsument (każda ma własne mutex/empty/full) --- */
    req_queue_t in_q, out_q; /* klient → bramki wjazdowe / bramka wyjazdowa */
    ev_queue_t  ev_q;        /* bramki → kontroler */
    /* --- sloty odpowiedzi: klient czeka w swoim slocie na wynik od bramki --- */
    reply_t replies[NSLOTS];  /* zapisuje bramka, czyta klient (synchronizacja: reply_ready) */
    int     slot_used[NSLOTS];/* zajętość slotów; chroni slots_mutex */
    sem_t   reply_ready[NSLOTS], slots, slots_mutex;
} shared_t;

/* NO_LOCK (make nolock) wyłącza TYLKO blokadę parkingu – demonstracja data race. */
#ifdef NO_LOCK
#define PARKING_LOCK(sh)
#define PARKING_UNLOCK(sh)
#else
#define PARKING_LOCK(sh)   sem_wait(&(sh)->parking_mutex)
#define PARKING_UNLOCK(sh) sem_post(&(sh)->parking_mutex)
#endif

/* Wolne miejsca są wyliczane (nie przechowywane). Po zmniejszeniu pojemności nie spadają poniżej 0. */
static inline int free_spots(const shared_t *sh)
{ return sh->occupied >= sh->capacity ? 0 : sh->capacity - sh->occupied; }

/* Stan parkingu wyliczany z danych źródłowych: PEŁNY, gdy brak wolnych miejsc. */
static inline const char *park_state_str(const shared_t *sh)
{ return free_spots(sh) == 0 ? "PEŁNY" : "DOSTĘPNY"; }

/* Tekst powodu odrzucenia – dokładnie jak w dokumencie Etapu I. */
static inline const char *reason_str(reject_t r)
{ return r == RJ_FULL ? "PARKING PEŁNY" : r == RJ_ALREADY_IN ? "AUTO JUŻ NA PARKINGU"
       : r == RJ_NOT_FOUND ? "BRAK AUTA NA PARKINGU" : ""; }

/* Tekst typu zdarzenia (Etap I: WJAZD, WYJAZD, ODMOWA). */
static inline const char *ev_str(ev_type_t t)
{ return t == EV_IN ? "WJAZD" : t == EV_OUT ? "WYJAZD" : "ODMOWA"; }

/* Zapisuje czas zdarzenia jako HH:MM:SS do buf (min. 9 bajtów). */
static inline void fmt_time(time_t t, char *buf)
{ strftime(buf, 9, "%H:%M:%S", localtime(&t)); }

/* shm.c */
shared_t *shm_create(void);
shared_t *shm_attach(void);
void shm_destroy(shared_t *sh);
void req_push(req_queue_t *q, const request_t *r);
void req_pop(req_queue_t *q, request_t *r);
void ev_push(ev_queue_t *q, const event_t *e);
int  ev_try_pop(ev_queue_t *q, event_t *e);
reply_t send_request(shared_t *sh, req_type_t type, const char *plate);
void print_event(const event_t *e);

/* gate.c, controller.c */
void gate_loop(shared_t *sh, int id);
void controller_loop(shared_t *sh);

#endif
