/*
 * Moonlight-Amiga
 * Copyright (C) 2026 Anubis (Enrique Ferrari Lorenzo)
 *
 * Este programa es software libre: puedes redistribuirlo y/o modificarlo
 * segun los terminos de la Licencia Publica General de GNU, version 3
 * (GNU GPL v3), publicada por la Free Software Foundation.
 * Se distribuye SIN NINGUNA GARANTIA, ni siquiera la de COMERCIALIZACION o
 * IDONEIDAD PARA UN FIN CONCRETO. Ver el fichero COPYING.
 */
/*
 * plat_thread.c - hilos, mutex, condiciones y eventos de la capa de
 * plataforma, sobre exec y dos.
 *
 *  - Hilo   = Process (CreateNewProc). Pila ML_THREAD_STACK.
 *  - Mutex  = SignalSemaphore.
 *  - Condicion = lista de esperadores (tarea + senal) con su semaforo.
 *  - Evento = mutex + condicion + bandera.
 *
 * Nada de esto toca el hardware. SIN COMPILAR NI PROBAR en el Amiga.
 */
#include <exec/types.h>
#include <exec/memory.h>
#include <exec/semaphores.h>
#include <exec/tasks.h>
#include <dos/dos.h>
#include <dos/dostags.h>
#include <utility/tagitem.h>
#include <proto/exec.h>
#include <proto/dos.h>

#include <string.h>
#include <stdint.h>

#include "../../core/amiga/Platform.h"
#include "../../core/amiga/PlatformThreads.h"
#include "plat_internal.h"

/* ---- Comprobaciones de tamano en compilacion (tamano de array negativo = error) ---- */

#define ML_STATIC_ASSERT(name, cond) typedef char ml_assert_##name[(cond) ? 1 : -1]

/* ---- Contadores de recursos vivos ---------------------------------------------------- */

static atomic_int ActiveThreads;
static atomic_int ActiveMutexes;
static atomic_int ActiveEvents;
static atomic_int ActiveConds;

long ML_ThreadsActive(void)
{
    return ActiveThreads + ActiveMutexes + ActiveEvents + ActiveConds;
}

/* ---- Mutex --------------------------------------------------------------------------- */

ML_STATIC_ASSERT(mutex, sizeof(struct SignalSemaphore) <= sizeof(PLT_MUTEX));

int PltCreateMutex(PLT_MUTEX *mutex)
{
    InitSemaphore((struct SignalSemaphore *)mutex);
    atomic_fetch_add(&ActiveMutexes, 1);
    return 0;
}

void PltDeleteMutex(PLT_MUTEX *mutex)
{
    /* un SignalSemaphore no pide nada al borrarlo (no debe estar tomado) */
    atomic_fetch_sub(&ActiveMutexes, 1);
}

void PltLockMutex(PLT_MUTEX *mutex)
{
    ObtainSemaphore((struct SignalSemaphore *)mutex);
}

bool PltTryLockMutex(PLT_MUTEX *mutex)
{
    return AttemptSemaphore((struct SignalSemaphore *)mutex) != 0;
}

void PltUnlockMutex(PLT_MUTEX *mutex)
{
    ReleaseSemaphore((struct SignalSemaphore *)mutex);
}

/* ---- Variables de condicion ---------------------------------------------------------- */

struct PltWaiter {
    struct MinNode node;
    struct Task *task;
    ULONG mask;
};

struct PltCond {
    struct MinList waiters;
    struct SignalSemaphore lock;
};

ML_STATIC_ASSERT(cond, sizeof(struct PltCond) <= sizeof(PLT_COND));

int PltCreateConditionVariable(PLT_COND *cond, PLT_MUTEX *mutex)
{
    struct PltCond *c = (struct PltCond *)cond;
    /* NewList() es de amiga.lib y no se enlaza: la lista vacia se arma a mano */
    c->waiters.mlh_Head = (struct MinNode *)&c->waiters.mlh_Tail;
    c->waiters.mlh_Tail = NULL;
    c->waiters.mlh_TailPred = (struct MinNode *)&c->waiters.mlh_Head;
    InitSemaphore(&c->lock);
    atomic_fetch_add(&ActiveConds, 1);
    return 0;
}

void PltDeleteConditionVariable(PLT_COND *cond)
{
    atomic_fetch_sub(&ActiveConds, 1);
}

