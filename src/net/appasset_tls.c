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
 * appasset_tls.c - ML_AppAssetGetTls: la peticion /appasset por HTTPS (como applist_tls.c). SIN COMPILAR NI PROBAR en el Amiga.
 */
#include <stddef.h>

#include "PlatformSockets.h"
#include "mlhttps.h"
#include "appasset.h"

int ML_AppAssetGetTls(const char *host, unsigned short port, int timeoutMs, long appId, char *buf, int bufSize,
                      int *pngLen, int *httpStatus, ML_TlsSession *sess, const ML_TlsConfig *cfg)
{
	char path[200], req[480];
	ML_HttpResult res;
	int rc;

	if (pngLen != NULL)
		*pngLen = 0;
	if (httpStatus != NULL)
		*httpStatus = 0;
	if (ML_AppAssetPath((unsigned long)PltGetMicroseconds(), appId, path, (int)sizeof(path)) < 0)
		return ML_ASSET_E_PATH;
	rc = ML_HttpsGetReq(host, port, path, timeoutMs, buf, bufSize, &res, req, (int)sizeof(req), sess, cfg);
	if (rc != ML_HTTP_OK)
		return rc;
	if (httpStatus != NULL)
		*httpStatus = res.status;
	if (res.status != 200)
		return ML_ASSET_E_STATUS;
	if (!ML_IsPng((const unsigned char *)buf, (unsigned long)res.bodyLen))
		return ML_ASSET_E_NOTPNG;
	if (pngLen != NULL)
		*pngLen = res.bodyLen;
	return 0;
}
