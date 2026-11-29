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
 * applist_tls.c - ML_AppListGetTls: la peticion /applist por HTTPS (como serverinfo_tls.c).
 * SIN COMPILAR NI PROBAR en el Amiga.
 */
#include <stddef.h>

#include "PlatformSockets.h"
#include "mlhttps.h"
#include "applist_tls.h"

int ML_AppListGetTls(const char *host, unsigned short port, int timeoutMs, ML_App *apps, int max,
                     int *total, char *work, int workSize, ML_TlsSession *sess, const ML_TlsConfig *cfg)
{
	char path[96], req[400];
	ML_HttpResult res;
	int rc;

	if (total != NULL)
		*total = 0;
	ML_AppListPath((unsigned long)PltGetMicroseconds(), path);
	rc = ML_HttpsGetReq(host, port, path, timeoutMs, work, workSize, &res, req, (int)sizeof(req),
	                    sess, cfg);
	if (rc != ML_HTTP_OK)
		return rc;
	rc = ML_AppListParse(work, apps, max, total);
	if (rc == -1)
		return -20;
	if (rc == -2)
		return -21;
	return rc;
}
