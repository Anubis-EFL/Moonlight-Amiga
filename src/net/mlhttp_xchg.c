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
 * mlhttp_xchg.c - ML_HttpExchange: una peticion GET y su respuesta sobre un ML_NetIo.
 * Ver mlhttp.h.
 *
 * Es el bucle que estaba dentro de ML_HttpGetReq (0.1.40 a 0.1.46, probado en el Amiga con
 * sockets reales), sacado a una funcion que no sabe nada de sockets: ahora sirve igual para
 * HTTP claro y para HTTPS. Se prueba en el PC (tests/host/net/test_net.c y test_tls.c).
 *
 * Cambios de comportamiento respecto a la 0.1.46, a proposito:
 *   - El plazo agotado es ML_HTTP_ERR_TIMEOUT, no ML_HTTP_ERR_RECV.
 *   - Si el servidor cierra antes de enviar los Content-Length bytes anunciados, es
 *     ML_HTTP_ERR_RECV (antes se aceptaba la respuesta cortada sin avisar).
 */
#include <string.h>

#include "mlhttp.h"
#include "mlhttp_parse.h"

/* Anade s a dst (tamano total size) en la posicion *o. Devuelve 0 si no cabe. */
static int Cat(char *dst, int size, int *o, const char *s)
{
	int l = (int)strlen(s);

	if (*o + l >= size)
		return 0;
	memcpy(dst + *o, s, (size_t)l);
	*o += l;
	dst[*o] = 0;
	return 1;
}

int ML_HttpExchange(const ML_NetIo *io, const char *host, const char *pathAndQuery,
                    char *buf, int bufSize, ML_HttpResult *res, char *req, int reqSize)
{
	int ro = 0, used = 0, haveHead = 0, done = 0, eof = 0;
	ML_HttpHead head;

	if (bufSize < 64)
		return ML_HTTP_ERR_SIZE;
	res->status = 0;
	res->bodyLen = 0;

	req[0] = 0;
	if (!Cat(req, reqSize, &ro, "GET ") || !Cat(req, reqSize, &ro, pathAndQuery) ||
	    !Cat(req, reqSize, &ro, " HTTP/1.1\r\nHost: ") || !Cat(req, reqSize, &ro, host) ||
	    !Cat(req, reqSize, &ro, "\r\nUser-Agent: Moonlight-Amiga\r\nConnection: close\r\n\r\n"))
		return ML_HTTP_ERR_SIZE;

	if (io->send(io->ctx, req, ro) != ro)
		return ML_HTTP_ERR_SEND;

	while (!done && !eof) {
		int n;

		if (used >= bufSize - 1)
			return ML_HTTP_ERR_SIZE;
		n = io->recv(io->ctx, buf + used, bufSize - 1 - used);
		if (n == ML_IO_TIMEOUT)
			return ML_HTTP_ERR_TIMEOUT;
		if (n < 0)
			return ML_HTTP_ERR_RECV;
		if (n == 0) {
			eof = 1;                           /* el servidor cerro: fin */
			break;
		}
		used += n;
		buf[used] = 0;

		if (!haveHead) {
			int h = ML_HttpParseHead(buf, used, &head);

			if (h < 0)
				return ML_HTTP_ERR_FORMAT;
			haveHead = (h == 1);
		}
		if (haveHead && !head.chunked && head.contentLength >= 0 &&
		    used - head.bodyOffset >= head.contentLength)
			done = 1;                          /* ya esta todo el cuerpo */
	}

	if (used == 0)
		return ML_HTTP_ERR_CLOSED;                 /* cerro sin contestar nada */
	if (!haveHead && ML_HttpParseHead(buf, used, &head) != 1)
		return ML_HTTP_ERR_FORMAT;
	{
		int blen = used - head.bodyOffset;

		if (!head.chunked && head.contentLength >= 0) {
			if (blen < head.contentLength)
				return ML_HTTP_ERR_RECV;           /* cerro antes de acabar el cuerpo */
			if (blen > head.contentLength)
				blen = (int)head.contentLength;
		}
		memmove(buf, buf + head.bodyOffset, (size_t)blen);
		if (head.chunked) {
			blen = ML_HttpDechunk(buf, blen);
			if (blen < 0)
				return ML_HTTP_ERR_FORMAT;
		}
		buf[blen] = 0;
		res->status = head.status;
		res->bodyLen = blen;
	}
	return ML_HTTP_OK;
}

const char *ML_HttpErrorText(int err)
{
	switch (err) {
	case ML_HTTP_OK:          return "bien";
	case ML_HTTP_ERR_RESOLVE: return "no se pudo resolver el nombre o la IP";
	case ML_HTTP_ERR_CONNECT: return "no se pudo conectar (Sunshine encendido? puerto? cortafuegos?)";
	case ML_HTTP_ERR_SEND:    return "fallo al enviar la peticion";
	case ML_HTTP_ERR_RECV:    return "error al recibir o respuesta cortada";
	case ML_HTTP_ERR_SIZE:    return "la respuesta no cabe en el buffer";
	case ML_HTTP_ERR_FORMAT:  return "respuesta que no es HTTP valido";
	case ML_HTTP_ERR_TIMEOUT: return "tiempo agotado";
	case ML_HTTP_ERR_CLOSED:  return "el servidor cerro la conexion sin contestar";
	case -20:                 return "el XML no es la respuesta esperada";
	case -21:                 return "el servidor contesto con status_code distinto de 200";
	default:                  return "error desconocido";
	}
}
