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
 * serverinfo_tls.c - ML_ServerInfoGetTls: la misma peticion que serverinfo_get.c por HTTPS.
 * SIN PROBAR en el Amiga.
 */
#include "PlatformSockets.h"
#include "mlhttps.h"
#include "serverinfo_tls.h"

int ML_ServerInfoGetTls(const char *host, unsigned short port, int timeoutMs, ML_ServerInfo *info,
                        char *work, int workSize, ML_TlsSession *sess, const ML_TlsConfig *cfg)
{
	char path[96], req[400];
	ML_HttpResult res;
	int rc;

	ML_ServerInfoPath((unsigned long)PltGetMicroseconds(), path);
	rc = ML_HttpsGetReq(host, port, path, timeoutMs, work, workSize, &res, req, (int)sizeof(req),
	                    sess, cfg);
	if (rc != ML_HTTP_OK)
		return rc;
	rc = ML_ServerInfoParse(work, info);
	if (rc == -1)
		return -20;
	if (rc == -2)
		return -21;
	return 0;
}
