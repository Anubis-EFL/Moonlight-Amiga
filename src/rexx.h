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
 * rexx.h - el puerto ARexx de Moonlight (0.1.257, docs/AREXX.md).
 *
 * El puerto es del programa, no del plugin de interfaz: sirve igual con MUI y con ReAction y sigue abierto si la interfaz se
 * cambia al vuelo. Este modulo abre el puerto, lee las ordenes y contesta las que no cambian nada; las que piden una accion
 * (START, STOP, QUIT) las devuelve en struct MLRexxReq para que el bucle de gui_main.c las haga como si se hubiera pulsado el boton.
 *
 * El nombre es MOONLIGHT.1; si ya existe, MOONLIGHT.2, y asi hasta el primero libre (lo mismo que hace CreateRexxHostPort() de
 * AmigaOS 3.2, pero escrito aqui para que valga igual en 3.1). Con PORT=NOMBRE el nombre es ese, tal cual y sin numero.
 */
#ifndef MOONLIGHT_REXX_H
#define MOONLIGHT_REXX_H

#include <moonlight/types.h>

#define MLREXX_NONE 0
#define MLREXX_START 1 /* Conectar con el servidor y la aplicacion de Server / App (-1 = los elegidos) */
#define MLREXX_STOP 2  /* Desconectar la sesion en marcha */
#define MLREXX_QUIT 3  /* Terminar el programa */

struct MLRexxReq
{
	int Kind;     /* MLREXX_* */
	LONG Server;  /* START: indice del servidor, o -1 */
	LONG App;     /* START: indice de la aplicacion, o -1 */
	LONG Width, Height, Fps, Depth; /* START: valores pedidos, o -1 = los de las preferencias */
	LONG Windowed;                  /* START: 1 ventana, 0 pantalla completa, -1 = el de las preferencias */
};

/* Las cifras de STATS (decimas donde dice "10"). */
struct MLRexxStats
{
	ULONG Width, Height, Fps;
	ULONG Recv10, Decoded10, Shown10;
	ULONG Kbps;
	ULONG Loss10;
	ULONG Host10;
	long RttMs, CpuFree;                   /* -1 = sin dato */
};

/* Lo que el programa dice del momento en que se atiende el puerto. */
struct MLRexxInfo
{
	int Streaming;                         /* 1 = hay una sesion en marcha */
	int Windowed;                          /* 1 = modo ventana, 0 = pantalla completa */
	ULONG ServerCount, ServerSel;
	ULONG AppCount, AppSel;
	const char *(*ServerName)(ULONG i);    /* Latin-1, terminado en 0 */
	const char *(*AppName)(ULONG i);
	int (*Stats)(struct MLRexxStats *out); /* 0 = no hay sesion con video */
};

/* Nombre base distinto de MOONLIGHT (argumento PORT): sin numero. NULL o "" = MOONLIGHT.n. Antes de MLRexx_Open(). */
void MLRexx_SetName(const char *name);
/* Abre rexxsyslib.library y el puerto. FALSE si no se pudo (sin la libreria, sin memoria o nombre ya en uso): el programa sigue sin puerto. */
BOOL MLRexx_Open(void);
/* Quita el puerto; las ordenes que queden sin contestar reciben RC 10. */
void MLRexx_Close(void);
/* El nombre del puerto abierto ("" si no hay). */
const char *MLRexx_PortName(void);
/* Mascara de la senal del puerto (0 si no esta abierto) para el Wait() del bucle. */
ULONG MLRexx_SigMask(void);
/* Atiende todas las ordenes pendientes; deja en @req la primera que pide una accion (Kind MLREXX_NONE si ninguna). */
void MLRexx_Service(const struct MLRexxInfo *info, struct MLRexxReq *req);

#endif
