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
 * plat_sock.c - sockets del nucleo sobre bsdsocket.library (Roadshow).
 *
 * Sustituye al PlatformSockets.c de moonlight-common-c. Mantiene los mismos
 * nombres y la misma logica; las llamadas de red (socket, connect, send,
 * recvfrom, WaitSelect...) son las de la biblioteca, no se reescribe nada de
 * red (regla 12). Lo propio de esta capa es:
 *
 *  - UNA sola base de biblioteca abierta, compartida por todos los hilos
 *    (SBTC_CAN_SHARE_LIBRARY_BASES). Los hilos del nucleo son procesos
 *    distintos y sin esto cada uno tendria que abrir la suya.
 *  - errno por hilo, mediante el gancho SBTC_ERROR_HOOK: al compartir la base
 *    la biblioteca no puede guardar un errno por tarea y nos avisa a nosotros.
 *  - pollSockets() emulado con WaitSelect(), que ademas despierta con la
 *    senal de interrupcion del hilo (PltInterruptThread).
 *  - Solo IPv4 (Roadshow 1.8 no trae AF_INET6 en sus cabeceras).
 *  - 0.1.315: pilas que no son Roadshow (Miami, AmiTCP). Todo su codigo esta en el
 *    bloque del final del fichero. Con Roadshow OtherErrno y SplitMode quedan en FALSE
 *    y el resto del fichero es el de la 0.1.294 (la ultima que el usuario probo con
 *    Roadshow) con una guarda de una linea donde hace falta.
 *
 */
#include <exec/types.h>
#include <exec/execbase.h>
#include <exec/libraries.h>
#include <exec/semaphores.h>
#include <exec/lists.h>
#include <exec/nodes.h>
#include <utility/hooks.h>
#include <utility/tagitem.h>
#include <proto/exec.h>
#include <string.h>

#include "../../core/amiga/PlatformSockets.h"
#include "../../core/amiga/PlatformThreads.h"
#include <libraries/bsdsocket.h>
#include "plat_internal.h"

#define UDP_RECV_POLL_TIMEOUT_MS 100
#define TEST_PORT_TIMEOUT_SEC 3
#define TCPv4_MSS 536                 /* RFC 879: tamano maximo de segmento minimo */
#define RCV_BUFFER_SIZE_MIN  32767
#define RCV_BUFFER_SIZE_STEP 16384

struct Library *SocketBase = NULL;

/* Tiempo para WaitSelect (misma forma que struct timeval de BSD). */
struct MLTimeVal {
    ULONG sec;
    ULONG usec;
};

/*
 * 0.1.315: soporte de pilas que no son Roadshow; definido en el bloque del final del fichero.
 *   OtherErrno  el errno no va por el gancho de Roadshow (variable comun o Errno() de la biblioteca).
 *   SplitMode   cada hilo duerme con su propia base (Miami, AmiTCP).
 * Con Roadshow los dos valen siempre FALSE.
 */
static BOOL OtherErrno;
static BOOL SplitMode;
static BOOL TraceFileMade, WatchFileMade;   /* 0.2.3 (TEMPORAL): una segunda activacion no vacia MLSplit.log ni MLWatch.log */
static BOOL DiagT0Set;
static ULONG DiagT0;     /* 0.2.2 (TEMPORAL, diagnostico): PltGetMillis() al entrar en MiamiInit; las lineas nuevas llevan los ms desde ahi */
#define DIAGMS() ((unsigned long)((ULONG)PltGetMillis() - DiagT0))
static void SplitTrace(const char *format, ...);   /* 0.2.2: declaradas aqui para cleanupPlatformSockets */
static void SplitTraceFlush(void);
static int  MiamiInit(void);
static void MiamiOpenDiag(void);
static void MiamiCleanup(void);
static long MiamiGetErrno(void);
static void MiamiSetErrno(long err);
static LONG SplitWaitSelect(long nfds, fd_set *rd, fd_set *wr, fd_set *ex, struct __timeval *tv, ULONG *sigp);
static ULONG SplitTk5ms, SplitTk20ms;          /* 0.1.328: 5 ms y 20 ms en ciclos del reloj E */
static void SplitNoteRecv(ULONG us);          /* 0.1.327: tiempos por hilo (SplitMode) */
static void SplitEvent(UWORD code, LONG arg);   /* 0.1.320: anillo de eventos por hilo (SplitMode) */
/* 0.2.4: lectura de UDP con plazo sobre la base propia del hilo (solo SplitMode, ver el bloque del final) */
static BOOL SplitRecvOn;                        /* TRUE salvo que exista la variable ML_SPLITRECV con valor 0 */
static BOOL SplitRecvSetup(SOCKET s, int timeoutMs);
static int  SplitRecvDirect(SOCKET s, char *buffer, int size, struct sockaddr_storage *remoteAddr, SOCKADDR_LEN *addrLen, BOOL *handled);

/*
 * 0.3.3 (paso 2): los puntos donde una pila distinta de Roadshow hace algo diferente, reunidos en una tabla.
 * Hasta la 0.3.2 cada funcion de abajo miraba SplitMode y OtherErrno; ahora mira si el gancho existe. Con Roadshow la tabla esta
 * vacia (todo NULL / FALSE) y cada funcion hace exactamente lo de antes. MiamiInit la rellena (SetNetHooks) y MiamiCleanup la vacia.
 * Es la frontera que el paso 3 convertira en dos plugins: lo comun (las funciones del nucleo) no nombra nada del bloque del final.
 *   GetErrno/SetErrno  el errno no va por el gancho de Roadshow (antes OtherErrno)
 *   NoteClose          avisa antes y despues de CloseSocket (copias guardadas de ese descriptor)
 *   RecvTimeout        plazo de lectura propio del hilo (0.2.4); devuelve 0 si lo dejo preparado, -1 si no
 *   Sleep              WaitSelect que duerme con la base del hilo (se usa solo con plazo distinto de 0)
 *   Event/NoteRecv     diagnostico por hilo
 *   RecvDirect         recvfrom con la base del hilo; *handled = FALSE si no lo tiene preparado
 *   NoStats            GetNetworkStatistics y compania son solo de Roadshow
 */
struct MLNetHooks {
    long (*GetErrno)(void);
    void (*SetErrno)(long err);
    void (*NoteClose)(SOCKET s);
    int  (*RecvTimeout)(SOCKET s, int timeoutMs);
    LONG (*Sleep)(long nfds, fd_set *rd, fd_set *wr, fd_set *ex, struct __timeval *tv, ULONG *sigp);
    void (*Event)(UWORD code, LONG arg);
    void (*NoteRecv)(ULONG ticks);
    int  (*RecvDirect)(SOCKET s, char *buffer, int size, struct sockaddr_storage *remoteAddr, SOCKADDR_LEN *addrLen, BOOL *handled);
    BOOL NoStats;
};
static struct MLNetHooks Net;           /* todo a cero = Roadshow */

static int SplitSetRecvTimeout(SOCKET s, int timeoutMs)
{
    /* 0.2.4: si el hilo que llama (VideoRecv, AudioRecv) consigue su copia del socket con plazo en su propia base, el nucleo lee con
     * una sola llamada por paquete, como con Roadshow; si algo falla se devuelve -1 y sigue el camino de antes */
    if (SplitRecvOn && SplitRecvSetup(s, timeoutMs))
        return 0;
    return -1;
}

/* Los ganchos de la pila que duerme con una base por hilo (Miami, AmiTCP). Los llama MiamiInit al encender SplitMode. */
static void SetNetHooks(void)
{
    Net.NoteClose = ML_SockNoteClose;
    Net.RecvTimeout = SplitSetRecvTimeout;
    Net.Sleep = SplitWaitSelect;
    Net.Event = SplitEvent;
    Net.NoteRecv = SplitNoteRecv;
    Net.RecvDirect = SplitRecvDirect;
    Net.NoStats = TRUE;
}

static void ClearNetHooks(void)
{
    Net.NoteClose = NULL;
    Net.RecvTimeout = NULL;
    Net.Sleep = NULL;
    Net.Event = NULL;
    Net.NoteRecv = NULL;
    Net.RecvDirect = NULL;
    Net.NoStats = FALSE;
}

/* ---- errno por hilo ---------------------------------------------------------------------- */

#define ERRNO_SLOTS 64

struct ErrnoSlot {
    struct Task *task;
    long err;
};

static struct ErrnoSlot ErrnoTable[ERRNO_SLOTS];
static struct SignalSemaphore ErrnoLock;
static long ErrnoNext;                 /* turno para reutilizar casillas cuando esta llena */

/* Casilla de la tarea que llama; la crea si no existe. Con ErrnoLock tomado. */
static struct ErrnoSlot *FindSlot(struct Task *me)
{
    long i;

    for (i = 0; i < ERRNO_SLOTS; i++)
        if (ErrnoTable[i].task == me)
            return &ErrnoTable[i];
    for (i = 0; i < ERRNO_SLOTS; i++) {
        if (ErrnoTable[i].task == NULL) {
            ErrnoTable[i].task = me;
            ErrnoTable[i].err = 0;
            return &ErrnoTable[i];
        }
    }
    /* Llena (tareas muertas sin limpiar): se reutiliza por turno. */
    i = ErrnoNext;
    ErrnoNext = (ErrnoNext + 1) % ERRNO_SLOTS;
    ErrnoTable[i].task = me;
    ErrnoTable[i].err = 0;
    return &ErrnoTable[i];
}

long ML_SockGetErrno(void)
{
    struct ErrnoSlot *s;
    long e;

    if (Net.GetErrno)
        return Net.GetErrno();
    ObtainSemaphore(&ErrnoLock);
    s = FindSlot(FindTask(NULL));
    e = s->err;
    ReleaseSemaphore(&ErrnoLock);
    return e;
}

void ML_SockSetErrno(long err)
{
    struct ErrnoSlot *s;

    if (Net.SetErrno) {
        Net.SetErrno(err);
        return;
    }
    ObtainSemaphore(&ErrnoLock);
    s = FindSlot(FindTask(NULL));
    s->err = err;
    ReleaseSemaphore(&ErrnoLock);
}

/* Gancho que Roadshow llama cuando una operacion falla (en la tarea que llamo). */
static struct Hook ErrorHook;

static ULONG ErrorHookEntry(__reg("a0") struct Hook *hook, __reg("a2") APTR object, __reg("a1") struct ErrorHookMsg *msg)
{
    if (msg != NULL && msg->ehm_Action == EHMA_Set_errno)
        ML_SockSetErrno(msg->ehm_Code);
    return 0;
}

/* ---- Arranque y cierre ------------------------------------------------------------------- */

int initializePlatformSockets(void)
{
    struct TagItem tags[3];

    InitSemaphore(&ErrnoLock);

    SocketBase = OpenLibrary("bsdsocket.library", 4);
    if (SocketBase == NULL) {
        Limelog("No se pudo abrir bsdsocket.library (pila TCP/IP parada?)\n");
        MiamiOpenDiag();
        return -1;
    }
    SplitTrace("0.2.3 initializePlatformSockets: base abierta %08lx, a los %lu ms", (unsigned long)SocketBase, DIAGMS());

    ErrorHook.h_Entry = (HOOKFUNC)ErrorHookEntry;
    ErrorHook.h_SubEntry = NULL;
    ErrorHook.h_Data = NULL;

    tags[0].ti_Tag = SBTM_SETVAL(SBTC_CAN_SHARE_LIBRARY_BASES);
    tags[0].ti_Data = TRUE;
    tags[1].ti_Tag = SBTM_SETVAL(SBTC_ERROR_HOOK);
    tags[1].ti_Data = (ULONG)&ErrorHook;
    tags[2].ti_Tag = TAG_END;
    tags[2].ti_Data = 0;

    {
        LONG tr = SocketBaseTagList(tags);

        /* 0.2.3 (TEMPORAL, diagnostico): resultado de la llamada de etiquetas; solo deja linea si la traza ya existe (segunda apertura). */
        SplitTrace("0.2.3 initializePlatformSockets: etiquetas compartir+gancho %s (%ld), a los %lu ms",
                   tr == 0 ? "ACEPTADAS" : "rechazadas", (long)tr, DIAGMS());
        SplitTraceFlush();
        if (tr != 0)
            return MiamiInit();     /* 0.1.315: la pila no es Roadshow (antes: "hace falta Roadshow" y -1) */
    }
    return 0;
}

void cleanupPlatformSockets(void)
{
    SplitTrace("0.2.3 cleanupPlatformSockets: entra (SplitMode %ld), a los %lu ms", (long)SplitMode, DIAGMS());
    SplitTraceFlush();
    if (SplitMode) {
        SplitTrace("0.2.2 cleanupPlatformSockets: llamado con SplitMode activo, a los %lu ms", DIAGMS());
        SplitTraceFlush();
        MiamiCleanup();
    }
    if (SocketBase != NULL) {
        CloseLibrary(SocketBase);
        SocketBase = NULL;
    }
}

/* ---- Funciones del nucleo ---------------------------------------------------------------- */

void addrToUrlSafeString(struct sockaddr_storage *addr, char *string, size_t stringLength)
{
    struct sockaddr_in *sin = (struct sockaddr_in *)addr;
    unsigned long a = sin->sin_addr.s_addr;
    char tmp[INET_ADDRSTRLEN];
    int n = 0;
    int i;

    /* IPv4 a mano (big-endian: el primer byte es el mas alto) */
    for (i = 3; i >= 0; i--) {
        unsigned long b = (a >> (i * 8)) & 0xFF;
        if (b >= 100) tmp[n++] = (char)('0' + b / 100);
        if (b >= 10)  tmp[n++] = (char)('0' + (b / 10) % 10);
        tmp[n++] = (char)('0' + b % 10);
        if (i > 0) tmp[n++] = '.';
    }
    tmp[n] = 0;
    PltSafeStrcpy(string, stringLength, tmp);
}

int setSocketNonBlocking(SOCKET s, bool enabled)
{
    LONG val = enabled ? 1 : 0;
    return (int)IoctlSocket((LONG)s, FIONBIO, &val);
}

SOCKET createSocket(int addressFamily, int socketType, int protocol, bool nonBlocking)
{
    SOCKET s = socket(addressFamily, socketType, protocol);

    if (s == INVALID_SOCKET) {
        Limelog("socket() failed: %ld\n", LastSocketError());
        return INVALID_SOCKET;
    }
    if (nonBlocking)
        setSocketNonBlocking(s, true);
    return s;
}

