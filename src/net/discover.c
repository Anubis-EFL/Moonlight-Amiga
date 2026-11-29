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
 * discover.c - ver discover.h. SIN COMPILAR con vbcc ni probar en el Amiga (0.1.121).
 *
 * Mismas llamadas de red que MLMcast PORT5353 (tools/mlmcast/mlmcast.c, probado en el Amiga con la 0.1.120): createSocket,
 * SO_REUSEADDR, bind a 0.0.0.0:5353, IP_ADD_MEMBERSHIP en ese mismo socket, sendto a 224.0.0.251:5353 y recvUdpSocket.
 */
#include <string.h>

#include "PlatformSockets.h"
#include "../plat/plat_internal.h"
#include "discover.h"
#include "mlsockio.h"

#define MDNS_GROUP 0xE00000FBUL /* 224.0.0.251 */
#define MDNS_PORT  5353
#define SLICE_MS   100          /* lo que espera recvUdpSocket(): la rejilla de tiempos de la busqueda */

/* Lo que comparten los pasos de una busqueda (una a la vez; sin estado entre busquedas). */
typedef struct {
	SOCKET s;
	ML_Mdns *m;
	ML_DiscoverInfo *info;
	void (*tick)(int secondsLeft, void *user);
	void *user;
	unsigned long t0;         /* inicio de la busqueda (PltGetMillis) */
	unsigned long totalMs;    /* duracion prevista */
	int lastTick;     /* ultimo segundo restante anunciado */
} Ctx;

static unsigned char Rx[1500]; /* un datagrama mDNS cabe de sobra; estatico, la pila de la tarea es corta */

/* Una vez por segundo: cuantos segundos faltan. */
static void do_tick(Ctx *c)
{
	long left = (long)(c->totalMs - ((unsigned long)PltGetMillis() - c->t0));
	int sec = left > 0 ? (int)((left + 999) / 1000) : 0;

	if (c->tick && sec != c->lastTick) {
		c->lastTick = sec;
		c->tick(sec, c->user);
	}
}

/* Escucha hasta @endMs (PltGetMillis) y entrega cada datagrama a mdns.c. */
static void listen_until(Ctx *c, unsigned long endMs)
{
	while ((long)(endMs - (unsigned long)PltGetMillis()) > 0) {
		struct sockaddr_storage rem;
		SOCKADDR_LEN rl = sizeof(rem);
		struct sockaddr_in *sin = (struct sockaddr_in *)&rem;
		int n;

		n = recvUdpSocket(c->s, (char *)Rx, sizeof(Rx), true, &rem, &rl); /* espera hasta 100 ms */
		do_tick(c);
		ML_SockIoPump();                           /* 0.3.19: la ventana se atiende en cada espera de 100 ms, no solo una vez por segundo */
		if (n <= 0)
			continue;
		c->info->datagrams++;
		/* Un datagrama mal formado no corta la busqueda: lo ya leido se conserva (mdns.h) */
		(void)ML_MdnsAdd(c->m, Rx, n, (unsigned long)sin->sin_addr.s_addr);
	}
}

/* Socket de escucha: puerto 5353 + grupo. Si el 5353 esta ocupado por otro programa, un puerto cualquiera (solo unicast). */
static SOCKET open_socket(ML_DiscoverInfo *info)
{
	SOCKET s = createSocket(AF_INET, SOCK_DGRAM, IPPROTO_UDP, false);
	struct sockaddr_in a;
	long one = 1;

	if (s != INVALID_SOCKET) {
		(void)ML_NetSetOpt(s, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
		memset(&a, 0, sizeof(a));
		a.sin_len = sizeof(a);
		a.sin_family = AF_INET;
		a.sin_port = MDNS_PORT;
		if (ML_NetBind(s, &a, sizeof(a)) == 0) {
			info->port5353 = 1;
#ifdef IP_ADD_MEMBERSHIP
			{
				struct ip_mreq mr;

				memset(&mr, 0, sizeof(mr));
				mr.imr_multiaddr.s_addr = MDNS_GROUP;
				mr.imr_interface.s_addr = 0; /* INADDR_ANY: interfaz por omision */
				if (ML_NetSetOpt(s, IPPROTO_IP, IP_ADD_MEMBERSHIP, &mr, sizeof(mr)) == 0)
					info->joined = 1;
				else if (info->error == 0)
					info->error = (long)LastSocketError();
			}
#endif
			return s;
		}
		info->error = (long)LastSocketError();
		closeSocket(s);
	} else {
		info->error = (long)LastSocketError();
	}
	/* Respaldo: puerto cualquiera. Solo llegara la respuesta de quien conteste por unicast (RFC 6762 6.7) */
	return bindUdpSocket(AF_INET, NULL, 0, 0, SOCK_QOS_TYPE_BEST_EFFORT);
}

int ML_Discover(ML_Mdns *m, ML_DiscoverInfo *infoOut, void (*tick)(int secondsLeft, void *user), void *user)
{
	ML_DiscoverInfo local;
	ML_DiscoverInfo *info = infoOut ? infoOut : &local;
	unsigned char q[ML_MDNS_QUERY_MAX];
	struct sockaddr_in to;
	Ctx c;
	int qlen, i, rc;

	memset(info, 0, sizeof(*info));
	if (initializePlatform() != 0)
		return ML_DISCOVER_E_NET;
	c.s = open_socket(info);
	if (c.s == INVALID_SOCKET) {
		cleanupPlatform();
		return ML_DISCOVER_E_SOCK;
	}
	c.m = m;
	c.info = info;
	c.tick = tick;
	c.user = user;
	c.totalMs = (unsigned long)(ML_DISCOVER_QUERIES - 1) * ML_DISCOVER_GAP_MS + ML_DISCOVER_TAIL_MS;
	c.lastTick = -1;

	qlen = ML_MdnsBuildQuery(q, sizeof(q), 0x4D4C);
	memset(&to, 0, sizeof(to));
	to.sin_len = sizeof(to);
	to.sin_family = AF_INET;
	to.sin_port = MDNS_PORT;
	to.sin_addr.s_addr = MDNS_GROUP;

	c.t0 = (unsigned long)PltGetMillis();
	for (i = 0; i < ML_DISCOVER_QUERIES; i++) {
		if (qlen > 0 && ML_NetSendTo(c.s, (char *)q, qlen, &to, sizeof(to)) == qlen)
			info->sent++;
		else if (info->error == 0)
			info->error = (long)LastSocketError();
		if (i < ML_DISCOVER_QUERIES - 1)
			listen_until(&c, c.t0 + (unsigned long)(i + 1) * ML_DISCOVER_GAP_MS);
		else
			listen_until(&c, c.t0 + c.totalMs);
	}

	closeSocket(c.s);
	cleanupPlatform();
	rc = ML_MdnsCount(m);
	if (info->sent == 0)
		return ML_DISCOVER_E_SEND;
	return rc;
}
