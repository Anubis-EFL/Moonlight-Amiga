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
 * mlhex.c - paso a hexadecimal y vuelta (paso I1). Ver mlhex.h.
 * Codigo puro: se prueba en el PC con "make -f Makefile.mk hostpair".
 */
#include "mlhex.h"

static const char Digits[] = "0123456789abcdef";

void ML_BytesToHex(const unsigned char *in, int len, char *out)
{
    int i;

    for (i = 0; i < len; i++) {
        out[2 * i]     = Digits[(in[i] >> 4) & 15];
        out[2 * i + 1] = Digits[in[i] & 15];
    }
    out[2 * len] = '\0';
}

/* Valor de un digito hexadecimal, o -1 si no lo es. */
static int Nibble(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

int ML_HexToBytes(const char *hex, int hexLen, unsigned char *out, int outMax)
{
    int i, n;

    if (hexLen < 0 || (hexLen & 1) != 0)
        return -1;
    n = hexLen / 2;
    if (n > outMax)
        return -1;
    for (i = 0; i < n; i++) {
        int hi = Nibble(hex[2 * i]);
        int lo = Nibble(hex[2 * i + 1]);

        if (hi < 0 || lo < 0)
            return -1;
        out[i] = (unsigned char)((hi << 4) | lo);
    }
    return n;
}