int enableNoDelay(SOCKET s)
{
    LONG val = 1;
    int err = (int)setsockopt((LONG)s, IPPROTO_TCP, TCP_NODELAY, &val, sizeof(val));
    if (err == SOCKET_ERROR)
        Limelog("setsockopt(TCP_NODELAY) failed: %ld\n", LastSocketError());
    return err;
}

/* ---- 0.3.4: llamadas de red del programa fuera de plat_sock.c (ver PlatformSockets.h) -------------------------------
 * Pasarela 1:1: cada una hace exactamente la llamada que antes escribia el llamante (plat_enet.c, mlsockio.c, discover.c). */

int ML_NetReady(void)
{
    return SocketBase != NULL;
}

SOCKET ML_NetSocket(int type)
{
    return socket(AF_INET, type, 0);
}

int ML_NetBind(SOCKET s, const void *addr, long len)
{
    return (int)bind((LONG)s, (struct sockaddr *)addr, (LONG)len);
}

int ML_NetGetSockName(SOCKET s, void *addr, SOCKADDR_LEN *len)
{
    return (int)getsockname((LONG)s, (struct sockaddr *)addr, len);
}

int ML_NetListen(SOCKET s, int backlog)
{
    return (int)listen((LONG)s, backlog < 0 ? SOMAXCONN : backlog);
}

int ML_NetNonBlock(SOCKET s, long on)
{
    LONG v = (LONG)on;

    return (int)IoctlSocket((LONG)s, FIONBIO, &v);
}

int ML_NetSetOpt(SOCKET s, int level, int name, const void *val, long len)
{
    return (int)setsockopt((LONG)s, level, name, (void *)val, (LONG)len);
}

int ML_NetGetOpt(SOCKET s, int level, int name, void *val, SOCKADDR_LEN *len)
{
    return (int)getsockopt((LONG)s, level, name, val, len);
}

int ML_NetConnect(SOCKET s, const void *addr, long len)
{
    return (int)connect((LONG)s, (struct sockaddr *)addr, (LONG)len);
}

SOCKET ML_NetAccept(SOCKET s, void *addr, SOCKADDR_LEN *len)
{
    return (SOCKET)accept((LONG)s, (struct sockaddr *)addr, len);
}

int ML_NetShutdown(SOCKET s, int how)
{
    return (int)shutdown((LONG)s, (LONG)how);
}

void ML_NetClose(SOCKET s)
{
    ML_SockNoteClose(s);         /* 0.1.313: no hace nada fuera de SplitMode */
    CloseSocket((LONG)s);
    ML_SockNoteClose(s);
}

long ML_NetSendTo(SOCKET s, void *buf, long len, const void *to, long tolen)
{
    return (long)sendto((LONG)s, buf, (LONG)len, 0, (struct sockaddr *)to, (LONG)tolen);
}

long ML_NetRecvFrom(SOCKET s, void *buf, long len, void *from, SOCKADDR_LEN *fromlen)
{
    return (long)recvfrom((LONG)s, buf, (LONG)len, 0, (struct sockaddr *)from, fromlen);
}

long ML_NetRecv(SOCKET s, void *buf, long len)
{
    return (long)recv((LONG)s, buf, (LONG)len, 0);
}

long ML_NetSelect(long nfds, void *rd, void *wr, void *ex, unsigned long timeoutMs)
{
    struct MLTimeVal tv;

    tv.sec = (ULONG)(timeoutMs / 1000);
    tv.usec = (ULONG)((timeoutMs % 1000) * 1000);
    return (long)WaitSelect(nfds, (fd_set *)rd, (fd_set *)wr, (fd_set *)ex, (struct __timeval *)&tv, NULL);
}

/* ---- diagnostico: contadores de Roadshow durante el flujo de video ---------------------------
 * bsdsocket.doc: GetNetworkStatistics (NETSTATUS_udp: udps_fullsock = "not delivered, input
 * socket full") y QueryInterfaceTagList (IFQ_*: lo que cuenta el driver SANA-II). Solo se mira:
 * se toma una foto al abrir el socket de video y otra al cerrarlo, y se escribe la diferencia. */

#define NS_MAXIF 4

struct MLUdpStat {                   /* struct udpstat de bsdsocket.doc (version 1) */
    ULONG ipackets, hdrops, badsum, badlen, noport, noportbcast, fullsock, pcbcachemiss, opackets;
};

struct MLIfSnap {
    char  name[16];
    ULONG rx, badData, overruns, unknownTypes;
    LONG  inDrops, inErrors, ipDrops, numRead, maxRead, pendRead;
    SBQUAD_T bytesIn;
    LONG  bps, mtu, hwType;          /* 0.3.6: lo que declara el driver (0 = no lo dio); solo se lee y se registra */
};

struct MLNetSnap {
    BOOL  haveUdp, haveIf;
    struct MLUdpStat udp;
    LONG  nif;
    struct MLIfSnap ifs[NS_MAXIF];
};

static struct MLNetSnap NetStart;
static SOCKET NetSock = INVALID_SOCKET;     /* socket de video al que corresponde NetStart */

static void net_snap(struct MLNetSnap *n)
{
    struct List *list;
    struct Node *nd;

    memset(n, 0, sizeof(*n));
    if (Net.NoStats)            /* 0.1.321: GetNetworkStatistics/ObtainInterfaceList/QueryInterfaceTags son solo de Roadshow (no estan en los SDK de Miami ni AmiTCP) */
        return;
    n->haveUdp = (GetNetworkStatistics(NETSTATUS_udp, 1, &n->udp, sizeof(n->udp)) > 0);
    list = ObtainInterfaceList();
    if (list == NULL)
        return;
    n->haveIf = TRUE;
    for (nd = list->lh_Head; nd->ln_Succ != NULL && n->nif < NS_MAXIF; nd = nd->ln_Succ) {
        struct MLIfSnap *f = &n->ifs[n->nif];

        strncpy(f->name, nd->ln_Name, sizeof(f->name) - 1);
        QueryInterfaceTags(nd->ln_Name,
            IFQ_PacketsReceived, &f->rx,
            IFQ_BadData, &f->badData,
            IFQ_Overruns, &f->overruns,
            IFQ_UnknownTypes, &f->unknownTypes,
            IFQ_InputDrops, &f->inDrops,
            IFQ_InputErrors, &f->inErrors,
            IFQ_IPDrops, &f->ipDrops,
            IFQ_NumReadRequests, &f->numRead,
            IFQ_MaxReadRequests, &f->maxRead,
            IFQ_NumReadRequestsPending, &f->pendRead,
            IFQ_GetBytesIn, &f->bytesIn,
            IFQ_BPS, &f->bps,
            IFQ_MTU, &f->mtu,
            IFQ_HardwareType, &f->hwType,
            TAG_DONE);
        n->nif++;
    }
    ReleaseInterfaceList(list);
}

static void net_report(void)
{
    struct MLNetSnap end;
    LONG i, j;

    if (Net.NoStats)            /* 0.1.321: ver net_snap */
        return;
    net_snap(&end);
    if (end.haveUdp && NetStart.haveUdp)
        Limelog("Red durante el video, UDP: recibidos %lu, no entregados por socket lleno %lu, "
                "sin puerto %lu, cortos %lu, longitud mala %lu\n",
                (unsigned long)(end.udp.ipackets - NetStart.udp.ipackets),
                (unsigned long)(end.udp.fullsock - NetStart.udp.fullsock),
                (unsigned long)(end.udp.noport - NetStart.udp.noport),
                (unsigned long)(end.udp.hdrops - NetStart.udp.hdrops),
                (unsigned long)(end.udp.badlen - NetStart.udp.badlen));
    else
        Limelog("Red durante el video: GetNetworkStatistics(NETSTATUS_udp) no disponible\n");
    if (!end.haveIf || !NetStart.haveIf) {
        Limelog("Red durante el video: ObtainInterfaceList no disponible\n");
        return;
    }
    for (i = 0; i < end.nif; i++) {
        struct MLIfSnap *e = &end.ifs[i], *b = NULL;

        for (j = 0; j < NetStart.nif; j++)
            if (strcmp(NetStart.ifs[j].name, e->name) == 0)
                b = &NetStart.ifs[j];
        if (b == NULL)
            continue;
        Limelog("Red durante el video, interfaz %s: paquetes %lu, bytes %lu, baddata %lu, overruns %lu, "
                "tipo desconocido %lu\n", e->name,
                (unsigned long)(e->rx - b->rx),
                (unsigned long)(e->bytesIn.sbq_Low - b->bytesIn.sbq_Low),
                (unsigned long)(e->badData - b->badData),
                (unsigned long)(e->overruns - b->overruns),
                (unsigned long)(e->unknownTypes - b->unknownTypes));
        Limelog("Red durante el video, interfaz %s: velocidad declarada por el driver %ld bit/s (%ld Mbit/s), MTU %ld, "
                "tipo SANA-II %ld (1 = Ethernet; 0 = el driver no lo dio)\n", e->name,
                (long)e->bps, (long)(e->bps / 1000000L), (long)e->mtu, (long)e->hwType);
        Limelog("Red durante el video, interfaz %s: descartados al recibir %ld, errores al recibir %ld, "
                "IP descartados %ld; lecturas %ld, max en uso %ld, pendientes %ld\n", e->name,
                (long)(e->inDrops - b->inDrops), (long)(e->inErrors - b->inErrors),
                (long)(e->ipDrops - b->ipDrops),
                (long)e->numRead, (long)e->maxRead, (long)e->pendRead);
    }
}

void closeSocket(SOCKET s)
{
    if (s == NetSock) {
        NetSock = INVALID_SOCKET;
        net_report();
    }
    if (Net.NoteClose) {            /* 0.1.315 */
        Net.NoteClose(s);
        CloseSocket((LONG)s);
        Net.NoteClose(s);
        return;
    }
    CloseSocket((LONG)s);
}

void shutdownTcpSocket(SOCKET s)
{
    shutdown((LONG)s, SHUT_RDWR);
}

