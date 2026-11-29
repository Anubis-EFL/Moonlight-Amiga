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
 * ll_calls.h - la llamada a lowlevel.library que usa lowlevel.mlplug, escrita a mano para vbcc con los registros
 * de su FD (mismo metodo que plugins/intuition/in_calls.h). El desplazamiento sale de
 * NDK3.2/FD/lowlevel_lib.fd (##bias 30, 6 bytes por funcion) y esta comprobado contra el:
 *
 *   -30   ReadJoyPort(port d0)   devuelve ULONG
 *
 * Es la unica funcion de lowlevel.library que usa el plugin (docs/MANDOS.md 4.2): ni SetJoyPortAttrs ni las
 * interrupciones (reglas 7 y 12).
 */
#ifndef LL_CALLS_H
#define LL_CALLS_H

#include <exec/types.h>
#include <exec/libraries.h>

extern struct Library *LowLevelBase;

ULONG ML_ReadJoyPort(__reg("a6") struct Library *b, __reg("d0") ULONG port) = "\tjsr\t-30(a6)";
#define ReadJoyPort(p) ML_ReadJoyPort(LowLevelBase, (p))

#endif /* LL_CALLS_H */
