/*
 * Moonlight-Amiga
 * Copyright (C) 2026 Anubis (Enrique Ferrari Lorenzo)
 *
 * Este programa es software libre: puedes redistribuirlo y/o modificarlo
 * segun los terminos de la Licencia Publica General de GNU, version 3
 * (GNU GPL v3), publicada por la Free Software Foundation.
 * Se distribuye SIN NINGUNA GARANTIA, ni siquiera la de COMERCIALIZACION o
 * IDONEIDAD PARA UN FIN CONCRETO. Ver el fichero COPYING.
 *
 * Parte de este fichero deriva de ENet (unix.c / unix.h), licencia MIT:
 *   Copyright (c) 2002-2020 Lee Salzman
 * Permission is hereby granted, free of charge, to any person obtaining a
 * copy of this software and associated documentation files (the "Software"),
 * to deal in the Software without restriction, including without limitation
 * the rights to use, copy, modify, merge, publish, distribute, sublicense,
 * and/or sell copies of the Software, and to permit persons to whom the
 * Software is furnished to do so, subject to the following conditions:
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING
 * FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS
 * IN THE SOFTWARE.
 */
/*
 * enet/unix.h (Amiga) - sustituye al unix.h de ENet (cgutman/enet).
 *
 * enet.h hace `#include "enet/unix.h"` en todo lo que no es Windows. Con
 * -Icore/amiga delante de -I<enet>/include, esta cabecera gana y ENet no se
 * toca: el resto de ficheros de ENet (host.c, peer.c, protocol.c...) se
 * compilan tal cual. Lo que en ENet es unix.c lo hace src/plat/plat_enet.c.
 *
 * Los sockets son los de bsdsocket.library (Roadshow) a traves de
 * PlatformSockets.h. Solo IPv4. Amiga es big-endian: orden de red = nativo.
 */
#ifndef ML_ENET_UNIX_H
#define ML_ENET_UNIX_H

#include <stdlib.h>
#include "ml_alloc.h"      /* ENet reserva y libera desde varios procesos (0.1.142) */
#include "PlatformSockets.h"

/* Roadshow no tiene sendmsg con informacion de paquete (IP_PKTINFO): ENet usara
 * un solo buffer por envio (ENET_BUFFER_MAXIMUM no se define). */

typedef long ENetSocket;

#define ENET_SOCKET_NULL -1

/* Big-endian: el orden de red ya es el del procesador. */
#define ENET_HOST_TO_NET_16(value) (value)
#define ENET_HOST_TO_NET_32(value) (value)
#define ENET_NET_TO_HOST_16(value) (value)
#define ENET_NET_TO_HOST_32(value) (value)

typedef struct
{
    void * data;
    size_t dataLength;
} ENetBuffer;

#define ENET_CALLBACK

#define ENET_API extern

typedef fd_set ENetSocketSet;

#define ENET_SOCKETSET_EMPTY(sockset)          FD_ZERO (& (sockset))
#define ENET_SOCKETSET_ADD(sockset, socket)    FD_SET (socket, & (sockset))
#define ENET_SOCKETSET_REMOVE(sockset, socket) FD_CLR (socket, & (sockset))
#define ENET_SOCKETSET_CHECK(sockset, socket)  FD_ISSET (socket, & (sockset))

#endif /* ML_ENET_UNIX_H */
