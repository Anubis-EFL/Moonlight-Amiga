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
 * servers_text.c - ver servers_text.h. Codigo puro, sin llamadas al sistema.
 */
#include "servers_text.h"

static UBYTE lower(UBYTE c)
{
	return (c >= 'A' && c <= 'Z') ? (UBYTE)(c + ('a' - 'A')) : c;
}

/* Iguales sin distinguir mayusculas (solo ASCII). */
static BOOL same_text(const UBYTE *a, const UBYTE *b)
{
	while (*a && *b)
	{
		if (lower(*a) != lower(*b))
			return FALSE;
		a++;
		b++;
	}
	return *a == *b;
}

/* Copia @len bytes de @src a @dst (de @size bytes) y pone el 0 final. */
static void put_text(UBYTE *dst, ULONG size, const char *src, ULONG len)
{
	ULONG n;

	for (n = 0; n < len && n < size - 1; n++)
		dst[n] = (UBYTE)src[n];
	dst[n] = 0;
}

/* Cuenta los bytes hasta el proximo tabulador, salto de linea o el final. */
static ULONG field_length(const char *p, const char *end)
{
	ULONG n = 0;

	while (p + n < end && p[n] != '\t' && p[n] != '\n' && p[n] != '\r')
		n++;
	return n;
}

ULONG SRV_Parse(const char *text, ULONG length, struct MLGuiMain *m)
{
	const char *p = text, *end = text + length;
	UBYTE sel[32];
	ULONG i;

	m->ServerCount = 0;
	m->ServerSel = 0;
	sel[0] = 0;

	while (p < end)
	{
		const char *line = p;
		ULONG len;

		/* un renglon: hasta el salto de linea */
		while (p < end && *p != '\n')
			p++;
		len = (ULONG)(p - line);
		if (p < end)
			p++; /* el salto */
		while (len > 0 && line[len - 1] == '\r')
			len--;
		if (len == 0)
			continue;

		if (line[0] == '#')
		{
			if (len >= 5 && line[1] == 's' && line[2] == 'e' && line[3] == 'l' && line[4] == '\t')
				put_text(sel, sizeof(sel), line + 5, len - 5);
			continue;
		}

		{
			const char *f = line, *lend = line + len;
			struct MLGuiServer *s;
			ULONG port = 0, k;
			ULONG name_len, addr_len, port_len;

			name_len = field_length(f, lend);
			f += name_len;
			if (f < lend)
				f++; /* el tabulador */
			addr_len = field_length(f, lend);
			{
				const char *addr = f;

				f += addr_len;
				if (f < lend)
					f++;
				port_len = field_length(f, lend);
				for (k = 0; k < port_len && f[k] >= '0' && f[k] <= '9' && port <= 65535; k++)
					port = port * 10 + (ULONG)(f[k] - '0');
				if (port > 65535 || (port_len > 0 && k < port_len))
					port = 0; /* no es un numero valido: el de omision */
				if (name_len == 0 && addr_len == 0)
					continue; /* un renglon sin nombre ni direccion no es un servidor */
				if (m->ServerCount >= MLG_MAX_SERVERS)
					continue;
				s = &m->Servers[m->ServerCount++];
				put_text(s->Name, sizeof(s->Name), line, name_len);
				put_text(s->Address, sizeof(s->Address), addr, addr_len);
				s->Port = port;
			}
		}
	}

	for (i = 0; i < m->ServerCount && sel[0]; i++)
		if (same_text(m->Servers[i].Name, sel))
		{
			m->ServerSel = i;
			break;
		}
	return m->ServerCount;
}

/* Escribe @src en @buf[*pos], cambiando tabuladores y saltos de linea por espacios. FALSE si no cabe. */
static BOOL put_field(char *buf, ULONG size, ULONG *pos, const UBYTE *src)
{
	for (; *src; src++)
	{
		if (*pos >= size)
			return FALSE;
		buf[(*pos)++] = (*src == '\t' || *src == '\n' || *src == '\r') ? ' ' : (char)*src;
	}
	return TRUE;
}

static BOOL put_char(char *buf, ULONG size, ULONG *pos, char c)
{
	if (*pos >= size)
		return FALSE;
	buf[(*pos)++] = c;
	return TRUE;
}

static BOOL put_number(char *buf, ULONG size, ULONG *pos, ULONG value)
{
	char tmp[12];
	int n = 0;

	do
	{
		tmp[n++] = (char)('0' + value % 10);
		value /= 10;
	} while (value);
	while (n)
		if (!put_char(buf, size, pos, tmp[--n]))
			return FALSE;
	return TRUE;
}

