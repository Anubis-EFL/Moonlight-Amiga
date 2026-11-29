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
 * plat_enet.c - parte dependiente del sistema de ENet (lo que en ENet es
 * unix.c) sobre bsdsocket.library (Roadshow) y la capa de plataforma.
 *
 * Mismas funciones y comportamiento que unix.c de ENet (cgutman/enet), con
 * estas diferencias, todas por lo que Roadshow no tiene:
 *   - Solo IPv4.
 *   - Un solo buffer por envio/recepcion (como el camino NO_MSGAPI de unix.c):
 *     si ENet pasa varios trozos se juntan en una copia en la pila.
 *   - Sin direccion local del paquete (IP_PKTINFO): no se rellena localAddress.
 *   - La espera (enet_socket_wait) usa pollSockets() de plat_sock.c, asi que
 *     PltInterruptThread() la corta igual que cualquier otra espera de red.
 *
 * Las llamadas de red (sendto, recvfrom, setsockopt...) son las de la
 * biblioteca.
 */
#include <exec/types.h>
#include <string.h>

#define ENET_BUILDING_LIB 1
#include "enet/enet.h"

#include "PlatformThreads.h"
#include "plat_internal.h"

/* Tamano maximo de un datagrama de ENet (ENET_PROTOCOL_MAXIMUM_MTU) */
#define ENET_SEND_COPY_MAX 4096

/* Tiempo (forma de struct timeval de BSD, como en plat_sock.c) */
struct MLEnetTimeVal {
    ULONG sec;
    ULONG usec;
};

static enet_uint32 timeBase = 0;

/*
 * 0.3.1: la despedida de ENet debe poder salir aunque la pila se haya quedado sin buffers.
 * Con un flujo mayor que lo que el enlace deja pasar, sendto() da ENOBUFS (55): en las pilas BSD es una falta pasajera de
 * memoria de red (como EWOULDBLOCK), no un fallo del socket. El ENet original (unix.c) lo trata como fatal; en el stream
 * se deja igual (el corte es el del nucleo, como en Qt). Solo durante la parada (ML_EnetGoodbye(1), lo pone session.c
 * con ML_STOPBUDGET activo) se devuelve 0 y ENet reintenta la despedida dentro de su espera de 2 s en vez de rendirse al
 * primer intento (gracefullyDisconnectEnetPeer: "Failed to receive ENet peer disconnection acknowledgement: 55").
 * Revertir: SetEnv ML_STOPBUDGET 0 (el interruptor de toda la parada), o quitar EnetGoodbye y el case ENOBUFS.
 */
#ifndef ENOBUFS
#define ENOBUFS 55
#endif
static volatile int EnetGoodbye;
static volatile unsigned long EnetGoodbyeRetries;

void
ML_EnetGoodbye (int on)
{
    if (on)
      EnetGoodbyeRetries = 0;
    EnetGoodbye = on ? 1 : 0;
}

unsigned long
ML_EnetGoodbyeRetries (void)
{
    return EnetGoodbyeRetries;
}

/* ---- Arranque y tiempo ---------------------------------------------------------------------- */

int
enet_initialize (void)
{
    /* Los sockets los abre initializePlatformSockets(); aqui solo se comprueba */
    return ML_NetReady () ? 0 : -1;
}

void
enet_deinitialize (void)
{
}

enet_uint32
enet_host_random_seed (void)
{
    uint64_t us = PltGetMicroseconds ();

    return (enet_uint32) (us ^ (us >> 20));
}

enet_uint32
enet_time_get (void)
{
    return (enet_uint32) PltGetMillis () - timeBase;
}

void
enet_time_set (enet_uint32 newTimeBase)
{
    timeBase = (enet_uint32) PltGetMillis () - newTimeBase;
}

/* ---- Direcciones (IPv4) --------------------------------------------------------------------- */

int
enet_address_equal (ENetAddress * address1, ENetAddress * address2)
{
    struct sockaddr_in *sin1, *sin2;

    if (address1 -> address.ss_family != AF_INET || address2 -> address.ss_family != AF_INET)
      return 0;

    sin1 = (struct sockaddr_in *) & address1 -> address;
    sin2 = (struct sockaddr_in *) & address2 -> address;
    return sin1 -> sin_port == sin2 -> sin_port &&
        sin1 -> sin_addr.s_addr == sin2 -> sin_addr.s_addr;
}

int
enet_address_wildcard (const ENetAddress * address)
{
    struct sockaddr_in *sin = (struct sockaddr_in *) & address -> address;

    if (address -> address.ss_family != AF_INET)
      return 0;
    return sin -> sin_addr.s_addr == INADDR_ANY;
}

int
enet_address_set_port (ENetAddress * address, enet_uint16 port)
{
    struct sockaddr_in *sin = (struct sockaddr_in *) & address -> address;

    if (address -> address.ss_family != AF_INET)
      return -1;
    sin -> sin_port = ENET_HOST_TO_NET_16 (port);
    return 0;
}

