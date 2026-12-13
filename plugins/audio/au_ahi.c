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
 * au_ahi.c - ahi.mlplug: la salida de sonido por AHI (ahi.device).
 *
 * Se usa la interfaz de DISPOSITIVO de AHI (OpenDevice, CMD_WRITE con
 * SendIO), la misma que el ejemplo PlayTest del SDK de AHI: no hace falta
 * ninguna llamada de biblioteca, y AHI se encarga de adaptar frecuencia y
 * formato a lo que tenga la tarjeta (en este equipo, videocore.audio por
 * HDMI). Se escribe PCM de 16 bits estereo a 48000 Hz tal cual sale de Opus.
 *
 * Como se reproduce sin cortes:
 *
 *   - Se juntan varios paquetes en un BLOQUE de unos 60 ms; hay NUM_CHUNKS
 *     bloques (360 ms de cola maxima).
 *   - Cada bloque es una peticion CMD_WRITE. Una peticion nueva se ENCADENA a
 *     la anterior (ahir_Link) para que empiece justo cuando acabe esta.
 *   - En AHI van como mucho AHI_MAXQ peticiones a la vez (la que suena y la
 *     siguiente), como en PlayTest. Los demas bloques llenos esperan en una
 *     cola propia y se mandan cuando AHI devuelve uno. (0.1.13 a 0.1.15:
 *     con cuatro encadenadas AHI se paraba tras unos 6 bloques; con dos,
 *     MLATest suena seguido.)
 *   - Si ya no queda ningun bloque libre, el paquete se TIRA (se cuenta en
 *     PacketsDropped): mejor un salto que ir cada vez mas atrasado.
 *
 * MLAA_AHIMode: con la interfaz de dispositivo solo se puede elegir la
 * UNIDAD de AHI (0 a 3), que es lo que hace este plugin; el modo de audio
 * concreto lo decide AHI por sus preferencias. Un valor fuera de 0 a 3 se
 * toma como 0.
 *
 * MLAA_SwapChannels (API 1.32, audio.ahiswap): intercambia izquierda y derecha
 * al copiar cada paquete al bloque (AHI_Write). Es un arreglo para equipos donde
 * el controlador de Paula de AHI saca los canales al reves. Con
 * AHIpaulaSwapChannels puesta en AHI y esta opcion a la vez se intercambia dos
 * veces.
 *
 * SIN PROBAR en el Amiga.
 */
#include <exec/types.h>
#include <exec/memory.h>
#include <proto/exec.h>
#include <devices/ahi.h>

#include <moonlight/version.h>
#include <moonlight/plugdef.h>

#include "au_internal.h"

#define NUM_CHUNKS 6 /* bloques en cola como mucho */
/*
 * Peticiones de AHI: el doble que bloques y usadas en ronda. Una peticion
 * puede estar enlazada (ahir_Link) por la siguiente: si se reutilizara en
 * cuanto vuelve, la que la esperaba pasaria a esperar a la nueva y todo se
 * quedaria parado en un ciclo (0.1.13: 6 bloques enviados, 2 devueltos). En
 * ronda, una peticion no se reutiliza hasta que han pasado NUM_REQS - 1 envios.
 */
#define NUM_REQS 8
#define AHI_MAXQ 2 /* peticiones en AHI a la vez */
/*
 * Tamano del bloque: 60 ms a 48000 Hz (0.1.20; antes 20 ms). AHI devuelve una
 * peticion cuando EMPIEZA la siguiente y este plugin solo se entera al llamarle
 * (una vez por paquete, cada 20 ms): con bloques de 20 ms y dos en vuelo, la
 * siguiente llegaba justo tarde y AHI se quedaba sin datos casi un bloque de
 * cada cinco (0.1.19: 567 bloques de 960 muestras en 14 s = 80 % del ritmo,
 * y 19 % de paquetes tirados). Con 60 ms hay margen de sobra.
 */