int setNonFatalRecvTimeoutMs(SOCKET s, int timeoutMs)
{
    struct MLTimeVal tv;

    if (Net.RecvTimeout)            /* 0.1.315: el nucleo espera entonces con pollSockets (ver el bloque del final); 0.2.4: ver SplitSetRecvTimeout */
        return Net.RecvTimeout(s, timeoutMs);
    tv.sec = (ULONG)(timeoutMs / 1000);
    tv.usec = (ULONG)((timeoutMs % 1000) * 1000);
    return (int)setsockopt((LONG)s, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
}

/*
 * poll() emulado con WaitSelect(). Devuelve el numero de sockets con algo
 * que contar, 0 si vence el tiempo, -1 si falla (errno en LastSocketError).
 * Si el hilo recibe PltInterruptThread() mientras espera, sale con -1 y EINTR.
 */
int pollSockets(struct pollfd *pollFds, int pollFdsCount, int timeoutMs)
{
    fd_set readFds, writeFds, exceptFds;
    struct MLTimeVal tv;
    ULONG signals, mask;
    ULONG *sigp;
    long nfds = 0;
    long err;
    int i, ready;

    FD_ZERO(&readFds);
    FD_ZERO(&writeFds);
    FD_ZERO(&exceptFds);

    for (i = 0; i < pollFdsCount; i++) {
        pollFds[i].revents = 0;
        if (pollFds[i].events & POLLIN)
            FD_SET(pollFds[i].fd, &readFds);
        if (pollFds[i].events & POLLOUT) {
            FD_SET(pollFds[i].fd, &writeFds);
            FD_SET(pollFds[i].fd, &exceptFds);
        }
        if (pollFds[i].fd + 1 > nfds)
            nfds = pollFds[i].fd + 1;
    }

    if (Net.Event)
        Net.Event(1, (LONG)timeoutMs);
    mask = ML_ThreadInterruptMask();
    if (Net.Event)
        Net.Event(2, (LONG)mask);
    signals = mask;
    sigp = (mask != 0) ? &signals : NULL;
    tv.sec = (ULONG)(timeoutMs / 1000);
    tv.usec = (ULONG)((timeoutMs % 1000) * 1000);

    if (Net.Sleep && timeoutMs != 0)        /* 0.1.315: tiempo 0 no duerme y va con la base compartida */
        err = Net.Sleep(nfds, &readFds, &writeFds, &exceptFds,
                       timeoutMs >= 0 ? (struct __timeval *)&tv : NULL,
                       sigp);
    else
        err = WaitSelect(nfds, &readFds, &writeFds, &exceptFds,
                         timeoutMs >= 0 ? (struct __timeval *)&tv : NULL,
                         sigp);
    if (Net.Event)
        Net.Event(3, (LONG)err);
    if (mask != 0 && (signals & mask) != 0) {
        /* PltInterruptThread(): se limpia la senal y se sale como interrumpido */
        SetSignal(0, mask);
        SetLastSocketError(EINTR);
        return -1;
    }
    if (err < 0)
        return -1;
    if (err == 0)
        return 0;

    ready = 0;
    for (i = 0; i < pollFdsCount; i++) {
        if (FD_ISSET(pollFds[i].fd, &readFds))
            pollFds[i].revents |= POLLRDNORM;
        if (FD_ISSET(pollFds[i].fd, &writeFds))
            pollFds[i].revents |= POLLWRNORM;
        if (FD_ISSET(pollFds[i].fd, &exceptFds))
            pollFds[i].revents |= POLLERR;
        if (pollFds[i].revents != 0)
            ready++;
    }
    return ready;
}

bool isSocketReadable(SOCKET s)
{
    struct pollfd pfd;

    pfd.fd = s;
    pfd.events = POLLIN;
    return pollSockets(&pfd, 1, 0) == 1;
}

int recvUdpSocket(SOCKET s, char *buffer, int size, bool useSelect,
                  struct sockaddr_storage *remoteAddr, SOCKADDR_LEN *addrLen)
{
    int err;
    ULONG rt0 = 0;

    do {
        if (useSelect) {
            struct pollfd pfd;

            pfd.fd = s;
            pfd.events = POLLIN;
            err = pollSockets(&pfd, 1, UDP_RECV_POLL_TIMEOUT_MS);
            if (err <= 0)
                return err;
            if (Net.Event)
                Net.Event(11, (LONG)size);
            if (Net.NoteRecv)
                rt0 = ML_TimeTicks();
            err = (int)recvfrom((LONG)s, buffer, size, 0, (struct sockaddr *)remoteAddr, addrLen);
            if (Net.NoteRecv) {
                Net.NoteRecv(ML_TimeTicks() - rt0);   /* 0.1.327/328: ciclos del reloj E */
                if (Net.Event)
                    Net.Event(12, (LONG)err);
            }
        } else {
            /* El que llama dejo SO_RCVTIMEO en el socket */
            BOOL direct = FALSE;

            if (Net.RecvDirect)      /* 0.2.4: con Miami la lectura va por la base del hilo si SplitRecvSetup la dejo preparada */
                err = Net.RecvDirect(s, buffer, size, remoteAddr, addrLen, &direct);
            else
                err = 0;
            if (!direct)
                err = (int)recvfrom((LONG)s, buffer, size, 0, (struct sockaddr *)remoteAddr, addrLen);
            if (err < 0 &&
                (LastSocketError() == EWOULDBLOCK ||
                 LastSocketError() == EINTR ||
                 LastSocketError() == ETIMEDOUT))
                return 0;
        }
        /* Un ICMP de "puerto inaccesible" anterior no cuenta: se sigue leyendo */
    } while (err < 0 && LastSocketError() == ECONNREFUSED);

    return err;
}

int sendMtuSafe(SOCKET s, char *buffer, int size)
{
    int bytesSent = 0;

    while (bytesSent < size) {
        int bytesToSend = size - bytesSent > TCPv4_MSS ? TCPv4_MSS : size - bytesSent;

        if (send((LONG)s, &buffer[bytesSent], bytesToSend, 0) < 0)
            return -1;
        bytesSent += bytesToSend;
    }
    return bytesSent;
}

/* 0.3.20: gancho de espera de la conexion (lo pone mlsockio.c junto con el de las lecturas). NULL = sin gancho. Global: una operacion a la vez, desde su tarea. */
#define CONNECT_SLICE_MS 100
static int (*ConnectHook)(void *user);
static void *ConnectUser;

void setConnectWaitHook(int (*hook)(void *user), void *user)
{
    ConnectUser = user;
    ConnectHook = hook;
}

SOCKET connectTcpSocket(struct sockaddr_storage *dstaddr, SOCKADDR_LEN addrlen, unsigned short port, int timeoutSec)
{
    SOCKET s;
    LC_SOCKADDR addr;
    struct pollfd pfd;
    long err;

    s = createSocket(dstaddr->ss_family, SOCK_STREAM, IPPROTO_TCP, true);
    if (s == INVALID_SOCKET)
        return INVALID_SOCKET;

    memcpy(&addr, dstaddr, addrlen);
    SET_PORT(&addr, port);
    err = connect((LONG)s, (struct sockaddr *)&addr, addrlen);
    if (err < 0) {
        err = LastSocketError();
        if (err != EWOULDBLOCK && err != EINPROGRESS)
            goto Exit;
    }

    pfd.fd = s;
    pfd.events = POLLOUT;
    /* 0.3.20: la espera de la conexion, en trozos de 100 ms si hay un gancho (setConnectWaitHook), para que la ventana se repinte con un servidor
     * apagado. Sin gancho es UNA sola espera de timeoutSec, igual que antes. Un gancho que devuelve distinto de 0 la corta como un plazo vencido. */
    {
        int remain = timeoutSec * 1000;

        for (;;) {
            int slice = (ConnectHook != NULL && remain > CONNECT_SLICE_MS) ? CONNECT_SLICE_MS : remain;

            err = pollSockets(&pfd, 1, slice);
            if (err != 0)
                break;
            remain -= slice;
            if (remain <= 0)
                break;                      /* plazo vencido: err == 0, sigue como antes */
            if (ConnectHook != NULL && ConnectHook(ConnectUser) != 0)
                break;                      /* cancelado: igual que un plazo vencido */
        }
    }
    if (err < 0) {
        err = LastSocketError();
        Limelog("pollSockets() failed: %ld\n", err);
        closeSocket(s);
        SetLastSocketError(err);
        return INVALID_SOCKET;
    } else if (err == 0) {
        Limelog("Connection timed out after %d seconds (TCP port %u)\n", timeoutSec, (unsigned)port);
        closeSocket(s);
        SetLastSocketError(ETIMEDOUT);
        return INVALID_SOCKET;
    } else {
        LONG soerr = 0;
        socklen_t len = sizeof(soerr);

        getsockopt((LONG)s, SOL_SOCKET, SO_ERROR, &soerr, &len);
        err = soerr;
        if (err != 0 || (pfd.revents & POLLERR))
            err = (err != 0) ? err : LastSocketFail();
    }

    /* Conectado: de vuelta a bloqueante */
    setSocketNonBlocking(s, false);

Exit:
    if (err != 0) {
        Limelog("connect() failed: %ld\n", err);
        closeSocket(s);
        SetLastSocketError(err);
        return INVALID_SOCKET;
    }
    return s;
}

int getLocalAddressByUdpConnect(const struct sockaddr_storage *targetAddr, SOCKADDR_LEN targetAddrLen, unsigned short targetPort,
                                struct sockaddr_storage *localAddr, SOCKADDR_LEN *localAddrLen)
{
    SOCKET udpSocket;
    LC_SOCKADDR connAddr;
    int err;

    udpSocket = createSocket(targetAddr->ss_family, SOCK_DGRAM, IPPROTO_UDP, false);
    if (udpSocket == INVALID_SOCKET)
        return (int)LastSocketError();

    memcpy(&connAddr, targetAddr, targetAddrLen);
    SET_PORT(&connAddr, targetPort);

    if (connect((LONG)udpSocket, (struct sockaddr *)&connAddr, targetAddrLen) < 0) {
        err = (int)LastSocketError();
        Limelog("UDP connect() failed: %d\n", err);
        closeSocket(udpSocket);
        return err;
    }

    *localAddrLen = sizeof(*localAddr);
    if (getsockname((LONG)udpSocket, (struct sockaddr *)localAddr, localAddrLen) < 0) {
        err = (int)LastSocketError();
        Limelog("getsockname() failed: %d\n", err);
        closeSocket(udpSocket);
        return err;
    }
    closeSocket(udpSocket);
    return 0;
}

SOCKET bindUdpSocket(int addressFamily, struct sockaddr_storage *localAddr, SOCKADDR_LEN addrLen, int bufferSize, int socketQosType)
{
    SOCKET s;
    LC_SOCKADDR bindAddr;
    int err;

    s = createSocket(addressFamily, SOCK_DGRAM, IPPROTO_UDP, false);
    if (s == INVALID_SOCKET)
        return INVALID_SOCKET;

    if (localAddr && localAddr->ss_family != 0) {
        memcpy(&bindAddr, localAddr, addrLen);
        SET_PORT(&bindAddr, 0);
    } else {
        memset(&bindAddr, 0, sizeof(bindAddr));
        SET_FAMILY(&bindAddr, addressFamily);
        addrLen = sizeof(struct sockaddr_in);
    }

    if (bind((LONG)s, (struct sockaddr *)&bindAddr, addrLen) == SOCKET_ERROR) {
        err = (int)LastSocketError();
        Limelog("bind() failed: %d\n", err);
        closeSocket(s);
        SetLastSocketError(err);
        return INVALID_SOCKET;
    }

    if (bufferSize != 0) {
        LONG pedido = bufferSize;

        /* Se pide el tamano y se baja por escalones hasta que la pila lo acepta */
        for (;;) {
            LONG v = bufferSize;
            err = (int)setsockopt((LONG)s, SOL_SOCKET, SO_RCVBUF, &v, sizeof(v));
            if (err == 0)
                break;
            else if (bufferSize <= RCV_BUFFER_SIZE_MIN) {
                Limelog("Set rcv buffer size failed: %ld\n", LastSocketError());
                break;
            } else if (bufferSize - RCV_BUFFER_SIZE_STEP <= RCV_BUFFER_SIZE_MIN)
                bufferSize = RCV_BUFFER_SIZE_MIN;
            else
                bufferSize -= RCV_BUFFER_SIZE_STEP;
        }
        /* Diagnostico: lo pedido, lo que acepto setsockopt y lo que dice la pila
         * (bsdsocket.doc: "the system places an absolute limit on these values") */
        {
            LONG real = -1;
            socklen_t len = sizeof(real);
            LONG r = getsockopt((LONG)s, SOL_SOCKET, SO_RCVBUF, &real, &len);

            Limelog("Buffer de recepcion UDP: pedido %ld, aceptado %ld (setsockopt %d), "
                    "getsockopt %s %ld\n", (long)pedido, (long)bufferSize, err,
                    (r == 0) ? "devuelve" : "falla, errno", (long)((r == 0) ? real : LastSocketError()));
        }
        net_snap(&NetStart);
        NetSock = s;
    }
    return s;
}

bool isPrivateNetworkAddress(struct sockaddr_storage *address)
{
    struct sockaddr_in *sin = (struct sockaddr_in *)address;
    unsigned long a;

    if (address->ss_family != AF_INET)
        return false;
    a = sin->sin_addr.s_addr;     /* big-endian nativo: 10.0.0.1 = 0x0A000001 */
    if ((a >> 24) == 10) return true;                        /* 10.0.0.0/8 */
    if ((a >> 20) == 0xAC1) return true;                     /* 172.16.0.0/12 */
    if ((a >> 16) == 0xC0A8) return true;                    /* 192.168.0.0/16 */
    if ((a >> 16) == 0xA9FE) return true;                    /* 169.254.0.0/16 */
    if ((a >> 24) == 127) return true;                       /* loopback */
    return false;
}

bool isNat64SynthesizedAddress(struct sockaddr_storage *address)
{
    return false;
}

/* Nombre o IPv4 en texto -> direccion. Solo IPv4. */
int resolveHostName(const char *host, int family, int tcpTestPort, struct sockaddr_storage *addr, SOCKADDR_LEN *addrLen)
{
    struct sockaddr_in sin;
    in_addr_t ip;
    struct hostent *he;


    memset(&sin, 0, sizeof(sin));
    sin.sin_len = sizeof(sin);
    sin.sin_family = AF_INET;

    ip = inet_addr((STRPTR)host);
    if (ip != 0xFFFFFFFFUL) {
        sin.sin_addr.s_addr = ip;
    } else {
        he = gethostbyname((STRPTR)host);
        if (he == NULL || he->h_addrtype != AF_INET || he->h_addr_list == NULL || he->h_addr_list[0] == NULL) {
            Limelog("No se pudo resolver el nombre: %s\n", host);
            return -1;
        }
        memcpy(&sin.sin_addr, he->h_addr_list[0], 4);
    }

    if (tcpTestPort & TCP_PORT_FLAG_ALWAYS_TEST) {
        SOCKET t;

        memset(addr, 0, sizeof(*addr));
        memcpy(addr, &sin, sizeof(sin));
        t = connectTcpSocket(addr, sizeof(sin), (unsigned short)(tcpTestPort & TCP_PORT_MASK), TEST_PORT_TIMEOUT_SEC);
        if (t == INVALID_SOCKET)
            return -1;
        closeSocket(t);
    }

    memset(addr, 0, sizeof(*addr));
    memcpy(addr, &sin, sizeof(sin));
    *addrLen = sizeof(sin);
    return 0;
}

void enterLowLatencyMode(void) { }
void exitLowLatencyMode(void) { }

/*
 * 0.1.316: traza en PROGDIR:MLSplit.log, solo en SplitMode. Cada linea abre el fichero, escribe y lo cierra
 * (como MLBase), asi que sobrevive a un guru; el registro normal pasa por una cola y las ultimas lineas pueden perderse.
 * Con Roadshow no se llama nunca.
 */
/* ------------------------------------------------------------------------------------------------------
 * 0.1.320: anillo de eventos por hilo, solo en SplitMode. Con la 0.1.318 y la 0.1.319 el vigilante se callo a la vez que el
 * resto de Moonlight (a los ~7 s, justo despues del primer paquete de video) y los ficheros no dicen que hacia cada hilo en
 * ese momento. Esto lo apunta en MEMORIA, sin disco, sin semaforos y sin temporizador (nada que pueda estar parado
 * durante el congelado): cada hilo escribe solo en su propio anillo (256 eventos de 12 bytes: hora en microsegundos, codigo
 * y un dato) en cada paso de pollSockets, SplitWaitSelect, las copias, recvUdpSocket y la traza. Se vuelca a
 * PROGDIR:MLRing.log cuando la tarea principal recibe Ctrl-C (session.c, antes de LiStopConnection) o al limpiar los
 * sockets, lo que ocurra antes: por hilo, los ultimos eventos y cuanto hace que ocurrio el ultimo. El ultimo evento de un
 * hilo parado dice en que paso se quedo (por ejemplo POLL_ENTRA sin POLL_TRAS_MASCARA = esperando el semaforo del registro).
 * Con Roadshow SplitEvent no hace nada (SplitRingOn solo se activa en SplitMode).
 * Revertir: quitar este bloque, las llamadas SplitEvent y ML_SockDumpRing (plat_sock.c, session.c) y su declaracion en
 * plat_internal.h.
 * ------------------------------------------------------------------------------------------------------ */
#define SPLIT_RING_THREADS 16
#define SPLIT_RING_EVENTS  256          /* potencia de 2 */
#define SPLIT_RING_SHOW    48           /* eventos que se vuelcan por hilo */
#define SPLIT_RING_FILE    "PROGDIR:MLRing.log"

/*
 * 0.1.322: el anillo se guarda en una tabla plana de ULONG (3 palabras por evento: us, arg, codigo), sin estructuras anidadas:
 * con la 0.1.320 y la 0.1.321 el volcado salio con los campos corridos (causa sin hallar; sizeof y desplazamientos eran
 * correctos), asi que escritura y lectura pasan por SplitRingSlot() y se imprime cada campo con una llamada propia.
 */
struct SplitRing {
    struct Task *task;
    ULONG head;                         /* eventos apuntados en total; solo los incrementa el hilo duenyo */
    char name[16];
    ULONG d[SPLIT_RING_EVENTS * 3];
};

static struct SplitRing SplitRings[SPLIT_RING_THREADS];
static volatile BOOL SplitRingOn;
static BOOL SplitRingDumped;

static const char *const SplitEvName[] = {
    "?", "POLL_ENTRA", "POLL_TRAS_MASCARA", "POLL_SALE", "SW_ENTRA", "SW_TRAS_FIND", "SW_TRAS_BASE", "SW_COPIAS_LISTAS",
    "SW_DUERME", "SW_DESPIERTA", "SW_FIN", "RECV_ENTRA", "RECV_SALE", "DUENA_DUERME", "DUENA_DESPIERTA", "COPIA_GETSOCKOPT",
    "COPIA_RELEASE", "COPIA_OBTAIN", "COPIA_HECHA", "TRAZA_ENTRA", "TRAZA_TOMADA", "TRAZA_SALE",
    "PRINC_WAIT_ENTRA", "PRINC_WAIT_SALE", "PRINC_TEMPORIZADOR", "PRINC_PARADA_ENTRA", "PRINC_PARADA_HECHA",
    "COND_ESPERA_ENTRA", "COND_ESPERA_SALE", "DORMIR_ENTRA", "DORMIR_SALE",
    "PRINC_TRAS_POLL", "PRINC_TRAS_ENTRADA", "PRINC_TRAS_MANDOS", "PRINC_TRAS_COLA", "PRINC_TRAS_AUDIO", "PRINC_TRAS_SERVICIO",
    "PRINC_SEGUNDO_ENTRA", "PRINC_TRAS_RTT", "PRINC_TRAS_LATIDO", "PRINC_VUELTA_FIN",
    "LISTART_VUELVE", "TRAS_OPENAUDIO", "ANTES_OPENINPUT", "TRAS_OPENINPUT", "TRAS_PADGUARD", "TRAS_ATRIBUTOS", "TRAS_TICKSTART",
    "ANTES_BUCLE", "LLEGA_OUT", "TRAS_LOADSTOP", "TRAS_REMOVEPADS"
};
#define SPLIT_EV_NAMES (sizeof(SplitEvName) / sizeof(SplitEvName[0]))

static ULONG *SplitRingSlot(struct SplitRing *r, ULONG index)
{
    return &r->d[(index & (SPLIT_RING_EVENTS - 1)) * 3];
}

static struct SplitRing *SplitRingFor(struct Task *me)
{
    long i;
    struct SplitRing *free = NULL;

    for (i = 0; i < SPLIT_RING_THREADS; i++)
        if (SplitRings[i].task == me)
            return &SplitRings[i];
    Forbid();
    for (i = 0; i < SPLIT_RING_THREADS; i++) {
        if (SplitRings[i].task == me) {
            free = &SplitRings[i];
            break;
        }
        if (free == NULL && SplitRings[i].task == NULL)
            free = &SplitRings[i];
    }
    if (free != NULL && free->task != me) {
        const char *nm = (me != NULL && me->tc_Node.ln_Name != NULL) ? me->tc_Node.ln_Name : "?";
        long k;

        for (k = 0; nm[k] != 0 && k < 15; k++)
            free->name[k] = nm[k];
        free->name[k] = 0;
        free->head = 0;
        free->task = me;
    }
    Permit();
    return free;
}

/*
 * 0.1.324: el anillo por hilo salio corrupto en 0.1.320-0.1.323. Ahora solo se apunta la tarea principal (MainEvTask, la
 * duena de SocketBase) en tablas planas independientes; el vigilante las imprime en MLWatch.log (WatchMainEvents).
 * Revertir: quitar MainEv* y WatchMainEvents; SplitEvent vuelve al anillo de 0.1.323.
 */
#define MAIN_EV_N 64                    /* potencia de 2 */
static struct Task *MainEvTask;
static volatile ULONG MainEvHead;
static volatile ULONG MainEvUs[MAIN_EV_N];
static volatile ULONG MainEvArg[MAIN_EV_N];
static volatile ULONG MainEvCode[MAIN_EV_N];

static void SplitEvent(UWORD code, LONG arg)
{
    ULONG h;

    if (MainEvTask == NULL || FindTask(NULL) != MainEvTask)
        return;
    h = MainEvHead;
    MainEvUs[h & (MAIN_EV_N - 1)] = (ULONG)PltGetMicroseconds();
    MainEvArg[h & (MAIN_EV_N - 1)] = (ULONG)arg;
    MainEvCode[h & (MAIN_EV_N - 1)] = (ULONG)code;
    MainEvHead = h + 1;
}

/* Para la sesion (session.c) y el hilo principal: apunta un suceso en el anillo del hilo que llama. Solo SplitMode. */
void ML_SockEvent(int code, long arg)
{
    SplitEvent((UWORD)code, (LONG)arg);
}

/* Libera el anillo del hilo que acaba (para que otro hilo con la misma direccion no herede sus eventos). */
static void SplitRingRelease(void)
{
    struct Task *me = FindTask(NULL);
    long i;

    for (i = 0; i < SPLIT_RING_THREADS; i++)
        if (SplitRings[i].task == me) {
            Forbid();
            SplitRings[i].task = NULL;
            SplitRings[i].head = 0;
            Permit();
        }
}

#include <stdarg.h>
#include <stdio.h>
#include <dos/dos.h>
#include <proto/dos.h>

/* Una linea al fichero, texto ya armado (sin formato: lo que se escribe es lo que se pasa). */
static void SplitRingPut(const char *text, LONG len)
{
    BPTR fh = Open((CONST_STRPTR)SPLIT_RING_FILE, MODE_READWRITE);

    if (fh != 0) {
        Seek(fh, 0, OFFSET_END);
        Write(fh, (CONST APTR)text, len);
        Close(fh);
    }
}

static void SplitRingLine(const char *format, ...)
{
    char line[200];
    va_list ap;
    LONG n = 0;

    va_start(ap, format);
    vsnprintf(line, sizeof(line) - 2, format, ap);
    va_end(ap);
    while (line[n] != 0 && n < (LONG)sizeof(line) - 2)
        n++;
    line[n++] = '\n';
    SplitRingPut(line, n);
}

/* Numero sin signo en decimal a buf (devuelve los caracteres usados); sin printf. */
static long SplitRingU(char *buf, ULONG u)
{
    char tmp[12];
    long n = 0, k = 0;

    do {
        tmp[n++] = (char)('0' + (u % 10UL));
        u /= 10UL;
    } while (u != 0 && n < 11);
    while (n > 0)
        buf[k++] = tmp[--n];
    return k;
}

static long SplitRingS(char *buf, const char *s)
{
    long k = 0;

    while (s[k] != 0 && k < 40) {
        buf[k] = s[k];
        k++;
    }
    return k;
}

/*
 * Vuelca los anillos a PROGDIR:MLRing.log (una sola vez por ejecucion). La llama la tarea principal desde session.c
 * (Ctrl-C, antes de LiStopConnection) y cleanupPlatformSockets. Cada linea se arma a mano:
 *   "  -<us antes del volcado> us  <NOMBRE>  <arg>"
 */
void ML_SockDumpRing(void)
{
    ULONG now;
    long i;

    if (!SplitRingOn)
        return;                       /* 0.1.323: se puede volcar varias veces (el vigilante reescribe el fichero) */
    now = (ULONG)PltGetMicroseconds();
    {
        BPTR fh = Open((CONST_STRPTR)SPLIT_RING_FILE, MODE_NEWFILE);

        if (fh != 0)
            Close(fh);
    }
    SplitRingLine("volcado del anillo (0.1.323): reloj %lu us; cada evento lleva cuantos us antes del volcado ocurrio", (unsigned long)now);
    SplitRingLine("tamanos: SplitRing %lu bytes; SplitRings en %08lx", (unsigned long)sizeof(struct SplitRing), (unsigned long)&SplitRings[0]);
    for (i = 0; i < SPLIT_RING_THREADS; i++) {
        struct SplitRing *r = &SplitRings[i];
        ULONG head = r->head;
        ULONG first, j;
        char b[120];
        long k;

        if (r->task == NULL || head == 0)
            continue;
        first = head > SPLIT_RING_SHOW ? head - SPLIT_RING_SHOW : 0;
        k = SplitRingS(b, "--- hilo ");
        k += SplitRingS(b + k, r->name);
        b[k++] = ' ';
        k += SplitRingS(b + k, "tarea ");
        {
            static const char hex[] = "0123456789abcdef";
            ULONG v = (ULONG)r->task;
            long q;

            for (q = 7; q >= 0; q--)
                b[k++] = hex[(v >> (q * 4)) & 15];
        }
        k += SplitRingS(b + k, ": eventos ");
        k += SplitRingU(b + k, head);
        k += SplitRingS(b + k, "; el ultimo hace ");
        k += SplitRingU(b + k, now - SplitRingSlot(r, head - 1)[0]);
        k += SplitRingS(b + k, " us ---");
        b[k++] = '\n';
        SplitRingPut(b, k);
        for (j = first; j < head; j++) {
            ULONG *e = SplitRingSlot(r, j);
            ULONG code = e[2];

            k = SplitRingS(b, "  -");
            k += SplitRingU(b + k, now - e[0]);
            k += SplitRingS(b + k, " us  ");
            k += SplitRingS(b + k, code < SPLIT_EV_NAMES ? SplitEvName[code] : "?");
            k += SplitRingS(b + k, "  ");
            if ((LONG)e[1] < 0) {
                b[k++] = '-';
                k += SplitRingU(b + k, (ULONG)(-(LONG)e[1]));
            } else
                k += SplitRingU(b + k, e[1]);
            b[k++] = '\n';
            SplitRingPut(b, k);
        }
    }
    SplitRingLine("fin del volcado");
}

#define SPLIT_TRACE_FILE "PROGDIR:MLSplit.log"

static struct SignalSemaphore SplitTraceLock;
static BOOL SplitTraceOk;
/*
 * 0.1.329: la traza ya no escribe a disco desde el hilo que llama. Con la 0.1.328 (Miami + PCMCIA) cada SplitTrace abria, escribia y cerraba
 * PROGDIR:MLSplit.log desde el hilo de recepcion (y el nucleo vuelca ahi cada linea de su registro, p. ej. "Waiting for IDR frame"):
 * sospecha (aun sin confirmar): esa escritura frena la recepcion, se pierden paquetes y salen mas lineas. Ahora
 * la linea se copia a un buffer en memoria (semaforo corto) y la escribe a disco SplitTraceFlush(), desde el vigilante (cada 250 ms), al acabar
 * cada hilo, en las marcas de parada y al cerrar. Con un guru se pierde lo ultimo (como maximo ~250 ms de lineas) y se avisa si el buffer se llena.
 */
#define SPLIT_TRACE_BUFSZ 49152
static char SplitTraceBuf[SPLIT_TRACE_BUFSZ];
static char SplitTraceOut[SPLIT_TRACE_BUFSZ];
static ULONG SplitTraceLen;
static ULONG SplitTraceLost;
static struct SignalSemaphore SplitFlushLock;

static void SplitTraceFlush(void)
{
    ULONG n, lost;
    BPTR fh;

    if (!SplitTraceOk)
        return;
    ObtainSemaphore(&SplitFlushLock);
    ObtainSemaphore(&SplitTraceLock);
    n = SplitTraceLen;
    lost = SplitTraceLost;
    if (n != 0)
        memcpy(SplitTraceOut, SplitTraceBuf, (size_t)n);
    SplitTraceLen = 0;
    SplitTraceLost = 0;
    ReleaseSemaphore(&SplitTraceLock);
    if (n != 0 || lost != 0) {
        fh = Open((CONST_STRPTR)SPLIT_TRACE_FILE, MODE_READWRITE);
        if (fh != 0) {
            static const char lostMsg[] = "(se perdieron lineas de traza: buffer en memoria lleno)\n";

            Seek(fh, 0, OFFSET_END);
            if (n != 0)
                Write(fh, (CONST APTR)SplitTraceOut, (LONG)n);
            if (lost != 0)
                Write(fh, (CONST APTR)lostMsg, (LONG)(sizeof(lostMsg) - 1));
            Close(fh);
        }
    }
    ReleaseSemaphore(&SplitFlushLock);
}

/* Una linea de la traza: tarea (direccion y nombre) y el texto. format: como printf. */
static void SplitTrace(const char *format, ...)
{
    char line[200];
    char text[260];
    struct Task *me = FindTask(NULL);
    const char *name = (me != NULL && me->tc_Node.ln_Name != NULL) ? me->tc_Node.ln_Name : "?";
    va_list ap;
    LONG n;

    if (!SplitTraceOk)
        return;
    va_start(ap, format);
    vsnprintf(line, sizeof(line), format, ap);
    va_end(ap);
    /* Sin snprintf (la libreria de C de vbcc solo se usa aqui con vsnprintf, como plat_main.c): se arma a mano. */
    {
        static const char hex[] = "0123456789abcdef";
        ULONG v = (ULONG)me;
        long k = 0;
        long j;

        for (j = 7; j >= 0; j--)
            text[k++] = hex[(v >> (j * 4)) & 15];
        text[k++] = ' ';
        for (j = 0; name[j] != 0 && j < 24; j++)
            text[k++] = name[j];
        text[k++] = ':';
        text[k++] = ' ';
        for (j = 0; line[j] != 0 && k < (long)sizeof(text) - 2; j++)
            text[k++] = line[j];
        text[k++] = '\n';
        text[k] = 0;
        n = k;
    }
    SplitEvent(19, 0);
    ObtainSemaphore(&SplitTraceLock);
    SplitEvent(20, 0);
    if (SplitTraceLen + (ULONG)n <= SPLIT_TRACE_BUFSZ) {     /* 0.1.329: solo memoria; la escritura es de SplitTraceFlush */
        memcpy(&SplitTraceBuf[SplitTraceLen], text, (size_t)n);
        SplitTraceLen += (ULONG)n;
    } else
        SplitTraceLost++;
    ReleaseSemaphore(&SplitTraceLock);
    SplitEvent(21, 0);
}

/* 0.1.322: una linea suelta en la traza (session.c: parada del nucleo). Solo SplitMode (SplitTraceOk). */
void ML_SockMark(const char *text)
{
    SplitTrace("%s", text);
}

int ML_SockMarkOn(void)
{
    return SplitTraceOk ? 1 : 0;
}

/* Parada de hilos (plat_thread.c): quien interrumpe, a quien espera, a quien ya unio. */
static void SplitThreadMark(int what, const char *name, long arg)
{
    if (what >= 4) {                 /* 0.1.323: solo anillo (en memoria): 4/5 cond, 6/7 dormir */
        SplitEvent((UWORD)(27 + what - 4), (LONG)arg);
        return;
    }
    SplitTrace("parada: %s %s", what == 1 ? "interrumpe" : what == 2 ? "espera a" : "unido", name);
    SplitTraceFlush();               /* 0.1.329: es la tarea principal parando el nucleo, fuera del camino de recepcion */
}

/* ======================================================================================================
 * 0.1.315: pilas que no son Roadshow (Miami, AmiTCP). Todo lo de este bloque solo corre cuando la llamada
 * conjunta de initializePlatformSockets (SBTC_CAN_SHARE_LIBRARY_BASES + SBTC_ERROR_HOOK) la rechaza la pila.
 * Lo medido con MLBase y lo leido en los SDK.
 * ====================================================================================================== */

/*
 * De donde sale el errno cuando no hay gancho (medido con Miami: acepta SBTC_ERRNOLONGPTR y rechaza el gancho).
 *   ERRMODE_HOOK  gancho de Roadshow: es el codigo de la 0.1.294 (ErrnoTable); aqui no se usa.
 *   ERRMODE_PTR   la pila escribe en SharedErrno (SBTC_ERRNOLONGPTR, comun a las tres pilas); uno solo para todos los hilos.
 *   ERRMODE_STACK ninguna de las dos: se lee con Errno() de la biblioteca (SetLastSocketError no puede escribirlo).
 */
#define ERRMODE_HOOK  0
#define ERRMODE_PTR   1
#define ERRMODE_STACK 2

static int ErrMode = ERRMODE_STACK;
static LONG SharedErrno;
static BOOL BaseShared;                /* la pila acepto SBTC_CAN_SHARE_LIBRARY_BASES por separado */

static long MiamiGetErrno(void)
{
    if (ErrMode == ERRMODE_PTR)
        return (long)SharedErrno;
    return SocketBase != NULL ? (long)Errno() : 0;
}

static void MiamiSetErrno(long err)
{
    if (ErrMode == ERRMODE_PTR)
        SharedErrno = (LONG)err;
}

/* ---- 0.1.313: una base por hilo para dormir (Miami, AmiTCP) ------------------------------------ */

/*
 * Que dicen los SDK y que se midio (MLBase, Miami,):
 *  - Miami README: una base de bsdsocket.library no se comparte entre procesos; cada proceso tiene su tabla de
 *    descriptores (Socket.doc de Miami, bsdsocket.guide de AmiTCP). Roadshow lo permite solo con
 *    SBTC_CAN_SHARE_LIBRARY_BASES (bsdsocket.doc).
 *  - Medido con Miami: todo lo que no duerme funciona con la base de otro proceso (opciones, ioctl, crear y cerrar,
 *    connect, sendto, recv con datos, errno, WaitSelect de tiempo 0); un WaitSelect que duerme con ella corta la
 *    tarea (sin datos, despertado por un datagrama y con senal).
 *  - Medido con Miami: ReleaseCopyOfSocket con la base ajena (no duerme), ObtainSocket con la base propia y WaitSelect
 *    bloqueante con la base propia sobre esa copia funcionan, y una copia ve lo que llega al socket original (HYBRID).
 * Diseno: pollSockets() (el unico WaitSelect que duerme del programa; enet_socketset_select no lo llama nadie) saca
 * una copia de cada socket con la base compartida, la recoge con la base del hilo y duerme ahi. Las copias de UDP se
 * guardan en la tabla del hilo (hasta SPLIT_COPIES); las de TCP y las que no caben se cierran al volver. Una copia
 * guardada vale mientras CloseGen[fd] no cambie: cada cierre del socket compartido lo incrementa antes y despues, y
 * una copia con otra generacion se cierra y se vuelve a sacar (el numero de descriptor se reutiliza).
 * Sin medir: cerrar una copia desde otro hilo (por eso solo la cierra su dueno), una base por hilo con muchos hilos
 * (se midieron 6), y AmiTCP.
 */
#define SPLIT_TASKS   16        /* tareas con base propia a la vez */
#define SPLIT_COPIES  8         /* copias de UDP guardadas por tarea */
#define SPLIT_MAXFD   256       /* FD_SETSIZE de Roadshow (sys/socket.h): ningun descriptor de fd_set lo supera */
#define SPLIT_MAXMAP  16        /* descriptores distintos en una sola espera */

#define SPLITWARN_OPEN 0x01UL
#define SPLITWARN_COPY 0x02UL
#define SPLITWARN_FULL 0x04UL

struct SplitCopy {
    LONG shared;                /* descriptor en la base compartida */
    LONG local;                 /* descriptor de la copia en la base del hilo */
    ULONG gen;                  /* CloseGen[shared] cuando se saco la copia */
};

struct SplitTask {
    struct Task *task;          /* NULL = casilla libre */
    struct Library *base;       /* base propia del hilo; solo la toca su dueno */
    LONG ncopy;
    ULONG calls;                /* esperas hechas (para la traza: solo las primeras y alguna mas) */
    ULONG hits;                 /* 0.1.318: esperas que volvieron con datos (las lee el vigilante) */
    const char *volatile where; /* 0.1.318: que esta haciendo el hilo dentro de SplitWaitSelect (texto fijo) */
    volatile ULONG whereClock;  /* 0.1.318: SplitClock cuando cambio "where" */
    struct SplitCopy copy[SPLIT_COPIES];
    /* 0.1.327: tiempos en ciclos del reloj E desde la 0.1.328 (solo diagnostico; se vuelcan en MLSplit.log al acabar el hilo) */
    ULONG prepSum, prepMax;     /* de entrar en SplitWaitSelect hasta llamar a __WaitSelect (copias) */
    ULONG postSum, postMax;     /* de volver de __WaitSelect hasta volver de SplitWaitSelect */
    ULONG rfN, rfSum, rfMax, rfSlow;    /* recvfrom (base compartida): llamadas, suma, maximo, mas de 5 ms */
    ULONG gapN, gapSum, gapMax, gapSlow;/* de salir de SplitWaitSelect a volver a entrar (trabajo del hilo), mas de 20 ms */
    ULONG lastOut;              /* ML_TimeTicks al salir de la ultima espera */
    BOOL lastOutOk;
    BOOL rcvOk;                 /* 0.2.4: este hilo lee su socket de UDP con recvfrom y plazo sobre su base (SplitRecvSetup) */
    LONG rcvShared;             /* descriptor compartido que lee */
    LONG rcvLocal;              /* su copia en la base del hilo */
    ULONG rcvMask;              /* senal de PltInterruptThread, puesta como SBTC_BREAKMASK de la base del hilo */
};

struct SplitMap {
    LONG shared;
    LONG local;
    BOOL temp;                  /* copia que se cierra al volver de la espera */
};

static struct Task *OwnerTask;  /* la tarea que abrio SocketBase: usa su base tal cual */
static struct SignalSemaphore SplitLock;
static struct SplitTask SplitTasks[SPLIT_TASKS];
static volatile ULONG CloseGen[SPLIT_MAXFD];
static ULONG SplitWarned;
static volatile ULONG SplitClock;      /* 0.1.318: cuartos de segundo desde que arranco el vigilante (lo incrementa el) */
static volatile ULONG OwnerCalls;      /* 0.1.318: esperas de la tarea duena de SocketBase (usa su base tal cual) */
static volatile ULONG OwnerIn;         /* 0.1.318: 1 mientras esta dentro de WaitSelect */

/* Escribe una sola vez cada causa de que se vuelva al camino normal. bit: SPLITWARN_*. text: la linea. */
static void SplitWarn(ULONG bit, const char *text)
{
    if ((SplitWarned & bit) == 0) {
        SplitWarned |= bit;
        Limelog("%s\n", text);
    }
}

/*
 * Casilla de la tarea "me" en SplitTasks. create: si no la tiene se le reserva una (base = NULL hasta abrirla).
 * Devuelve NULL si no tiene casilla y no se pidio crearla o no queda ninguna libre.
 */
static struct SplitTask *SplitFind(struct Task *me, BOOL create)
{
    struct SplitTask *found = NULL;
    struct SplitTask *freeSlot = NULL;
    long i;

    ObtainSemaphore(&SplitLock);
    for (i = 0; i < SPLIT_TASKS; i++) {
        if (SplitTasks[i].task == me) {
            found = &SplitTasks[i];
            break;
        }
        if (freeSlot == NULL && SplitTasks[i].task == NULL)
            freeSlot = &SplitTasks[i];
    }
    if (found == NULL && create && freeSlot != NULL) {
        freeSlot->task = me;
        freeSlot->base = NULL;
        freeSlot->ncopy = 0;
        freeSlot->calls = 0;
        freeSlot->hits = 0;
        freeSlot->where = "sin empezar";
        freeSlot->whereClock = SplitClock;
        freeSlot->prepSum = freeSlot->prepMax = 0;
        freeSlot->postSum = freeSlot->postMax = 0;
        freeSlot->rfN = freeSlot->rfSum = freeSlot->rfMax = freeSlot->rfSlow = 0;
        freeSlot->gapN = freeSlot->gapSum = freeSlot->gapMax = freeSlot->gapSlow = 0;
        if (SplitTk5ms == 0) {                 /* 0.1.328: el reloj ya esta abierto cuando un hilo pide su casilla */
            SplitTk5ms = ML_TimeUsToTicks(5000UL);
            SplitTk20ms = ML_TimeUsToTicks(20000UL);
        }
        freeSlot->lastOut = 0;
        freeSlot->lastOutOk = FALSE;
        freeSlot->rcvOk = FALSE;
        freeSlot->rcvShared = -1;
        freeSlot->rcvLocal = -1;
        freeSlot->rcvMask = 0;
        found = freeSlot;
    }
    ReleaseSemaphore(&SplitLock);
    return found;
}

/* Libera la casilla (tarea = NULL). st: la casilla. */
static void SplitFree(struct SplitTask *st)
{
    ObtainSemaphore(&SplitLock);
    st->task = NULL;
    st->base = NULL;
    st->ncopy = 0;
    ReleaseSemaphore(&SplitLock);
}

/*
 * Abre la base propia de la tarea que llama (OpenLibrary de bsdsocket.library, version 4, como en
 * initializePlatformSockets) y, si el errno va por variable comun, le fija la misma variable.
 * Devuelve TRUE si la base quedo abierta.
 */
static BOOL SplitOpenBase(struct SplitTask *st)
{
    struct TagItem tags[2];

    st->base = OpenLibrary("bsdsocket.library", 4);
    SplitTrace("OpenLibrary(bsdsocket.library, 4) = %08lx", (unsigned long)st->base);
    if (st->base == NULL)
        return FALSE;
    if (ErrMode == ERRMODE_PTR) {
        tags[0].ti_Tag = SBTM_SETVAL(SBTC_ERRNOLONGPTR);
        tags[0].ti_Data = (ULONG)&SharedErrno;
        tags[1].ti_Tag = TAG_END;
        tags[1].ti_Data = 0;
        SplitTrace("SBTC_ERRNOLONGPTR en la base propia");
        __SocketBaseTagList(st->base, tags);
        SplitTrace("SBTC_ERRNOLONGPTR hecho");
    }
    return TRUE;
}

/* Cierra la copia i de la tabla de la tarea (con su base) y la quita. st: la casilla; i: indice. */
static void SplitDropCopy(struct SplitTask *st, LONG i)
{
    __CloseSocket(st->base, st->copy[i].local);
    st->ncopy--;
    if (i != st->ncopy)
        st->copy[i] = st->copy[st->ncopy];
}

/*
 * Descriptor, en la base de la tarea, de una copia del socket compartido "shared". *temp = TRUE si hay que cerrarla
 * al volver de la espera. Devuelve -1 si no se pudo (nada queda reservado).
 */
static LONG SplitGetLocal(struct SplitTask *st, LONG shared, BOOL *temp, BOOL tr)
{
    LONG type = 0;
    socklen_t len = sizeof(type);
    LONG protocol;
    LONG key;
    LONG local;
    ULONG gen;
    LONG i;

    *temp = FALSE;
    for (i = 0; i < st->ncopy; i++) {
        if (st->copy[i].shared != shared)
            continue;
        if (st->copy[i].gen == CloseGen[shared]) {
            if (tr)
                SplitTrace("copia guardada: compartido %ld -> local %ld", (long)shared, (long)st->copy[i].local);
            return st->copy[i].local;
        }
        if (tr)
            SplitTrace("copia vieja del compartido %ld: se cierra", (long)shared);
        SplitDropCopy(st, i);          /* el socket se cerro y el numero se reutilizo */
        break;
    }
    SplitEvent(15, (LONG)shared);
    if (tr)
        SplitTrace("getsockopt SO_TYPE del compartido %ld", (long)shared);
    if (getsockopt(shared, SOL_SOCKET, SO_TYPE, &type, &len) != 0)
        return -1;
    if (tr)
        SplitTrace("tipo %ld", (long)type);
    if (type == SOCK_DGRAM)
        protocol = IPPROTO_UDP;
    else if (type == SOCK_STREAM)
        protocol = IPPROTO_TCP;
    else
        return -1;
    gen = CloseGen[shared];
    if (tr)
        SplitTrace("ReleaseCopyOfSocket(%ld) con la base compartida", (long)shared);
    SplitEvent(16, (LONG)shared);
    key = ReleaseCopyOfSocket(shared, UNIQUE_ID);
    if (tr)
        SplitTrace("clave %ld", (long)key);
    if (key == -1)
        return -1;
    SplitEvent(17, (LONG)key);
    local = __ObtainSocket(st->base, key, AF_INET, type, protocol);
    SplitEvent(18, (LONG)local);
    if (tr)
        SplitTrace("ObtainSocket = %ld", (long)local);
    if (local < 0)
        return -1;
    if (type == SOCK_DGRAM && st->ncopy < SPLIT_COPIES) {
        st->copy[st->ncopy].shared = shared;
        st->copy[st->ncopy].local = local;
        st->copy[st->ncopy].gen = gen;
        st->ncopy++;
    } else
        *temp = TRUE;
    return local;
}

/* Cierra las copias temporales de map[0..n-1] con la base de la tarea. */
static void SplitDropTemps(struct SplitTask *st, struct SplitMap *map, long n)
{
    long i;

    for (i = 0; i < n; i++)
        if (map[i].temp)
            __CloseSocket(st->base, map[i].local);
}

/*
 * WaitSelect de pollSockets() en SplitMode. Mismos parametros y resultado que WaitSelect(); los fd_set llevan los
 * descriptores de la base compartida, que es lo que ve el que llama. La tarea que abrio SocketBase usa su base tal
 * cual. Si no se puede abrir la base propia o sacar una copia, se escribe una linea (una vez) y se hace el WaitSelect
 * de antes con la base compartida, que es lo que pasaba hasta la 0.1.312.
 */
static LONG SplitWaitSelect(long nfds, fd_set *rd, fd_set *wr, fd_set *ex, struct __timeval *tv, ULONG *sigp)
{
    struct Task *me = FindTask(NULL);
    struct SplitTask *st;
    struct SplitMap map[SPLIT_MAXMAP];
    fd_set lr, lw, le;
    ULONG t0, t1, t2, t3;
    long n = 0;
    long i;
    long localMax = 0;
    BOOL ok = TRUE;
    BOOL tr = FALSE;
    LONG r;

    if (me == OwnerTask) {
        OwnerIn = 1;
        SplitEvent(13, (LONG)nfds);
        r = WaitSelect(nfds, rd, wr, ex, tv, sigp);
        SplitEvent(14, (LONG)r);
        OwnerIn = 0;
        OwnerCalls++;
        return r;
    }
    t0 = ML_TimeTicks();
    SplitEvent(4, (LONG)nfds);
    st = SplitFind(me, TRUE);
    SplitEvent(5, (LONG)(st != NULL ? st->calls : 0));
    if (st != NULL && st->calls == 0)       /* 0.2.1 (TEMPORAL, diagnostico): la primera espera de cada hilo deja una linea con su nombre */
        SplitTrace("primera espera de este hilo a los %lu ms: casilla creada, nfds %ld", DIAGMS(), (long)nfds);
    if (st != NULL) {
        st->calls++;
        tr = (st->calls <= 4 || st->calls % 2000 == 0) ? TRUE : FALSE;
        if (st->lastOutOk && st->calls > 2) {      /* 0.1.327: trabajo del hilo entre dos esperas */
            ULONG g = t0 - st->lastOut;

            st->gapN++;
            st->gapSum += g;
            if (g > st->gapMax)
                st->gapMax = g;
            if (g > SplitTk20ms)
                st->gapSlow++;
        }
    }
    if (tr)
        SplitTrace("espera %lu: nfds %ld, tiempo %s", (unsigned long)st->calls, (long)nfds, tv != NULL ? "con plazo" : "sin plazo");
    if (st != NULL && st->base == NULL && !SplitOpenBase(st)) {
        SplitFree(st);
        st = NULL;
        SplitWarn(SPLITWARN_OPEN, "bsdsocket.library: este hilo no pudo abrir su base; espera con la base compartida");
    } else if (st == NULL)
        SplitWarn(SPLITWARN_FULL, "bsdsocket.library: no quedan casillas para bases por hilo; espera con la base compartida");
    if (st == NULL)
        return WaitSelect(nfds, rd, wr, ex, tv, sigp);
    SplitEvent(6, 0);
    st->where = "prepara las copias";
    st->whereClock = SplitClock;

    FD_ZERO(&lr);
    FD_ZERO(&lw);
    FD_ZERO(&le);
    for (i = 0; i < nfds && i < SPLIT_MAXFD; i++) {
        BOOL inr = (rd != NULL && FD_ISSET(i, rd)) ? TRUE : FALSE;
        BOOL inw = (wr != NULL && FD_ISSET(i, wr)) ? TRUE : FALSE;
        BOOL ine = (ex != NULL && FD_ISSET(i, ex)) ? TRUE : FALSE;

        if (!inr && !inw && !ine)
            continue;
        if (n >= SPLIT_MAXMAP) {
            ok = FALSE;
            break;
        }
        map[n].shared = i;
        map[n].local = SplitGetLocal(st, i, &map[n].temp, tr);
        if (map[n].local < 0) {
            ok = FALSE;
            break;
        }
        if (inr)
            FD_SET(map[n].local, &lr);
        if (inw)
            FD_SET(map[n].local, &lw);
        if (ine)
            FD_SET(map[n].local, &le);
        if (map[n].local + 1 > localMax)
            localMax = map[n].local + 1;
        n++;
    }
    if (!ok) {
        SplitTrace("no se pudo sacar la copia de un socket: se espera con la base compartida");
        SplitDropTemps(st, map, n);
        SplitWarn(SPLITWARN_COPY, "bsdsocket.library: no se pudo sacar la copia de un socket; espera con la base compartida");
        return WaitSelect(nfds, rd, wr, ex, tv, sigp);
    }

    if (tr)
        SplitTrace("WaitSelect con la base propia %08lx, nfds local %ld", (unsigned long)st->base, (long)localMax);
    SplitEvent(7, (LONG)localMax);
    st->where = "dentro de WaitSelect (base propia)";
    st->whereClock = SplitClock;
    SplitEvent(8, (LONG)localMax);
    t1 = ML_TimeTicks();
    r = __WaitSelect(st->base, localMax, &lr, &lw, &le, tv, sigp);
    t2 = ML_TimeTicks();
    SplitEvent(9, (LONG)r);
    st->where = "fuera de la espera (lee o hace otra cosa)";
    st->whereClock = SplitClock;
    if (r > 0)
        st->hits++;
    if (tr)
        SplitTrace("WaitSelect = %ld", (long)r);

    if (rd != NULL)
        FD_ZERO(rd);
    if (wr != NULL)
        FD_ZERO(wr);
    if (ex != NULL)
        FD_ZERO(ex);
    if (r > 0) {
        for (i = 0; i < n; i++) {
            if (rd != NULL && FD_ISSET(map[i].local, &lr))
                FD_SET(map[i].shared, rd);
            if (wr != NULL && FD_ISSET(map[i].local, &lw))
                FD_SET(map[i].shared, wr);
            if (ex != NULL && FD_ISSET(map[i].local, &le))
                FD_SET(map[i].shared, ex);
        }
    }
    SplitDropTemps(st, map, n);
    SplitEvent(10, (LONG)r);
    t3 = ML_TimeTicks();
    if (st->calls > 2) {                           /* 0.1.327: la primera espera abre la base y no cuenta */
        ULONG prep = t1 - t0;
        ULONG post = t3 - t2;

        st->prepSum += prep;
        if (prep > st->prepMax)
            st->prepMax = prep;
        st->postSum += post;
        if (post > st->postMax)
            st->postMax = post;
    }
    st->lastOut = t3;
    st->lastOutOk = TRUE;
    return r;
}

/*
 * 0.2.4: lectura de UDP con plazo sobre la base propia del hilo (solo Miami y las pilas en SplitMode).
 *
 * Hasta la 0.2.3 cada paquete de VideoRecv y AudioRecv costaba dos llamadas a la pila (WaitSelect en la base del hilo y
 * recvfrom en la compartida) mas el trabajo de SplitWaitSelect (semaforos, copias, lecturas del reloj). El nucleo, con
 * Roadshow, Qt y embedded, hace una sola: recvfrom con SO_RCVTIMEO (PlatformSockets.c, setNonFatalRecvTimeoutMs; usa select
 * solo si ese setsockopt falla). Aqui el hilo que llama a setNonFatalRecvTimeoutMs saca su copia del socket, le pone el plazo
 * y deja anotado en su casilla que lee directamente con su base; recvUdpSocket (rama sin select) la usa.
 * La senal de PltInterruptThread va como SBTC_BREAKMASK de esa base (recvfrom sale con EINTR); si no cortara, el plazo de
 * 100 ms acota la espera. El errno de la base propia es SharedErrno (SplitOpenBase), asi que solo se usa con ErrMode PTR.
 * Cualquier fallo devuelve FALSE y todo sigue como en la 0.2.3 (WaitSelect + recvfrom).
 * Apagar: SetEnv ML_SPLITRECV 0 (se lee al abrir la capa de red).
 * Revertir: quitar SplitRecvSetup/SplitRecvDirect y las tres guardas (setNonFatalRecvTimeoutMs, recvUdpSocket, MiamiInit).
 */
static BOOL SplitRecvSetup(SOCKET s, int timeoutMs)
{
    struct Task *me = FindTask(NULL);
    struct SplitTask *st;
    struct MLTimeVal tv;
    struct TagItem tags[2];
    BOOL temp = FALSE;
    LONG local;
    ULONG mask;

    if (me == OwnerTask || ErrMode != ERRMODE_PTR || s < 0 || s >= SPLIT_MAXFD)
        return FALSE;
    st = SplitFind(me, TRUE);
    if (st == NULL)
        return FALSE;
    if (st->base == NULL && !SplitOpenBase(st)) {
        SplitFree(st);
        return FALSE;
    }
    local = SplitGetLocal(st, (LONG)s, &temp, TRUE);
    if (local < 0) {
        SplitTrace("0.2.4 lectura directa: no se pudo sacar la copia del socket %ld; se queda el camino de WaitSelect", (long)s);
        return FALSE;
    }
    if (temp) {                      /* no cabe en la tabla del hilo: no se guarda, se cierra y se usa el camino de antes */
        __CloseSocket(st->base, local);
        return FALSE;
    }
    tv.sec = (ULONG)(timeoutMs / 1000);
    tv.usec = (ULONG)((timeoutMs % 1000) * 1000);
    if (__setsockopt(st->base, local, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv)) != 0) {
        SplitTrace("0.2.4 lectura directa: SO_RCVTIMEO en la copia %ld fallo (errno %ld); se queda el camino de WaitSelect",
                   (long)local, (long)MiamiGetErrno());
        return FALSE;
    }
    mask = ML_ThreadInterruptMask();
    if (mask != 0) {
        tags[0].ti_Tag = SBTM_SETVAL(SBTC_BREAKMASK);
        tags[0].ti_Data = mask;
        tags[1].ti_Tag = TAG_END;
        tags[1].ti_Data = 0;
        __SocketBaseTagList(st->base, tags);
    }
    st->rcvShared = (LONG)s;
    st->rcvLocal = local;
    st->rcvMask = mask;
    st->rcvOk = TRUE;
    SplitTrace("0.2.4 lectura directa: socket %ld -> copia %ld en la base %08lx, plazo %ld ms, senal de corte %08lx",
               (long)s, (long)local, (unsigned long)st->base, (long)timeoutMs, (unsigned long)mask);
    return TRUE;
}

