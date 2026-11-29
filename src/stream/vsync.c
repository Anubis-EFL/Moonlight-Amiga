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
 * vsync.c - la tarea de pulsos de refresco. Ver vsync.h. Mismo patron que load.c (CreateNewProc).
 *
 * SIN compilar con vbcc ni probar en el Amiga.
 */
#include <exec/types.h>
#include <exec/tasks.h>
#include <dos/dos.h>
#include <dos/dostags.h>
#include <utility/tagitem.h>
#include <proto/exec.h>
#include <proto/dos.h>

#include "vsync.h"

#define VS_STACK    4096
#define VS_PRIORITY 5      /* un poco por encima de lo normal: son ~59 despertares por segundo de un bucle de dos instrucciones */
#define STOP_WAIT   100    /* ticks de 1/50 s: 2 s */

/* graphics.library -270: WaitTOF(). Escrita a mano, como ScrollVPort en plugins/videocodec/vc_calls.h (sin proto/graphics.h). */
void ML_VsWaitTOF(__reg("a6") struct Library *b) = "\tjsr\t-270(a6)";

static unsigned long Times[ML_VSYNC_MAX];     /* la escribe solo la tarea de pulsos */
static volatile ULONG Count;                  /* apuntados en la tabla; idem; la lee quien analiza cuando la tarea ya ha parado */
static volatile ULONG Total;                  /* pulsos dados en total */
static volatile ULONG Coalesced;              /* avisos que llegaron con el anterior sin atender */
static struct Task *Notify;                   /* a quien avisar (PACING), o NULL */
static ULONG NotifyMask;
static volatile LONG  Quit;                   /* 1 = que salga */
static volatile LONG  Running;                /* 1 desde antes de crear el proceso hasta que sale */
static unsigned long (*Clock)(void);

/* El cuerpo de la tarea. Abre y cierra su propia graphics.library: un proceso no debe usar la base de otro sin abrirla. */
static void VsMain(void)
{
	struct Library *gfx = OpenLibrary((CONST_STRPTR) "graphics.library", 39);

	if (gfx != NULL) {
		while (!Quit) {
			ML_VsWaitTOF(gfx);
			if (Clock != NULL && Count < ML_VSYNC_MAX) {
				Times[Count] = Clock();
				Count++;
			}
			Total++;
			if (Notify != NULL) {
				if (Notify->tc_SigRecvd & NotifyMask)
					Coalesced++;                 /* el aviso anterior sigue sin atender */
				Signal(Notify, NotifyMask);
			}
		}
		CloseLibrary(gfx);
	}
	Running = 0;
}

int ML_VsyncStart(unsigned long (*clock)(void), void *task, unsigned long sigMask)
{
	struct TagItem tags[6];

	if (Running || (clock == NULL && task == NULL))
		return -1;
	Clock = clock;
	Notify = (struct Task *)task;
	NotifyMask = (ULONG)sigMask;
	Count = 0;
	Total = 0;
	Coalesced = 0;
	Quit = 0;
	Running = 1;
	tags[0].ti_Tag = NP_Entry;     tags[0].ti_Data = (ULONG)VsMain;
	tags[1].ti_Tag = NP_Name;      tags[1].ti_Data = (ULONG)"Moonlight vsync";
	tags[2].ti_Tag = NP_StackSize; tags[2].ti_Data = VS_STACK;
	tags[3].ti_Tag = NP_Priority;  tags[3].ti_Data = (ULONG)(LONG)VS_PRIORITY;
	tags[4].ti_Tag = NP_Cli;       tags[4].ti_Data = 0;
	tags[5].ti_Tag = TAG_DONE;     tags[5].ti_Data = 0;
	if (CreateNewProc(tags) == NULL) {
		Running = 0;
		return -1;
	}
	return 0;
}

unsigned long ML_VsyncTotal(void)
{
	return (unsigned long)Total;
}

unsigned long ML_VsyncCoalesced(void)
{
	return (unsigned long)Coalesced;
}

unsigned long ML_VsyncCount(void)
{
	return (unsigned long)Count;
}

const unsigned long *ML_VsyncTimes(void)
{
	return Times;
}

void ML_VsyncStop(void)
{
	LONG waited = 0;

	if (!Running)
		return;
	Quit = 1;
	while (Running && waited < STOP_WAIT) {
		Delay(1);
		waited++;
	}
}
