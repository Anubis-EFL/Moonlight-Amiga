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
 * appasset.c - ver appasset.h. Parte pura (se prueba en el PC); la peticion esta en appasset_tls.c.
 */
#include <stddef.h>
#include <string.h>

#include "serverinfo.h"
#include "appasset.h"

int ML_IsPng(const unsigned char *data, unsigned long len)
{
	static const unsigned char Sig[8] = { 0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A };

	return data != NULL && len >= 8UL && memcmp(data, Sig, 8) == 0;
}

static unsigned long Be32(const unsigned char *p)
{
	return ((unsigned long)p[0] << 24) | ((unsigned long)p[1] << 16) | ((unsigned long)p[2] << 8) | (unsigned long)p[3];
}

int ML_PngInfoGet(const unsigned char *data, unsigned long len, struct ML_PngInfo *info)
{
	unsigned long pos = 8UL, clen;

	if (info == NULL)
		return -1;
	memset(info, 0, sizeof(*info));
	if (!ML_IsPng(data, len) || len < 8UL + 12UL + 13UL)
		return -1;
	if (Be32(data + 8) != 13UL || memcmp(data + 12, "IHDR", 4) != 0)
		return -1;
	info->Width = Be32(data + 16);
	info->Height = Be32(data + 20);
	info->BitDepth = data[24];
	info->ColorType = data[25];
	info->Interlace = data[28];
	while (len - pos >= 12UL) { /* longitud 4 + tipo 4 + CRC 4 como minimo */
		clen = Be32(data + pos);
		if (clen > len - pos - 12UL)
			return 0; /* trozo que se sale del final: cortado */
		if (memcmp(data + pos + 4, "IEND", 4) == 0) {
			info->Complete = (pos + 12UL + clen == len);
			return 0;
		}
		pos += 12UL + clen;
	}
	return 0;
}

/* @v en decimal con signo detras de @out (que apunta al NUL); devuelve cuantos escribio. */
static int AppendLong(char *out, long v)
{
	char tmp[16];
	int k = 0, n = 0;
	unsigned long u = v < 0 ? (unsigned long)(-(v + 1L)) + 1UL : (unsigned long)v;

	do {
		tmp[k++] = (char)('0' + (int)(u % 10UL));
		u /= 10UL;
	} while (u != 0 && k < 15);
	if (v < 0)
		out[n++] = '-';
	while (k > 0)
		out[n++] = tmp[--k];
	out[n] = 0;
	return n;
}

int ML_AppAssetPath(unsigned long seed, long appId, char *out, int outMax)
{
	char uuid[40];
	int n;

	if (out == NULL || outMax < 160)
		return ML_ASSET_E_PATH;
	ML_MakeUuid(seed, uuid);
	strcpy(out, "/appasset?uniqueid=" ML_CLIENT_UNIQUEID "&uuid=");
	strcat(out, uuid);
	strcat(out, "&appid=");
	n = (int)strlen(out);
	n += AppendLong(out + n, appId);
	strcat(out, "&AssetType=2&AssetIdx=0");
	return (int)strlen(out);
}
