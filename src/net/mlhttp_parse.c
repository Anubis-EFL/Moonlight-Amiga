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
 * mlhttp_parse.c - analisis de respuestas HTTP. Codigo puro (C89/C99): se
 * compila igual con vbcc y con gcc del PC.
 */
#include <string.h>

#include "mlhttp_parse.h"

static int lower(int c)
{
	return (c >= 'A' && c <= 'Z') ? c + 32 : c;
}

/* Compara n caracteres sin distinguir mayusculas; 0 si son iguales. */
static int ncase(const char *a, const char *b, int n)
{
	int i;
	for (i = 0; i < n; i++)
		if (lower((unsigned char)a[i]) != lower((unsigned char)b[i]))
			return 1;
	return 0;
}

/* Posicion de "\r\n\r\n" dentro de raw[0..len), o -1. */
static int find_end(const char *raw, int len)
{
	int i;
	for (i = 0; i + 3 < len; i++)
		if (raw[i] == '\r' && raw[i + 1] == '\n' && raw[i + 2] == '\r' && raw[i + 3] == '\n')
			return i;
	return -1;
}

int ML_HttpParseHead(const char *raw, int len, ML_HttpHead *h)
{
	int end, i, line, lineEnd, v;
	long cl;

	end = find_end(raw, len);
	if (end < 0) {
		/* no hay cabeceras completas; si ya se ve que no es HTTP, avisar */
		if (len >= 5 && ncase(raw, "HTTP/", 5) != 0)
			return -1;
		return 0;
	}
	if (end < 12 || ncase(raw, "HTTP/", 5) != 0)
		return -1;

	h->status = 0;
	h->chunked = 0;
	h->contentLength = -1;
	h->bodyOffset = end + 4;

	/* "HTTP/1.1 200 OK": el codigo va tras el primer espacio */
	for (i = 5; i < end && raw[i] != ' '; i++)
		;
	if (i >= end)
		return -1;
	i++;
	for (v = 0; i < end && raw[i] >= '0' && raw[i] <= '9'; i++)
		v = v * 10 + (raw[i] - '0');
	if (v < 100 || v > 599)
		return -1;
	h->status = v;

	/* resto de lineas */
	line = 0;
	while (line < end) {
		while (line < end && raw[line] != '\n')
			line++;
		line++;                          /* salta el \n */
		if (line >= end)
			break;
		lineEnd = line;
		while (lineEnd < end && raw[lineEnd] != '\r')
			lineEnd++;
		if (lineEnd - line > 15 && ncase(raw + line, "content-length:", 15) == 0) {
			i = line + 15;
			while (i < lineEnd && raw[i] == ' ')
				i++;
			for (cl = 0; i < lineEnd && raw[i] >= '0' && raw[i] <= '9'; i++)
				cl = cl * 10 + (raw[i] - '0');
			h->contentLength = cl;
		} else if (lineEnd - line > 18 && ncase(raw + line, "transfer-encoding:", 18) == 0) {
			for (i = line + 18; i + 7 <= lineEnd; i++)
				if (ncase(raw + i, "chunked", 7) == 0)
					h->chunked = 1;
		}
	}
	return 1;
}

static int hexval(int c)
{
	if (c >= '0' && c <= '9') return c - '0';
	if (c >= 'a' && c <= 'f') return c - 'a' + 10;
	if (c >= 'A' && c <= 'F') return c - 'A' + 10;
	return -1;
}

int ML_HttpDechunk(char *body, int len)
{
	int in = 0, out = 0;

	for (;;) {
		long size = 0;
		int digits = 0, d;

		while (in < len && (d = hexval((unsigned char)body[in])) >= 0) {
			size = size * 16 + d;
			digits++;
			in++;
			if (size > 0x7FFFFFL)
				return -1;
		}
		if (digits == 0)
			return in >= len ? -2 : -1;
		/* extensiones tras el tamano ("; nombre=valor"): se ignoran hasta CRLF */
		while (in < len && body[in] != '\r')
			in++;
		if (in + 1 >= len)
			return -2;
		if (body[in + 1] != '\n')
			return -1;
		in += 2;
		if (size == 0)
			return out;                  /* trozo final; los "trailers" se ignoran */
		if (in + size + 2 > len)
			return -2;
		memmove(body + out, body + in, (size_t)size);
		out += (int)size;
		in += (int)size;
		if (body[in] != '\r' || body[in + 1] != '\n')
			return -1;
		in += 2;
	}
}
