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
 * mdns.c - lectura de respuestas mDNS/DNS-SD (_nvstream._tcp). Ver mdns.h.
 *
 * Formato DNS (RFC 1035): cabecera de 12 bytes (ID, banderas, QD, AN, NS, AR) y luego las
 * preguntas y los registros. Un nombre son etiquetas (1 byte de longitud + texto) acabadas en 0, o
 * un puntero de compresion (dos bytes 11xxxxxx xxxxxxxx) a otro punto del paquete.
 * Sin reserva de memoria, sin red, sin tipos de Amiga: se prueba en el PC.
 */
#include <string.h>

#include "mdns.h"

#define DNS_HDR       12
#define TYPE_A        1
#define TYPE_PTR      12
#define TYPE_TXT      16
#define TYPE_SRV      33
#define CLASS_IN      1
#define MAX_HOPS      16     /* saltos de compresion permitidos en un nombre */
#define NAME_TMP      256    /* un nombre DNS decodificado no pasa de 255 */

static const char SvcName[]   = "_nvstream._tcp.local";
static const char SvcSuffix[] = "._nvstream._tcp.local";

/* ---- utilidades de texto (sin dependencias de locale) ------------------------------------------ */

static int lower(int c) { return (c >= 'A' && c <= 'Z') ? c + 32 : c; }

static int eq_ci(const char *a, const char *b)
{
	while (*a && *b) {
		if (lower((unsigned char)*a) != lower((unsigned char)*b))
			return 0;
		a++; b++;
	}
	return *a == *b;
}

/* Longitud de 'a' si termina en 'suffix' (sin distinguir mayusculas) y queda algo delante; si no, -1. */
static int strip_suffix_ci(const char *a, const char *suffix)
{
	int la = (int)strlen(a), ls = (int)strlen(suffix);

	if (la <= ls || !eq_ci(a + la - ls, suffix))
		return -1;
	return la - ls;
}

/* ---- lectura de bytes con limites --------------------------------------------------------------- */

static unsigned rd16(const unsigned char *p) { return ((unsigned)p[0] << 8) | p[1]; }

/*
 * name_read - decodifica en 'out' (punto entre etiquetas, mayusculas como vinieron) el nombre que
 * empieza en 'pos'. 'pos' avanza solo por la parte inline (no por lo que sigue a un puntero).
 * Devuelve la longitud del texto, o -1 si el nombre se sale del paquete, es demasiado largo, tiene
 * un puntero invalido o mas de MAX_HOPS saltos.
 */
static int name_read(const unsigned char *pkt, int len, int *pos, char *out, int outMax)
{
	int p = *pos, hops = 0, o = 0, resumed = 0;

	for (;;) {
		int l;

		if (p >= len)
			return -1;
		l = pkt[p];
		if (l == 0) {
			p++;
			break;
		}
		if ((l & 0xC0) == 0xC0) {
			int target;

			if (p + 1 >= len)
				return -1;
			target = ((l & 0x3F) << 8) | pkt[p + 1];
			if (!resumed) {
				*pos = p + 2;
				resumed = 1;
			}
			if (++hops > MAX_HOPS || target >= len)
				return -1;
			p = target;
			continue;
		}
		if (l & 0xC0)             /* 01 y 10: tipos de etiqueta no admitidos */
			return -1;
		if (p + 1 + l > len)
			return -1;
		if (o + (o ? 1 : 0) + l + 1 > outMax)
			return -1;
		if (o)
			out[o++] = '.';
		memcpy(out + o, pkt + p + 1, (size_t)l);
		o += l;
		p += 1 + l;
	}
	out[o] = 0;
	if (!resumed)
		*pos = p;
	return o;
}

/* ---- tabla -------------------------------------------------------------------------------------- */

void ML_MdnsInit(ML_Mdns *m)
{
	memset(m, 0, sizeof(*m));
}

static ML_MdnsEntry *entry_find_or_add(ML_Mdns *m, const char *inst, unsigned long src)
{
	int i;

	if (strlen(inst) >= ML_MDNS_NAME_MAX)
		return NULL;
	for (i = 0; i < m->count; i++)
		if (eq_ci(m->e[i].inst, inst))
			return &m->e[i];
	if (m->count >= ML_MDNS_MAX_SERVERS) {
		m->dropped++;
		return NULL;
	}
	memset(&m->e[m->count], 0, sizeof(m->e[0]));
	strcpy(m->e[m->count].inst, inst);
	m->e[m->count].srcAddr = src;
	return &m->e[m->count++];
}

static void host_set(ML_Mdns *m, const char *name, unsigned long addr)
{
	int i;

	if (strlen(name) >= ML_MDNS_NAME_MAX)
		return;
	for (i = 0; i < m->hostCount; i++)
		if (eq_ci(m->h[i].name, name)) {
			m->h[i].addr = addr;
			return;
		}
	if (m->hostCount >= ML_MDNS_MAX_HOSTS) {
		/*
		 * Tabla llena: en una red con muchos aparatos mDNS (domotica, impresoras) los registros A de equipos
		 * ajenos llenarian la tabla y el del servidor se perderia. Se sobrescribe en turno (el mas antiguo
		 * primero); link_hosts() copia la direccion a la instancia al final de cada datagrama, asi que el
		 * servidor no la pierde aunque su casilla se reutilice despues.
		 */
		i = m->hostNext;
		m->hostNext = (m->hostNext + 1) % ML_MDNS_MAX_HOSTS;
	} else {
		i = m->hostCount++;
	}
	strcpy(m->h[i].name, name);
	m->h[i].addr = addr;
}