/*
 * Espera: se apunta en la lista ANTES de soltar el mutex y la senal queda
 * pendiente si llega antes de Wait(), asi no se pierden despertares. Solo se
 * espera la propia senal: Ctrl-C y las demas no se consumen.
 */
void PltWaitForConditionVariable(PLT_COND *cond, PLT_MUTEX *mutex)
{
    struct PltCond *c = (struct PltCond *)cond;
    struct PltWaiter w;
    BYTE sig = AllocSignal(-1);

    if (sig < 0) {
        /* Sin senales libres (muy raro): se cede el turno y se vuelve; el que llama repite su bucle. */
        PltUnlockMutex(mutex);
        Delay(1);
        PltLockMutex(mutex);
        return;
    }
    w.task = FindTask(NULL);
    w.mask = 1UL << sig;
    SetSignal(0, w.mask);

    ObtainSemaphore(&c->lock);
    AddTail((struct List *)&c->waiters, (struct Node *)&w.node);
    ReleaseSemaphore(&c->lock);

    PltUnlockMutex(mutex);
    ML_ThreadMark(4, NULL, (long)sig);      /* 0.1.323: solo SplitMode */
    Wait(w.mask);
    ML_ThreadMark(5, NULL, (long)sig);
    PltLockMutex(mutex);
    FreeSignal(sig);
}

void PltSignalConditionVariable(PLT_COND *cond)
{
    struct PltCond *c = (struct PltCond *)cond;
    struct PltWaiter *w;
    struct Task *task = NULL;
    ULONG mask = 0;

    ObtainSemaphore(&c->lock);
    w = (struct PltWaiter *)RemHead((struct List *)&c->waiters);
    if (w != NULL) {
        task = w->task;   /* se copia antes: el esperador puede salir en cuanto se le senale */
        mask = w->mask;
    }
    if (task != NULL)
        Signal(task, mask);
    ReleaseSemaphore(&c->lock);
}

void PltBroadcastConditionVariable(PLT_COND *cond)
{
    struct PltCond *c = (struct PltCond *)cond;
    struct PltWaiter *w;

    ObtainSemaphore(&c->lock);
    while ((w = (struct PltWaiter *)RemHead((struct List *)&c->waiters)) != NULL) {
        struct Task *task = w->task;
        ULONG mask = w->mask;
        Signal(task, mask);
    }
    ReleaseSemaphore(&c->lock);
}

/* ---- Eventos (igual que la version POSIX del nucleo) ---------------------------------- */

int PltCreateEvent(PLT_EVENT *event)
{
    PltCreateMutex(&event->mutex);
    PltCreateConditionVariable(&event->cond, &event->mutex);
    event->signalled = false;
    atomic_fetch_add(&ActiveEvents, 1);
    return 0;
}

void PltCloseEvent(PLT_EVENT *event)
{
    PltDeleteConditionVariable(&event->cond);
    PltDeleteMutex(&event->mutex);
    atomic_fetch_sub(&ActiveEvents, 1);
}

void PltSetEvent(PLT_EVENT *event)
{
    PltLockMutex(&event->mutex);
    event->signalled = true;
    PltUnlockMutex(&event->mutex);
    PltBroadcastConditionVariable(&event->cond);
}

void PltClearEvent(PLT_EVENT *event)
{
    PltLockMutex(&event->mutex);
    event->signalled = false;
    PltUnlockMutex(&event->mutex);
}

void PltWaitForEvent(PLT_EVENT *event)
{
    PltLockMutex(&event->mutex);
    while (!event->signalled)
        PltWaitForConditionVariable(&event->cond, &event->mutex);
    PltUnlockMutex(&event->mutex);
}

/* ---- Hilos ----------------------------------------------------------------------------- */

struct PltRec {
    struct MinNode node;            /* en la lista de hilos vivos (Registry) */
    struct Task *task;              /* NULL cuando el hilo ya no existe (protegido por Forbid) */
    LONG intSig;                    /* senal de interrupcion, -1 si no hay */
    struct SignalSemaphore done;    /* el hijo lo tiene tomado mientras vive: Join lo espera */
    ThreadEntry entry;
    void *context;
    BOOL detached;
    BOOL exited;
    char name[32];
};