#define CHUNK_FRAMES_TARGET 2880

const char ml_libname[] = "ahi.mlplug";
const char ml_libid[] = ML_VERSTAG("ahi.mlplug");

static LONG plug_init(void)
{
	return ML_OK;
}

const struct MLPlugDef ml_plugdef = {plug_init, 0};

/* Lo propio de esta salida, colgado de MLAudio.Out. */
struct AhiOut
{
	struct MsgPort *Port;
	struct AHIRequest *Req[NUM_REQS];
	BOOL ReqBusy[NUM_REQS]; /* la peticion esta en AHI */
	LONG ReqBuf[NUM_REQS];  /* bloque que lleva cada peticion */
	LONG NextReq;           /* siguiente peticion a usar (ronda) */
	WORD *Buf[NUM_CHUNKS];  /* PCM estereo entrelazado */
	BOOL Busy[NUM_CHUNKS];  /* el bloque esta en AHI */
	BOOL Used[NUM_CHUNKS];  /* el bloque se esta llenando, espera en la cola o esta en AHI */
	LONG ReadyQ[NUM_CHUNKS]; /* bloques llenos que esperan su turno, el mas antiguo primero */
	ULONG ReadyN;
	ULONG InFlight;         /* peticiones ahora en AHI */
	BOOL DeviceOpen;
	ULONG ChunkFrames;
	LONG Cur;   /* bloque que se esta llenando; -1 = ninguno (se tira) */
	ULONG Fill; /* muestras por canal ya en Cur */
	LONG Last;  /* ultima peticion enviada, para encadenar; -1 si no hay */
	ULONG Volume; /* formato fijo 16.16 de AHI: 0x10000 es el maximo */
	BOOL Swap;    /* MLAA_SwapChannels: se intercambian izquierda y derecha al copiar el PCM al bloque */
	struct MLAudioStats *St; /* contadores de diagnostico (los de MLAudio) */
};

/* ---- Abrir y cerrar el dispositivo --------------------------------------------------------- */

/* Abre ahi.device unidad @unit con una peticion nueva. NULL si no se puede. */
static struct AHIRequest *open_device(struct MsgPort **port_out, ULONG unit)
{
	struct MsgPort *port = CreateMsgPort();
	struct AHIRequest *req;

	if (!port)
		return 0;
	req = (struct AHIRequest *)CreateIORequest(port, sizeof(struct AHIRequest));
	if (!req)
	{
		DeleteMsgPort(port);
		return 0;
	}
	req->ahir_Version = 4;
	if (OpenDevice((CONST_STRPTR)AHINAME, unit, (struct IORequest *)req, 0))
	{
		DeleteIORequest((struct IORequest *)req);
		DeleteMsgPort(port);
		return 0;
	}
	*port_out = port;
	return req;
}

static void close_device(struct MsgPort *port, struct AHIRequest *req)
{
	CloseDevice((struct IORequest *)req);
	DeleteIORequest((struct IORequest *)req);
	DeleteMsgPort(port);
}

static LONG AHI_Probe(struct MLAudioCaps *caps)
{
	struct MsgPort *port;
	struct AHIRequest *req = open_device(&port, AHI_DEFAULT_UNIT);

	if (!req)
		return MLERR_NODEVICE;
	close_device(port, req);
	caps->MaxChannels = 2; /* por dispositivo no hay 5.1 */
	caps->Flags = 0;
	caps->MaxRate = AU_RATE;
	caps->Bits = 16;
	return ML_OK;
}

/* ---- Bloques ------------------------------------------------------------------------------------ */

