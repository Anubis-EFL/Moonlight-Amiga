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
 * pairhttps.h - transporte HTTPS del paso 5 del emparejamiento (I3a): une ML_PairRun
 * (src/pair/mlpair.h) con ML_HttpsGetReq (mlhttps.h).
 */
#ifndef ML_PAIRHTTPS_H
#define ML_PAIRHTTPS_H

#include "mltls.h"
#include "../pair/mlpki.h"

typedef struct ML_PairHttps {
	const char        *host;      /* IP o nombre del servidor */
	unsigned short     port;      /* puerto HTTPS (HttpsPort de serverinfo, 47984 por defecto) */
	char              *req;       /* buffer de la peticion (ML_PairWork.req) */
	int                reqSize;
	ML_TlsSession     *sess;      /* memoria de la sesion TLS (la pone el llamador) */
	const ML_Identity *id;        /* certificado y clave de cliente */
} ML_PairHttps;

/*
 * Es un ML_PairGetSecureFn: ctx apunta a un ML_PairHttps. El certificado del servidor que hay que
 * reconocer lo da ML_PairRun (el que recibio en el paso 1), porque aun no esta guardado.
 * Devuelve 0 o un ML_HTTP_ERR_* / ML_TLS_E_*.
 */
int ML_PairHttpsGet(void *ctx, const char *serverCertPem, int serverCertLen,
                    const char *pathAndQuery, int timeoutMs,
                    char *body, int bodySize, int *httpStatus);

#endif
