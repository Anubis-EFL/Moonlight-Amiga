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
 * artpath.c - ver artpath.h. Sin libc salvo lo imprescindible (nada de stdio).
 */
#include <stddef.h>

#include "artpath.h"

/* Copia @s a @out desde @n; devuelve el nuevo n, o -1 si no cabe (deja sitio para el NUL). */
static int Put(char *out, int outMax, int n, const char *s)
{
	while (*s != 0) {
		if (n >= outMax - 1)
			return -1;
		out[n++] = *s++;
	}
	out[n] = 0;
	return n;
}

/* Escribe @v en decimal con signo. */
static int PutLong(char *out, int outMax, int n, long v)
{
	char tmp[16];
	int k = 0;
	unsigned long u = v < 0 ? (unsigned long)(-(v + 1L)) + 1UL : (unsigned long)v;

	do {
		tmp[k++] = (char)('0' + (int)(u % 10UL));
		u /= 10UL;
	} while (u != 0 && k < 15);
	if (v < 0)
		tmp[k++] = '-';
	while (k > 0) {
		if (n >= outMax - 1)
			return -1;
		out[n++] = tmp[--k];
	}
	out[n] = 0;
	return n;
}

int ML_ArtServerDir(const char *artDir, const char *serverKey, char *out, int outMax)
{
	int n = 0, len;

	if (artDir == NULL || serverKey == NULL || out == NULL || artDir[0] == 0 || serverKey[0] == 0 || outMax < 2)
		return ML_ARTPATH_E_ARGS;
	n = Put(out, outMax, 0, artDir);
	if (n < 0)
		return ML_ARTPATH_E_SIZE;
	len = n;
	if (out[len - 1] != ':' && out[len - 1] != '/') {
		n = Put(out, outMax, n, "/");
		if (n < 0)
			return ML_ARTPATH_E_SIZE;
	}
	n = Put(out, outMax, n, serverKey);
	return n < 0 ? ML_ARTPATH_E_SIZE : n;
}

int ML_ArtPath(const char *artDir, const char *serverKey, long appId, char *out, int outMax)
{
	int n = ML_ArtServerDir(artDir, serverKey, out, outMax);

	if (n < 0)
		return n;
	n = Put(out, outMax, n, "/");
	if (n < 0)
		return ML_ARTPATH_E_SIZE;
	n = PutLong(out, outMax, n, appId);
	if (n < 0)
		return ML_ARTPATH_E_SIZE;
	n = Put(out, outMax, n, ".png");
	return n < 0 ? ML_ARTPATH_E_SIZE : n;
}

int ML_ArtDefaultPath(const char *artDir, char *out, int outMax)
{
	int n;

	if (artDir == NULL || out == NULL || artDir[0] == 0 || outMax < 2)
		return ML_ARTPATH_E_ARGS;
	n = Put(out, outMax, 0, artDir);
	if (n < 0)
		return ML_ARTPATH_E_SIZE;
	if (out[n - 1] != ':' && out[n - 1] != '/') {
		n = Put(out, outMax, n, "/");
		if (n < 0)
			return ML_ARTPATH_E_SIZE;
	}
	n = Put(out, outMax, n, "default.png");
	return n < 0 ? ML_ARTPATH_E_SIZE : n;
}