/* Recoge las peticiones que AHI ya ha devuelto: sus bloques vuelven a estar libres. */
static void reap(struct AhiOut *o)
{
	struct Message *msg;
	ULONG i;

	while ((msg = GetMsg(o->Port)) != 0)
		for (i = 0; i < NUM_REQS; i++)
			if ((struct Message *)o->Req[i] == msg)
			{
				o->ReqBusy[i] = FALSE;
				o->Busy[o->ReqBuf[i]] = FALSE;
				o->Used[o->ReqBuf[i]] = FALSE;
				if (o->InFlight)
					o->InFlight--;
				o->St->BlocksDone++;
				if (o->Req[i]->ahir_Std.io_Error)
				{
					o->St->BlocksFailed++;
					o->St->LastIoError = (LONG)o->Req[i]->ahir_Std.io_Error;
				}
			}
}

/* Un bloque libre, o -1. */
static LONG acquire(struct AhiOut *o)
{
	LONG i;

	for (i = 0; i < NUM_CHUNKS; i++)
		if (!o->Used[i])
		{
			o->Used[i] = TRUE;
			return i;
		}
	return -1;
}

/* Manda el bloque @i a AHI, encadenado a la ultima peticion si esta sigue sonando. */
static void send_chunk(struct AhiOut *o, LONG i)
{
	LONG q = o->NextReq;
	struct AHIRequest *r = o->Req[q];

	r->ahir_Std.io_Command = CMD_WRITE;
	r->ahir_Std.io_Data = o->Buf[i];
	r->ahir_Std.io_Length = o->ChunkFrames * 4; /* 2 canales x 16 bits */
	r->ahir_Std.io_Offset = 0;
	r->ahir_Type = AHIST_S16S;
	r->ahir_Frequency = AU_RATE;
	r->ahir_Volume = o->Volume;
	r->ahir_Position = 0x8000; /* centrado */
	r->ahir_Link = (o->Last >= 0 && o->ReqBusy[o->Last]) ? o->Req[o->Last] : 0;
	o->ReqBuf[q] = i;
	o->ReqBusy[q] = TRUE;
	o->Busy[i] = TRUE;
	o->Last = q;
	o->NextReq = (q + 1) % NUM_REQS;
	o->St->BlocksSent++;
	o->InFlight++;
	SendIO((struct IORequest *)r);
}

/* Manda a AHI los bloques que esperan mientras haya sitio (AHI_MAXQ). */
static void pump(struct AhiOut *o)
{
	while (o->ReadyN && o->InFlight < AHI_MAXQ)
	{
		LONG i = o->ReadyQ[0], k;

		for (k = 1; k < (LONG)o->ReadyN; k++)
			o->ReadyQ[k - 1] = o->ReadyQ[k];
		o->ReadyN--;
		send_chunk(o, i);
	}
}

/* ---- Funciones de la salida ---------------------------------------------------------------------- */

static void AHI_Close(struct MLAudio *a);

static LONG AHI_Open(struct MLAudio *a, const struct TagItem *tags)
{
	struct AhiOut *o;
	ULONG unit = au_tag_data(tags, MLAA_AHIMode, 0);
	ULONG per, i;

	if (unit > 3)
		unit = AHI_DEFAULT_UNIT;
	o = (struct AhiOut *)AllocVec(sizeof(struct AhiOut), MEMF_PUBLIC | MEMF_CLEAR);
	if (!o)
		return MLERR_NOMEM;
	o->St = &a->Stats;
	o->Cur = -1;
	o->Last = -1;
	o->Volume = a->Volume * 0x10000UL / 100;
	o->Swap = au_tag_data(tags, MLAA_SwapChannels, FALSE) ? TRUE : FALSE;
	per = (CHUNK_FRAMES_TARGET + a->SamplesPerFrame / 2) / a->SamplesPerFrame;
	o->ChunkFrames = (per ? per : 1) * a->SamplesPerFrame;
	if (o->ChunkFrames > AU_MAX_FRAME)
		o->ChunkFrames = AU_MAX_FRAME;

	o->Req[0] = open_device(&o->Port, unit);
	if (!o->Req[0])
	{
		FreeVec(o);
		return MLERR_NODEVICE;
	}
	o->DeviceOpen = TRUE;
	for (i = 0; i < NUM_REQS; i++)
	{
		if (i > 0)
		{
			/* como en PlayTest: las demas peticiones son copias de la abierta */
			o->Req[i] = (struct AHIRequest *)AllocVec(sizeof(struct AHIRequest), MEMF_PUBLIC);
			if (o->Req[i])
				CopyMem(o->Req[0], o->Req[i], sizeof(struct AHIRequest));
		}
		if (!o->Req[i])
		{
			a->Out = o;
			AHI_Close(a); /* libera lo que hubiera */
			return MLERR_NOMEM;
		}
	}
	for (i = 0; i < NUM_CHUNKS; i++)
	{
		o->Buf[i] = (WORD *)AllocVec(o->ChunkFrames * 4, MEMF_PUBLIC | MEMF_CLEAR);
		if (!o->Buf[i])
		{
			a->Out = o;
			AHI_Close(a);
			return MLERR_NOMEM;
		}
	}
	a->Out = o;
	return ML_OK;
}

