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
 * plat_atomic.c - lectura-modificacion-escritura de las atomicas
 * (core/amiga/stdatomic.h). Forbid()/Permit() de exec: un solo procesador, no
 * hay otra cosa que toque estas variables mientras no cambie la tarea.
 * Son llamadas cortas (unas pocas instrucciones entre Forbid y Permit).
 */
#include <proto/exec.h>

#include "../../core/amiga/stdatomic.h"

long ML_AtomicAdd32(volatile long *p, long v)
{
    long old;
    Forbid();
    old = *p;
    *p = old + v;
    Permit();
    return old;
}

long ML_AtomicXchg32(volatile long *p, long v)
{
    long old;
    Forbid();
    old = *p;
    *p = v;
    Permit();
    return old;
}

long ML_AtomicXchg8(volatile unsigned char *p, long v)
{
    long old;
    Forbid();
    old = *p;
    *p = (unsigned char)v;
    Permit();
    return old;
}

long ML_AtomicCas32(volatile long *p, long *expected, long desired)
{
    long ok;
    Forbid();
    if (*p == *expected) {
        *p = desired;
        ok = 1;
    } else {
        *expected = *p;
        ok = 0;
    }
    Permit();
    return ok;
}
