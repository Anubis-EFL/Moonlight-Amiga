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
 * mlxml.c - extraccion de etiquetas de un XML plano. Codigo puro.
 */
#include <string.h>

#include "mlxml.h"

/* Copia src[0..n) a out decodificando entidades. */
void ML_XmlUnescape(const char *src, int n, char *out, int outSize)
{
	int i = 0, o = 0;

	while (i < n && o < outSize - 1) {
		if (src[i] == '&') {
			static const struct { const char *e; char c; } tab[] = {
				{ "&amp;", '&' }, { "&lt;", '<' }, { "&gt;", '>' },
				{ "&quot;", '"' }, { "&apos;", '\'' }
			};
			int k, hit = 0;
			for (k = 0; k < 5; k++) {
				int l = (int)strlen(tab[k].e);
				if (i + l <= n && strncmp(src + i, tab[k].e, (size_t)l) == 0) {
					out[o++] = tab[k].c;
					i += l;
					hit = 1;
					break;
				}
			}
			if (hit)
				continue;
		}
		out[o++] = src[i++];
	}
	out[o] = 0;
}

int ML_XmlTag(const char *xml, const char *tag, char *out, int outSize)
{
	char open[64], close[64];
	const char *a, *b;
	int tl = (int)strlen(tag);

	if (outSize > 0)
		out[0] = 0;
	if (tl > 60 || outSize <= 0)
		return 0;
	open[0] = '<'; memcpy(open + 1, tag, (size_t)tl); open[tl + 1] = '>'; open[tl + 2] = 0;
	close[0] = '<'; close[1] = '/'; memcpy(close + 2, tag, (size_t)tl); close[tl + 2] = '>'; close[tl + 3] = 0;

	a = strstr(xml, open);
	if (a == NULL)
		return 0;
	a += tl + 2;
	b = strstr(a, close);
	if (b == NULL)
		return 0;
	ML_XmlUnescape(a, (int)(b - a), out, outSize);
	return 1;
}

int ML_XmlAttr(const char *xml, const char *tag, const char *attr, char *out, int outSize)
{
	char open[64], pat[64];
	const char *a, *end, *p;
	int tl = (int)strlen(tag), al = (int)strlen(attr);

	if (outSize > 0)
		out[0] = 0;
	if (tl > 60 || al > 56 || outSize <= 0)
		return 0;
	open[0] = '<'; memcpy(open + 1, tag, (size_t)tl); open[tl + 1] = 0;
	memcpy(pat, attr, (size_t)al); pat[al] = '='; pat[al + 1] = '"'; pat[al + 2] = 0;

	a = strstr(xml, open);
	while (a != NULL && a[tl + 1] != ' ' && a[tl + 1] != '>' && a[tl + 1] != '/')
		a = strstr(a + 1, open);          /* <rootfoo no es <root */
	if (a == NULL)
		return 0;
	end = strchr(a, '>');
	if (end == NULL)
		return 0;
	for (p = a; p + al + 2 <= end; p++) {
		if ((p == a + tl + 1 || p[-1] == ' ') && strncmp(p, pat, (size_t)(al + 2)) == 0) {
			const char *v = p + al + 2, *q = v;
			while (q < end && *q != '"')
				q++;
			if (q >= end)
				return 0;
			ML_XmlUnescape(v, (int)(q - v), out, outSize);
			return 1;
		}
	}
	return 0;
}

int ML_XmlNext(const char *xml, const char *tag, const char **pos, char *out, int outSize)
{
	char open[64], close[64];
	const char *a, *b, *from;
	int tl = (int)strlen(tag), n;

	if (outSize > 0)
		out[0] = 0;
	if (tl > 60 || outSize <= 0 || pos == NULL)
		return 0;
	from = (*pos != NULL) ? *pos : xml;
	open[0] = '<'; memcpy(open + 1, tag, (size_t)tl); open[tl + 1] = '>'; open[tl + 2] = 0;
	close[0] = '<'; close[1] = '/'; memcpy(close + 2, tag, (size_t)tl); close[tl + 2] = '>'; close[tl + 3] = 0;

	a = strstr(from, open);
	if (a == NULL)
		return 0;
	a += tl + 2;
	b = strstr(a, close);
	if (b == NULL)
		return 0;
	*pos = b + tl + 3;
	n = (int)(b - a);
	if (n > outSize - 1)
		return -1;
	memcpy(out, a, (size_t)n);
	out[n] = 0;
	return 1;
}
