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
 * ra_glue.c - las funciones de apoyo de ReAction que en otros compiladores vienen de amiga.lib o de las
 * bibliotecas de enlace: abrir las bibliotecas de clases, crear objetos con argumentos variables, llamar
 * a un metodo, poner y leer atributos y repartir de nuevo un grupo (RethinkLayout).
 *
 * No se usan las macros de reaction_macros.h (LayoutObject, ButtonObject...) ni <proto/button.h> y compania:
 * cada biblioteca de clases tiene su propia base y el plugin solo necesita la funcion _GetClass de cada una,
 * que esta siempre en la posicion -30 (en layout.gadget, ademas, PAGE_GetClass en -60 y RethinkLayout en -48;
 * NDK3.2 Include_H/inline/layout_protos.h). Los argumentos variables ocupan posiciones consecutivas de 4 bytes
 * en la pila del 68k, es decir, ya son un vector de TagItem (mismo truco que mui_glue.c).
 *
 * SIN COMPILAR NI PROBAR con vbcc (ver CHANGELOG.md).
 */
#include <exec/types.h>
#include <proto/exec.h>
#include <utility/tagitem.h>
#include <intuition/classes.h>
#include <intuition/intuition.h>
#include <proto/intuition.h>
#include <classes/requester.h>

#include "ra_internal.h"

struct RaClasses RA;
struct Library *LayoutBase;

/* Las bibliotecas que se abren: nombre (como las busca OpenLibrary) y quien guarda su base. */
static struct Library *LibWindow, *LibButton, *LibString, *LibInteger, *LibChooser, *LibCheckbox, *LibClickTab, *LibVirtual, *LibLabel, *LibBitmap, *LibRequester;

#define RA_MIN_VERSION 44 /* ReAction de AmigaOS 3.9 / 3.2 */

/* <clase>_GetClass(): siempre en -30 de la biblioteca de la clase. */
Class *ra_getclass(__reg("a6") struct Library *b) = "\tjsr\t-30(a6)";
/* NDK3.2/FD/clicktab_lib.fd (bias 30): -30 CLICKTAB_GetClass, -36 AllocClickTabNodeA(tags a0), -42 FreeClickTabNode(node a0) */
struct Node *ra_alloctab(__reg("a6") struct Library *b, __reg("a0") struct TagItem *tags) = "\tjsr\t-36(a6)";
void ra_freetab(__reg("a6") struct Library *b, __reg("a0") struct Node *node) = "\tjsr\t-42(a6)";
Class *ra_pageclass(__reg("a6") struct Library *b) = "\tjsr\t-60(a6)";
BOOL ra_rethink(__reg("a6") struct Library *b, __reg("a0") struct Gadget *gad, __reg("a1") struct Window *win,
                       __reg("a2") struct Requester *req, __reg("d0") LONG refresh) = "\tjsr\t-48(a6)";

static ULONG classes_open; /* cuantas veces se ha pedido ra_open_classes() */

static struct Library *open_class(CONST_STRPTR name)
{
	return OpenLibrary(name, RA_MIN_VERSION);
}

static void close_all(void)
{
	if (LibRequester)
		CloseLibrary(LibRequester);
	if (LibBitmap)
		CloseLibrary(LibBitmap);
	if (LibLabel)
		CloseLibrary(LibLabel);
	if (LibVirtual)
		CloseLibrary(LibVirtual);
	if (LibClickTab)
		CloseLibrary(LibClickTab);
	if (LibCheckbox)
		CloseLibrary(LibCheckbox);
	if (LibChooser)
		CloseLibrary(LibChooser);
	if (LibInteger)
		CloseLibrary(LibInteger);
	if (LibString)
		CloseLibrary(LibString);
	if (LibButton)
		CloseLibrary(LibButton);
	if (LayoutBase)
		CloseLibrary(LayoutBase);
	if (LibWindow)
		CloseLibrary(LibWindow);
	LibWindow = LayoutBase = LibButton = LibString = LibInteger = LibChooser = LibCheckbox = LibClickTab = LibVirtual = LibLabel = LibBitmap = LibRequester = 0;
	RA.Window = RA.Layout = RA.Page = RA.Button = RA.String = RA.Integer = RA.Chooser = RA.Checkbox = RA.ClickTab = RA.Virtual = RA.Label = RA.Bitmap = RA.Requester = 0;
}

BOOL ra_open_classes(void)
{
	if (classes_open > 0)
	{
		classes_open++;
		return TRUE;
	}
	LibWindow = open_class((CONST_STRPTR) "window.class");
	LayoutBase = open_class((CONST_STRPTR) "gadgets/layout.gadget");
	LibButton = open_class((CONST_STRPTR) "gadgets/button.gadget");
	LibString = open_class((CONST_STRPTR) "gadgets/string.gadget");
	LibInteger = open_class((CONST_STRPTR) "gadgets/integer.gadget");
	LibChooser = open_class((CONST_STRPTR) "gadgets/chooser.gadget");
	LibCheckbox = open_class((CONST_STRPTR) "gadgets/checkbox.gadget");
	LibClickTab = open_class((CONST_STRPTR) "gadgets/clicktab.gadget");
	LibVirtual = open_class((CONST_STRPTR) "gadgets/virtual.gadget");
	LibLabel = open_class((CONST_STRPTR) "images/label.image");
	LibBitmap = open_class((CONST_STRPTR) "images/bitmap.image");
	LibRequester = open_class((CONST_STRPTR) "requester.class"); /* opcional: sin ella los avisos usan EasyRequest */
	if (!LibWindow || !LayoutBase || !LibButton || !LibString || !LibInteger || !LibChooser || !LibCheckbox || !LibClickTab || !LibVirtual || !LibLabel || !LibBitmap)
	{
		close_all();
		return FALSE;
	}
	RA.Window = ra_getclass(LibWindow);
	RA.Layout = ra_getclass(LayoutBase);
	RA.Page = ra_pageclass(LayoutBase);
	RA.Button = ra_getclass(LibButton);
	RA.String = ra_getclass(LibString);
	RA.Integer = ra_getclass(LibInteger);
	RA.Chooser = ra_getclass(LibChooser);
	RA.Checkbox = ra_getclass(LibCheckbox);
	RA.ClickTab = ra_getclass(LibClickTab);
	RA.Virtual = ra_getclass(LibVirtual);
	RA.Label = ra_getclass(LibLabel);
	RA.Bitmap = ra_getclass(LibBitmap);
	RA.Requester = LibRequester ? ra_getclass(LibRequester) : 0;
	classes_open = 1;
	return TRUE;
}