/* Une cada instancia con el registro A de su equipo (si ya se conoce). */
static void link_hosts(ML_Mdns *m)
{
	int i, j;

	for (i = 0; i < m->count; i++) {
		if (m->e[i].target[0] == 0)
			continue;
		for (j = 0; j < m->hostCount; j++)
			if (eq_ci(m->h[j].name, m->e[i].target)) {
				m->e[i].aAddr = m->h[j].addr;
				break;
			}
	}
}

/* ---- consulta ----------------------------------------------------------------------------------- */

int ML_MdnsBuildQuery(unsigned char *buf, int max, unsigned short id)
{
	static const unsigned char q[] = {
		9, '_', 'n', 'v', 's', 't', 'r', 'e', 'a', 'm',
		4, '_', 't', 'c', 'p',
		5, 'l', 'o', 'c', 'a', 'l', 0,
		0, TYPE_PTR, 0, CLASS_IN
	};
	int n = DNS_HDR + (int)sizeof(q);

	if (max < n)
		return -1;
	memset(buf, 0, DNS_HDR);
	buf[0] = (unsigned char)(id >> 8);
	buf[1] = (unsigned char)id;
	buf[5] = 1;                              /* QDCOUNT = 1; banderas 0 = consulta normal */
	memcpy(buf + DNS_HDR, q, sizeof(q));
	return n;
}

/* ---- lectura de una respuesta ------------------------------------------------------------------- */

int ML_MdnsAdd(ML_Mdns *m, const unsigned char *pkt, int len, unsigned long srcAddr)
{
	int pos, i, qd, total, used = 0, err = 0;
	char name[NAME_TMP], tgt[NAME_TMP];

	if (len < DNS_HDR)
		return ML_MDNS_ERR_FORMAT;
	if (!(pkt[2] & 0x80))                    /* QR = 0: es una consulta, no una respuesta */
		return 0;

	qd = (int)rd16(pkt + 4);
	total = (int)rd16(pkt + 6) + (int)rd16(pkt + 8) + (int)rd16(pkt + 10);
	pos = DNS_HDR;

	for (i = 0; i < qd; i++) {               /* preguntas: se saltan */
		if (name_read(pkt, len, &pos, name, NAME_TMP) < 0 || pos + 4 > len)
			return ML_MDNS_ERR_FORMAT;
		pos += 4;
	}

	for (i = 0; i < total; i++) {
		unsigned type, cls, rdlen;
		int rdend, p;

		if (name_read(pkt, len, &pos, name, NAME_TMP) < 0 || pos + 10 > len) {
			err = 1;
			break;
		}
		type = rd16(pkt + pos);
		cls = rd16(pkt + pos + 2) & 0x7FFF;     /* el bit alto es "cache-flush" de mDNS */
		rdlen = rd16(pkt + pos + 8);
		pos += 10;
		if (pos + (int)rdlen > len) {
			err = 1;
			break;
		}
		rdend = pos + (int)rdlen;
		p = pos;

		if (cls == CLASS_IN) {
			if (type == TYPE_PTR && eq_ci(name, SvcName)) {
				if (name_read(pkt, len, &p, tgt, NAME_TMP) < 0 || p > rdend) {
					err = 1;
					break;
				}
				if (strip_suffix_ci(tgt, SvcSuffix) > 0) {
					entry_find_or_add(m, tgt, srcAddr);
					used++;
				}
			} else if (type == TYPE_SRV && strip_suffix_ci(name, SvcSuffix) > 0) {
				ML_MdnsEntry *e;
				unsigned port;

				if (rdlen < 7) {
					err = 1;
					break;
				}
				port = rd16(pkt + p + 4);
				p += 6;
				if (name_read(pkt, len, &p, tgt, NAME_TMP) < 0 || p > rdend) {
					err = 1;
					break;
				}
				e = entry_find_or_add(m, name, srcAddr);
				if (e != NULL && strlen(tgt) < ML_MDNS_NAME_MAX) {
					strcpy(e->target, tgt);
					e->port = (unsigned short)port;
					e->havePort = 1;
					used++;
				}
			} else if (type == TYPE_A && rdlen == 4) {
				host_set(m, name, ((unsigned long)pkt[p] << 24) | ((unsigned long)pkt[p + 1] << 16) |
				                  ((unsigned long)pkt[p + 2] << 8) | pkt[p + 3]);
				used++;
			}
			/* TXT y demas tipos: se saltan (solo se comprobo que caben en el paquete) */
		}
		pos = rdend;
	}

	link_hosts(m);
	return err ? ML_MDNS_ERR_FORMAT : used;
}

/* ---- resultado ---------------------------------------------------------------------------------- */

int ML_MdnsCount(const ML_Mdns *m)
{
	return m->count;
}

int ML_MdnsGet(const ML_Mdns *m, int i, ML_MdnsServer *out)
{
	const ML_MdnsEntry *e;
	int n;

	if (i < 0 || i >= m->count)
		return -1;
	e = &m->e[i];
	memset(out, 0, sizeof(*out));
	n = strip_suffix_ci(e->inst, SvcSuffix);
	if (n < 0 || n >= ML_MDNS_LABEL_MAX)
		n = n < 0 ? 0 : ML_MDNS_LABEL_MAX - 1;
	memcpy(out->name, e->inst, (size_t)n);
	out->name[n] = 0;
	out->port = e->havePort ? e->port : ML_MDNS_DEFAULT_PORT;
	out->havePort = e->havePort;
	if (e->aAddr != 0) {
		out->addr = e->aAddr;
		out->addrFromA = 1;
	} else {
		out->addr = e->srcAddr;
	}
	return 0;
}
