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
 * load.c - el proceso que cuenta vueltas (paso L1, medida M1; 0.1.81). Ver load.h.
 *
 * Es del programa, no de un plugin (regla 7). Se crea con CreateNewProc como los hilos de plat_thread.c. A la
 * prioridad -127 solo corre cuando nadie mas quiere la CPU. SIN compilar con vbcc ni probar en el Amiga.
 */
#include <exec/types.h>
#include <dos/dos.h>
#include <dos/dostags.h>
#include <utility/tagitem.h>
#include <proto/exec.h>
#include <proto/dos.h>

#include "load.h"

#define LOAD_STACK    4096
#define LOAD_PRIORITY (-127)
#define STOP_WAIT     100 /* ticks de 1/50 s: 2 s */

static volatile ULONG Count;   /* lo escribe solo el proceso de carga */
static volatile LONG  Quit;    /* 1 = que salga */
static volatile LONG  Running; /* 1 desde antes de crear el proceso hasta que sale */

/* El cuerpo del proceso: sin llamadas al sistema, para que cada vuelta sea lo mas barata y constante posible. */
static void LoadMain(void)
{
	while (!Quit)
		Count++;
	Running = 0;
}

int ML_LoadStart(void)
{
	struct TagItem tags[6];

	if (Running)
		return 0;
	Count = 0;
	Quit = 0;
	Running = 1; /* antes de crear: el proceso lo pone a 0 al salir; si no se crea, se deshace abajo */
	tags[0].ti_Tag = NP_Entry;     tags[0].ti_Data = (ULONG)LoadMain;
	tags[1].ti_Tag = NP_Name;      tags[1].ti_Data = (ULONG)"Moonlight load";
	tags[2].ti_Tag = NP_StackSize; tags[2].ti_Data = LOAD_STACK;
	tags[3].ti_Tag = NP_Priority;  tags[3].ti_Data = (ULONG)(LONG)LOAD_PRIORITY;
	tags[4].ti_Tag = NP_Cli;       tags[4].ti_Data = 0;
	tags[5].ti_Tag = TAG_DONE;     tags[5].ti_Data = 0;
	if (CreateNewProc(tags) == NULL) {
		Running = 0;
		return -1;
	}
	return 0;
}

unsigned long ML_LoadCount(void)
{
	return (unsigned long)Count;
}

void ML_LoadStop(void)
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