int
enet_address_set_address (ENetAddress * address, struct sockaddr * addr, socklen_t addrlen)
{
    if (addrlen > sizeof (struct sockaddr_storage))
      return -1;

    memcpy (& address -> address, addr, addrlen);
    address -> addressLength = addrlen;
    return 0;
}

int
enet_address_set_host (ENetAddress * address, const char * name)
{
    struct sockaddr_storage resolved;
    SOCKADDR_LEN resolvedLen = 0;

    if (resolveHostName (name, AF_INET, 0, & resolved, & resolvedLen) != 0)
      return -1;

    memcpy (& address -> address, & resolved, resolvedLen);
    address -> addressLength = resolvedLen;
    return 0;
}

/* ---- Sockets -------------------------------------------------------------------------------- */

ENetSocket
enet_socket_create (int af, ENetSocketType type)
{
    /* Solo IPv4; si el nucleo pide otra familia se cae a IPv4 igualmente */
    return ML_NetSocket (type == ENET_SOCKET_TYPE_DATAGRAM ? SOCK_DGRAM : SOCK_STREAM);
}

int
enet_socket_bind (ENetSocket socket, const ENetAddress * address)
{
    return ML_NetBind (socket, & address -> address, address -> addressLength);
}

int
enet_socket_get_address (ENetSocket socket, ENetAddress * address)
{
    address -> addressLength = sizeof (address -> address);

    if (ML_NetGetSockName (socket, & address -> address, & address -> addressLength) == -1)
      return -1;
    return 0;
}

int
enet_socket_listen (ENetSocket socket, int backlog)
{
    return ML_NetListen (socket, backlog);
}

int
enet_socket_set_option (ENetSocket socket, ENetSocketOption option, int value)
{
    long result = -1;
    LONG v = value;

    switch (option)
    {
        case ENET_SOCKOPT_NONBLOCK:
            result = ML_NetNonBlock (socket, v);
            break;

        case ENET_SOCKOPT_REUSEADDR:
            result = ML_NetSetOpt (socket, SOL_SOCKET, SO_REUSEADDR, & v, sizeof (v));
            break;

        case ENET_SOCKOPT_RCVBUF:
            result = ML_NetSetOpt (socket, SOL_SOCKET, SO_RCVBUF, & v, sizeof (v));
            break;

        case ENET_SOCKOPT_SNDBUF:
            result = ML_NetSetOpt (socket, SOL_SOCKET, SO_SNDBUF, & v, sizeof (v));
            break;

        case ENET_SOCKOPT_RCVTIMEO:
        {
            struct MLEnetTimeVal tv;
            tv.sec = (ULONG) (value / 1000);
            tv.usec = (ULONG) ((value % 1000) * 1000);
            result = ML_NetSetOpt (socket, SOL_SOCKET, SO_RCVTIMEO, & tv, sizeof (tv));
            break;
        }

        case ENET_SOCKOPT_SNDTIMEO:
        {
            struct MLEnetTimeVal tv;
            tv.sec = (ULONG) (value / 1000);
            tv.usec = (ULONG) ((value % 1000) * 1000);
            result = ML_NetSetOpt (socket, SOL_SOCKET, SO_SNDTIMEO, & tv, sizeof (tv));
            break;
        }

        case ENET_SOCKOPT_NODELAY:
            result = ML_NetSetOpt (socket, IPPROTO_TCP, TCP_NODELAY, & v, sizeof (v));
            break;

        case ENET_SOCKOPT_QOS:
            /* DSCP Expedited Forwarding + ECT(1), como unix.c (IPv4) */
            v = value ? (46 << 2 | 0x01) : 0;
            result = ML_NetSetOpt (socket, IPPROTO_IP, IP_TOS, & v, sizeof (v));
            break;

        case ENET_SOCKOPT_TTL:
            result = ML_NetSetOpt (socket, IPPROTO_IP, IP_TTL, & v, sizeof (v));
            break;

        default:
            break;
    }
    return result == -1 ? -1 : 0;
}

int
enet_socket_get_option (ENetSocket socket, ENetSocketOption option, int * value)
{
    long result = -1;
    LONG v = 0;
    socklen_t len = sizeof (v);

    switch (option)
    {
        case ENET_SOCKOPT_ERROR:
            result = ML_NetGetOpt (socket, SOL_SOCKET, SO_ERROR, & v, & len);
            break;

        case ENET_SOCKOPT_TTL:
            result = ML_NetGetOpt (socket, IPPROTO_IP, IP_TTL, & v, & len);
            break;

        default:
            break;
    }
    * value = (int) v;
    return result == -1 ? -1 : 0;
}

int
enet_socket_connect (ENetSocket socket, const ENetAddress * address)
{
    long result;

    result = ML_NetConnect (socket, & address -> address, address -> addressLength);
    if (result == -1 && LastSocketError () == EINPROGRESS)
      return 0;

    return (int) result;
}

