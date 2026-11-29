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
 * applist.c - XML de /applist -> ML_App[]. Codigo puro (se prueba en el PC con "hostnet").
 */
#include <stdlib.h>
#include <string.h>

#include "mlxml.h"
#include "serverinfo.h"
#include "applist.h"

#define BLOCK_MAX 2048   /* interior de un <App>; uno mas grande se cuenta y se salta */

/*
 * Texto -> entero con signo de 32 bits, sin depender del tamano de long ni de strtol (que satura).
 * Devuelve 1 y *out si es un entero (con signo opcional) que cabe; 0 si no.
 */
static int ParseId32(const char *s, long *out)
{
	unsigned long v = 0, limit;
	int neg = 0;

	if (*s == '-') { neg = 1; s++; }
	else if (*s == '+') { s++; }
	if (*s == 0)
		return 0;
	limit = neg ? 2147483648UL : 2147483647UL;
	for (; *s != 0; s++) {
		unsigned long d;
		if (*s < '0' || *s > '9')
			return 0;
		d = (unsigned long)(*s - '0');
		if (v > (limit - d) / 10UL)
			return 0;                    /* v*10+d pasaria de limit */
		v = v * 10UL + d;
	}
	*out = neg ? -(long)(v - 1UL) - 1L : (long)v;   /* -(v) sin desbordar con v = 2^31 */
	return 1;
}

/* Rellena una ML_App a partir del interior de un <App>. */
static void FillApp(const char *block, ML_App *a)
{
	char t[24];

	memset(a, 0, sizeof(*a));
	ML_XmlTag(block, "AppTitle", a->title, (int)sizeof(a->title));
	if (ML_XmlTag(block, "IsHdrSupported", t, (int)sizeof(t)))
		a->hdr = (int)strtol(t, NULL, 10);
	if (ML_XmlTag(block, "ID", a->idText, (int)sizeof(a->idText)))
		a->idOk = ParseId32(a->idText, &a->id);
}

int ML_AppListParse(const char *xml, ML_App *apps, int max, int *total)
{
	char t[16], block[BLOCK_MAX];
	const char *pos = NULL;
	int n = 0, count = 0, rc;

	if (total != NULL)
		*total = 0;
	if (xml == NULL || strstr(xml, "<root") == NULL)
		return -1;
	if (!ML_XmlAttr(xml, "root", "status_code", t, (int)sizeof(t)))
		return -1;
	if (strtol(t, NULL, 10) != 200)
		return -2;

	while ((rc = ML_XmlNext(xml, "App", &pos, block, (int)sizeof(block))) != 0) {
		count++;
		if (rc < 0 || n >= max)
			continue;                  /* no cabe el bloque, o ya no caben mas aplicaciones */
		FillApp(block, &apps[n]);
		n++;
	}
	if (total != NULL)
		*total = count;
	return n;
}

void ML_AppListPath(unsigned long seed, char *out)
{
	char uuid[40];

	ML_MakeUuid(seed, uuid);
	strcpy(out, "/applist?uniqueid=" ML_CLIENT_UNIQUEID "&uuid=");
	strcat(out, uuid);
}
