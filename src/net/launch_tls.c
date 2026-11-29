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
 * launch_tls.c - ML_LaunchGetTls y ML_CancelGetTls: las peticiones por HTTPS (como applist_tls.c).
 * SIN COMPILAR NI PROBAR en el Amiga.
 */
#include <stddef.h>
#include <string.h>

#include "PlatformSockets.h"
#include "mlhttps.h"
#include "launch_tls.h"

/* Codigo de ML_*Parse -> codigo de esta capa. */
static int MapParse(int rc)
{
	if (rc == 0)  return 0;
	if (rc == -1) return -20;
	if (rc == -2) return -21;
	return -22;
}

int ML_LaunchGetTls(const char *host, unsigned short port, int timeoutMs, const ML_LaunchParams *p,
                    ML_LaunchResult *r, char *work, int workSize, ML_TlsSession *sess,
                    const ML_TlsConfig *cfg)
{
	char path[ML_LAUNCH_PATH_MAX], req[ML_LAUNCH_PATH_MAX + 200];
	ML_HttpResult res;
	int rc;

	memset(r, 0, sizeof(*r));
	if (ML_LaunchBuildPath(p, (unsigned long)PltGetMicroseconds(), path, (int)sizeof(path)) < 0)
		return ML_HTTP_ERR_FORMAT;
	rc = ML_HttpsGetReq(host, port, path, timeoutMs, work, workSize, &res, req, (int)sizeof(req),
	                    sess, cfg);
	if (rc != ML_HTTP_OK)
		return rc;
	return MapParse(ML_LaunchParse(work, p->resume, r));
}

int ML_CancelGetTls(const char *host, unsigned short port, int timeoutMs, ML_LaunchResult *r,
                    char *work, int workSize, ML_TlsSession *sess, const ML_TlsConfig *cfg)
{
	char path[96], req[400];
	ML_HttpResult res;
	int rc;

	memset(r, 0, sizeof(*r));
	ML_CancelPath((unsigned long)PltGetMicroseconds(), path);
	rc = ML_HttpsGetReq(host, port, path, timeoutMs, work, workSize, &res, req, (int)sizeof(req),
	                    sess, cfg);
	if (rc != ML_HTTP_OK)
		return rc;
	return MapParse(ML_CancelParse(work, r));
}
