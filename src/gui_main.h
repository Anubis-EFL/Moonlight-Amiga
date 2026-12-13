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
 * gui_main.h - la ventana principal de Moonlight (paso M2).
 *
 * El plugin de interfaz dibuja la ventana y dice que boton se pulso; este modulo hace el trabajo de cada boton: llama a las
 * acciones (stream/actions.h), guarda la lista de servidores (servers.h) y, para lanzar la sesion o editar las
 * preferencias, usa las funciones que da main.c.
 */
#ifndef MOONLIGHT_GUI_MAIN_H
#define MOONLIGHT_GUI_MAIN_H

#include <moonlight/types.h>
#include "mlprefs.h"

/* Lo que main.c presta a la ventana. */
struct GUIM_Ops
{
	/* La sesion de video con las preferencias dadas; deja en @summary (de @size bytes) la ultima linea que dijo. Devuelve el codigo de dos.library. */
	/* @poll y @pollUser: la ventana atendida durante la sesion (ML_StreamParams.Poll); NULL si el plugin no puede (API anterior a 1.18). */
	LONG (*Stream)(const struct MLPrefs *prefs, char *summary, ULONG size, int (*poll)(unsigned long, unsigned long *, void *),
	               void *pollUser);
	/* El editor de preferencias (escribe ENV:/ENVARC: si el usuario lo pide). Devuelve el codigo de dos.library. */
	LONG (*Prefs)(struct MLPrefs *prefs, CONST_STRPTR gui_name);
	/* Escribe las preferencias en ENV: y, con @archive distinto de 0, tambien en ENVARC: (0.1.165, preferencias rapidas). 0 si se pudo. */
	LONG (*SavePrefs)(const struct MLPrefs *prefs, int archive);
};

/* 0.3.1: el aviso de "mala conexion" en una ventana que no bloquea; es el gancho ML_StreamParams.Notice. Lo llama la sesion desde la
 * tarea principal, con la ventana principal en modo sesion. @text vacio la cierra. No hace nada si el plugin de interfaz es anterior a la API 1.29. */
void GUIM_SessionNotice(const char *text, void *user);

/*
 * 0.4.7 (API 1.33): escribe en @buf (de @size >= MLG_SCREENNAME bytes) el nombre de la pantalla publica en la que esta ahora la ventana principal y
 * devuelve 1; 0 (y @buf vacio) si no hay ventana principal abierta, el plugin de interfaz es anterior a la API 1.33 o su pantalla no es publica. Es lo
 * que se usa para abrir el editor de preferencias y el video en ventana en la misma pantalla que la principal.
 */
int GUIM_ScreenName(char *buf, unsigned long size);

/*
 * Abre el plugin de interfaz (@gui_name o el de mayor prioridad), muestra la ventana y atiende los botones hasta Salir.
 * Devuelve un codigo de dos.library: 0 bien, 5 la ultima accion no salio bien, 10 sin plugin de interfaz o de una API
 * demasiado antigua, 20 el plugin fallo.
 */
LONG GUIM_Run(struct MLPrefs *prefs, CONST_STRPTR gui_name, const struct GUIM_Ops *ops);

#endif
