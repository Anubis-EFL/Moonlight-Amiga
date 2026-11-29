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
 * au_paula.c - paula.mlplug: la salida de sonido por el audio nativo del
 * Amiga (Paula), a traves de audio.device, sin AHI.
 *
 * Lo que impone Paula:
 *
 *   - Solo 8 bits por canal y, con el reloj del sistema, una frecuencia
 *     maxima de unos 28 kHz (periodo minimo 124 de 3546895 Hz PAL): el flujo
 *     de 48000 Hz se REMUESTREA aqui con interpolacion lineal. Por eso el
 *     plugin marca MLACF_Resamples.
 *   - Cuatro canales: 0 y 3 suenan por la izquierda y 1 y 2 por la derecha.
 *     Una salida estereo usa un canal de cada lado.
 *   - Los datos tienen que estar en memoria CHIP y con longitud par.
 *
 * Calidad "alta" (MLAA_HighQuality): 14 bits uniendo DOS canales por lado. El
 * canal fuerte (volumen 64) lleva los 8 bits altos de la muestra de 14 y el
 * debil (volumen 1) los 6 bajos: 64*alto + bajo = la muestra. Cuesta los
 * cuatro canales de Paula.
 *
 * Como se reproduce sin cortes (igual que au_ahi.c):
 *
 *   - Bloques de unos 60 ms; NUM_CHUNKS en cola; cada bloque es una peticion
 *     CMD_WRITE por canal; los de un mismo canal se encolan y audio.device los
 *     toca uno tras otro.
 *   - Al empezar se hace CMD_STOP, se encolan dos bloques, y CMD_START arranca
 *     todos los canales a la vez (asi izquierda y derecha no se desfasan).
 *   - Sin bloque libre, el paquete se tira (PacketsDropped).
 *
 * Reparto: el volumen (MLAA_Volume) se aplica a la muestra al convertirla,
 * los volumenes del hardware quedan fijos (64, y 1 en el canal debil).
 *
 * IMPORTANTE (0.1.22): las peticiones CMD_WRITE se lanzan con BeginIO, NO con
 * SendIO. SendIO() deja io_Flags a cero y audio.device pierde ADIOF_PERVOL:
 * entonces ignora el periodo y el volumen de la peticion y toca con los que
 * tuviera el canal (periodo minimo y volumen 0). Era la causa del silencio
 * de 0.1.4 a 0.1.21 (el DMA arrancaba, DMACONR lo mostraba, pero a volumen 0).
 *
 * SIN PROBAR en el Amiga.
 */
#include <exec/types.h>
#include <exec/memory.h>
#include <proto/exec.h>
#include <devices/audio.h>

#include <moonlight/version.h>
#include <moonlight/plugdef.h>

#include "au_internal.h"

#define NUM_CHUNKS 6            /* bloques en cola como mucho */
/*
 * Duracion de un bloque: 60 ms (0.1.23; antes 20 ms). El plugin solo se entera
 * de que audio.device ha acabado un bloque cuando le llega un paquete (cada
 * 20 ms); con bloques de 20 ms el margen era justo y en 0.1.22 se tiraba el 7 %
 * de los paquetes (29 de 424). Es lo mismo que se hizo en au_ahi.c en 0.1.20.
 */
#define CHUNK_MS 60
#define PERIOD_MIN 124          /* el menor periodo que admite Paula en PAL */
#define MAX_SLOTS 4             /* peticiones por bloque: 2 en estereo, 4 en calidad alta */

const char ml_libname[] = "paula.mlplug";
const char ml_libid[] = ML_VERSTAG("paula.mlplug");

static LONG plug_init(void)
{
	return ML_OK;
}

const struct MLPlugDef ml_plugdef = {plug_init, 0};

/* Lo propio de esta salida, colgado de MLAudio.Out. */
struct PaulaOut
{
	struct MsgPort *Port;
	struct IOAudio *Ctl;                           /* peticion para CMD_STOP / CMD_START; es la que abre el dispositivo */
	struct IOAudio *Req[NUM_CHUNKS][MAX_SLOTS];    /* [bloque][casilla]; NULL si no se usa */
	BYTE *Buf[NUM_CHUNKS][MAX_SLOTS];              /* memoria CHIP */
	ULONG Outstanding[NUM_CHUNKS];                 /* peticiones del bloque que siguen en el dispositivo */
	ULONG Slots;                                   /* 2 o 4 */
	ULONG UnitBit[MAX_SLOTS];                      /* canal de Paula (1<<n) de cada casilla */
	ULONG AllMask;                                 /* todos los canales asignados */
	BOOL HighQuality;
	BOOL DeviceOpen;
	BOOL Stopped;                                  /* CMD_STOP puesto y aun sin CMD_START */
	ULONG Sent;                                    /* bloques enviados desde el arranque, para saber cuando arrancar */