/* Traspaso al hijo recien creado; solo se toca con StartLock tomado. */
/* Prioridad por familia de hilos (0.1.296, stream.pri.audio y stream.pri.video). -128 = heredar la del creador. */
static LONG PriAudio = -128;
static LONG PriVideo = -128;

void ML_ThreadSetPriorities(long audio, long video)
{
    PriAudio = (LONG)audio;
    PriVideo = (LONG)video;
}

/* Prioridad del hilo @name: los del nucleo se llaman AudioRecv, AudioDec, VideoRecv... (moonlight-common-c). Si no es de audio ni de video, la del creador. */
static LONG PriorityFor(const char *name, LONG inherited)
{
    LONG p = inherited;

    if (name != NULL && strncmp(name, "Audio", 5) == 0 && PriAudio != -128)
        p = PriAudio;
    else if (name != NULL && strncmp(name, "Video", 5) == 0 && PriVideo != -128)
        p = PriVideo;
    if (p > 127)
        p = 127;
    if (p < -127)
        p = -127;
    return p;
}

/* 0.4.1: la misma regla para un proceso que crea el programa por su cuenta (la tarea de audio de session.c). */
long ML_ThreadPriority(const char *name, long inherited)
{
    return (long)PriorityFor(name, (LONG)inherited);
}

static struct SignalSemaphore StartLock;
static struct PltRec *PendingRec;
static struct Task *PendingCreator;
static ULONG PendingMask;

/* Hilos vivos, para saber cual es la senal de interrupcion de la tarea que llama. */
static struct MinList Registry;
static struct SignalSemaphore RegistryLock;

/* Ganchos por hilo (plat_internal.h). volatile: se leen desde los hilos hijos. */
static void (*volatile HookAttach)(void);
static void (*volatile HookDetach)(void);

void ML_ThreadSetHooks(void (*attach)(void), void (*detach)(void))
{
    HookAttach = attach;
    HookDetach = detach;
}

/* 0.1.313: gancho de fin de hilo (plat_internal.h). NULL = no hace nada (Roadshow). */
static void (*volatile HookExit)(void);

void ML_ThreadSetExitHook(void (*onExit)(void))
{
    HookExit = onExit;
}

/* 0.1.322: avisos de la parada de hilos para la traza de SplitMode (Miami). Con Roadshow nadie lo pone: no hace nada. */
static void (*volatile HookMark)(int what, const char *name, long arg);

void ML_ThreadSetMarkHook(void (*mark)(int what, const char *name, long arg))
{
    HookMark = mark;
}

void ML_ThreadMark(int what, const char *name, long arg)
{
    if (HookMark != NULL)
        HookMark(what, name, arg);
}

/* 0.1.141: traza de hilos para el registro (session.c). Se llama dentro del hilo, nunca con Forbid(). */
static void (*volatile TraceThread)(const char *name, const struct Task *task, int started);

void ML_ThreadSetTrace(void (*trace)(const char *name, const struct Task *task, int started))
{
    TraceThread = trace;
}

int ML_ThreadsInit(void)
{
    InitSemaphore(&StartLock);
    InitSemaphore(&RegistryLock);
    Registry.mlh_Head = (struct MinNode *)&Registry.mlh_Tail;
    Registry.mlh_Tail = NULL;
    Registry.mlh_TailPred = (struct MinNode *)&Registry.mlh_Head;
    return 0;
}

/*
 * Mascara de la senal de interrupcion del hilo que llama (0 si no es un hilo
 * creado con PltCreateThread, por ejemplo el principal). La usa pollSockets()
 * para que PltInterruptThread() tambien corte las esperas de red.
 */
ULONG ML_ThreadInterruptMask(void)
{
    struct Task *me = FindTask(NULL);
    struct PltRec *r;
    ULONG mask = 0;

    ObtainSemaphore(&RegistryLock);
    for (r = (struct PltRec *)Registry.mlh_Head; r->node.mln_Succ != NULL; r = (struct PltRec *)r->node.mln_Succ) {
        if (r->task == me) {
            if (r->intSig >= 0)
                mask = 1UL << r->intSig;
            break;
        }
    }
    ReleaseSemaphore(&RegistryLock);
    return mask;
}

/*
 * 0.1.318: recorre los hilos vivos y da a cb una foto de cada uno (plat_internal.h; 0.1.319: no espera el semaforo del registro, devuelve 0 si lo tiene otro, y la foto lleva la prioridad y 24 palabras de pila desde tc_SPReg). Solo la usa el vigilante de plat_sock.c
 * en SplitMode; con Roadshow nadie la llama. La foto se toma bajo Forbid para que el hilo no desaparezca a medias.
 */
