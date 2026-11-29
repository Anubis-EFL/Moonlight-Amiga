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
 * nanors_patch.h - se ANADE al final de nanors/deps/obl/oblas_common.h (lo
 * hace tools/gencore.sh en una copia; el original no se toca).
 * vbcc no tiene __builtin_ctz, que usa el codigo generico de oblas_lite.c.
 * Cuenta los ceros por la derecha (ctz de 0 no se define en el original;
 * aqui da 32).
 */
static unsigned ML_Ctz32(unsigned x)
{
    unsigned n = 0;
    if (x == 0)
        return 32;
    while ((x & 1) == 0) {
        x >>= 1;
        n++;
    }
    return n;
}
#define __builtin_ctz(x) ML_Ctz32(x)
