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
 * pairhttps.c - ML_PairHttpsGet: transporte del paso 5 sobre ML_HttpsGetReq.
 * Necesita sockets y AmiSSL. SIN PROBAR en el Amiga.
 */
#include "mlhttps.h"
#include "pairhttps.h"

int ML_PairHttpsGet(void *ctx, const char *serverCertPem, int serverCertLen,
                    const char *pathAndQuery, int timeoutMs,
                    char *body, int bodySize, int *httpStatus)
{
	ML_PairHttps *h = (ML_PairHttps *)ctx;
	ML_TlsConfig cfg;
	ML_HttpResult res;
	int rc;

	cfg.clientCertPem = h->id->certPem;
	cfg.clientCertLen = h->id->certLen;
	cfg.clientKeyPem = h->id->keyPem;
	cfg.clientKeyLen = h->id->keyLen;
	cfg.serverCertPem = serverCertPem;
	cfg.serverCertLen = serverCertLen;

	rc = ML_HttpsGetReq(h->host, h->port, pathAndQuery, timeoutMs, body, bodySize, &res,
	                    h->req, h->reqSize, h->sess, &cfg);
	if (rc != ML_HTTP_OK)
		return rc;
	*httpStatus = res.status;
	return 0;
}