/* recvfrom con la base y la copia del hilo. *handled = FALSE si este hilo no lo tiene preparado (el que llama lee como siempre). */
static int SplitRecvDirect(SOCKET s, char *buffer, int size, struct sockaddr_storage *remoteAddr, SOCKADDR_LEN *addrLen, BOOL *handled)
{
    struct Task *me = FindTask(NULL);
    long i;
    ULONG t0, dt;
    int err;

    for (i = 0; i < SPLIT_TASKS; i++) {
        struct SplitTask *st = &SplitTasks[i];

        if (st->task != me)
            continue;
        if (!st->rcvOk || st->rcvShared != (LONG)s || st->base == NULL)
            break;
        *handled = TRUE;
        t0 = ML_TimeTicks();
        err = (int)__recvfrom(st->base, st->rcvLocal, buffer, size, 0, (struct sockaddr *)remoteAddr, addrLen);
        dt = ML_TimeTicks() - t0;
        st->rfN++;
        st->rfSum += dt;
        if (dt > st->rfMax)
            st->rfMax = dt;
        if (dt > SplitTk5ms)
            st->rfSlow++;
        if (err < 0 && st->rcvMask != 0 && LastSocketError() == EINTR)
            SetSignal(0, st->rcvMask);       /* como pollSockets: la senal de corte se limpia; el nucleo mira el indicador de parada */
        return err;
    }
    *handled = FALSE;
    return 0;
}

