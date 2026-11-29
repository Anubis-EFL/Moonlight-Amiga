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
 * tick.c - el temporizador periodico. Ver tick.h.
 *
 * SIN PROBAR en el Amiga.
 */
#include <exec/types.h>
#include <exec/ports.h>
#include <exec/io.h>
#include <devices/timer.h>
#include <proto/exec.h>

#include "tick.h"

static struct MsgPort *Port;
static struct timerequest *Req;
static int DevOpen, Pending;

int ML_TickOpen(void)
{
	Port = CreateMsgPort();
	if (Port == NULL)
		return -1;
	Req = (struct timerequest *)CreateIORequest(Port, sizeof(struct timerequest));
	if (Req == NULL)
	{
		ML_TickClose();
		return -1;
	}
	/* UNIT_MICROHZ: plazos de milisegundos (el reloj de presentacion los pide de 16 ms). Si no, UNIT_VBLANK, que redondea al refresco. */
	if (OpenDevice((CONST_STRPTR)TIMERNAME, UNIT_MICROHZ, (struct IORequest *)Req, 0) != 0 &&
	    OpenDevice((CONST_STRPTR)TIMERNAME, UNIT_VBLANK, (struct IORequest *)Req, 0) != 0)
	{
		ML_TickClose();
		return -1;
	}
	DevOpen = 1;
	return 0;
}

ULONG ML_TickMask(void)
{
	return Port != NULL ? 1UL << Port->mp_SigBit : 0;
}

void ML_TickStart(ULONG ms)
{
	if (!DevOpen || Pending)
		return;
	Req->tr_node.io_Command = TR_ADDREQUEST;
	Req->tr_time.tv_secs = ms / 1000;
	Req->tr_time.tv_micro = (ms % 1000) * 1000;
	SendIO((struct IORequest *)Req);
	Pending = 1;
}

void ML_TickRestart(ULONG ms)
{
	if (!DevOpen)
		return;
	if (Pending)
	{
		AbortIO((struct IORequest *)Req);
		WaitIO((struct IORequest *)Req);
		Pending = 0;
		SetSignal(0, 1UL << Port->mp_SigBit); /* por si el aviso llego a la vez: se borra la senal */
	}
	ML_TickStart(ms);
}

void ML_TickAck(void)
{
	if (Port != NULL && Pending)
	{
		GetMsg(Port);
		Pending = 0;
	}
}

void ML_TickClose(void)
{
	if (Pending)
	{
		AbortIO((struct IORequest *)Req);
		WaitIO((struct IORequest *)Req);
		Pending = 0;
	}
	if (DevOpen)
	{
		CloseDevice((struct IORequest *)Req);
		DevOpen = 0;
	}
	if (Req != NULL)
	{
		DeleteIORequest((struct IORequest *)Req);
		Req = NULL;
	}
	if (Port != NULL)
	{
		DeleteMsgPort(Port);
		Port = NULL;
	}
}
