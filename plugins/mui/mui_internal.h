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
 * mui_internal.h - lo que comparten los ficheros de mui.mlplug.
 *
 *   mui_plugin.c   la ficha y las funciones comunes (GetInfo, Open, Close...)
 *                  y la tabla de funciones
 *   mui_editor.c   el editor de preferencias (MLG_EditPrefsTagList)
 *   mui_main.c     la ventana principal (MLG_MainRunTagList, MLG_MainStatusTagList, MLG_MainClose; API 1.5)
 *   mui_glue.c     funciones de apoyo de MUI (lo que seria amiga.lib)
 *
 * SIN PROBAR con vbcc (ver CHANGELOG.md).
 */
#ifndef MUI_INTERNAL_H
#define MUI_INTERNAL_H

#include <exec/types.h>
#include <utility/tagitem.h>
#include <moonlight/types.h>
#include <moonlight/prefs.h>
#include <moonlight/gui_plugin.h>
#include "mlloc.h"   /* 0.1.251: textos en el idioma del usuario (src/stream/mlloc.h; se compila con -Isrc/stream) */

/* Version minima de muimaster.library: MUI 3.8 es la 19. */
#define MUI_MIN_VERSION 19

/* Un sabor abierto. Pocas cosas: lo demas se crea y se destruye en cada ventana. */
struct MainWin; /* la ventana principal; su contenido es de mui_main.c */

struct MLGui
{
	CONST_STRPTR PubScreen; /* MLGA_PubScreen de la apertura, o NULL */
	CONST_STRPTR Title;     /* MLGA_Title de la apertura, o "Moonlight" */
	struct MainWin *Main;   /* la ventana principal si esta abierta, o NULL (API 1.5) */
};

/* Busca una etiqueta en una lista (sigue TAG_MORE, TAG_SKIP, TAG_IGNORE); @def si no esta. */
ULONG ml_tag_data(const struct TagItem *tags, ULONG id, ULONG def);

/* Texto de un numero (con signo) en @buf, que ha de tener sitio para 12 bytes; devuelve el final. */
char *ml_ltoa(char *buf, LONG value);

/* El editor: lo que hay detras de MLG_EditPrefsTagList(). */
LONG mui_edit_prefs(struct MLGui *gui, struct MLPrefSet *set, const struct TagItem *tags);

/* La ventana principal (API 1.5): lo que hay detras de MLG_MainRunTagList(), MLG_MainStatusTagList() y MLG_MainClose(). */
LONG mui_main_run(struct MLGui *gui, struct MLGuiMain *main, const struct TagItem *tags);
LONG mui_main_status(struct MLGui *gui, CONST_STRPTR text, const struct TagItem *tags);
void mui_main_close(struct MLGui *gui);
/* La aplicacion y la ventana de MUI de la ventana principal, o 0 y 0 si no esta abierta (para que MUI_RequestA use un requester de MUI y no el de Intuition). */
void mui_main_objects(struct MLGui *gui, APTR *app, APTR *win);

#endif /* MUI_INTERNAL_H */
