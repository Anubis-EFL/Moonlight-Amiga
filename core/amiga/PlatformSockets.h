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
 * PlatformSockets.h (Amiga) - sustituye al PlatformSockets.h de
 * moonlight-common-c. Mismas funciones y nombres; detras esta
 * bsdsocket.library (Roadshow) sin reescribir ninguna funcion de red:
 * las llamadas de red son las de la biblioteca (socket, connect, send, recv,
 * WaitSelect...). Solo se adaptan los tipos y la espera (pollSockets sobre
 * WaitSelect).
 *
 * Solo IPv4 (Roadshow 1.8 no trae AF_INET6 en sus cabeceras). Hace falta
 * -I$(RS_INC), las cabeceras de Roadshow (netinclude).
 */
#ifndef ML_CORE_PLATFORM_SOCKETS_H
#define ML_CORE_PLATFORM_SOCKETS_H

#include "Platform.h"
#include <stdbool.h>

#include <sys/socket.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <arpa/inet.h>
#include <netdb.h>
#include <sys/filio.h>
#include <sys/ioctl.h>
#include <sys/errno.h>
#include <proto/bsdsocket.h>

/*
 * Roadshow no tiene AI_ADDRCONFIG (SimpleStun.c lo pone en getaddrinfo para
 * ignorar familias sin direccion local). Con 0 no se pide nada: solo hay IPv4.
 */
#ifndef AI_ADDRCONFIG
#define AI_ADDRCONFIG 0
#endif

/* ---- Tipos del nucleo ---------------------------------------------------------------- */

typedef long SOCKET;
typedef long SOCK_RET;
typedef socklen_t SOCKADDR_LEN;

#define INVALID_SOCKET (-1)
#define SOCKET_ERROR (-1)

#ifndef SHUT_RDWR
#define SHUT_RDWR 2
#endif

/* Roadshow no trae sockaddr_storage: una estructura de 128 bytes con la
 * misma cabecera que struct sockaddr (sa_len, sa_family) y alineada a 4. */
struct sockaddr_storage {
    unsigned char ss_len;
    unsigned char ss_family;
    unsigned char ss_pad[122];
    long ss_align;
};

/* poll(): no existe en Roadshow; pollSockets() lo emula con WaitSelect. */
struct pollfd {
    long fd;
    short events;
    short revents;
};
#define POLLIN     0x0001
#define POLLRDNORM 0x0040
#define POLLOUT    0x0004
#define POLLWRNORM 0x0100
#define POLLERR    0x0008

typedef struct sockaddr_in LC_SOCKADDR;
#define SET_FAMILY(addr, family) ((addr)->sin_family = (family))
#define SET_PORT(addr, port) ((addr)->sin_port = htons(port))

/* errno por hilo: la base de la biblioteca se comparte (plat_sock.c). */
long ML_SockGetErrno(void);
void ML_SockSetErrno(long err);
#define LastSocketError() ML_SockGetErrno()
#define SetLastSocketError(x) ML_SockSetErrno(x)
#define LastSocketFail() ((LastSocketError() != 0) ? LastSocketError() : -1)

#define URLSAFESTRING_LEN INET_ADDRSTRLEN
void addrToUrlSafeString(struct sockaddr_storage* addr, char* string, size_t stringLength);

#define SOCK_QOS_TYPE_BEST_EFFORT 0
#define SOCK_QOS_TYPE_AUDIO 1
#define SOCK_QOS_TYPE_VIDEO 2

SOCKET createSocket(int addressFamily, int socketType, int protocol, bool nonBlocking);
SOCKET connectTcpSocket(struct sockaddr_storage* dstaddr, SOCKADDR_LEN addrlen, unsigned short port, int timeoutSec);
/* 0.3.20 (solo Amiga): gancho que se llama cada ~100 ms mientras connectTcpSocket espera; si devuelve distinto de 0 la espera se corta. NULL lo quita. */
void setConnectWaitHook(int (*hook)(void *user), void *user);
int getLocalAddressByUdpConnect(const struct sockaddr_storage* targetAddr, SOCKADDR_LEN targetAddrLen, unsigned short targetPort,
                                struct sockaddr_storage* localAddr, SOCKADDR_LEN* localAddrLen);