/* 0.1.327: apunta lo que tardo un recvfrom (base compartida) en la casilla del hilo que llama; sin bloqueo. Solo SplitMode. */
static void SplitNoteRecv(ULONG us)   /* us: ciclos del reloj E (0.1.328) */
{
    struct Task *me = FindTask(NULL);
    long i;

    for (i = 0; i < SPLIT_TASKS; i++) {
        if (SplitTasks[i].task == me) {
            SplitTasks[i].rfN++;
            SplitTasks[i].rfSum += us;
            if (us > SplitTasks[i].rfMax)
                SplitTasks[i].rfMax = us;
            if (us > SplitTk5ms)
                SplitTasks[i].rfSlow++;
            return;
        }
    }
}

/* 0.1.327: vuelca los tiempos de la casilla en MLSplit.log (al acabar el hilo). */
static void SplitStatsDump(struct SplitTask *st, struct Task *me)
{
    const char *name = (me->tc_Node.ln_Name != NULL) ? me->tc_Node.ln_Name : "?";
    ULONG n = (st->calls > 2) ? st->calls - 2 : 0;

    if (n == 0 && st->rfN == 0)
        return;
    /* 0.1.328: las sumas y maximos estan en ciclos del reloj E; la media se pasa a us despues de dividir */
    SplitTrace("tiempos(us) de %s: esperas %lu; preparar media %lu max %lu; tras la espera media %lu max %lu",
               name, (unsigned long)n,
               (unsigned long)(n ? ML_TimeTicksToUs(st->prepSum / n) : 0), (unsigned long)ML_TimeTicksToUs(st->prepMax),
               (unsigned long)(n ? ML_TimeTicksToUs(st->postSum / n) : 0), (unsigned long)ML_TimeTicksToUs(st->postMax));
    SplitTrace("tiempos(us) de %s: recvfrom %lu llamadas, media %lu max %lu, mas de 5 ms: %lu",
               name, (unsigned long)st->rfN,
               (unsigned long)(st->rfN ? ML_TimeTicksToUs(st->rfSum / st->rfN) : 0), (unsigned long)ML_TimeTicksToUs(st->rfMax),
               (unsigned long)st->rfSlow);
    SplitTrace("tiempos(us) de %s: entre esperas %lu, media %lu max %lu, mas de 20 ms: %lu",
               name, (unsigned long)st->gapN,
               (unsigned long)(st->gapN ? ML_TimeTicksToUs(st->gapSum / st->gapN) : 0), (unsigned long)ML_TimeTicksToUs(st->gapMax),
               (unsigned long)st->gapSlow);
}