static void AHI_Close(struct MLAudio *a)
{
	struct AhiOut *o = (struct AhiOut *)a->Out;
	ULONG i;

	if (!o)
		return;
	if (o->DeviceOpen)
	{
		reap(o);
		for (i = 0; i < NUM_REQS; i++)
			if (o->ReqBusy[i])
			{
				AbortIO((struct IORequest *)o->Req[i]);
				WaitIO((struct IORequest *)o->Req[i]);
			}
	}
	for (i = 0; i < NUM_CHUNKS; i++)
		if (o->Buf[i])
			FreeVec(o->Buf[i]);
	for (i = 1; i < NUM_REQS; i++)
		if (o->Req[i])
			FreeVec(o->Req[i]);
	if (o->DeviceOpen)
		close_device(o->Port, o->Req[0]);
	FreeVec(o);
	a->Out = 0;
}

static LONG AHI_Write(struct MLAudio *a, const WORD *pcm, ULONG frames)
{
	struct AhiOut *o = (struct AhiOut *)a->Out;
	BOOL dropped = FALSE;

	reap(o);
	pump(o);
	while (frames)
	{
		ULONG n;

		if (o->Cur < 0)
		{
			o->Cur = acquire(o);
			o->Fill = 0;
		}
		if (o->Cur < 0)
		{
			dropped = TRUE; /* sin bloque libre: se tira lo que quede del paquete */
			break;
		}
		n = o->ChunkFrames - o->Fill;
		if (n > frames)
			n = frames;
		if (o->Swap)
		{
			/* AHIST_S16S: estereo de 16 bits, 2 WORD por muestra (ahi.doc del SDK de AHI): los dos WORD de cada muestra se copian cambiados de sitio */
			WORD *dst = o->Buf[o->Cur] + o->Fill * 2;
			ULONG k;

			for (k = 0; k < n; k++)
			{
				dst[k * 2] = pcm[k * 2 + 1];
				dst[k * 2 + 1] = pcm[k * 2];
			}
		}
		else
			CopyMem((APTR)pcm, o->Buf[o->Cur] + o->Fill * 2, n * 4);
		o->Fill += n;
		pcm += n * 2;
		frames -= n;
		if (o->Fill == o->ChunkFrames)
		{
			o->ReadyQ[o->ReadyN++] = o->Cur;
			o->Cur = -1;
			pump(o);
		}
	}
	if (dropped)
		a->Stats.PacketsDropped++;
	return ML_OK;
}

static void AHI_SetVolume(struct MLAudio *a, ULONG percent)
{
	struct AhiOut *o = (struct AhiOut *)a->Out;

	if (o)
		o->Volume = percent * 0x10000UL / 100; /* vale desde el siguiente bloque */
}

const struct AuOutput au_output = {"ahi", "Opus por AHI (ahi.device)", AHI_Probe, AHI_Open, AHI_Close, AHI_Write, AHI_SetVolume};