	ULONG Period;
	ULONG ChunkSamples;                            /* muestras por canal de un bloque (par) */
	LONG Cur;                                      /* bloque que se esta llenando; -1 = ninguno (se tira) */
	ULONG Fill;                                    /* muestras ya en Cur */

	/* remuestreo 48000 Hz -> salida, interpolacion lineal */
	ULONG Step;   /* avance en la entrada por muestra de salida, formato 16.16 */
	ULONG Phase;  /* posicion respecto al principio del paquete, 16.16 */
	LONG PrevL, PrevR;
	ULONG VolQ;   /* volumen en 0..256 */
	struct MLAudioStats *St; /* contadores de diagnostico (los de MLAudio) */
};

/* ---- Abrir y cerrar el dispositivo ------------------------------------------------------- */

/*
 * Abre audio.device pidiendo los canales de @masks. @masks son combinaciones
 * validas para ioa_Data: {3,5,10,12} es "un canal izquierdo y uno derecho";
 * {15} son los cuatro. NULL si no se puede (otro programa tiene los canales).
 */
static struct IOAudio *open_device(struct MsgPort **port_out, const UBYTE *masks, ULONG nmasks)
{
	struct MsgPort *port = CreateMsgPort();
	struct IOAudio *io;

	if (!port)
		return 0;
	io = (struct IOAudio *)CreateIORequest(port, sizeof(struct IOAudio));
	if (!io)
	{
		DeleteMsgPort(port);
		return 0;
	}
	io->ioa_Request.io_Message.mn_Node.ln_Pri = 0;
	io->ioa_Request.io_Command = ADCMD_ALLOCATE;
	io->ioa_Request.io_Flags = ADIOF_NOWAIT;
	io->ioa_AllocKey = 0;
	io->ioa_Data = (UBYTE *)masks;
	io->ioa_Length = nmasks;
	if (OpenDevice((CONST_STRPTR)AUDIONAME, 0, (struct IORequest *)io, 0))
	{
		DeleteIORequest((struct IORequest *)io);
		DeleteMsgPort(port);
		return 0;
	}
	*port_out = port;
	return io;
}

static void close_device(struct MsgPort *port, struct IOAudio *io)
{
	CloseDevice((struct IORequest *)io);
	DeleteIORequest((struct IORequest *)io);
	DeleteMsgPort(port);
}

static const UBYTE stereo_masks[4] = {3, 5, 10, 12}; /* un canal izquierdo (0,3) y uno derecho (1,2) */
static const UBYTE all_mask[1] = {15};

static ULONG max_rate(void)
{
	return au_paula_clock() / PERIOD_MIN;
}

static LONG PAULA_Probe(struct MLAudioCaps *caps)
{
	struct MsgPort *port;
	struct IOAudio *io = open_device(&port, stereo_masks, sizeof(stereo_masks));

	if (!io)
		return MLERR_NODEVICE;
	close_device(port, io);
	caps->MaxChannels = 2;
	caps->Flags = MLACF_Resamples;
	caps->MaxRate = max_rate();
	caps->Bits = 8; /* 14 con MLAA_HighQuality */
	return ML_OK;
}

/* ---- Bloques ---------------------------------------------------------------------------------- */

/* Recoge las peticiones que audio.device ya ha devuelto. */
static void reap(struct PaulaOut *o)
{
	struct Message *msg;
	ULONG i, s;

	while ((msg = GetMsg(o->Port)) != 0)
		for (i = 0; i < NUM_CHUNKS; i++)
			for (s = 0; s < o->Slots; s++)
				if ((struct Message *)o->Req[i][s] == msg && o->Outstanding[i])
				{
					if (--o->Outstanding[i] == 0)
						o->St->BlocksDone++;
					if (o->Req[i][s]->ioa_Request.io_Error)
					{
						o->St->BlocksFailed++;
						o->St->LastIoError = (LONG)o->Req[i][s]->ioa_Request.io_Error;
					}
				}
}

/* Un bloque libre, o -1. */
static LONG acquire(struct PaulaOut *o)
{
	LONG i;

	for (i = 0; i < NUM_CHUNKS; i++)
		if (o->Outstanding[i] == 0)
			return i;
	return -1;
}

/* CMD_STOP o CMD_START sobre todos los canales; sincrono. */
static void control(struct PaulaOut *o, UWORD command)
{
	o->Ctl->ioa_Request.io_Command = command;
	o->Ctl->ioa_Request.io_Flags = IOF_QUICK;
	o->Ctl->ioa_Request.io_Unit = (struct Unit *)o->AllMask;
	DoIO((struct IORequest *)o->Ctl);
}

