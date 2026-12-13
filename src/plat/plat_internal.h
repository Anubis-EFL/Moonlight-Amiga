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
 * plat_internal.h - lo que comparten los ficheros de la capa de plataforma
 * (plat_time.c, plat_thread.c, plat_main.c) y que el nucleo no ve.
 */
#ifndef PLAT_INTERNAL_H
#define PLAT_INTERNAL_H

#include <exec/types.h>

/* Pila de cada hilo del nucleo, en bytes. */
#define ML_THREAD_STACK 262144

/* plat_time.c */
int  ML_TimeOpen(void);          /* abre timer.device; 0 = bien */
void ML_TimeClose(void);
/*
 * Duerme "ms" milisegundos. Si llega alguna senal de "extraMask" antes del
 * plazo, vuelve en cuanto llega. Devuelve las senales de extraMask recibidas
 * (0 si se agoto el plazo). Se puede llamar desde cualquier tarea.
 */
ULONG ML_TimeSleep(ULONG ms, ULONG extraMask);
ULONG ML_TimeTicks(void);               /* 0.1.328: ReadEClock, palabra baja (barato, para diagnostico) */
ULONG ML_TimeTicksToUs(ULONG ticks);
ULONG ML_TimeUsToTicks(ULONG us);

/* plat_thread.c */
int  ML_ThreadsInit(void);
void ML_ThreadsExit(void);
ULONG ML_ThreadInterruptMask(void); /* senal de interrupcion del hilo que llama; 0 si no es un hilo del nucleo */
long ML_ThreadsActive(void);     /* hilos, mutex, eventos y condiciones vivos (para detectar fugas) */
/* Prioridad de los hilos que se creen despues (0.1.296): los de nombre "Audio..." con @audio, los "Video..." con @video; el resto hereda la del
 * creador. Valores de exec: BYTE, -128 a 127. -128 en los dos = volver a heredar (lo que hay si nadie llama). */
void ML_ThreadSetPriorities(long audio, long video);
/* 0.4.1: la prioridad que tendria un hilo llamado @name creado ahora por una tarea de prioridad @inherited (la misma regla que PltCreateThread).
 * Para los procesos que crea el programa con CreateNewProc y deben seguir stream.pri.* (la tarea de audio). */
long ML_ThreadPriority(const char *name, long inherited);

/*
 * Ganchos por hilo. Si no son NULL, cada hilo creado con PltCreateThread()
 * llama a attach() antes de su funcion y a detach() cuando esta termina,
 * dentro del propio hilo. Los usa plat_amissl.c para InitAmiSSL/CleanupAmiSSL
 *. Se fijan antes de crear hilos.
 */
void ML_ThreadSetHooks(void (*attach)(void), void (*detach)(void));

/*
 * Gancho de fin de hilo (0.1.313). Si no es NULL, cada hilo de PltCreateThread() lo llama dentro del propio hilo, justo
 * despues de detach() y antes de salir. Lo fija plat_sock.c solo en el modo de una base por hilo (Miami, AmiTCP) para
 * cerrar las copias de socket y la base de bsdsocket.library que abrio ese hilo; con Roadshow queda en NULL.
 */
void ML_ThreadSetExitHook(void (*onExit)(void));
/* 0.1.322: aviso de la parada de hilos (what: 1 interrumpe, 2 espera, 3 unido) para la traza de SplitMode; NULL = nada */
void ML_ThreadSetMarkHook(void (*mark)(int what, const char *name, long arg));
void ML_ThreadMark(int what, const char *name, long arg);   /* 0.1.323: 1-3 parada de hilos; 4/5 entra/sale de PltWaitForConditionVariable (arg = senal); 6/7 entra/sale de ML_TimeSleep */

/*
 * 0.1.318: foto de un hilo vivo, para el vigilante del modo de una base por hilo (plat_sock.c, solo con Miami/AmiTCP).
 * ML_ThreadEnum llama a cb una vez por hilo registrado (los creados con PltCreateThread), con la foto tomada bajo Forbid.
 * w[] son 24 palabras en bruto de la pila del hilo desde tc_SPReg (si esta esperando o listo, nw = 24; si no, nw = 0):
 * donde se guarda el contexto con la direccion de retorno; SIN verificar el diseno exacto del marco en el Amiga
 * (con la 0.1.318 salian palabras de registros de coma flotante desde tc_SPReg + 56).
 */
struct MLTaskSnap {
    struct Task *task;
    ULONG state;                /* tc_State: 2 corriendo, 3 listo, 4 esperando */
    LONG pri;                   /* tc_Node.ln_Pri (0.1.319) */
    ULONG sigwait;              /* tc_SigWait */
    ULONG sigrecvd;             /* tc_SigRecvd */
    ULONG nw;                   /* palabras validas de w[]: 24 o 0 */
    ULONG w[24];                /* 0.1.319: desde tc_SPReg (0.1.318 empezaba en +56 y salian registros de coma flotante) */
};
/* Devuelve 0 si no pudo tomar el semaforo del registro (no espera: el vigilante no debe quedarse parado ahi). */
int ML_ThreadEnum(void (*cb)(void *ctx, const struct MLTaskSnap *snap, const char *name), void *ctx);

/*
 * 0.1.320: vuelca a PROGDIR:MLRing.log el anillo de eventos por hilo de plat_sock.c (solo SplitMode; con Roadshow no hace
 * nada). Una sola vez por ejecucion. La llama session.c cuando la tarea principal sale (Ctrl-C), antes de LiStopConnection.
 */
void ML_SockDumpRing(void);
void ML_SockEvent(int code, long arg);      /* 0.1.322: suceso en el anillo del hilo que llama (solo SplitMode) */
void ML_SockMark(const char *text);         /* 0.1.322: linea suelta en PROGDIR:MLSplit.log (solo SplitMode) */
void ML_SockCount(const char *what, long before, long after);   /* 0.2.3 (TEMPORAL): contador de initializePlatform en MLSplit.log */
int  ML_SockMarkOn(void);                   /* 0.1.323: 1 si la traza de SplitMode esta activa */

/*
 * 0.3.1 (plat_enet.c): mientras vale 1, un ENOBUFS al enviar por ENet no corta: devuelve 0 y ENet reintenta. Lo pone session.c
 * durante la parada para que el mensaje de despedida llegue al servidor; la segunda funcion dice cuantos envios se reintentaron.
 */
void          ML_EnetGoodbye(int on);
unsigned long ML_EnetGoodbyeRetries(void);

/*
 * Traza (0.1.141): si no es NULL, cada hilo de PltCreateThread() llama a trace(nombre, tarea, 1) al empezar y a
 * trace(nombre, tarea, 0) al terminar, dentro del propio hilo y sin Forbid(). La usa session.c para el registro:
 * una alerta de exec da la direccion de la tarea y con esto se sabe de que hilo es.
 */
struct Task;
void ML_ThreadSetTrace(void (*trace)(const char *name, const struct Task *task, int started));

/* plat_amissl.c (paso H). 0 = bien; 1 = falta amisslmaster.library; 2 = no abre AmiSSL */
int  ML_AmiSSLOpen(void);
void ML_AmiSSLClose(void);
void ML_AmiSSLAttach(void);   /* tareas que no son hilos del nucleo ni la que abrio */
void ML_AmiSSLDetach(void);

/* plat_crypto.c: distinto de 0 si RAND_bytes fallo alguna vez */
extern int ML_CryptoRandFailed;

#endif /* PLAT_INTERNAL_H */