/*
 * Fin de hilo (ML_ThreadSetExitHook): la tarea que llama cierra sus copias y su base. Solo la tarea duena toca
 * esas cosas. Las tareas que no son hilos del nucleo no pasan por aqui y conservan su base hasta que acabe el programa.
 */
static void SplitTaskDone(void)
{
    struct Task *me = FindTask(NULL);
    struct SplitTask *st;
    LONG i;

    if (me == OwnerTask)
        return;
    SplitRingRelease();
    st = SplitFind(me, FALSE);
    if (st == NULL) {
        /* 0.2.1 (TEMPORAL, diagnostico): el gancho se llama pero el hilo nunca espero con SplitWaitSelect */
        SplitTrace("fin de hilo a los %lu ms: sin casilla (nunca espero con SplitWaitSelect)", DIAGMS());
        SplitTraceFlush();
        return;
    }
    SplitStatsDump(st, me);
    SplitTrace("fin de hilo: cierra %ld copias y su base %08lx", (long)st->ncopy, (unsigned long)st->base);
    if (st->base != NULL) {
        for (i = 0; i < st->ncopy; i++)
            __CloseSocket(st->base, st->copy[i].local);
        CloseLibrary(st->base);
    }
    SplitTrace("fin de hilo hecho");
    SplitTraceFlush();               /* 0.1.329 */
    SplitFree(st);
}