/* Manda el bloque @i: una peticion CMD_WRITE por canal. */
static void send_chunk(struct PaulaOut *o, LONG i)
{
	ULONG s;

	for (s = 0; s < o->Slots; s++)
	{
		struct IOAudio *r = o->Req[i][s];

		r->ioa_Request.io_Command = CMD_WRITE;
		r->ioa_Request.io_Flags = ADIOF_PERVOL;
		r->ioa_Request.io_Unit = (struct Unit *)o->UnitBit[s];
		r->ioa_Data = (UBYTE *)o->Buf[i][s];
		r->ioa_Length = o->ChunkSamples;
		r->ioa_Period = (UWORD)o->Period;
		r->ioa_Volume = (o->HighQuality && s >= 2) ? 1 : 64;
		r->ioa_Cycles = 1;
		/* BeginIO y no SendIO: SendIO borra io_Flags y con ello ADIOF_PERVOL (ver au_calls.h) */
		r->ioa_Request.io_Flags = ADIOF_PERVOL;
		BeginIOReq((struct IORequest *)r);
	}
	o->Outstanding[i] = o->Slots;
	o->Sent++;
	o->St->BlocksSent++;
	if (o->Stopped && o->Sent >= 2)
	{
		control(o, CMD_START); /* ya hay dos bloques en cola: arrancan todos los canales a la vez */
		o->Stopped = FALSE;
	}
}

/* ---- Funciones de la salida --------------------------------------------------------------------- */

static void PAULA_Close(struct MLAudio *a);

static LONG PAULA_Open(struct MLAudio *a, const struct TagItem *tags)
{
	struct PaulaOut *o;
	ULONG rate = au_tag_data(tags, MLAA_OutputRate, 0);
	ULONG clock = au_paula_clock();
	ULONG i, s, key_bits;

	o = (struct PaulaOut *)AllocVec(sizeof(struct PaulaOut), MEMF_PUBLIC | MEMF_CLEAR);
	if (!o)
		return MLERR_NOMEM;
	a->Out = o;
	o->St = &a->Stats;
	o->Cur = -1;
	o->HighQuality = au_tag_data(tags, MLAA_HighQuality, FALSE) ? TRUE : FALSE;
	o->Slots = o->HighQuality ? 4 : 2;
	o->VolQ = a->Volume * 256 / 100;

	/* frecuencia: 0 = la mayor; si no, la pedida, con el periodo redondeado */
	if (!rate || rate > max_rate())
		rate = max_rate();
	if (rate < 3000)
		rate = 3000;
	o->Period = (clock + rate / 2) / rate;
	if (o->Period < PERIOD_MIN)
		o->Period = PERIOD_MIN;
	if (o->Period > 65535)
		o->Period = 65535;
	rate = clock / o->Period; /* la que sale de verdad */
	o->Step = ((ULONG)AU_RATE << 16) / rate; /* 48000 << 16 cabe en 32 bits sin signo */
	o->ChunkSamples = (rate * CHUNK_MS / 1000 + 1) & ~1UL; /* par */

	o->Ctl = o->HighQuality ? open_device(&o->Port, all_mask, sizeof(all_mask))
	                        : open_device(&o->Port, stereo_masks, sizeof(stereo_masks));
	if (!o->Ctl)
	{
		FreeVec(o);
		a->Out = 0;
		return MLERR_NODEVICE;
	}
	o->DeviceOpen = TRUE;

	/*
	 * Que canales de Paula nos han tocado (la peticion abierta lleva sus bits
	 * en io_Unit) y a que lado suena cada uno. Casillas: 0 izquierdo, 1
	 * derecho; en calidad alta 2 izquierdo flojo, 3 derecho flojo.
	 */
	o->AllMask = (ULONG)o->Ctl->ioa_Request.io_Unit;
	key_bits = o->AllMask;
	if (o->HighQuality)
	{
		o->UnitBit[0] = 1; /* canal 0, izquierdo */
		o->UnitBit[1] = 2; /* canal 1, derecho */
		o->UnitBit[2] = 8; /* canal 3, izquierdo */
		o->UnitBit[3] = 4; /* canal 2, derecho */
	}
	else
	{
		o->UnitBit[0] = key_bits & 9; /* canales 0 o 3: izquierda */
		o->UnitBit[1] = key_bits & 6; /* canales 1 o 2: derecha */
	}

	for (i = 0; i < NUM_CHUNKS; i++)
		for (s = 0; s < o->Slots; s++)
		{
			o->Buf[i][s] = (BYTE *)AllocVec(o->ChunkSamples, MEMF_CHIP | MEMF_PUBLIC | MEMF_CLEAR);
			o->Req[i][s] = (struct IOAudio *)AllocVec(sizeof(struct IOAudio), MEMF_PUBLIC);
			if (!o->Buf[i][s] || !o->Req[i][s])
			{
				PAULA_Close(a);
				return MLERR_NOMEM;
			}
			CopyMem(o->Ctl, o->Req[i][s], sizeof(struct IOAudio)); /* hereda dispositivo y clave de asignacion */
			o->Req[i][s]->ioa_Request.io_Message.mn_ReplyPort = o->Port;
		}

	o->Stopped = TRUE;
	control(o, CMD_STOP);
	return ML_OK;
}