int ML_ThreadEnum(void (*cb)(void *ctx, const struct MLTaskSnap *snap, const char *name), void *ctx)
{
    struct PltRec *r;
    struct MLTaskSnap snap;
    char name[32];
    struct Task *me = FindTask(NULL);
    ULONG k;

    if (!AttemptSemaphore(&RegistryLock))
        return 0;
    for (r = (struct PltRec *)Registry.mlh_Head; r->node.mln_Succ != NULL; r = (struct PltRec *)r->node.mln_Succ) {
        snap.task = NULL;
        snap.nw = 0;
        Forbid();
        if (r->task != NULL) {
            struct Task *t = r->task;

            snap.task = t;
            snap.state = t->tc_State;
            snap.pri = t->tc_Node.ln_Pri;
            snap.sigwait = t->tc_SigWait;
            snap.sigrecvd = t->tc_SigRecvd;
            strncpy(name, r->name, sizeof(name) - 1);
            name[sizeof(name) - 1] = 0;
            if (t != me && (t->tc_State == TS_WAIT || t->tc_State == TS_READY)) {
                ULONG sp = (ULONG)t->tc_SPReg;

                if (sp >= (ULONG)t->tc_SPLower && sp + 96UL <= (ULONG)t->tc_SPUpper) {
                    for (k = 0; k < 24; k++)
                        snap.w[k] = *(volatile ULONG *)(sp + 4UL * k);
                    snap.nw = 24;
                }
            }
        }
        Permit();
        if (snap.task != NULL)
            cb(ctx, &snap, name);
    }
    ReleaseSemaphore(&RegistryLock);
    return 1;
}

/* ---- Marca de pila -------------------------------------- */

#define ML_STACK_PATTERN 0xA55AA55AUL
#define ML_STACK_MARGIN  512UL
#define ML_STACK_TABLE   16

struct PltStackUse {
    char  name[32];
    ULONG size;                 /* bytes de pila del hilo */
    ULONG used;                 /* mayor uso visto con ese nombre */
    BOOL  exhausted;            /* la primera palabra ya no era el patron */
};

static struct PltStackUse StackUse[ML_STACK_TABLE];
static ULONG StackUseCount;

/* Rellena con el patron la parte libre de la pila del hilo que llama (por debajo de su SP). */
static void StackFill(struct Task *t)
{
    ULONG marker;
    ULONG *p = (ULONG *)(((ULONG)t->tc_SPLower + 3UL) & ~3UL);
    ULONG *end = (ULONG *)(((ULONG)&marker - ML_STACK_MARGIN) & ~3UL);

    while (p < end)
        *p++ = ML_STACK_PATTERN;
}

/* Mide cuanta pila uso el hilo y lo apunta en la tabla. */
static void StackNote(struct Task *t, const char *name)
{
    ULONG *low = (ULONG *)(((ULONG)t->tc_SPLower + 3UL) & ~3UL);
    ULONG *p = low;
    ULONG *top = (ULONG *)t->tc_SPUpper;
    ULONG size = (ULONG)top - (ULONG)t->tc_SPLower;
    ULONG used;
    BOOL exhausted = (*low != ML_STACK_PATTERN);
    ULONG i;

    while (p < top && *p == ML_STACK_PATTERN)
        p++;
    used = exhausted ? size : (ULONG)top - (ULONG)p;

    ObtainSemaphore(&RegistryLock);
    for (i = 0; i < StackUseCount; i++)
        if (strcmp(StackUse[i].name, name) == 0)
            break;
    if (i == StackUseCount && StackUseCount < ML_STACK_TABLE) {
        strncpy(StackUse[i].name, name, sizeof(StackUse[i].name) - 1);
        StackUse[i].name[sizeof(StackUse[i].name) - 1] = 0;
        StackUse[i].size = size;
        StackUse[i].used = 0;
        StackUse[i].exhausted = FALSE;
        StackUseCount++;
    }
    if (i < StackUseCount) {
        if (used > StackUse[i].used)
            StackUse[i].used = used;
        if (exhausted)
            StackUse[i].exhausted = TRUE;
    }
    ReleaseSemaphore(&RegistryLock);
}