/*
 * Avisa de que el socket compartido "s" se va a cerrar o se acaba de cerrar (se llama antes y despues de CloseSocket):
 * las copias guardadas de ese numero de descriptor dejan de valer. No hace nada fuera de SplitMode.
 */
void ML_SockNoteClose(SOCKET s)
{
    if (!SplitMode || s < 0 || s >= SPLIT_MAXFD)
        return;
    ObtainSemaphore(&SplitLock);
    CloseGen[s]++;
    ReleaseSemaphore(&SplitLock);
    if (CloseGen[s] <= 2)
        SplitTrace("cierre del compartido %ld (generacion %lu)", (long)s, (unsigned long)CloseGen[s]);
}

/* ------------------------------------------------------------------------------------------------------
 * 0.1.318: vigilante (solo SplitMode; 0.1.319: su propio fichero MLWatch.log, prioridad 8, lista de tareas listas, contadores de exec). Con la 0.1.316 en Miami el programa se queda congelado tras el primer paquete de
 * video y MLSplit.log no dice donde (MLBase HRECVC/HRECVS/HRECVN 0.1.317: la lectura tras despertar con la copia es segura).
 * Un hilo propio, que NO usa sockets, escribe en PROGDIR:MLSplit.log un volcado cada 2 s los primeros 30 s y cada 10 s
 * despues (como mucho 400 volcados): por cada hilo del nucleo, su estado de exec (2 corriendo, 3 listo, 4 esperando), la
 * mascara de senales que espera, cuantas esperas ha hecho y con cuantas hubo datos (y lo que sumo desde el volcado
 * anterior), que esta haciendo ahora dentro de SplitWaitSelect y desde hace cuanto, y 8 palabras en bruto de su pila
 * (donde exec guarda el contexto con la direccion de retorno; SIN verificar el marco en el Amiga). Si entre dos volcados
 * ningun hilo avanzo, lo dice. Con Roadshow no se crea.
 * Revertir: quitar este bloque, SplitWatchStart/SplitWatchStop de MiamiInit/MiamiCleanup, los campos nuevos de SplitTask
 * y sus escrituras en SplitWaitSelect, y ML_ThreadEnum (plat_thread.c, plat_internal.h).
 * ------------------------------------------------------------------------------------------------------ */
#define SPLIT_WATCH_MAXDUMPS 600
#define SPLIT_WATCH_FILE "PROGDIR:MLWatch.log"
#define SPLIT_WATCH_READY 12

static PLT_THREAD WatchThread;
static BOOL WatchRunning;
static volatile BOOL WatchStop;
static ULONG WatchPrevCalls[SPLIT_TASKS];
static ULONG WatchPrevHits[SPLIT_TASKS];
static ULONG WatchPrevOwner;
static ULONG WatchTotCalls, WatchTotHits;
static ULONG WatchPrevDisp, WatchPrevIdle;
static ULONG WatchDumpNo;

/*
 * 0.1.319: el vigilante escribe en SU fichero (PROGDIR:MLWatch.log) sin semaforos ni nada que comparta con los hilos de red:
 * con la 0.1.318 dejo de escribir justo cuando se congelo todo (SplitTrace toma un semaforo y ML_ThreadEnum tomaba el del
 * registro de hilos). Cada linea abre el fichero, escribe y cierra, como SplitTrace.
 */
#define SPLIT_WATCH_BUFSZ 16384
static char WatchBuf[SPLIT_WATCH_BUFSZ];
static ULONG WatchLen;

/* 0.1.329: escribe el buffer del vigilante (una sola vez por volcado: antes eran un Open/Write/Close por linea, ~100 por segundo). */
static void WatchFlush(void)
{
    BPTR fh;

    if (WatchLen == 0)
        return;
    fh = Open((CONST_STRPTR)SPLIT_WATCH_FILE, MODE_READWRITE);
    if (fh != 0) {
        Seek(fh, 0, OFFSET_END);
        Write(fh, (CONST APTR)WatchBuf, (LONG)WatchLen);
        Close(fh);
    }
    WatchLen = 0;
}

static void WatchLine(const char *format, ...)
{
    char line[220];
    va_list ap;
    LONG n = 0;

    va_start(ap, format);
    vsnprintf(line, sizeof(line) - 2, format, ap);
    va_end(ap);
    while (line[n] != 0 && n < (LONG)sizeof(line) - 2)
        n++;
    line[n++] = '\n';
    if (WatchLen + (ULONG)n > SPLIT_WATCH_BUFSZ)
        WatchFlush();
    memcpy(&WatchBuf[WatchLen], line, (size_t)n);
    WatchLen += (ULONG)n;
}

static void WatchOne(void *ctx, const struct MLTaskSnap *snap, const char *name)
{
    struct SplitTask *st = NULL;
    long i;
    ULONG calls = 0, hits = 0, dcalls = 0, dhits = 0;
    const char *where = "sin base propia (no ha esperado con SplitWaitSelect)";
    ULONG ms = 0;

    (void)ctx;
    if (snap->task == FindTask(NULL))
        return;
    for (i = 0; i < SPLIT_TASKS; i++)
        if (SplitTasks[i].task == snap->task) {
            st = &SplitTasks[i];
            break;
        }
    if (st != NULL) {
        calls = st->calls;
        hits = st->hits;
        dcalls = calls - WatchPrevCalls[i];
        dhits = hits - WatchPrevHits[i];
        WatchPrevCalls[i] = calls;
        WatchPrevHits[i] = hits;
        where = st->where != NULL ? st->where : "?";
        ms = (SplitClock - st->whereClock) * 250UL;
        WatchTotCalls += calls;
        WatchTotHits += hits;
    }
    WatchLine("  %s %08lx pri %ld est %lu espera %08lx recib %08lx | esperas %lu (+%lu) datos %lu (+%lu) | %s, %lu ms",
              name, (unsigned long)snap->task, (long)snap->pri, (unsigned long)snap->state, (unsigned long)snap->sigwait,
              (unsigned long)snap->sigrecvd, (unsigned long)calls, (unsigned long)dcalls, (unsigned long)hits,
              (unsigned long)dhits, where, (unsigned long)ms);
    /* La pila en bruto solo en los primeros volcados y solo si esta esperando: (0.1.319) 24 palabras desde tc_SPReg. */
    if (snap->nw == 24 && snap->state == TS_WAIT && WatchDumpNo <= 12UL) {
        long k;

        for (k = 0; k < 24; k += 8)
            WatchLine("    pila+%ld: %08lx %08lx %08lx %08lx %08lx %08lx %08lx %08lx", (long)(k * 4),
                      (unsigned long)snap->w[k], (unsigned long)snap->w[k + 1], (unsigned long)snap->w[k + 2],
                      (unsigned long)snap->w[k + 3], (unsigned long)snap->w[k + 4], (unsigned long)snap->w[k + 5],
                      (unsigned long)snap->w[k + 6], (unsigned long)snap->w[k + 7]);
    }
}

/* Escribe el numero (con signo) en buf y devuelve cuantos caracteres uso. */
static long WatchNum(char *buf, long v)
{
    char tmp[12];
    long n = 0, k = 0;
    unsigned long u = v < 0 ? (unsigned long)(-v) : (unsigned long)v;

    if (v < 0)
        buf[k++] = '-';
    do {
        tmp[n++] = (char)('0' + (u % 10UL));
        u /= 10UL;
    } while (u != 0 && n < 11);
    while (n > 0)
        buf[k++] = tmp[--n];
    return k;
}

/*
 * Tareas LISTAS para correr (lista TaskReady de exec) en este instante, con su prioridad: si un hilo no espera nunca y
 * deja sin CPU a los demas, sale aqui. El vigilante ya esta corriendo (no esta en la lista).
 */
static void WatchReady(void)
{
    char names[SPLIT_WATCH_READY][20];
    BYTE pris[SPLIT_WATCH_READY];
    long n = 0, i, total = 0;
    struct Node *nd;
    char buf[200];
    long len = 0;

    Forbid();
    for (nd = SysBase->TaskReady.lh_Head; nd->ln_Succ != NULL; nd = nd->ln_Succ) {
        total++;
        if (n < SPLIT_WATCH_READY) {
            const char *nm = nd->ln_Name != NULL ? nd->ln_Name : "?";
            long k;

            for (k = 0; nm[k] != 0 && k < 19; k++)
                names[n][k] = nm[k];
            names[n][k] = 0;
            pris[n] = nd->ln_Pri;
            n++;
        }
    }
    Permit();
    /* Sin sprintf (como SplitTrace: solo vsnprintf, que es lo que usa plat_main.c): se arma a mano. */
    {
        static const char head[] = "  listos para correr: ";
        long k;

        for (k = 0; head[k] != 0; k++)
            buf[len++] = head[k];
        len += WatchNum(buf + len, total);
        for (i = 0; i < n && len < 170; i++) {
            buf[len++] = ' ';
            for (k = 0; names[i][k] != 0; k++)
                buf[len++] = names[i][k];
            buf[len++] = '(';
            len += WatchNum(buf + len, (long)pris[i]);
            buf[len++] = ')';
        }
        buf[len] = 0;
    }
    WatchLine("%s", buf);
}

static void WatchMainEvents(void)
{
    ULONG head = MainEvHead, now = (ULONG)PltGetMicroseconds(), j, first;

    if (head == 0UL)
        return;
    first = head > 20UL ? head - 20UL : 0UL;
    WatchLine("  principal: %lu eventos; ultimos (hace us, codigo, arg):", (unsigned long)head);
    for (j = first; j < head; j++) {
        ULONG c = MainEvCode[j & (MAIN_EV_N - 1)];

        WatchLine("    -%lu  %lu %s  %ld", (unsigned long)(now - MainEvUs[j & (MAIN_EV_N - 1)]), (unsigned long)c,
                  c < SPLIT_EV_NAMES ? SplitEvName[c] : "?", (long)MainEvArg[j & (MAIN_EV_N - 1)]);
    }
}

static void WatchDump(ULONG quarters)
{
    ULONG prevCalls = WatchTotCalls, prevHits = WatchTotHits, owner = OwnerCalls;
    ULONG disp = SysBase->DispCount, idle = SysBase->IdleCount;

    WatchTotCalls = 0;
    WatchTotHits = 0;
    WatchDumpNo++;
    WatchLine("--- t=%lu s: duena %lu esperas (+%lu) %s | exec: despachos +%lu, reposo +%lu, Forbid %ld, Disable %ld ---",
              (unsigned long)(quarters / 4UL), (unsigned long)owner, (unsigned long)(owner - WatchPrevOwner),
              OwnerIn ? "dentro de WaitSelect" : "fuera", (unsigned long)(disp - WatchPrevDisp),
              (unsigned long)(idle - WatchPrevIdle), (long)(BYTE)SysBase->TDNestCnt, (long)(BYTE)SysBase->IDNestCnt);
    WatchPrevOwner = owner;
    WatchPrevDisp = disp;
    WatchPrevIdle = idle;
    WatchReady();
    /* 0.1.322: la tarea que abrio SocketBase (la principal): estado y senales; se mira bajo Forbid y se escribe despues */
    {
        struct Task *ot = OwnerTask;
        UBYTE ostate = 0;
        BYTE opri = 0;
        ULONG owait = 0, orecv = 0, oalloc = 0;
        BOOL alive = FALSE;
        struct Node *nd;

        Forbid();
        for (nd = SysBase->TaskWait.lh_Head; nd->ln_Succ != NULL; nd = nd->ln_Succ)
            if (nd == (struct Node *)ot)
                alive = TRUE;
        for (nd = SysBase->TaskReady.lh_Head; nd->ln_Succ != NULL; nd = nd->ln_Succ)
            if (nd == (struct Node *)ot)
                alive = TRUE;
        if (ot != NULL && alive) {
            ostate = ot->tc_State;
            opri = ot->tc_Node.ln_Pri;
            owait = ot->tc_SigWait;
            orecv = ot->tc_SigRecvd;
            oalloc = ot->tc_SigAlloc;
        }
        Permit();
        if (alive)
            WatchLine("  principal %08lx pri %ld est %lu espera %08lx recib %08lx asignadas %08lx", (unsigned long)ot, (long)opri,
                      (unsigned long)ostate, (unsigned long)owait, (unsigned long)orecv, (unsigned long)oalloc);
        else
            WatchLine("  principal %08lx: no esta en espera ni lista (corriendo, o ya no existe)", (unsigned long)ot);
    }
    if (!ML_ThreadEnum(WatchOne, NULL))
        WatchLine("  AVISO: el semaforo del registro de hilos lo tiene otro hilo; no se listan los hilos");
    else if (quarters > 8UL && WatchTotCalls == prevCalls && WatchTotHits == prevHits)
        WatchLine("  AVISO: ningun hilo ha hecho esperas nuevas desde el volcado anterior");
    WatchMainEvents();
    WatchLine("--- fin del volcado t=%lu s ---", (unsigned long)(quarters / 4UL));
    WatchFlush();                    /* 0.1.329 */
}

