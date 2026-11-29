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
 * ra_internal.h - lo que comparten los ficheros de reaction.mlplug.
 *
 *   ra_plugin.c   la ficha y las funciones comunes (GetInfo, Open, Close...), el aviso (Message) y la tabla de funciones
 *   ra_main.c     la ventana principal (MLG_MainRunTagList, MLG_MainStatusTagList, MLG_MainClose; API 1.5 a 1.19)
 *   ra_glue.c     funciones de apoyo de ReAction (lo que seria amiga.lib y los _GetClass de las bibliotecas de clases)
 *
 *   ra_editor.c   el editor de preferencias (MLG_EditPrefsTagList)
 *
 * SIN COMPILAR NI PROBAR con vbcc (ver CHANGELOG.md).
 */
#ifndef RA_INTERNAL_H
#define RA_INTERNAL_H

#include <exec/types.h>
#include <exec/libraries.h>
#include <utility/tagitem.h>
#include <intuition/classes.h>
#include <intuition/classusr.h>
#include <intuition/intuition.h>
#include <moonlight/types.h>
#include <moonlight/prefs.h>
#include <moonlight/gui_plugin.h>
#include "mlloc.h"   /* 0.1.251: textos en el idioma del usuario (src/stream/mlloc.h; se compila con -Isrc/stream) */

/* Un sabor abierto. Pocas cosas: lo demas se crea y se destruye con la ventana. */
struct MainWin; /* la ventana principal; su contenido es de ra_main.c */

struct MLGui
{
	CONST_STRPTR PubScreen; /* MLGA_PubScreen de la apertura, o NULL */
	CONST_STRPTR Title;     /* MLGA_Title de la apertura, o "Moonlight" */
	struct MainWin *Main;   /* la ventana principal si esta abierta, o NULL */
};

/* Las clases de ReAction que usa el plugin: sus punteros salen de <clase>_GetClass() al abrir la biblioteca. */
struct RaClasses
{
	Class *Window;
	Class *Layout;
	Class *Page; /* page.gadget vive dentro de layout.gadget (posicion -60) */
	Class *Button;
	Class *String;
	Class *Integer;
	Class *Chooser;
	Class *ClickTab; /* las pestanas del editor */
	Class *Checkbox; /* el editor de preferencias */
	Class *Virtual;
	Class *Label;
	Class *Bitmap; /* bitmap.image: las caratulas */
	Class *Requester; /* requester.class: avisos y preguntas; 0 si no esta (entonces EasyRequest de Intuition) */
};
extern struct RaClasses RA;
extern struct Library *LayoutBase; /* RethinkLayout() */

/* Abre / cierra las bibliotecas de clases (cuenta de aperturas del plugin, en ra_glue.c). */
BOOL ra_open_classes(void);
void ra_close_classes(void);

/* Los nodos de las pestanas (clicktab.gadget): AllocClickTabNodeA en -36 y FreeClickTabNode en -42, como dice NDK3.2/FD/clicktab_lib.fd. */
struct Node *RA_AllocTab(struct TagItem *tags);
void RA_FreeTab(struct Node *node);

/*
 * Un requester de ReAction (requester.class, RM_OPENREQ de NDK3.2/Autodocs/requester_cl.doc) con @gadgets ("_Si|_No"), sobre la ventana
 * @win (o, sin ventana, la pantalla publica @pubscreen). Devuelve el numero del boton (1, 2, ... y 0 el ultimo), 0 si no se pudo abrir,
 * o RA_REQ_NONE si requester.class no esta (el llamador usa EasyRequest).
 */
#define RA_REQ_NONE (-2)
LONG RA_Request(struct Window *win, CONST_STRPTR pubscreen, CONST_STRPTR title, CONST_STRPTR text, CONST_STRPTR gadgets);

/* Crear objetos, metodos y atributos (ra_glue.c). */
Object *RA_New(Class *cl, ULONG tag1, ...);
ULONG RA_DoMethod(Object *obj, ULONG method, ...);
ULONG RA_Get(Object *obj, ULONG attr);
void RA_Set(Object *obj, ULONG attr, ULONG value);                       /* objetos que no son gadgets (ventanas) */
void RA_SetG(Object *gad, struct Window *win, ULONG attr, ULONG value); /* gadgets dentro de una ventana abierta (o NULL) */
void RA_SetGV(Object *gad, struct Window *win, ULONG tag1, ...);          /* varias etiquetas de una vez, acabadas en TAG_DONE */
void RA_Rethink(Object *group, struct Window *win);

/* Busca una etiqueta en una lista (sigue TAG_MORE, TAG_SKIP, TAG_IGNORE); @def si no esta. */
ULONG ml_tag_data(const struct TagItem *tags, ULONG id, ULONG def);

/* Texto de un numero (con signo) en @buf, que ha de tener sitio para 12 bytes; devuelve el final. */
char *ml_ltoa(char *buf, LONG value);

/* El editor de preferencias (ra_editor.c): vuelve al cerrar la ventana con MLGR_Cancel, MLGR_Use o MLGR_Save, o con un MLERR_*. */
LONG ra_edit_prefs(struct MLGui *gui, struct MLPrefSet *set, const struct TagItem *tags);

/* La ventana principal. */
LONG ra_main_run(struct MLGui *gui, struct MLGuiMain *main, const struct TagItem *tags);
LONG ra_main_status(struct MLGui *gui, CONST_STRPTR text, const struct TagItem *tags);
struct Window *ra_main_window(struct MLGui *gui); /* la ventana principal de Intuition, o 0 si no esta abierta */
void ra_main_close(struct MLGui *gui);
ULONG ra_main_signals(void); /* las senales de la ventana principal abierta, o 0 */
void ra_main_pump(void);     /* atiende (y descarta) lo pendiente de la ventana principal: se repinta mientras el editor tiene el control */

#endif /* RA_INTERNAL_H */
