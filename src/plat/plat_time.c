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
 * plat_time.c - tiempo de la capa de plataforma: reloj de microsegundos y
 * esperas, todo con timer.device. Sin tocar
 * hardware: el reloj es ReadEClock() de la biblioteca.
 */
#include <exec/types.h>
#include <exec/memory.h>
#include <exec/io.h>
#include <devices/timer.h>
#include <proto/exec.h>
#include <proto/timer.h>

#include <stdint.h>

#include "../../core/amiga/Platform.h"
#include "plat_internal.h"

/* TimerBase lo pide proto/timer.h (ReadEClock). */
struct Device *TimerBase;

static struct MsgPort *MasterPort;
static struct timerequest *MasterReq;   /* solo para tener Device y Unit que copiar */
static ULONG EFreq;                     /* ciclos del reloj E por segundo */
static uint64_t EStart;                 /* valor del reloj al abrir */
static long Refs;

static uint64_t eclock_now(void)
{
    struct EClockVal ev;
    ReadEClock(&ev);
    return ((uint64_t)ev.ev_hi << 32) | ev.ev_lo;
}

int ML_TimeOpen(void)
{
    if (Refs > 0) {
        Refs++;
        return 0;
    }
    MasterPort = CreateMsgPort();
    if (MasterPort == NULL)
        return -1;
    MasterReq = (struct timerequest *)CreateIORequest(MasterPort, sizeof(struct timerequest));
    if (MasterReq == NULL) {
        DeleteMsgPort(MasterPort);
        MasterPort = NULL;
        return -1;
    }
    if (OpenDevice((CONST_STRPTR) "timer.device", UNIT_MICROHZ, (struct IORequest *)MasterReq, 0) != 0) {
        DeleteIORequest((struct IORequest *)MasterReq);
        DeleteMsgPort(MasterPort);
        MasterReq = NULL;
        MasterPort = NULL;
        return -1;
    }
    TimerBase = MasterReq->tr_node.io_Device;
    {
        struct EClockVal ev;
        EFreq = ReadEClock(&ev);
        EStart = ((uint64_t)ev.ev_hi << 32) | ev.ev_lo;
    }
    Refs = 1;
    return 0;
}

void ML_TimeClose(void)
{
    if (Refs == 0)
        return;
    if (--Refs > 0)
        return;
    CloseDevice((struct IORequest *)MasterReq);
    DeleteIORequest((struct IORequest *)MasterReq);
    DeleteMsgPort(MasterPort);
    MasterReq = NULL;
    MasterPort = NULL;
    TimerBase = NULL;
}

/* El nucleo llama a PltTicksInit() al arrancar (initializePlatform). */
void PltTicksInit(void)
{
    ML_TimeOpen();
}

uint64_t PltGetMicroseconds(void)
{
    uint64_t t;
    if (Refs == 0 || EFreq == 0)
        return 0;
    t = eclock_now() - EStart;
    /* (t / f) * 1e6 + (t % f) * 1e6 / f: sin desbordar con 64 bits */
    return (t / EFreq) * 1000000ULL + ((t % EFreq) * 1000000ULL) / EFreq;
}

/*
 * 0.1.328: reloj barato para el diagnostico de plat_sock.c (SplitMode): palabra baja de ReadEClock, sin divisiones de 64 bits.
 * La 0.1.327 usaba PltGetMicroseconds() ocho veces por paquete y el flujo con Miami cayo a 1-2 fotogramas por segundo.
 * Las diferencias se hacen en ciclos (ULONG sin signo; vuelve a cero cada ~100 min a 709379 Hz) y se pasan a us al volcar.
 */
ULONG ML_TimeTicks(void)
{
    struct EClockVal ev;

    if (Refs == 0)
        return 0;
    ReadEClock(&ev);
    return ev.ev_lo;
}

ULONG ML_TimeTicksToUs(ULONG ticks)
{
    if (EFreq == 0)
        return 0;
    return (ULONG)(((uint64_t)ticks * 1000000ULL) / EFreq);
}

ULONG ML_TimeUsToTicks(ULONG us)
{
    return (ULONG)(((uint64_t)us * EFreq) / 1000000ULL);
}

uint64_t PltGetMillis(void)
{
    return PltGetMicroseconds() / 1000ULL;
}

ULONG ML_TimeSleep(ULONG ms, ULONG extraMask)
{
    struct MsgPort *port;
    struct timerequest *req;
    ULONG got = 0, portMask, sigs;

    if (ms == 0 || Refs == 0)
        return 0;
    port = CreateMsgPort();
    if (port == NULL)
        return 0;
    req = (struct timerequest *)CreateIORequest(port, sizeof(struct timerequest));
    if (req == NULL) {
        DeleteMsgPort(port);
        return 0;
    }
    /* Misma unidad que la peticion maestra: no se vuelve a abrir el dispositivo. */
    req->tr_node.io_Device = MasterReq->tr_node.io_Device;
    req->tr_node.io_Unit = MasterReq->tr_node.io_Unit;
    req->tr_node.io_Command = TR_ADDREQUEST;
    req->tr_time.tv_secs = ms / 1000;
    req->tr_time.tv_micro = (ms % 1000) * 1000;

    portMask = 1UL << port->mp_SigBit;
    SendIO((struct IORequest *)req);
    ML_ThreadMark(6, NULL, (long)ms);        /* 0.1.323: solo SplitMode */
    sigs = Wait(portMask | extraMask);
    ML_ThreadMark(7, NULL, (long)sigs);
    got = sigs & extraMask;
    if ((sigs & portMask) == 0) {
        /* salio por una senal extra: se cancela la espera */
        AbortIO((struct IORequest *)req);
    }
    WaitIO((struct IORequest *)req);
    DeleteIORequest((struct IORequest *)req);
    DeleteMsgPort(port);
    return got;
}

void PltSleepMs(uint32_t ms)
{
    ML_TimeSleep(ms, 0);
}