ULONG SRV_Format(const struct MLGuiMain *m, char *buf, ULONG size)
{
	ULONG pos = 0, i;

	for (i = 0; i < m->ServerCount && i < MLG_MAX_SERVERS; i++)
	{
		const struct MLGuiServer *s = &m->Servers[i];

		if (!put_field(buf, size, &pos, s->Name) || !put_char(buf, size, &pos, '\t') ||
		    !put_field(buf, size, &pos, s->Address) || !put_char(buf, size, &pos, '\t') ||
		    !put_number(buf, size, &pos, s->Port ? s->Port : SRV_DEFAULT_PORT) || !put_char(buf, size, &pos, '\n'))
			return 0;
	}
	if (m->ServerCount > 0 && m->ServerSel < m->ServerCount)
	{
		if (!put_char(buf, size, &pos, '#') || !put_char(buf, size, &pos, 's') || !put_char(buf, size, &pos, 'e') ||
		    !put_char(buf, size, &pos, 'l') || !put_char(buf, size, &pos, '\t') ||
		    !put_field(buf, size, &pos, m->Servers[m->ServerSel].Name) || !put_char(buf, size, &pos, '\n'))
			return 0;
	}
	return pos;
}

/* ---- SRV_Merge: los servidores que encuentra la busqueda (0.1.121) ------------------------------------------------- */

static ULONG text_length(const char *s)
{
	ULONG n = 0;

	while (s[n])
		n++;
	return n;
}

/* 0.4.10: el nombre que el programa pone solo a un servidor que ya estaba en la lista sin que nadie lo nombrara: "Servidor" (o "Server" y "Serveur", segun el
 * idioma de cuando se guardo; gui_main.c, init_servers, 0.3.35) o ninguno. */
static BOOL is_default_name(const UBYTE *n)
{
	static const char *const names[] = {"Servidor", "Server", "Serveur"};
	ULONG i;

	if (n[0] == 0)
		return TRUE;
	for (i = 0; i < 3; i++)
		if (same_text(n, (const UBYTE *)names[i]))
			return TRUE;
	return FALSE;
}

/* Pone en el servidor @index el nombre @name. Si otro servidor de la lista (no el @index) ya lo lleva, "nombre (direccion)", recortando el nombre para que
 * quepa la direccion; lo que sobre de la direccion se pierde. Es lo que hacia SRV_Merge al anadir (0.1.121), sacado a una funcion en la 0.4.10. */
static void put_server_name(struct MLGuiMain *m, ULONG index, const char *name, const char *address)
{
	struct MLGuiServer *s = &m->Servers[index];
	ULONG i, len, nlen = text_length(name);
	BOOL clash = FALSE;

	for (i = 0; i < m->ServerCount; i++)
		if (i != index && same_text(m->Servers[i].Name, (const UBYTE *)name))
			clash = TRUE;

	if (!clash)
		put_text(s->Name, sizeof(s->Name), name, nlen);
	else
	{
		ULONG alen = text_length(address), room = sizeof(s->Name) - 1, keep;

		if (alen + 3 > room)
			alen = room > 3 ? room - 3 : 0;
		keep = room > alen + 3 ? room - alen - 3 : 0;
		if (keep > nlen)
			keep = nlen;
		len = 0;
		for (i = 0; i < keep; i++)
			s->Name[len++] = (UBYTE)name[i];
		s->Name[len++] = ' ';
		s->Name[len++] = '(';
		for (i = 0; i < alen; i++)
			s->Name[len++] = (UBYTE)address[i];
		s->Name[len++] = ')';
		s->Name[len] = 0;
	}
}

ULONG SRV_Merge(struct MLGuiMain *m, const char *name, const char *address, ULONG port)
{
	struct MLGuiServer *s;
	ULONG i;
	ULONG want = port ? port : SRV_DEFAULT_PORT;

	if (m->ServerCount > MLG_MAX_SERVERS)
		m->ServerCount = MLG_MAX_SERVERS;
	for (i = 0; i < m->ServerCount; i++)
		if (same_text(m->Servers[i].Address, (const UBYTE *)address) &&
		    (m->Servers[i].Port ? m->Servers[i].Port : SRV_DEFAULT_PORT) == want)
		{
			/* 0.4.10: solo una entrada con el nombre de omision (o sin nombre) toma el nombre de la busqueda; un nombre puesto por el usuario no se toca */
			if (name != 0 && name[0] != 0 && is_default_name(m->Servers[i].Name) && !same_text(m->Servers[i].Name, (const UBYTE *)name))
			{
				put_server_name(m, i, name, address);
				return SRV_MERGE_RENAMED;
			}
			return SRV_MERGE_KNOWN;
		}
	if (m->ServerCount >= MLG_MAX_SERVERS)
		return SRV_MERGE_FULL;

	if (name == 0 || name[0] == 0)
		name = address;
	s = &m->Servers[m->ServerCount];
	put_server_name(m, m->ServerCount, name, address);
	put_text(s->Address, sizeof(s->Address), address, text_length(address));
	s->Port = port;
	m->ServerState[m->ServerCount] = MLGS_Unknown;
	m->ServerPaired[m->ServerCount] = MLGP_Unknown;
	m->ServerGame[m->ServerCount] = 0;
	m->ServerCount++;
	return SRV_MERGE_ADDED;
}
