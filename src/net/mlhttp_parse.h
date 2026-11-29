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
 * mlhttp_parse.h - analisis de respuestas HTTP (puro, sin sockets ni AmigaOS).
 * Probado en el PC (tests/host/net/test_net.c).
 */
#ifndef ML_HTTP_PARSE_H
#define ML_HTTP_PARSE_H

typedef struct {
	int  status;          /* codigo HTTP (200, 404...) */
	int  bodyOffset;      /* donde empieza el cuerpo dentro del buffer */
	int  chunked;         /* 1 si Transfer-Encoding: chunked */
	long contentLength;   /* -1 si no hay Content-Length */
} ML_HttpHead;

/*
 * Analiza raw[0..len). Devuelve 1 si las cabeceras estan completas (h relleno),
 * 0 si faltan datos, -1 si no parece HTTP.
 */
int ML_HttpParseHead(const char *raw, int len, ML_HttpHead *h);

/*
 * Decodifica un cuerpo chunked en el sitio. Devuelve la longitud nueva,
 * -1 si esta mal formado, -2 si esta incompleto (falta el trozo final de tamano 0).
 */
int ML_HttpDechunk(char *body, int len);

#endif
