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
 * pairhttp.h - transporte HTTP real del emparejamiento (paso I2): une ML_PairRun
 * (src/pair/mlpair.h) con el cliente HTTP sobre bsdsocket.library (mlhttp.h).
 */
#ifndef ML_PAIRHTTP_H
#define ML_PAIRHTTP_H

typedef struct ML_PairHttp {
	const char     *host;      /* IP o nombre del servidor */
	unsigned short  port;      /* puerto HTTP (47989) */
	char           *req;       /* buffer de la peticion (ML_PairWork.req) */
	int             reqSize;
} ML_PairHttp;

/* Es un ML_PairGetFn: ctx apunta a un ML_PairHttp. Devuelve 0 o un ML_HTTP_ERR_*. */
int ML_PairHttpGet(void *ctx, const char *pathAndQuery, int timeoutMs,
                   char *body, int bodySize, int *httpStatus);

#endif