int sendMtuSafe(SOCKET s, char* buffer, int size);
SOCKET bindUdpSocket(int addressFamily, struct sockaddr_storage* localAddr, SOCKADDR_LEN addrLen, int bufferSize, int socketQosType);
int enableNoDelay(SOCKET s);
int setSocketNonBlocking(SOCKET s, bool enabled);
int recvUdpSocket(SOCKET s, char* buffer, int size, bool useSelect,
                  struct sockaddr_storage* remoteAddr, SOCKADDR_LEN* addrLen);
void shutdownTcpSocket(SOCKET s);
int setNonFatalRecvTimeoutMs(SOCKET s, int timeoutMs);
void closeSocket(SOCKET s);
/* 0.1.313: aviso de cierre de un socket (plat_sock.c); no hace nada con Roadshow. Lo llama closeSocket y el cierre de ENet. */
void ML_SockNoteClose(SOCKET s);

/*
 * 0.3.4: las llamadas de red del programa que no son las del nucleo (ENet, HTTP, mDNS). Cada una es 1:1 la llamada de la biblioteca de sockets
 * (mismos argumentos, mismo resultado, errno por LastSocketError()), definidas en plat_sock.c. Existen para que NADIE fuera de plat_sock.c
 * llame a bsdsocket.library: es lo que permite que la red sea un plugin. Sin tipos de BSD en los argumentos
 * (direcciones como void *, conjuntos de descriptores como void *) para que la frontera no dependa de las cabeceras de una pila.
 */
int  ML_NetReady(void);                                   /* 1 si la pila esta abierta (antes: SocketBase != NULL) */
SOCKET ML_NetSocket(int type);                            /* AF_INET; type: SOCK_DGRAM o SOCK_STREAM; protocolo 0 */
int  ML_NetBind(SOCKET s, const void *addr, long len);
int  ML_NetGetSockName(SOCKET s, void *addr, SOCKADDR_LEN *len);
int  ML_NetListen(SOCKET s, int backlog);                 /* backlog < 0 = SOMAXCONN */
int  ML_NetNonBlock(SOCKET s, long on);                   /* IoctlSocket(FIONBIO) */
int  ML_NetSetOpt(SOCKET s, int level, int name, const void *val, long len);
int  ML_NetGetOpt(SOCKET s, int level, int name, void *val, SOCKADDR_LEN *len);
int  ML_NetConnect(SOCKET s, const void *addr, long len);
SOCKET ML_NetAccept(SOCKET s, void *addr, SOCKADDR_LEN *len);
int  ML_NetShutdown(SOCKET s, int how);
void ML_NetClose(SOCKET s);                               /* aviso de cierre antes y despues, como closeSocket pero sin el informe de red */
long ML_NetSendTo(SOCKET s, void *buf, long len, const void *to, long tolen);
long ML_NetRecvFrom(SOCKET s, void *buf, long len, void *from, SOCKADDR_LEN *fromlen);
long ML_NetRecv(SOCKET s, void *buf, long len);
long ML_NetSelect(long nfds, void *rd, void *wr, void *ex, unsigned long timeoutMs);   /* WaitSelect con plazo en ms y sin mascara de senales */
bool isPrivateNetworkAddress(struct sockaddr_storage* address);
bool isNat64SynthesizedAddress(struct sockaddr_storage* address);
int pollSockets(struct pollfd* pollFds, int pollFdsCount, int timeoutMs);
bool isSocketReadable(SOCKET s);

#define TCP_PORT_MASK 0xFFFF
#define TCP_PORT_FLAG_ALWAYS_TEST 0x10000
int resolveHostName(const char* host, int family, int tcpTestPort, struct sockaddr_storage* addr, SOCKADDR_LEN* addrLen);

void enterLowLatencyMode(void);
void exitLowLatencyMode(void);

int initializePlatformSockets(void);
void cleanupPlatformSockets(void);

#endif /* ML_CORE_PLATFORM_SOCKETS_H */
