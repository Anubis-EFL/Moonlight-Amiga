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
 * mlsockio.c - ML_SockIo: un socket TCP de Roadshow como ML_NetIo. Ver mlsockio.h.
 * Lo que hace es lo mismo que hacia ML_HttpGetReq hasta la 0.1.46 (probado en el Amiga),
 * movido aqui para compartirlo entre HTTP y HTTPS. SIN PROBAR en el Amiga en esta forma.
 */
#include <string.h>

#include "mlhttp.h"
#include "mlsockio.h"

#define WAIT_SLICE_MS 100 /* 0.3.19: 100 ms (era 200): la ventana se repinta 10 veces por segundo durante las esperas de red */

static int (*WaitHook)(void *user);
static void *WaitUser;

void ML_SockIoSetWaitHook(int (*hook)(void *user), void *user)
{
	WaitUser = user;
	WaitHook = hook;
	setConnectWaitHook(hook, user);   /* 0.3.20: tambien la espera de la conexion TCP (plat_sock.c) */
}

/* 0.3.19: lo llaman los bucles que esperan sin pasar por SockRecv (la busqueda mDNS) para que el gancho atienda la ventana; el resultado se ignora. */
void ML_SockIoPump(void)
{
	if (WaitHook != NULL)
		(void)WaitHook(WaitUser);
}

static int SockSend(void *ctx, const void *data, int len)
{
	ML_SockIo *sio = (ML_SockIo *)ctx;

	return sendMtuSafe(sio->s, (char *)data, len) == len ? len : ML_IO_ERROR;
}

/* Espera hasta que haya datos o se agote el plazo de la operacion. */
static int SockRecv(void *ctx, void *buf, int max)
{
	ML_SockIo *sio = (ML_SockIo *)ctx;

	for (;;) {
		struct pollfd pfd;
		long long remain = (long long)sio->deadline - (long long)PltGetMillis();
		int pr, n;

		if (remain <= 0)
			return ML_IO_TIMEOUT;
		pfd.fd = sio->s;
		pfd.events = POLLIN;
		pfd.revents = 0;
		pr = pollSockets(&pfd, 1, (WaitHook != NULL && remain > WAIT_SLICE_MS) ? WAIT_SLICE_MS : (int)remain);
		if (pr == 0) {
			if (WaitHook != NULL && WaitHook(WaitUser) != 0)
				return ML_IO_ERROR;            /* 0.1.298: cancelado desde fuera */
			continue;                          /* vencio esta espera: se mira el plazo arriba */
		}
		if (pr < 0)
			return ML_IO_ERROR;
		n = (int)ML_NetRecv(sio->s, (char *)buf, max);
		return n < 0 ? ML_IO_ERROR : n;
	}
}

int ML_SockIoOpen(ML_SockIo *sio, const char *host, unsigned short port, int timeoutMs)
{
	struct sockaddr_storage dst;
	SOCKADDR_LEN dl = 0;

	memset(sio, 0, sizeof(*sio));
	sio->s = INVALID_SOCKET;
	sio->io.ctx = sio;
	sio->io.send = SockSend;
	sio->io.recv = SockRecv;
	sio->deadline = PltGetMillis() + (unsigned long long)timeoutMs;

	if (resolveHostName(host, AF_INET, 0, &dst, &dl) != 0)
		return ML_HTTP_ERR_RESOLVE;
	sio->s = connectTcpSocket(&dst, dl, port, (timeoutMs + 999) / 1000);
	if (sio->s == INVALID_SOCKET)
		return ML_HTTP_ERR_CONNECT;
	enableNoDelay(sio->s);
	return 0;
}

void ML_SockIoClose(ML_SockIo *sio)
{
	if (sio->s != INVALID_SOCKET) {
		shutdownTcpSocket(sio->s);
		closeSocket(sio->s);
		sio->s = INVALID_SOCKET;
	}
}