static void PAULA_Close(struct MLAudio *a)
{
	struct PaulaOut *o = (struct PaulaOut *)a->Out;
	ULONG i, s;

	if (!o)
		return;
	if (o->DeviceOpen)
	{
		if (o->Stopped)
			control(o, CMD_START);
		reap(o);
		for (i = 0; i < NUM_CHUNKS; i++)
			if (o->Outstanding[i])
				for (s = 0; s < o->Slots; s++)
				{
					AbortIO((struct IORequest *)o->Req[i][s]);
					WaitIO((struct IORequest *)o->Req[i][s]);
				}
	}
	for (i = 0; i < NUM_CHUNKS; i++)
		for (s = 0; s < MAX_SLOTS; s++)
		{
			if (o->Buf[i][s])
				FreeVec(o->Buf[i][s]);
			if (o->Req[i][s])
				FreeVec(o->Req[i][s]);
		}
	if (o->DeviceOpen)
		close_device(o->Port, o->Ctl);
	FreeVec(o);
	a->Out = 0;
}

/* Una muestra de salida ya remuestreada (16 bits) en el bloque actual. TRUE si se guardo. */
static BOOL emit(struct PaulaOut *o, LONG l, LONG r)
{
	ULONG at;

	if (o->Cur < 0)
	{
		o->Cur = acquire(o);
		o->Fill = 0;
		if (o->Cur < 0)
			return FALSE;
	}
	l = (l * (LONG)o->VolQ) >> 8;
	r = (r * (LONG)o->VolQ) >> 8;
	at = o->Fill;
	if (o->HighQuality)
	{
		/* 14 bits: alto (8 bits con signo) al canal fuerte, bajo (6 bits) al debil */
		o->Buf[o->Cur][0][at] = (BYTE)(l >> 8);
		o->Buf[o->Cur][1][at] = (BYTE)(r >> 8);
		o->Buf[o->Cur][2][at] = (BYTE)((l >> 2) & 63);
		o->Buf[o->Cur][3][at] = (BYTE)((r >> 2) & 63);
	}
	else
	{
		o->Buf[o->Cur][0][at] = (BYTE)(l >> 8);
		o->Buf[o->Cur][1][at] = (BYTE)(r >> 8);
	}
	if (++o->Fill == o->ChunkSamples)
	{
		send_chunk(o, o->Cur);
		o->Cur = -1;
	}
	return TRUE;
}

static LONG PAULA_Write(struct MLAudio *a, const WORD *pcm, ULONG frames)
{
	struct PaulaOut *o = (struct PaulaOut *)a->Out;
	ULONG t = o->Phase;
	BOOL dropped = FALSE;

	reap(o);
	/*
	 * Entrada virtual: x[0] = la ultima muestra del paquete anterior y
	 * x[k] = pcm[k-1]. La posicion t (16.16) cuenta desde x[0].
	 */
	while ((t >> 16) + 1 <= frames)
	{
		ULONG i = t >> 16;
		LONG fr = (LONG)((t & 0xFFFF) >> 1); /* 0..32767: (b-a)*fr cabe en 32 bits con signo */
		LONG al = i ? pcm[(i - 1) * 2] : o->PrevL;
		LONG ar = i ? pcm[(i - 1) * 2 + 1] : o->PrevR;
		LONG bl = pcm[i * 2];
		LONG br = pcm[i * 2 + 1];

		if (!emit(o, al + (((bl - al) * fr) >> 15), ar + (((br - ar) * fr) >> 15)))
			dropped = TRUE;
		t += o->Step;
	}
	o->Phase = t - (frames << 16);
	o->PrevL = pcm[(frames - 1) * 2];
	o->PrevR = pcm[(frames - 1) * 2 + 1];
	if (dropped)
		a->Stats.PacketsDropped++;
	return ML_OK;
}

static void PAULA_SetVolume(struct MLAudio *a, ULONG percent)
{
	struct PaulaOut *o = (struct PaulaOut *)a->Out;

	if (o)
		o->VolQ = percent * 256 / 100;
}

const struct AuOutput au_output = {"paula", "Opus por el audio nativo (Paula, audio.device)", PAULA_Probe, PAULA_Open, PAULA_Close, PAULA_Write, PAULA_SetVolume};
