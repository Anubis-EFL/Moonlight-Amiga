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
 * mlhttps.c - ML_HttpsGetReq: socket (mlsockio.c) + TLS (mltls.c) + peticion (mlhttp_xchg.c).
 * Ver mlhttps.h. SIN PROBAR en el Amiga.
 */
#include "mlhttps.h"
#include "mlsockio.h"

int ML_HttpsGetReq(const char *host, unsigned short port, const char *pathAndQuery,
                   int timeoutMs, char *buf, int bufSize, ML_HttpResult *res,
                   char *req, int reqSize, ML_TlsSession *sess, const ML_TlsConfig *cfg)
{
	ML_SockIo sio;
	int rc;

	res->status = 0;
	res->bodyLen = 0;
	rc = ML_SockIoOpen(&sio, host, port, timeoutMs);
	if (rc == 0)
		rc = ML_TlsOpen(sess, &sio.io, cfg);
	if (rc == 0) {
		rc = ML_HttpExchange(ML_TlsIo(sess), host, pathAndQuery, buf, bufSize, res, req, reqSize);
		/* Un fallo de lectura con un error de AmiSSL detras es un rechazo del servidor
		 * (p. ej. no acepta nuestro certificado de cliente), no un problema de red. */
		if (rc == ML_HTTP_ERR_RECV && sess->sslError != 0)
			rc = ML_TLS_E_PROTOCOL;
		ML_TlsClose(sess);
	}
	ML_SockIoClose(&sio);
	return rc;
}
