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
 * launch.c - ruta de /launch, /resume y /cancel y analisis de sus respuestas. Codigo puro.
 * Formato tomado de gs_start_app / gs_quit_app de Moonlight Embedded 2.7.1.
 */
#include <stdlib.h>
#include <string.h>

#include "mlxml.h"
#include "serverinfo.h"
#include "launch.h"

/* ---- escritura de la ruta, sin snprintf: se lleva la cuenta a mano --------------------------- */

typedef struct { char *buf; int size; int len; int bad; } Out;

static void PutStr(Out *o, const char *s)
{
	int n = (int)strlen(s);

	if (o->bad || o->len + n >= o->size) {   /* >= : deja sitio para el NUL */
		o->bad = 1;
		return;
	}
	memcpy(o->buf + o->len, s, (size_t)n + 1);
	o->len += n;
}

/* Entero sin signo en decimal. */
static void PutULong(Out *o, unsigned long v)
{
	char t[16];
	int i = 0;

	do { t[i++] = (char)('0' + (int)(v % 10UL)); v /= 10UL; } while (v != 0 && i < 15);
	{
		char r[16];
		int j = 0;
		while (i > 0) r[j++] = t[--i];
		r[j] = 0;
		PutStr(o, r);
	}
}

/* Entero con signo (long de 32 o 64 bits). */
static void PutLong(Out *o, long v)
{
	if (v < 0) {
		PutStr(o, "-");
		PutULong(o, (unsigned long)(-(v + 1L)) + 1UL);   /* sin desbordar con el minimo */
	} else {
		PutULong(o, (unsigned long)v);
	}
}

static void PutHex(Out *o, const unsigned char *b, int n)
{
	static const char D[] = "0123456789abcdef";
	char h[3];
	int i;

	h[2] = 0;
	for (i = 0; i < n; i++) {
		h[0] = D[b[i] >> 4];
		h[1] = D[b[i] & 15];
		PutStr(o, h);
	}
}

long ML_LaunchKeyId(const unsigned char iv[16])
{
	unsigned long v = ((unsigned long)iv[0] << 24) | ((unsigned long)iv[1] << 16)
	                | ((unsigned long)iv[2] << 8)  |  (unsigned long)iv[3];

	if (v & 0x80000000UL)
		return -(long)((~v + 1UL) & 0xFFFFFFFFUL);
	return (long)v;
}

unsigned long ML_LaunchSurroundInfo(long audioConfig)
{
	unsigned long a = (unsigned long)audioConfig;

	return (((a >> 16) & 0xFFFFUL) << 16) | ((a >> 8) & 0xFFUL);
}

int ML_LaunchBuildPath(const ML_LaunchParams *p, unsigned long seed, char *out, int outSize)
{
	Out o;
	char uuid[40];

	if (p == NULL || out == NULL || outSize <= 0 || p->width <= 0 || p->height <= 0 || p->fps <= 0)
		return -1;
	o.buf = out; o.size = outSize; o.len = 0; o.bad = 0;
	out[0] = 0;
	ML_MakeUuid(seed, uuid);

	PutStr(&o, p->resume ? "/resume" : "/launch");
	PutStr(&o, "?uniqueid=" ML_CLIENT_UNIQUEID "&uuid=");
	PutStr(&o, uuid);
	PutStr(&o, "&appid=");        PutLong(&o, p->appId);
	PutStr(&o, "&mode=");         PutULong(&o, (unsigned long)p->width);
	PutStr(&o, "x");              PutULong(&o, (unsigned long)p->height);
	PutStr(&o, "x");              PutULong(&o, (unsigned long)p->fps);
	PutStr(&o, "&additionalStates=1&sops=");   PutStr(&o, p->sops ? "1" : "0");
	PutStr(&o, "&rikey=");        PutHex(&o, p->riKey, 16);
	PutStr(&o, "&rikeyid=");      PutLong(&o, ML_LaunchKeyId(p->riKeyIv));
	PutStr(&o, "&localAudioPlayMode="); PutStr(&o, p->localAudio ? "1" : "0");
	PutStr(&o, "&surroundAudioInfo=");  PutULong(&o, ML_LaunchSurroundInfo(p->audioConfig));
	PutStr(&o, "&remoteControllersBitmap="); PutLong(&o, p->gamepadMask);
	PutStr(&o, "&gcmap=");        PutLong(&o, p->gamepadMask);
	if (p->hdr)
		PutStr(&o, "&hdrMode=1&clientHdrCapVersion=0&clientHdrCapSupportedFlagsInUint32=0"
		           "&clientHdrCapMetaDataId=NV_STATIC_METADATA_TYPE_1&clientHdrCapDisplayData=0x0x0x0x0x0x0x0x0x0x0");
	if (p->extraQuery != NULL)
		PutStr(&o, p->extraQuery);
	return o.bad ? -1 : o.len;
}

/* ---- respuestas ------------------------------------------------------------------------------ */

/* Parte comun: <root status_code=200>. 0 bien, -1 no es la respuesta, -2 status_code != 200. */
static int CheckRoot(const char *xml, ML_LaunchResult *r)
{
	char t[16];

	memset(r, 0, sizeof(*r));
	if (xml == NULL || strstr(xml, "<root") == NULL)
		return -1;
	if (!ML_XmlAttr(xml, "root", "status_code", t, (int)sizeof(t)))
		return -1;
	r->statusCode = (int)strtol(t, NULL, 10);
	if (r->statusCode != 200) {
		ML_XmlAttr(xml, "root", "status_message", r->statusMessage, (int)sizeof(r->statusMessage));
		return -2;
	}
	return 0;
}

/* La etiqueta de exito debe existir y no valer "0". */
static int Accepted(const char *xml, const char *tag)
{
	char t[16];

	if (!ML_XmlTag(xml, tag, t, (int)sizeof(t)))
		return 0;
	return strcmp(t, "0") != 0;
}

int ML_LaunchParse(const char *xml, int resume, ML_LaunchResult *r)
{
	int rc = CheckRoot(xml, r);

	if (rc != 0)
		return rc;
	if (!Accepted(xml, resume ? "resume" : "gamesession"))
		return -3;
	ML_XmlTag(xml, "sessionUrl0", r->sessionUrl, (int)sizeof(r->sessionUrl));   /* opcional */
	return 0;
}

void ML_CancelPath(unsigned long seed, char *out)
{
	char uuid[40];

	ML_MakeUuid(seed, uuid);
	strcpy(out, "/cancel?uniqueid=" ML_CLIENT_UNIQUEID "&uuid=");
	strcat(out, uuid);
}

int ML_CancelParse(const char *xml, ML_LaunchResult *r)
{
	int rc = CheckRoot(xml, r);

	if (rc != 0)
		return rc;
	return Accepted(xml, "cancel") ? 0 : -3;
}
