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
 * mlsockio.h - un socket TCP de Roadshow visto como ML_NetIo (mlio.h).
 *
 * Es la unica parte del cliente HTTP/HTTPS que toca bsdsocket.library, y solo lo hace con
 * las funciones de la capa de plataforma ya probada en MLSock (resolveHostName,
 * connectTcpSocket, enableNoDelay, sendMtuSafe, pollSockets, recv, shutdownTcpSocket,
 * closeSocket): no se reescribe ninguna funcion de red (regla 12).
 */
#ifndef ML_SOCKIO_H
#define ML_SOCKIO_H

#include "PlatformSockets.h"
#include "mlio.h"

typedef struct ML_SockIo {
	ML_NetIo           io;        /* lo que se pasa a ML_HttpExchange o a ML_TlsOpen */
	SOCKET             s;
	unsigned long long deadline;  /* PltGetMillis() limite de toda la operacion */
} ML_SockIo;

/*
 * ML_SockIoOpen - resuelve, conecta (a IPv4) y deja 'sio' listo. 'timeoutMs' es el plazo de TODA
 * la operacion (conexion, apretones, peticion y respuesta), no de cada lectura.
 * Devuelve 0, ML_HTTP_ERR_RESOLVE (-1) o ML_HTTP_ERR_CONNECT (-2).
 */
int ML_SockIoOpen(ML_SockIo *sio, const char *host, unsigned short port, int timeoutMs);

/* Cierra el socket. Se puede llamar aunque ML_SockIoOpen fallara. */
void ML_SockIoClose(ML_SockIo *sio);

/*
 * 0.1.298: gancho de espera. Mientras esta puesto, la lectura espera en trozos de unos 200 ms y, cada vez que un trozo vence sin datos,
 * llama a @hook(user); si devuelve distinto de 0 la lectura falla (ML_IO_ERROR) y la operacion se corta. Lo usa el emparejamiento para
 * poder cancelar la espera del PIN sin reenviar la peticion. NULL lo quita. Es global: solo para una operacion a la vez, desde su tarea.
 */
void ML_SockIoSetWaitHook(int (*hook)(void *user), void *user);

/* 0.3.19: llama al gancho de espera, si hay uno, ignorando lo que devuelva. Para los bucles de espera que no son lecturas de un socket TCP (mDNS). */
void ML_SockIoPump(void);

#endif
