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
 * pairhttp.c - ML_PairHttpGet: transporte del emparejamiento sobre ML_HttpGetReq.
 * Necesita sockets (plat_sock). SIN COMPILAR NI PROBAR en el Amiga.
 */
#include "PlatformSockets.h"
#include "mlhttp.h"
#include "pairhttp.h"

int ML_PairHttpGet(void *ctx, const char *pathAndQuery, int timeoutMs,
                   char *body, int bodySize, int *httpStatus)
{
	ML_PairHttp *h = (ML_PairHttp *)ctx;
	ML_HttpResult res;
	int rc;

	rc = ML_HttpGetReq(h->host, h->port, pathAndQuery, timeoutMs, body, bodySize, &res,
	                   h->req, h->reqSize);
	if (rc != ML_HTTP_OK)
		return rc;
	*httpStatus = res.status;
	return 0;
}
