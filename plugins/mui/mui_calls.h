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
 * mui_calls.h - las llamadas a muimaster.library que usa mui.mlplug, y los
 * "atajos" de mui.h que dependen de funciones con numero variable de
 * argumentos.
 *
 * Por que no se incluye <proto/muimaster.h>: el SDK de MUI trae pragmas para
 * SAS/C y GCC, no para vbcc. Aqui se declaran a mano las pocas funciones
 * usadas, con los registros que da muimaster_lib.fd:
 *
 *   -30  MUI_NewObjectA(class a0, tags a1)
 *   -36  MUI_DisposeObject(obj a0)
 *   -42  MUI_RequestA(app d0, win d1, flags d2, title a0, gadgets a1, format a2, params a3)
 *   -120 MUI_MakeObjectA(type d0, params a0)      (posicion 16 de la tabla)
 *   -126 MUI_Layout(obj a0, left d0, top d1, width d2, height d3, flags d4)   (0.1.170; muimaster_lib.fd)
 *
 * Las macros de mui.h (VGroup, StringObject, Child, End...) usan
 * MUI_NewObject() y MUI_MakeObject() con argumentos variables: se escriben
 * en mui_glue.c con el truco habitual de amiga.lib (los argumentos de la
 * pila son una lista de etiquetas consecutiva en memoria).
 *
 * SIN PROBAR con vbcc (ver CHANGELOG.md).
 */
#ifndef MUI_CALLS_H
#define MUI_CALLS_H

#include <exec/types.h>
#include <exec/libraries.h>
#include <utility/tagitem.h>
#include <intuition/classusr.h>
#include <libraries/mui.h>

/* La base de muimaster.library: la abre MLG_OpenTagList() y la cierra MLG_Close(). */
extern struct Library *MUIMasterBase;

Object *ML_MUI_NewObjectA(__reg("a6") struct Library *b, __reg("a0") CONST_STRPTR cl,
                          __reg("a1") struct TagItem *tags) = "\tjsr\t-30(a6)";
void ML_MUI_DisposeObject(__reg("a6") struct Library *b, __reg("a0") Object *obj) = "\tjsr\t-36(a6)";
LONG ML_MUI_RequestA(__reg("a6") struct Library *b, __reg("d0") APTR app, __reg("d1") APTR win,
                     __reg("d2") ULONG flags, __reg("a0") CONST_STRPTR title, __reg("a1") CONST_STRPTR gadgets,
                     __reg("a2") CONST_STRPTR format, __reg("a3") APTR params) = "\tjsr\t-42(a6)";
Object *ML_MUI_MakeObjectA(__reg("a6") struct Library *b, __reg("d0") LONG type,
                           __reg("a0") ULONG *params) = "\tjsr\t-120(a6)";

BOOL ML_MUI_Layout(__reg("a6") struct Library *b, __reg("a0") Object *obj, __reg("d0") LONG left, __reg("d1") LONG top,
                   __reg("d2") LONG width, __reg("d3") LONG height, __reg("d4") ULONG flags) = "\tjsr\t-126(a6)";

#define MUI_NewObjectA(c, t) ML_MUI_NewObjectA(MUIMasterBase, (c), (t))
#define MUI_DisposeObject(o) ML_MUI_DisposeObject(MUIMasterBase, (o))
#define MUI_RequestA(a, w, f, ti, g, fo, p) ML_MUI_RequestA(MUIMasterBase, (a), (w), (f), (ti), (g), (fo), (p))
#define MUI_MakeObjectA(t, p) ML_MUI_MakeObjectA(MUIMasterBase, (t), (p))
#define MUI_Layout(o, l, t, w, h, f) ML_MUI_Layout(MUIMasterBase, (o), (l), (t), (w), (h), (f))

/* Con argumentos variables: en mui_glue.c. */
Object *MUI_NewObject(CONST_STRPTR classname, ULONG tag1, ...);
Object *MUI_MakeObject(LONG type, ...);

/* Metodos y atributos: en mui_glue.c. */
ULONG ML_DoMethod(Object *obj, ULONG method, ...);
void ML_Set(Object *obj, ULONG attr, ULONG value);
ULONG ML_Get(Object *obj, ULONG attr);

#endif /* MUI_CALLS_H */