ENetSocket
enet_socket_accept (ENetSocket socket, ENetAddress * address)
{
    long result;

    if (address != NULL)
      address -> addressLength = sizeof (address -> address);

    result = ML_NetAccept (socket,
                           address != NULL ? (void *) & address -> address : NULL,
                           address != NULL ? & address -> addressLength : NULL);

    if (result == -1)
      return ENET_SOCKET_NULL;

    return result;
}

int
enet_socket_shutdown (ENetSocket socket, ENetSocketShutdown how)
{
    return ML_NetShutdown (socket, (int) how);
}

void
enet_socket_destroy (ENetSocket socket)
{
    if (socket != -1) {
      ML_NetClose (socket);              /* 0.3.4: avisa del cierre antes y despues (0.1.313) y cierra */
    }
}

int
enet_socket_send (ENetSocket socket,
                  const ENetAddress * peerAddress,
                  const ENetAddress * localAddress,
                  const ENetBuffer * buffers,
                  size_t bufferCount)
{
    unsigned char copy [ENET_SEND_COPY_MAX];
    void * sendBuffer;
    size_t sendLength, i;
    long sentLength;


    if (bufferCount > 1)
    {
        sendLength = 0;
        for (i = 0; i < bufferCount; i++)
        {
            if (sendLength + buffers[i].dataLength > sizeof (copy))
              return -1;
            memcpy (& copy[sendLength], buffers[i].data, buffers[i].dataLength);
            sendLength += buffers[i].dataLength;
        }
        sendBuffer = copy;
    }
    else
    {
        sendBuffer = buffers[0].data;
        sendLength = buffers[0].dataLength;
    }

    sentLength = ML_NetSendTo (socket, sendBuffer, (long) sendLength,
        & peerAddress -> address, (long) peerAddress -> addressLength);

    if (sentLength == -1)
    {
        switch (LastSocketError ())
        {
        case EWOULDBLOCK:
            return 0;

        /* 0.3.1: sin buffers de red durante la despedida: se reintenta (ver ML_EnetGoodbye arriba) */
        case ENOBUFS:
            if (EnetGoodbye)
            {
                EnetGoodbyeRetries++;
                return 0;
            }
            return -1;

        /* Condiciones que pueden ser pasajeras (corte de red): se ignoran y
         * que decida el tiempo de espera de ENet, igual que unix.c */
        case EADDRNOTAVAIL:
        case ENETDOWN:
        case ENETUNREACH:
        case EHOSTDOWN:
        case EHOSTUNREACH:
            return 0;

        default:
            return -1;
        }
    }

    return (int) sentLength;
}

int
enet_socket_receive (ENetSocket socket,
                     ENetAddress * peerAddress,
                     ENetAddress * localAddress,
                     ENetBuffer * buffers,
                     size_t bufferCount)
{
    long recvLength;


    peerAddress -> addressLength = sizeof (peerAddress -> address);
    recvLength = ML_NetRecvFrom (socket, buffers[0].data, (long) buffers[0].dataLength,
        & peerAddress -> address, & peerAddress -> addressLength);

    if (recvLength == -1)
    {
       if (LastSocketError () == EWOULDBLOCK)
         return 0;

       return -1;
    }

    return (int) recvLength;
}

int
enet_socketset_select (ENetSocket maxSocket, ENetSocketSet * readSet, ENetSocketSet * writeSet, enet_uint32 timeout)
{
    return (int) ML_NetSelect ((long) maxSocket + 1, readSet, writeSet, NULL, (unsigned long) timeout);
}

/*
 * Espera a que el socket pueda leer/escribir. Como en unix.c, si el que
 * espera pidio ENET_SOCKET_WAIT_INTERRUPT y la espera se interrumpe, se
 * devuelve 0 con condition = INTERRUPT. Aqui "interrumpida" es
 * PltInterruptThread() (pollSockets devuelve -1 con EINTR).
 */
int
enet_socket_wait (ENetSocket socket, enet_uint32 * condition, enet_uint32 timeout)
{
    struct pollfd pfd;
    int count;

    pfd.fd = socket;
    pfd.events = 0;
    pfd.revents = 0;

    if (* condition & ENET_SOCKET_WAIT_SEND)
      pfd.events |= POLLOUT;

    if (* condition & ENET_SOCKET_WAIT_RECEIVE)
      pfd.events |= POLLIN;

    count = pollSockets (& pfd, 1, (int) timeout);

    if (count < 0)
    {
        if (LastSocketError () == EINTR && * condition & ENET_SOCKET_WAIT_INTERRUPT)
        {
            * condition = ENET_SOCKET_WAIT_INTERRUPT;

            return 0;
        }

        return -1;
    }

    * condition = ENET_SOCKET_WAIT_NONE;

    if (count == 0)
      return 0;

    if (pfd.revents & POLLWRNORM)
      * condition |= ENET_SOCKET_WAIT_SEND;

    if (pfd.revents & POLLRDNORM)
      * condition |= ENET_SOCKET_WAIT_RECEIVE;

    return 0;
}
