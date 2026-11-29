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
 * mlhttp.c - GET HTTP/1.1 sobre PlatformSockets (bsdsocket.library).
 *
 * Desde la 0.1.47 esto es solo pegamento: abre el socket (mlsockio.c), lanza la peticion
 * (mlhttp_xchg.c) y cierra. El bucle de lectura que estaba aqui paso a ML_HttpExchange para
 * compartirlo con HTTPS. SIN PROBAR en el Amiga en esta forma.
 */
#include "mlhttp.h"
#include "mlsockio.h"

int ML_HttpGet(const char *host, unsigned short port, const char *pathAndQuery,
               int timeoutMs, char *buf, int bufSize, ML_HttpResult *res)
{
	char req[600];

	return ML_HttpGetReq(host, port, pathAndQuery, timeoutMs, buf, bufSize, res, req, (int)sizeof(req));
}

int ML_HttpGetReq(const char *host, unsigned short port, const char *pathAndQuery,
                  int timeoutMs, char *buf, int bufSize, ML_HttpResult *res,
                  char *req, int reqSize)
{
	ML_SockIo sio;
	int rc;

	res->status = 0;
	res->bodyLen = 0;
	rc = ML_SockIoOpen(&sio, host, port, timeoutMs);
	if (rc == 0)
		rc = ML_HttpExchange(&sio.io, host, pathAndQuery, buf, bufSize, res, req, reqSize);
	ML_SockIoClose(&sio);
	return rc;
}
