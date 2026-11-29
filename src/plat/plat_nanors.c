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
 * plat_nanors.c - lo de nanors (correccion de errores FEC) que depende del
 * sistema: sustituye a nanors/deps/obl/oblas_common.c.
 *
 * El original reserva memoria alineada con posix_memalign / aligned_alloc,
 * que la biblioteca de C de vbcc no tiene. Aqui se reserva con malloc y se
 * alinea a mano guardando el puntero original justo delante del bloque.
 * En el 68k nanors usa la version generica (align_size = tamano de un
 * puntero), asi que en la practica no hace falta alineacion; esta funcion
 * la cumple igualmente por si algun dia cambia.
 * Las firmas son las de oblas_common.h.
 */
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "../../core/amiga/ml_alloc.h"   /* malloc/free sobre AllocVec/FreeVec (0.1.142) */

void obl_swap(uint8_t *a, uint8_t *b, unsigned k)
{
    unsigned i;
    for (i = 0; i < k; i++) {
        uint8_t tmp = a[i];
        a[i] = b[i];
        b[i] = tmp;
    }
}

/* num_rows filas de row_size bytes (cada una redondeada a "alignment"), a cero. */
void *obl_alloc(size_t num_rows, size_t row_size, size_t alignment)
{
    size_t stride, total;
    unsigned char *raw, *aligned;

    if (num_rows == 0 || row_size == 0)
        return NULL;
    if (alignment < 1)
        alignment = 1;
    if ((alignment & (alignment - 1)) != 0)
        return NULL;

    stride = (row_size + alignment - 1) & ~(alignment - 1);
    if (num_rows > ((size_t)-1) / stride)
        return NULL;
    total = num_rows * stride;
    if (total > ((size_t)-1) - alignment - sizeof(void *))
        return NULL;

    raw = (unsigned char *)malloc(total + alignment + sizeof(void *));
    if (raw == NULL)
        return NULL;
    aligned = (unsigned char *)(((uintptr_t)(raw + sizeof(void *) + alignment - 1)) & ~(uintptr_t)(alignment - 1));
    memcpy(aligned - sizeof(void *), &raw, sizeof(void *));
    memset(aligned, 0, total);
    return aligned;
}

void obl_free(void *ptr)
{
    unsigned char *raw;

    if (ptr == NULL)
        return;
    memcpy(&raw, (unsigned char *)ptr - sizeof(void *), sizeof(void *));
    free(raw);
}
