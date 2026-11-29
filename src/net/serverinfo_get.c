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
 * serverinfo_get.c - ML_ServerInfoGet: arma la peticion /serverinfo, la manda
 * con ML_HttpGet y analiza el XML. SIN COMPILAR NI PROBAR en el Amiga.
 */
#include "PlatformSockets.h"
#include "mlhttp.h"
#include "serverinfo.h"

int ML_ServerInfoGet(const char *host, unsigned short port, int timeoutMs, ML_ServerInfo *info,
                     char *work, int workSize)
{
	char path[96];
	ML_HttpResult res;
	int rc;

	ML_ServerInfoPath((unsigned long)PltGetMicroseconds(), path);

	rc = ML_HttpGet(host, port, path, timeoutMs, work, workSize, &res);
	if (rc != ML_HTTP_OK)
		return rc;
	rc = ML_ServerInfoParse(work, info);
	if (rc == -1)
		return -20;
	if (rc == -2)
		return -21;
	return 0;
}