/* Escribe @text en la salida de la consola, si hay. */
static void OutText(const char *text)
{
    BPTR out = Output();

    if (out)
        Write(out, (APTR)text, (LONG)strlen(text));
}

/* Numero decimal sin signo al final de @buf; devuelve el puntero al siguiente byte libre. */
static char *AppendNum(char *buf, ULONG n)
{
    char tmp[12];
    int k = 0;

    do {
        tmp[k++] = (char)('0' + (n % 10UL));
        n /= 10UL;
    } while (n && k < 11);
    while (k)
        *buf++ = tmp[--k];
    return buf;
}

static char *AppendStr(char *buf, const char *s)
{
    while (*s)
        *buf++ = *s++;
    return buf;
}

void ML_ThreadsExit(void)
{
    ULONG i;
    char line[160];
    char *q;

    ObtainSemaphore(&RegistryLock);
    for (i = 0; i < StackUseCount; i++) {
        q = line;
        q = AppendStr(q, "Moonlight: pila ");
        q = AppendStr(q, StackUse[i].name);
        q = AppendStr(q, ": usado ");
        q = AppendNum(q, StackUse[i].used);
        q = AppendStr(q, " de ");
        q = AppendNum(q, StackUse[i].size);
        q = AppendStr(q, " (");
        q = AppendNum(q, StackUse[i].size ? StackUse[i].used / (StackUse[i].size / 100UL) : 0UL);
        q = AppendStr(q, "%)");
        if (StackUse[i].exhausted)
            q = AppendStr(q, " AGOTADA");
        q = AppendStr(q, "\n");
        *q = 0;
        OutText(line);
    }
    StackUseCount = 0;
    ReleaseSemaphore(&RegistryLock);
}

static void ThreadMain(void)
{
    struct PltRec *rec;
    struct Task *creator;
    ULONG mask;
    BOOL freeSelf;

    /* Traspaso: copiar lo del creador y avisarle. */
    rec = PendingRec;
    creator = PendingCreator;
    mask = PendingMask;
    rec->task = FindTask(NULL);
    rec->intSig = AllocSignal(-1);
    ObtainSemaphore(&rec->done);
    ObtainSemaphore(&RegistryLock);
    AddTail((struct List *)&Registry, (struct Node *)&rec->node);
    ReleaseSemaphore(&RegistryLock);
    Signal(creator, mask);

    StackFill(rec->task);
    if (TraceThread != NULL)
        TraceThread(rec->name, rec->task, 1);
    if (HookAttach != NULL)
        HookAttach();
    rec->entry(rec->context);
    if (HookDetach != NULL)
        HookDetach();
    if (HookExit != NULL)
        HookExit();
    StackNote(rec->task, rec->name);
    if (TraceThread != NULL)
        TraceThread(rec->name, rec->task, 0);

    /*
     * Salida (0.1.141). Despues de Forbid()/task=NULL nadie le manda senales.
     * Hasta que el hijo suelta `done` dentro del Forbid() no puede correr el padre, asi que PltDetachThread/PltJoinThread
     * no liberan `rec` mientras el hijo todavia lo toca. Antes (0.1.140) el hijo hacia FreeSignal(rec->intSig) y
     * ReleaseSemaphore(&rec->done) DESPUES de Permit(): si el padre llamaba a PltDetachThread justo entonces veia `exited`,
     * liberaba `rec` y el hijo escribia en memoria ya liberada (exec.doc: Forbid/Permit; ReleaseSemaphore no hace Wait()).
     */
    ObtainSemaphore(&RegistryLock);
    Remove((struct Node *)&rec->node);
    ReleaseSemaphore(&RegistryLock);
    if (rec->intSig >= 0)
        FreeSignal((BYTE)rec->intSig);
    Forbid();
    rec->task = NULL;
    freeSelf = rec->detached;
    if (!freeSelf)
        rec->exited = TRUE;
    ReleaseSemaphore(&rec->done);   /* si lo espera Join, sigue siendo el ultimo acceso del hijo a rec (sin freeSelf) */
    Permit();
    if (freeSelf)
        FreeVec(rec);                /* detached: el hijo es el dueno y nadie mas tiene rec */
}