static void SplitWatchMain(void *context)
{
    ULONG quarters = 0;
    ULONG dumps = 0;

    (void)context;
    SetTaskPri(FindTask(NULL), 8);   /* por encima de los hilos de red (3 y 4), por debajo de los manejadores de disco (10) */
    WatchPrevDisp = SysBase->DispCount;
    WatchPrevIdle = SysBase->IdleCount;
    WatchLine("vigilante: empieza a los %lu ms (prioridad 8); SplitWaitSelect en %08lx; SocketBase %08lx", DIAGMS(),
              (unsigned long)SplitWaitSelect, (unsigned long)SocketBase);
    WatchFlush();
    while (!WatchStop) {
        PltSleepMs(250);
        /* 0.2.2 (TEMPORAL, diagnostico): hora de cada vuelta los 12 primeros ciclos (3 s), para ver si el sueno dura 250 ms o mas y quien pidio parar. */
        if (quarters < 12UL) {
            WatchLine("vigilante: vuelve del sueno a los %lu ms (ciclo %lu, parar=%ld)", DIAGMS(), (unsigned long)(quarters + 1UL), (long)WatchStop);
            WatchFlush();
        }
        SplitTraceFlush();           /* 0.1.329: la traza en memoria va a disco desde aqui, no desde los hilos de red */
        quarters++;
        SplitClock = quarters;
        /* Cada segundo los primeros 20 s (el congelado llego a ~1 s de empezar a recibir) y cada 10 s despues. */
        if (dumps < SPLIT_WATCH_MAXDUMPS && quarters % (quarters <= 80UL ? 4UL : 40UL) == 0) {
            WatchDump(quarters);
            dumps++;
        }
    }
    /* 0.2.1 (TEMPORAL, diagnostico): cuantos ciclos de 250 ms hizo; con 0 volcados dice si el bucle corrio o salio al instante. */
    WatchLine("vigilante: termina a los %lu ms tras %lu volcados y %lu ciclos de 250 ms", DIAGMS(), (unsigned long)dumps, (unsigned long)quarters);
    WatchFlush();
    SplitTraceFlush();
}

static void SplitWatchStart(void)
{
    BPTR wf;
    char wv[8];

    if (WatchRunning || !SplitTraceOk)
        return;
    /* 0.1.330: el vigilante (prioridad 8, escribe MLWatch.log) solo arranca si existe la variable ML_WATCH (SetEnv ML_WATCH 1). */
    if (GetVar((CONST_STRPTR)"ML_WATCH", (STRPTR)wv, (LONG)sizeof(wv), 0) < 0)
        return;
    if (!WatchFileMade) {                /* 0.2.3: no se vuelve a vaciar MLWatch.log en una segunda activacion */
        wf = Open((CONST_STRPTR)SPLIT_WATCH_FILE, MODE_NEWFILE);
        if (wf == 0)
            return;
        Close(wf);
        WatchFileMade = TRUE;
    }
    WatchStop = FALSE;
    SplitClock = 0;
    memset(WatchPrevCalls, 0, sizeof(WatchPrevCalls));
    memset(WatchPrevHits, 0, sizeof(WatchPrevHits));
    WatchPrevOwner = 0;
    WatchTotCalls = WatchTotHits = 0;
    WatchDumpNo = 0;
    if (PltCreateThread("MLSplitWatch", SplitWatchMain, NULL, &WatchThread) == 0)
        WatchRunning = TRUE;
}

static void SplitWatchStop(void)
{
    if (!WatchRunning)
        return;
    SplitTrace("0.2.2 SplitWatchStop: pide parar al vigilante a los %lu ms", DIAGMS());
    SplitTraceFlush();
    WatchStop = TRUE;
    PltJoinThread(&WatchThread);
    WatchRunning = FALSE;
}

/*
 * 0.1.296: bsdsocket.library no abrio. Se dice quien la abre y que hay en la lista de bibliotecas del
 * sistema (bsdsocket.doc: la biblioteca "may not even open for a Task"; Miami y AmiTCP la dan por proceso).
 * Con eso se distingue "no esta cargada" de "esta pero no se abre desde aqui".
 */
static void MiamiOpenDiag(void)
{
    struct Task *me = FindTask(NULL);
    struct Library *lib, *probe;
    BOOL listed = FALSE;
    UWORD ver = 0, rev = 0;
    ULONG cnt = 0;

    Forbid();
    lib = (struct Library *)FindName(&SysBase->LibList, (STRPTR)"bsdsocket.library");
    if (lib != NULL) {
        listed = TRUE;
        ver = lib->lib_Version;
        rev = lib->lib_Revision;
        cnt = lib->lib_OpenCnt;
    }
    Permit();
    Limelog("bsdsocket.library: abre la tarea \"%s\" (tipo %ld, %s)\n",
            me->tc_Node.ln_Name != NULL ? me->tc_Node.ln_Name : "?", (long)me->tc_Node.ln_Type,
            me->tc_Node.ln_Type == NT_PROCESS ? "Process" : "no es un Process");
    if (listed)
        Limelog("bsdsocket.library: esta en la lista de bibliotecas, version %lu.%lu, abierta %lu veces\n",
                (unsigned long)ver, (unsigned long)rev, (unsigned long)cnt);
    else
        Limelog("bsdsocket.library: NO esta en la lista de bibliotecas del sistema (la pila no la ha cargado)\n");
    probe = OpenLibrary("bsdsocket.library", 0);
    if (probe != NULL) {
        Limelog("bsdsocket.library: pidiendo cualquier version SI abre (version %lu.%lu): la pila no da la 4\n",
                (unsigned long)probe->lib_Version, (unsigned long)probe->lib_Revision);
        CloseLibrary(probe);
    } else
        Limelog("bsdsocket.library: pidiendo cualquier version tampoco abre\n");
}


/*
 * Pila que no es Roadshow: la llamada conjunta fallo con SocketBase abierta. Se prueba cada etiqueta por separado
 * (no se sabe cual rechazo), se elige de donde sale el errno y se decide SplitMode con las dos senales medidas con
 * MLBase STACK: SBTC_CAN_SHARE_LIBRARY_BASES rechazada y GETVAL SBTC_HAVE_ROADSHOWDATA_API sin TRUE (bsdsocket.doc de
 * Roadshow 1.8: TRUE si la API existe, FALSE o fallo si no; medido: Roadshow 1.15 devuelve 0 con dato 1, Miami
 * devuelve 1 y deja el dato). Devuelve 0.
 */
static int MiamiInit(void)
{
    struct TagItem tags[2];
    BOOL roadshowData = FALSE;

    if (SplitTraceOk) {                  /* 0.2.3: ya hubo una activacion antes en este proceso */
        SplitTrace("0.2.3 MiamiInit: SEGUNDA ACTIVACION, a los %lu ms", DIAGMS());
        SplitTraceFlush();
    }
    if (!DiagT0Set) {
        DiagT0 = (ULONG)PltGetMillis();
        DiagT0Set = TRUE;
    }
    InitSemaphore(&SplitLock);
    InitSemaphore(&SplitTraceLock);
    InitSemaphore(&SplitFlushLock);
    SplitTraceOk = FALSE;
    memset(SplitTasks, 0, sizeof(SplitTasks));
    memset((void *)CloseGen, 0, sizeof(CloseGen));
    SplitWarned = 0;
    OwnerTask = FindTask(NULL);
    ErrMode = ERRMODE_STACK;
    SharedErrno = 0;

    tags[1].ti_Tag = TAG_END;
    tags[1].ti_Data = 0;
    tags[0].ti_Tag = SBTM_SETVAL(SBTC_CAN_SHARE_LIBRARY_BASES);
    tags[0].ti_Data = TRUE;
    BaseShared = (SocketBaseTagList(tags) == 0);

    tags[0].ti_Tag = SBTM_SETVAL(SBTC_ERROR_HOOK);
    tags[0].ti_Data = (ULONG)&ErrorHook;
    if (SocketBaseTagList(tags) == 0) {
        ErrMode = ERRMODE_HOOK;
    } else {
        tags[0].ti_Tag = SBTM_SETVAL(SBTC_ERRNOLONGPTR);
        tags[0].ti_Data = (ULONG)&SharedErrno;
        if (SocketBaseTagList(tags) == 0)
            ErrMode = ERRMODE_PTR;
    }
    OtherErrno = (ErrMode != ERRMODE_HOOK);
    Net.GetErrno = OtherErrno ? MiamiGetErrno : NULL;      /* 0.3.3: antes lo decidia OtherErrno en ML_SockGetErrno/SetErrno */
    Net.SetErrno = OtherErrno ? MiamiSetErrno : NULL;

    if (!BaseShared) {
        tags[0].ti_Tag = SBTM_GETVAL(SBTC_HAVE_ROADSHOWDATA_API);
        tags[0].ti_Data = 0;
        if (SocketBaseTagList(tags) == 0 && tags[0].ti_Data != 0)
            roadshowData = TRUE;
        if (roadshowData)
            Limelog("bsdsocket.library: rechaza compartir bases pero dice tener la API RoadshowData: se sigue con la base compartida\n");
        else {
            BPTR tf = TraceFileMade ? 0 : Open((CONST_STRPTR)SPLIT_TRACE_FILE, MODE_NEWFILE);   /* 0.1.316: traza que sobrevive a un guru */

            if (TraceFileMade) {         /* 0.2.3: no se vuelve a vaciar; las lineas de la segunda activacion van detras */
                SplitTraceOk = TRUE;
            } else if (tf != 0) {
                Close(tf);
                SplitTraceOk = TRUE;
                TraceFileMade = TRUE;
            }
            SplitMode = TRUE;
            SetNetHooks();                /* 0.3.3 */
            SplitTrace("SplitMode activo; tarea duena de SocketBase %08lx; SocketBase %08lx; errno modo %ld",
                       (unsigned long)OwnerTask, (unsigned long)SocketBase, (long)ErrMode);
            ML_ThreadSetExitHook(SplitTaskDone);
            ML_ThreadSetMarkHook(SplitThreadMark);   /* 0.1.322 */
            SplitRingDumped = FALSE;
            MainEvTask = FindTask(NULL);  /* 0.1.324: SplitRingOn ya no se activa (anillo por hilo retirado) */
            {                             /* 0.2.4: lectura directa con plazo en la base del hilo; SetEnv ML_SPLITRECV 0 la apaga */
                char rv[8];

                SplitRecvOn = TRUE;
                if (GetVar((CONST_STRPTR)"ML_SPLITRECV", (STRPTR)rv, (LONG)sizeof(rv), 0) >= 0 && rv[0] == '0')
                    SplitRecvOn = FALSE;
                SplitTrace("0.2.4 MiamiInit: lectura directa de UDP con plazo en la base del hilo %s (ML_SPLITRECV)", SplitRecvOn ? "ACTIVA" : "apagada");
            }
            SplitWatchStart();
            SplitTrace("0.2.2 MiamiInit: SplitMode encendido; vigilante %s", WatchRunning ? "arrancado" : "no arrancado (sin ML_WATCH o sin MLWatch.log)");
            SplitTraceFlush();
        }
    }

    Limelog("bsdsocket.library %lu.%lu abierta; base compartida entre hilos: %s; errno: %s\n",
            (unsigned long)SocketBase->lib_Version, (unsigned long)SocketBase->lib_Revision,
            BaseShared ? "aceptado por la pila" : "la pila no lo declara",
            ErrMode == ERRMODE_HOOK ? "gancho por tarea" :
            ErrMode == ERRMODE_PTR ? "variable comun a todos los hilos" : "Errno() de la biblioteca");
    if (SplitMode)
        Limelog("bsdsocket.library: pila que no es Roadshow: cada hilo duerme con su propia base (0.1.315, sin probar en Moonlight)\n");
    return 0;
}

/* Cierre: quita el gancho de fin de hilo y dice cuantas tareas no devolvieron su base. */
static void MiamiCleanup(void)
{
    long i, left = 0;

    SplitTrace("0.2.2 MiamiCleanup: empieza a los %lu ms; vigilante %s", DIAGMS(), WatchRunning ? "en marcha" : "parado");
    SplitTraceFlush();
    ML_SockDumpRing();                   /* 0.1.320: si no se volco ya (Ctrl-C), se vuelca ahora */
    MainEvTask = NULL;
    ML_ThreadSetMarkHook(NULL);                  /* 0.1.322 */
    SplitWatchStop();
    SplitTraceFlush();                           /* 0.1.329 */
    ML_ThreadSetExitHook(NULL);
    for (i = 0; i < SPLIT_TASKS; i++)
        if (SplitTasks[i].task != NULL)
            left++;
    if (left != 0)
        Limelog("bsdsocket.library: %ld tareas no cerraron su base propia (no son hilos del nucleo); siguen abiertas hasta que acabe el programa\n", left);
    SplitMode = FALSE;
    ClearNetHooks();                     /* 0.3.3 (los ganchos de errno no se tocan: OtherErrno tampoco se apagaba) */
    SplitTrace("0.2.2 MiamiCleanup: SplitMode apagado a los %lu ms", DIAGMS());
    SplitTraceFlush();
}

/*
 * 0.2.3 (TEMPORAL, diagnostico): lo llama plat_main.c en cada initializePlatform/cleanupPlatform con el contador antes y despues.
 * Deja una linea en MLSplit.log (con la tarea que llama y los ms desde la primera MiamiInit) y la vuelca. Con Roadshow la traza no
 * existe (SplitTraceOk FALSE) y no hace nada. Revertir: quitar esta funcion y sus llamadas de plat_main.c.
 */
void ML_SockCount(const char *what, long before, long after)
{
    if (!SplitTraceOk)
        return;
    SplitTrace("0.2.3 %s: InitCount %ld -> %ld, a los %lu ms", what, before, after, DIAGMS());
    SplitTraceFlush();
}
