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
 * in_calls.h - las llamadas a intuition.library que usa intuition.mlplug,
 * escritas a mano para vbcc con los registros de su FD (mismo metodo que
 * plugins/videocodec/vc_calls.h). Los desplazamientos salen de
 * NDK3.2/FD/intuition_lib.fd (bias 30, 6 bytes por funcion) y estan
 * comprobados contra el:
 *
 *   -60   ClearPointer(window a0)
 *   -150  ModifyIDCMP(window a0, flags d0)       devuelve BOOL
 *   -234  ReportMouse(flag d0, window a0)
 *   -270  SetPointer(window a0, pointer a1, height d0, width d1, xOffset d2, yOffset d3)
 *
 * dos.library solo se abre un instante, para escribir un aviso con MLPLUGDEBUG.
 */
#ifndef IN_CALLS_H
#define IN_CALLS_H

#include <exec/types.h>
#include <exec/libraries.h>
#include <intuition/intuition.h>

extern struct Library *IntuitionBase;

void ML_ClearPointer(__reg("a6") struct Library *b, __reg("a0") struct Window *w) = "\tjsr\t-60(a6)";
LONG ML_ModifyIDCMP(__reg("a6") struct Library *b, __reg("a0") struct Window *w, __reg("d0") ULONG flags) = "\tjsr\t-150(a6)";
void ML_ReportMouse(__reg("a6") struct Library *b, __reg("d0") LONG flag, __reg("a0") struct Window *w) = "\tjsr\t-234(a6)";
void ML_SetPointer(__reg("a6") struct Library *b, __reg("a0") struct Window *w, __reg("a1") UWORD *pointer,
                   __reg("d0") LONG height, __reg("d1") LONG width, __reg("d2") LONG xoff,
                   __reg("d3") LONG yoff) = "\tjsr\t-270(a6)";
#define ClearPointer(w) ML_ClearPointer(IntuitionBase, (w))
#define ModifyIDCMP(w, f) ML_ModifyIDCMP(IntuitionBase, (w), (f))
#define ReportMouse(f, w) ML_ReportMouse(IntuitionBase, (f), (w))
#define SetPointer(w, p, h, wd, x, y) ML_SetPointer(IntuitionBase, (w), (p), (h), (wd), (x), (y))

/* ---- dos.library: solo para el aviso de in_debug() ---- */

LONG ML_DosOutput(__reg("a6") struct Library *b) = "\tjsr\t-60(a6)";
LONG ML_DosGetVar(__reg("a6") struct Library *b, __reg("d1") const char *name, __reg("d2") char *buf,
                  __reg("d3") LONG size, __reg("d4") LONG flags) = "\tjsr\t-906(a6)";
LONG ML_DosWrite(__reg("a6") struct Library *b, __reg("d1") LONG fh, __reg("d2") const void *buf,
                 __reg("d3") LONG len) = "\tjsr\t-48(a6)";

#endif /* IN_CALLS_H */
