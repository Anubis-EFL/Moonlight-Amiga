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
 * PlatformThreads.h (Amiga) - sustituye al de moonlight-common-c. Mismas
 * funciones; los tipos son bloques opacos del tamano justo (el codigo real
 * esta en src/plat/plat_thread.c, que comprueba en compilacion que caben).
 * Asi el nucleo no ve cabeceras de exec.
 */
#ifndef ML_CORE_PLATFORM_THREADS_H
#define ML_CORE_PLATFORM_THREADS_H
/* Guarda de inclusion: vbcc ignora #pragma once. */

#include "Platform.h"

#include <stdatomic.h>

typedef void (*ThreadEntry)(void* context);

/* Tamanos en LONG (4 bytes). plat_thread.c los comprueba contra las estructuras reales. */
#define PLT_MUTEX_LONGS  16   /* >= sizeof(struct SignalSemaphore)  = 46 bytes  */
#define PLT_COND_LONGS   32   /* >= lista de esperadores + semaforo + mutex*   */

typedef struct _PLT_MUTEX {
    long space[PLT_MUTEX_LONGS];
} PLT_MUTEX;

typedef struct _PLT_COND {
    long space[PLT_COND_LONGS];
} PLT_COND;

/* "rec" es el registro interno del hilo (en memoria aparte, ver plat_thread.c):
 * asi un hilo separado (Detach) no depende de que el PLT_THREAD siga vivo. */
typedef struct _PLT_THREAD {
    atomic_bool cancelled;
    void* rec;
} PLT_THREAD;

typedef struct _PLT_EVENT {
    PLT_MUTEX mutex;
    PLT_COND cond;
    bool signalled;
} PLT_EVENT;

int PltCreateMutex(PLT_MUTEX* mutex);
void PltDeleteMutex(PLT_MUTEX* mutex);
void PltLockMutex(PLT_MUTEX* mutex);
bool PltTryLockMutex(PLT_MUTEX* mutex);
void PltUnlockMutex(PLT_MUTEX* mutex);

int PltCreateThread(const char* name, ThreadEntry entry, void* context, PLT_THREAD* thread);
void PltInterruptThread(PLT_THREAD* thread);
bool PltIsThreadInterrupted(PLT_THREAD* thread);
void PltJoinThread(PLT_THREAD* thread);
void PltDetachThread(PLT_THREAD* thread);

int PltCreateEvent(PLT_EVENT* event);
void PltCloseEvent(PLT_EVENT* event);
void PltSetEvent(PLT_EVENT* event);
void PltClearEvent(PLT_EVENT* event);
void PltWaitForEvent(PLT_EVENT* event);

int PltCreateConditionVariable(PLT_COND* cond, PLT_MUTEX* mutex);
void PltDeleteConditionVariable(PLT_COND* cond);
void PltSignalConditionVariable(PLT_COND* cond);
void PltBroadcastConditionVariable(PLT_COND* cond);
void PltWaitForConditionVariable(PLT_COND* cond, PLT_MUTEX* mutex);

void PltSleepMs(uint32_t ms);
void PltSleepMsInterruptible(PLT_THREAD* thread, uint32_t ms);

#endif /* ML_CORE_PLATFORM_THREADS_H */