void ra_close_classes(void)
{
	if (classes_open == 0 || --classes_open > 0)
		return;
	close_all();
}

struct Node *RA_AllocTab(struct TagItem *tags)
{
	return LibClickTab ? ra_alloctab(LibClickTab, tags) : 0;
}

void RA_FreeTab(struct Node *node)
{
	if (LibClickTab && node)
		ra_freetab(LibClickTab, node);
}

LONG RA_Request(struct Window *win, CONST_STRPTR pubscreen, CONST_STRPTR title, CONST_STRPTR text, CONST_STRPTR gadgets)
{
	struct TagItem tags[6];
	struct Screen *scr = 0;
	Object *req;
	LONG r;
	UBYTE body[400];
	ULONG i, n = 0;

	if (!RA.Requester)
		return RA_REQ_NONE;
	body[n++] = 27; /* ESC c: texto centrado (requester_cl.doc) */
	body[n++] = 'c';
	for (i = 0; text[i] && n < sizeof(body) - 1; i++)
		body[n++] = text[i];
	body[n] = 0;
	tags[0].ti_Tag = REQ_Type;
	tags[0].ti_Data = REQTYPE_INFO;
	tags[1].ti_Tag = REQ_TitleText;
	tags[1].ti_Data = (ULONG)title;
	tags[2].ti_Tag = REQ_BodyText;
	tags[2].ti_Data = (ULONG)body;
	tags[3].ti_Tag = REQ_GadgetText;
	tags[3].ti_Data = (ULONG)gadgets;
	tags[4].ti_Tag = TAG_DONE;
	tags[4].ti_Data = 0;
	req = (Object *)NewObjectA(RA.Requester, 0, tags);
	if (!req)
		return RA_REQ_NONE;
	if (!win)
		scr = LockPubScreen((UBYTE *)pubscreen); /* sin ventana el requester pide pantalla (requester_cl.doc) */
	r = (LONG)RA_DoMethod(req, RM_OPENREQ, (ULONG)tags, (ULONG)win, (ULONG)scr);
	if (scr)
		UnlockPubScreen(0, scr);
	DisposeObject(req);
	return r;
}

Object *RA_New(Class *cl, ULONG tag1, ...)
{
	return (Object *)NewObjectA(cl, 0, (struct TagItem *)&tag1);
}

/*
 * Llamar a un metodo: el objeto es una instancia de una clase BOOPSI y la clase tiene un Hook cuyo h_Entry recibe
 * (hook A0, objeto A2, mensaje A1). El mensaje es el propio numero de metodo seguido de sus argumentos, que son otra
 * vez consecutivos en la pila (mismo patron que ML_DoMethod de mui_glue.c).
 */
typedef ULONG (*RaHookFunc)(__reg("a0") struct Hook *hook, __reg("a2") Object *obj, __reg("a1") APTR msg);

ULONG RA_DoMethod(Object *obj, ULONG method, ...)
{
	struct Hook *hook;

	if (!obj)
		return 0;
	hook = (struct Hook *)OCLASS(obj);
	return ((RaHookFunc)hook->h_Entry)(hook, obj, &method);
}

ULONG RA_Get(Object *obj, ULONG attr)
{
	ULONG value = 0;

	if (obj)
		GetAttr(attr, obj, &value);
	return value;
}

void RA_Set(Object *obj, ULONG attr, ULONG value)
{
	struct TagItem tags[2];

	if (!obj)
		return;
	tags[0].ti_Tag = attr;
	tags[0].ti_Data = value;
	tags[1].ti_Tag = TAG_DONE;
	tags[1].ti_Data = 0;
	SetAttrsA(obj, tags);
}

/* Un gadget dentro de una ventana abierta: SetGadgetAttrs() protege el trazado y repinta (layout_gc.doc: "MUST call through SetGadgetAttrs"). */
void RA_SetG(Object *gad, struct Window *win, ULONG attr, ULONG value)
{
	struct TagItem tags[2];

	if (!gad)
		return;
	tags[0].ti_Tag = attr;
	tags[0].ti_Data = value;
	tags[1].ti_Tag = TAG_DONE;
	tags[1].ti_Data = 0;
	SetGadgetAttrsA((struct Gadget *)gad, win, 0, tags);
}

/* Lo mismo con una lista de etiquetas variable (acabada en TAG_DONE). */
void RA_SetGV(Object *gad, struct Window *win, ULONG tag1, ...)
{
	if (gad)
		SetGadgetAttrsA((struct Gadget *)gad, win, 0, (struct TagItem *)&tag1);
}

/* Reparte otra vez un grupo (layout.gadget/RethinkLayout), con repintado si la ventana esta abierta. */
void RA_Rethink(Object *group, struct Window *win)
{
	if (group && LayoutBase)
		ra_rethink(LayoutBase, (struct Gadget *)group, win, 0, win != 0);
}