int PltCreateThread(const char *name, ThreadEntry entry, void *context, PLT_THREAD *thread)
{
    struct PltRec *rec;
    struct Process *proc;
    struct Task *me = FindTask(NULL);
    BYTE sig;

    rec = (struct PltRec *)AllocVec(sizeof(*rec), MEMF_PUBLIC | MEMF_CLEAR);
    if (rec == NULL)
        return -1;
    rec->intSig = -1;
    rec->entry = entry;
    rec->context = context;
    InitSemaphore(&rec->done);
    strncpy(rec->name, name != NULL ? name : "Moonlight thread", sizeof(rec->name) - 1);

    sig = AllocSignal(-1);
    if (sig < 0) {
        FreeVec(rec);
        return -1;
    }

    /* El PLT_THREAD ya apunta a rec antes de que el hijo corra (para PltSleepMsInterruptible). */
    thread->cancelled = false;
    thread->rec = rec;

    ObtainSemaphore(&StartLock);
    PendingRec = rec;
    PendingCreator = me;
    PendingMask = 1UL << sig;
    SetSignal(0, PendingMask);

    {
        struct TagItem tags[5];
        tags[0].ti_Tag = NP_Entry;     tags[0].ti_Data = (ULONG)ThreadMain;
        tags[1].ti_Tag = NP_Name;      tags[1].ti_Data = (ULONG)rec->name;
        tags[2].ti_Tag = NP_StackSize; tags[2].ti_Data = ML_THREAD_STACK;
        tags[3].ti_Tag = NP_Priority;  tags[3].ti_Data = (ULONG)PriorityFor(rec->name, (LONG)me->tc_Node.ln_Pri); /* 0.1.296: antes siempre la del creador */
        tags[4].ti_Tag = TAG_DONE;     tags[4].ti_Data = 0;
        proc = CreateNewProc(tags);
    }
    if (proc == NULL) {
        ReleaseSemaphore(&StartLock);
        FreeSignal(sig);
        FreeVec(rec);
        thread->rec = NULL;
        return -1;
    }
    Wait(PendingMask);       /* el hijo ya copio lo suyo y tiene tomado done */
    PendingRec = NULL;
    ReleaseSemaphore(&StartLock);
    FreeSignal(sig);
    atomic_fetch_add(&ActiveThreads, 1);
    return 0;
}

void PltInterruptThread(PLT_THREAD *thread)
{
    struct PltRec *rec = (struct PltRec *)thread->rec;

    thread->cancelled = true;
    if (rec == NULL)
        return;
    if (HookMark != NULL)
        HookMark(1, rec->name, 0);
    Forbid();
    if (rec->task != NULL && rec->intSig >= 0)
        Signal(rec->task, 1UL << rec->intSig);
    Permit();
}

bool PltIsThreadInterrupted(PLT_THREAD *thread)
{
    return thread->cancelled != 0;
}

void PltJoinThread(PLT_THREAD *thread)
{
    struct PltRec *rec = (struct PltRec *)thread->rec;

    if (rec == NULL)
        return;
    if (HookMark != NULL)
        HookMark(2, rec->name, 0);
    ObtainSemaphore(&rec->done);    /* sigue tomado hasta que el hijo sale */
    ReleaseSemaphore(&rec->done);
    if (HookMark != NULL)
        HookMark(3, rec->name, 0);
    FreeVec(rec);
    thread->rec = NULL;
    atomic_fetch_sub(&ActiveThreads, 1);
}

void PltDetachThread(PLT_THREAD *thread)
{
    struct PltRec *rec = (struct PltRec *)thread->rec;
    BOOL freeNow = FALSE;

    if (rec == NULL)
        return;
    thread->rec = NULL;
    Forbid();
    if (rec->exited)
        freeNow = TRUE;         /* ya termino: nadie mas lo usa */
    else
        rec->detached = TRUE;   /* lo libera el propio hijo al salir */
    Permit();
    if (freeNow)
        FreeVec(rec);
    atomic_fetch_sub(&ActiveThreads, 1);
}

void PltSleepMsInterruptible(PLT_THREAD *thread, uint32_t ms)
{
    struct PltRec *rec = thread != NULL ? (struct PltRec *)thread->rec : NULL;
    ULONG mask = (rec != NULL && rec->intSig >= 0) ? (1UL << rec->intSig) : 0;

    if (thread != NULL && PltIsThreadInterrupted(thread))
        return;
    ML_TimeSleep(ms, mask);
}
