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
 * mlserverkey.c - ver mlserverkey.h.
 */
#include "mlserverkey.h"

#define FULL_MAX 160 /* clave entera antes de acortar: host (hasta 127) + "_" + 5 cifras */

/* Letra en minuscula, o 0 si no es letra. */
static char Lower(char c)
{
	if (c >= 'A' && c <= 'Z')
		return (char)(c - 'A' + 'a');
	return c;
}

/* Cifra decimal de @v en @out (sin NUL); devuelve cuantas escribio. */
static int PutDecimal(unsigned long v, char *out)
{
	char tmp[12];
	int n = 0, i;

	do {
		tmp[n++] = (char)('0' + (int)(v % 10UL));
		v /= 10UL;
	} while (v != 0 && n < 11);
	for (i = 0; i < n; i++)
		out[i] = tmp[n - 1 - i];
	return n;
}

int ML_ServerKey(const char *host, unsigned long port, char *out, int outMax)
{
	char key[FULL_MAX];
	int n = 0, i;
	unsigned long h;
	static const char HEX[] = "0123456789abcdef";
	const char *p;

	if (host == (const char *)0 || out == (char *)0 || host[0] == 0)
		return -1;
	if (outMax < ML_SERVERKEY_MAX + 1)
		return -2;

	for (p = host; *p != 0 && n < 127; p++) {
		char c = Lower(*p);

		if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '.' || c == '-')
			key[n++] = c;
		else
			key[n++] = '_';
	}
	if (port != 0 && port != (unsigned long)ML_SERVERKEY_DEFAULT_PORT) {
		key[n++] = '_';
		n += PutDecimal(port > 65535UL ? 65535UL : port, key + n);
	}
	key[n] = 0;

	if (n > ML_SERVERKEY_MAX) {
		/* FNV-1a de 32 bits de la clave entera; se usan 24 bits (6 cifras) */
		h = 2166136261UL;
		for (i = 0; i < n; i++) {
			h ^= (unsigned long)(unsigned char)key[i];
			h = (h * 16777619UL) & 0xFFFFFFFFUL;
		}
		for (i = 0; i < 6; i++)
			key[12 + 1 + i] = HEX[(h >> (20 - 4 * i)) & 0xFUL];
		key[12] = '~';
		n = 19;
		key[n] = 0;
	}

	for (i = 0; i < n; i++)
		out[i] = key[i];
	out[n] = 0;
	return n;
}

int ML_ServerKeyFile(const char *host, unsigned long port, char *out, int outMax)
{
	char key[ML_SERVERKEY_MAX + 1];
	const char *pre = "server-";
	int n, o = 0, i;

	if (out == (char *)0)
		return -1;
	if (outMax < 31)
		return (host == (const char *)0 || host[0] == 0) ? -1 : -2;
	n = ML_ServerKey(host, port, key, (int)sizeof(key));
	if (n < 0)
		return n;
	for (; *pre != 0; pre++)
		out[o++] = *pre;
	for (i = 0; i < n; i++)
		out[o++] = key[i];
	out[o++] = '.';
	out[o++] = 'p';
	out[o++] = 'e';
	out[o++] = 'm';
	out[o] = 0;
	return o;
}
