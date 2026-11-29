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
 * serverinfo.c - XML de /serverinfo -> ML_ServerInfo. Codigo puro.
 */
#include <stdlib.h>
#include <string.h>

#include "mlxml.h"
#include "serverinfo.h"

static int getstr(const char *xml, const char *tag, char *out, int size, unsigned long *missing, unsigned long bit)
{
	int r = ML_XmlTag(xml, tag, out, size);
	if (!r && bit)
		*missing |= bit;
	return r;
}

static long getnum(const char *xml, const char *tag, unsigned long *missing, unsigned long bit)
{
	char t[32];
	if (!ML_XmlTag(xml, tag, t, sizeof(t))) {
		if (bit)
			*missing |= bit;
		return 0;
	}
	return strtol(t, NULL, 10);
}

int ML_ServerInfoParse(const char *xml, ML_ServerInfo *info)
{
	char t[16];

	memset(info, 0, sizeof(*info));
	if (xml == NULL || strstr(xml, "<root") == NULL)
		return -1;
	if (!ML_XmlAttr(xml, "root", "status_code", t, sizeof(t)))
		return -1;
	info->statusCode = (int)strtol(t, NULL, 10);
	if (info->statusCode != 200)
		return -2;

	getstr(xml, "hostname",   info->hostname,   sizeof(info->hostname),   &info->missing, ML_SI_HOSTNAME);
	getstr(xml, "appversion", info->appVersion, sizeof(info->appVersion), &info->missing, ML_SI_APPVERSION);
	getstr(xml, "GfeVersion", info->gfeVersion, sizeof(info->gfeVersion), &info->missing, 0);
	getstr(xml, "uniqueid",   info->uniqueId,   sizeof(info->uniqueId),   &info->missing, ML_SI_UNIQUEID);
	getstr(xml, "mac",        info->mac,        sizeof(info->mac),        &info->missing, 0);
	getstr(xml, "LocalIP",    info->localIp,    sizeof(info->localIp),    &info->missing, 0);
	getstr(xml, "state",      info->state,      sizeof(info->state),      &info->missing, ML_SI_STATE);

	info->httpsPort         = getnum(xml, "HttpsPort",               &info->missing, ML_SI_HTTPSPORT);
	info->externalPort      = getnum(xml, "ExternalPort",            &info->missing, 0);
	info->pairStatus        = getnum(xml, "PairStatus",              &info->missing, ML_SI_PAIRSTATUS);
	info->currentGame       = getnum(xml, "currentgame",             &info->missing, 0);
	info->codecModeSupport  = getnum(xml, "ServerCodecModeSupport",  &info->missing, ML_SI_CODEC);
	info->maxLumaPixelsHevc = getnum(xml, "MaxLumaPixelsHEVC",       &info->missing, 0);
	return 0;
}

const char *ML_ServerInfoMissingText(unsigned long missing, char *out, int outSize)
{
	static const struct { unsigned long bit; const char *name; } tab[] = {
		{ ML_SI_HOSTNAME, "hostname" }, { ML_SI_APPVERSION, "appversion" }, { ML_SI_UNIQUEID, "uniqueid" },
		{ ML_SI_HTTPSPORT, "HttpsPort" }, { ML_SI_PAIRSTATUS, "PairStatus" }, { ML_SI_STATE, "state" },
		{ ML_SI_CODEC, "ServerCodecModeSupport" }
	};
	int i, o = 0;

	if (outSize <= 0)
		return out;
	out[0] = 0;
	for (i = 0; i < 7; i++) {
		int l;
		if (!(missing & tab[i].bit))
			continue;
		l = (int)strlen(tab[i].name);
		if (o + l + 2 >= outSize)
			break;
		if (o > 0)
			out[o++] = ' ';
		memcpy(out + o, tab[i].name, (size_t)l);
		o += l;
		out[o] = 0;
	}
	return out;
}

/* "/serverinfo?uniqueid=...&uuid=..." (la comparten la peticion HTTP y la HTTPS). */
void ML_ServerInfoPath(unsigned long seed, char *out)
{
	char uuid[40];

	ML_MakeUuid(seed, uuid);
	strcpy(out, "/serverinfo?uniqueid=" ML_CLIENT_UNIQUEID "&uuid=");
	strcat(out, uuid);
}

/* xorshift32: suficiente para un uuid que solo debe cambiar en cada peticion. */
void ML_MakeUuid(unsigned long seed, char *out)
{
	static const char hex[] = "0123456789ABCDEF";
	unsigned long x = seed ? (seed & 0xFFFFFFFFUL) : 0x2545F491UL;
	int i;

	for (i = 0; i < 32; i++) {
		x ^= (x << 13) & 0xFFFFFFFFUL;
		x ^= x >> 17;
		x ^= (x << 5) & 0xFFFFFFFFUL;
		out[i] = hex[(x >> 7) & 15];
	}
	out[32] = 0;
}
