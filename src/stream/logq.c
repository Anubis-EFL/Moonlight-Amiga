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
 * logq.c - cola de lineas de registro y proceso que las escribe (0.1.148). Ver logq.h.
 *
 * Quien escribe toma el semaforo solo para copiar la linea en la cola (microsegundos) y avisa al proceso con Signal().
 * El proceso (prioridad 0, como el que lo crea) saca las lineas por tandas, abre el fichero una vez por tanda, va al
 * final, escribe y lo cierra: el fichero queda al dia unos ms despues de cada linea, y el disco solo frena a ese proceso.
 * Se crea con CreateNewProc como load.c. SIN compilar con vbcc ni probar en el Amiga.
 */
#include <exec/types.h>
#include <exec/tasks.h>
#include <exec/semaphores.h>
#include <dos/dos.h>
#include <dos/dostags.h>
#include <utility/tagitem.h>
#include <proto/exec.h>
#include <proto/dos.h>

#include <stdio.h>
#include <string.h>

#include "logq.h"

#define LQ_LINES   128       /* lineas en cola */
#define LQ_LEN     512       /* maximo por linea con el 0 final (las del latido "L:" miden unos 500) */
#define LQ_BATCH   16384     /* bytes por tanda */
#define LQ_STACK   16384
#define LQ_STOP_WAIT 250     /* ticks de 1/50 s: 5 s */

static struct SignalSemaphore QueueLock;          /* protege la cola y los contadores */
static char  Q[LQ_LINES][LQ_LEN];
static ULONG Head, Tail;                     /* crecen sin parar; Head - Tail = lineas en cola */
static ULONG Dropped, DroppedReported;
static char  Batch[LQ_BATCH];

static volatile LONG Running;                /* 1 desde antes de crear el proceso hasta que sale */
static volatile LONG Quit;
static volatile LONG Ready;                  /* el proceso ya tiene su senal: se le puede avisar */
static struct Task  *WriterTask;
static ULONG         WriterMask;
static const char   *Path;
static LONG          Inited;
static struct SignalSemaphore DirectLock;    /* un solo escritor al fichero a la vez (proceso o, sin proceso, quien llama) */

static void write_direct(const char *path, const char *text, ULONG len)
{
	BPTR fh;

	fh = Open((CONST_STRPTR)path, MODE_READWRITE);
	if (fh != 0) {
		Seek(fh, 0, OFFSET_END);
		Write(fh, (CONST APTR)text, (LONG)len);
		Close(fh);
	}
}

/* Pasa a Batch todas las lineas que quepan (con salto final); devuelve los bytes. Con QueueLock tomado. */
static ULONG fill_batch(void)
{
	ULONG used = 0, n;

	if (Dropped != DroppedReported) {
		used += (ULONG)snprintf(Batch, sizeof(Batch), "registro: %lu lineas perdidas por cola llena\n",
		                        (unsigned long)(Dropped - DroppedReported));
		DroppedReported = Dropped;
	}
	while (Tail != Head) {
		const char *s = Q[Tail % LQ_LINES];

		n = (ULONG)strlen(s);
		if (used + n + 1 > sizeof(Batch))
			break;
		memcpy(Batch + used, s, n);
		used += n;
		Batch[used++] = '\n';
		Tail++;
	}
	return used;
}

static void WriterMain(void)
{
	LONG bit = AllocSignal(-1);
	ULONG used;

	if (bit >= 0) {
		WriterTask = FindTask(NULL);
		WriterMask = 1UL << bit;
		Ready = 1;
	}
	for (;;) {
		ObtainSemaphore(&QueueLock);
		used = fill_batch();
		ReleaseSemaphore(&QueueLock);
		if (used > 0) {
			ObtainSemaphore(&DirectLock);          /* sin tener QueueLock: el disco no frena a quien pone lineas */
			write_direct(Path, Batch, used);
			ReleaseSemaphore(&DirectLock);
			continue;
		}
		if (Quit || bit < 0)
			break;
		Wait(WriterMask);
	}
	Ready = 0;
	if (bit >= 0)
		FreeSignal(bit);
	Running = 0;       /* lo ultimo que toca el proceso (igual que load.c) */
}

int ML_LogqStart(const char *path)
{
	struct TagItem tags[5];

	if (Running)
		return 0;
	if (!Inited) {
		InitSemaphore(&QueueLock);
		InitSemaphore(&DirectLock);
		Inited = 1;
	}
	Head = Tail = Dropped = DroppedReported = 0;
	Path = path;
	Quit = 0;
	Ready = 0;
	Running = 1;
	tags[0].ti_Tag = NP_Entry;     tags[0].ti_Data = (ULONG)WriterMain;
	tags[1].ti_Tag = NP_Name;      tags[1].ti_Data = (ULONG)"Moonlight log";
	tags[2].ti_Tag = NP_StackSize; tags[2].ti_Data = LQ_STACK;
	tags[3].ti_Tag = NP_Cli;       tags[3].ti_Data = 0;
	tags[4].ti_Tag = TAG_DONE;     tags[4].ti_Data = 0;
	if (CreateNewProc(tags) == NULL) {
		Running = 0;
		return -1;
	}
	return 0;
}

void ML_LogqPut(const char *path, const char *line)
{
	ULONG n;

	if (path == NULL)
		return;
	if (!Running || !Ready || Quit) {
		/* sin proceso (antes de arrancar, despues de parar o si no se pudo crear): como hasta la 0.1.147 */
		if (!Inited) {
			InitSemaphore(&QueueLock);
			InitSemaphore(&DirectLock);
			Inited = 1;
		}
		ObtainSemaphore(&DirectLock);
		write_direct(path, line, (ULONG)strlen(line));
		write_direct(path, "\n", 1);
		ReleaseSemaphore(&DirectLock);
		return;
	}
	n = (ULONG)strlen(line);
	if (n > LQ_LEN - 1)
		n = LQ_LEN - 1;
	ObtainSemaphore(&QueueLock);
	if (Head - Tail >= LQ_LINES) {
		Dropped++;
		ReleaseSemaphore(&QueueLock);
		return;
	}
	memcpy(Q[Head % LQ_LINES], line, n);
	Q[Head % LQ_LINES][n] = 0;
	Head++;
	ReleaseSemaphore(&QueueLock);
	Signal(WriterTask, WriterMask);
}

void ML_LogqWriteNow(const char *path, const char *line)
{
	if (path == NULL || line == NULL)
		return;
	if (!Inited) {
		InitSemaphore(&QueueLock);
		InitSemaphore(&DirectLock);
		Inited = 1;
	}
	ObtainSemaphore(&DirectLock);
	write_direct(path, line, (ULONG)strlen(line));
	write_direct(path, "\n", 1);
	ReleaseSemaphore(&DirectLock);
}

void ML_LogqStop(void)
{
	LONG waited = 0;

	if (!Running)
		return;
	Quit = 1;
	if (Ready)
		Signal(WriterTask, WriterMask);
	while (Running && waited < LQ_STOP_WAIT) {
		Delay(1);
		waited++;
	}
}

unsigned long ML_LogqDropped(void)
{
	return (unsigned long)Dropped;
}
