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
 * plat_mem.c - malloc, calloc, realloc y free del nucleo sobre AllocVec/FreeVec.
 * Ver core/amiga/ml_alloc.h.
 *
 * AllocVec no dice el tamano del bloque (exec.library/AllocVec), y realloc lo
 * necesita: cada bloque lleva delante 8 bytes propios con el tamano pedido y
 * una marca. La marca permite detectar un free() repetido: se cuenta en
 * ML_MemBadFree y NO se llama a FreeVec (que daria AN_FreeTwice, exec/alerts.h).
 *
 * SIN COMPILAR NI PROBAR en el Amiga.
 */
#include <exec/types.h>
#include <exec/memory.h>
#include <proto/exec.h>
#include <stdlib.h>
#include <string.h>

#include "../../core/amiga/ml_alloc.h"

#define MEM_HEADER 8UL
#define MEM_LIVE   0x4D4C4D41UL     /* "MLMA" */
#define MEM_DEAD   0x4D4C4D44UL     /* "MLMD" */

struct MemHead {
    ULONG size;
    ULONG magic;
};

volatile unsigned long ML_MemBadFree;

void *ML_Malloc(size_t size)
{
    struct MemHead *h;

    if (size > 0x7FFFFFFFUL - MEM_HEADER)
        return NULL;
    h = (struct MemHead *)AllocVec((ULONG)(size + MEM_HEADER), MEMF_PUBLIC);
    if (h == NULL)
        return NULL;
    h->size = (ULONG)size;
    h->magic = MEM_LIVE;
    return (void *)((UBYTE *)h + MEM_HEADER);
}

void *ML_Calloc(size_t count, size_t size)
{
    size_t total;
    void *p;

    if (count != 0 && size > 0x7FFFFFFFUL / count)
        return NULL;
    total = count * size;
    p = ML_Malloc(total);
    if (p != NULL)
        memset(p, 0, total);
    return p;
}

void ML_Free(void *ptr)
{
    struct MemHead *h;

    if (ptr == NULL)
        return;
    h = (struct MemHead *)((UBYTE *)ptr - MEM_HEADER);
    if (h->magic != MEM_LIVE) {
        ML_MemBadFree++;
        return;
    }
    h->magic = MEM_DEAD;
    FreeVec(h);
}

void *ML_Realloc(void *ptr, size_t size)
{
    struct MemHead *h;
    void *np;

    if (ptr == NULL)
        return ML_Malloc(size);
    if (size == 0) {
        ML_Free(ptr);
        return NULL;
    }
    h = (struct MemHead *)((UBYTE *)ptr - MEM_HEADER);
    if (h->magic != MEM_LIVE) {
        ML_MemBadFree++;
        return NULL;
    }
    np = ML_Malloc(size);
    if (np == NULL)
        return NULL;                    /* como realloc: el bloque original sigue vivo */
    CopyMem(ptr, np, (ULONG)(h->size < size ? h->size : size));
    ML_Free(ptr);
    return np;
}
