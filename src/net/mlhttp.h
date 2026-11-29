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
 * mlhttp.h - cliente HTTP minimo.
 *
 * Tres capas:
 *   ML_HttpExchange (mlhttp_xchg.c)  la peticion y la lectura de la respuesta sobre un
 *                                    ML_NetIo cualquiera. Pura: se prueba en el PC.
 *   ML_HttpGet/ML_HttpGetReq         lo anterior sobre un socket (mlhttp.c, mlsockio.c).
 *   ML_HttpsGetReq (mlhttps.h)       lo anterior sobre TLS con certificado de cliente.
 */
#ifndef ML_HTTP_H
#define ML_HTTP_H

#include "mlio.h"

typedef struct {
	int status;        /* codigo HTTP de la respuesta */
	int bodyLen;       /* bytes de cuerpo en buf (sin el NUL) */
} ML_HttpResult;

#define ML_HTTP_OK          0
#define ML_HTTP_ERR_RESOLVE (-1)
#define ML_HTTP_ERR_CONNECT (-2)
#define ML_HTTP_ERR_SEND    (-3)
#define ML_HTTP_ERR_RECV    (-4)   /* error al recibir, o respuesta cortada antes de tiempo */
#define ML_HTTP_ERR_SIZE    (-5)
#define ML_HTTP_ERR_FORMAT  (-6)
#define ML_HTTP_ERR_TIMEOUT (-7)   /* se acabo el plazo (antes se confundia con ERR_RECV) */
#define ML_HTTP_ERR_CLOSED  (-8)   /* el servidor cerro la conexion sin contestar ni un byte */
/* -20 y -21 los usa serverinfo (XML no valido, status_code != 200); -40 a -49, mltls.h. */

/*
 * ML_HttpExchange - manda "GET pathAndQuery" por 'io' y lee la respuesta entera. El cuerpo
 * queda en 'buf' terminado en NUL. La peticion se arma en 'req' (reqSize bytes, que pone el
 * llamador; necesita >= longitud de pathAndQuery + host + 100). 'host' va en la cabecera Host.
 * No abre ni cierra la conexion. Termina al recibir Content-Length bytes de cuerpo, al cerrar
 * el servidor, o al llegar el ultimo trozo de un cuerpo chunked. Si el servidor cierra con
 * menos bytes de cuerpo de los que anunciaba, es ML_HTTP_ERR_RECV (respuesta cortada).
 */
int ML_HttpExchange(const ML_NetIo *io, const char *host, const char *pathAndQuery,
                    char *buf, int bufSize, ML_HttpResult *res, char *req, int reqSize);

/* GET http://host:port/pathAndQuery. buf recibe el cuerpo terminado en NUL. */
int ML_HttpGet(const char *host, unsigned short port, const char *pathAndQuery,
               int timeoutMs, char *buf, int bufSize, ML_HttpResult *res);

/*
 * Igual que ML_HttpGet, pero la peticion se arma en el buffer 'req' (reqSize bytes) que
 * pone el llamador. ML_HttpGet usa uno interno de 600 bytes, suficiente para /serverinfo;
 * el emparejamiento manda el certificado entero en la URL (paso 1, unos 4 KB) y necesita
 * uno mayor. Necesita reqSize >= longitud de pathAndQuery + host + 100.
 */
int ML_HttpGetReq(const char *host, unsigned short port, const char *pathAndQuery,
                  int timeoutMs, char *buf, int bufSize, ML_HttpResult *res,
                  char *req, int reqSize);

/* Texto corto en espanol para un codigo de error (los ML_HTTP_ERR_* y los de serverinfo). */
const char *ML_HttpErrorText(int err);

#endif
