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
 * au_plugin.c - la parte comun de los plugins de audio (ahi.mlplug y
 * paula.mlplug): la ficha, abrir y cerrar, decodificar Opus con
 * opusfile.library y la tabla de funciones. La salida de sonido es de
 * au_ahi.c o de au_paula.c (struct AuOutput, au_internal.h).
 *
 * Plugin de la clase MLMK_Audio (include/moonlight/audio_plugin.h,
 * sfd/mlaudio.sfd, docs/API_PLUGINS.md).
 *
 * Reglas de esta version:
 *   - Solo estereo (o mono, que se duplica a los dos lados): AHI por
 *     dispositivo y Paula no tienen 5.1. GetCaps dice MaxChannels = 2 y el
 *     programa pide estereo al servidor; MLAA_Channels mayor que 2 da
 *     MLERR_UNSUPPORTED.
 *   - Abrir, enviar y cerrar se hacen desde la MISMA tarea.
 *   - MLA_Play() con length 0 es un paquete perdido: el decodificador rellena
 *     el hueco (concealment) y el sonido sigue.
 *
 * SIN PROBAR en el Amiga (ver CHANGELOG.md).
 */
#include <exec/types.h>
#include <exec/memory.h>
#include <proto/exec.h>

#include <moonlight/version.h>
#include <moonlight/plugdef.h>

#include "au_internal.h"

extern struct ExecBase *SysBase;
struct Library *OpusFileBase;
static ULONG open_count; /* cuantos MLA_OpenTagList() siguen vivos (y comprobaciones de GetCaps) */

/* ---- Ayudas ---------------------------------------------------------------------------- */

ULONG au_tag_data(const struct TagItem *tags, ULONG id, ULONG def)
{
	while (tags)
	{
		switch (tags->ti_Tag)
		{
		case TAG_DONE:
			return def;
		case TAG_MORE:
			tags = (const struct TagItem *)tags->ti_Data;
			continue;
		case TAG_SKIP:
			tags += tags->ti_Data + 1;
			continue;
		case TAG_IGNORE:
			break;
		default:
			if (tags->ti_Tag == id)
				return tags->ti_Data;
			break;
		}
		tags++;
	}
	return def;
}

/* El audio nativo cuenta con el reloj del sistema: 50 Hz de refresco = PAL. */
ULONG au_paula_clock(void)
{
	return SysBase->VBlankFrequency == 60 ? 3579545UL : 3546895UL;
}

/* Abre opusfile.library la primera vez; la cierra la ultima. */
static BOOL libs_open(void)
{
	if (open_count == 0)
	{
		OpusFileBase = OpenLibrary((CONST_STRPTR) "opusfile.library", 1);
		if (!OpusFileBase)
			return FALSE;
	}
	open_count++;
	return TRUE;
}

static void libs_close(void)
{
	if (open_count > 0 && --open_count == 0)
	{
		CloseLibrary(OpusFileBase);
		OpusFileBase = 0;
	}
}

/* ---- El reloj, para medir cuanto se tarda en decodificar ------------------------------------ */

static void timer_open(struct MLAudio *a)
{
	struct EClockVal ev;

	a->TimerReq = (struct timerequest *)AllocVec(sizeof(struct timerequest), MEMF_PUBLIC | MEMF_CLEAR);
	if (!a->TimerReq)
		return;
	if (OpenDevice((CONST_STRPTR) "timer.device", 0, (struct IORequest *)a->TimerReq, 0))
	{
		FreeVec(a->TimerReq);
		a->TimerReq = 0;
		return;
	}
	a->Timer = a->TimerReq->tr_node.io_Device;
	a->TimerFreq = ML_ReadEClock(a->Timer, &ev);
}

static void timer_close(struct MLAudio *a)
{
	if (!a->TimerReq)
		return;
	CloseDevice((struct IORequest *)a->TimerReq);
	FreeVec(a->TimerReq);
	a->TimerReq = 0;
	a->Timer = 0;
}

/* La hora del reloj E (parte baja: basta para restar tiempos cortos). 0 si no hay reloj. */
static ULONG now(struct MLAudio *a)
{
	struct EClockVal ev;

	if (!a->Timer)
		return 0;
	ML_ReadEClock(a->Timer, &ev);
	return ev.ev_lo;
}

/* ---- Funciones comunes (posiciones 1 a 5) ------------------------------------------------------ */

/* 1. GetInfo: la ficha. No abre nada. */
static LONG AUD_GetInfo(ML_REG(a0) struct MLPlugInfo *info)
{
	ULONG i;
	const char *name = au_output.Name;
	const char *desc = au_output.Description;

	if (!info || info->Size < sizeof(struct MLPlugInfo))
		return MLERR_BADPARAM;
	info->Magic = ML_PLUG_MAGIC;
	info->ApiMajor = ML_API_MAJOR;
	info->ApiMinor = ML_API_MINOR;
	info->Kind = MLMK_Audio;
	for (i = 0; i < sizeof(info->Name); i++)
		info->Name[i] = 0;
	for (i = 0; i + 1 < sizeof(info->Name) && name[i]; i++)
		info->Name[i] = (UBYTE)name[i];
	for (i = 0; i < sizeof(info->Description); i++)
		info->Description[i] = 0;
	for (i = 0; i + 1 < sizeof(info->Description) && desc[i]; i++)
		info->Description[i] = (UBYTE)desc[i];
	info->Priority = ML_PRIORITY_SOFTWARE; /* decodifica el 68k */
	return ML_OK;
}

/* 2. OpenTagList: decodificador y salida listos para recibir paquetes. */
static struct MLAudio *AUD_OpenTagList(ML_REG(a0) struct TagItem *tags)
{
	LONG *err_ptr = (LONG *)au_tag_data(tags, MLPA_ErrorPtr, 0);
	const UBYTE *mapping = (const UBYTE *)au_tag_data(tags, MLAA_Mapping, 0);
	struct MLAudio *a;
	LONG err = ML_OK, opus_err = 0;

	if (au_tag_data(tags, MLAA_SampleRate, 0) != AU_RATE || !mapping || !au_tag_data(tags, MLAA_Streams, 0) ||
	    !au_tag_data(tags, MLAA_SamplesPerFrame, 0) || !au_tag_data(tags, MLAA_Channels, 0))
		err = MLERR_BADPARAM;
	else if (au_tag_data(tags, MLAA_Channels, 0) > 2)
		err = MLERR_UNSUPPORTED;
	if (err != ML_OK)
	{
		if (err_ptr)
			*err_ptr = err;
		return 0;
	}
	if (!libs_open())
	{
		if (err_ptr)
			*err_ptr = MLERR_NODEVICE;
		return 0;
	}
	a = (struct MLAudio *)AllocVec(sizeof(struct MLAudio), MEMF_PUBLIC | MEMF_CLEAR);
	if (a)
		a->Pcm = (WORD *)AllocVec(AU_MAX_FRAME * 2 * sizeof(WORD), MEMF_PUBLIC);
	if (!a || !a->Pcm)
	{
		if (a)
			FreeVec(a);
		libs_close();
		if (err_ptr)
			*err_ptr = MLERR_NOMEM;
		return 0;
	}
	a->Channels = au_tag_data(tags, MLAA_Channels, 2);
	a->Streams = au_tag_data(tags, MLAA_Streams, 1);
	a->Coupled = au_tag_data(tags, MLAA_CoupledStreams, 0);
	a->SamplesPerFrame = au_tag_data(tags, MLAA_SamplesPerFrame, 240);
	a->Volume = 100;
	a->Stats.Size = sizeof(a->Stats);
	timer_open(a);

	a->Decoder = opus_ms_decoder_create(AU_RATE, (LONG)a->Channels, (LONG)a->Streams, (LONG)a->Coupled, mapping, &opus_err);
	if (!a->Decoder || opus_err < 0)
		err = MLERR_STREAM;
	else
		err = au_output.Open(a, tags);
	if (err != ML_OK)
	{
		if (a->Decoder)
			opus_ms_decoder_destroy(a->Decoder);
		timer_close(a);
		FreeVec(a->Pcm);
		FreeVec(a);
		libs_close();
		if (err_ptr)
			*err_ptr = err;
		return 0;
	}
	return a;
}

/* 3. Close: para la salida, espera sus bloques y libera. */
static void AUD_Close(ML_REG(a0) struct MLAudio *a)
{
	if (!a)
		return;
	au_output.Close(a);
	opus_ms_decoder_destroy(a->Decoder);
	timer_close(a);
	FreeVec(a->Pcm);
	FreeVec(a);
	libs_close();
}

/* 4. GetAttr: sin atributos en la 1.0. */
static LONG AUD_GetAttr(ML_REG(a0) struct MLAudio *a, ML_REG(d0) ULONG attr, ML_REG(a1) ULONG *storage)
{
	if (!a || !storage)
		return MLERR_BADPARAM;
	if (attr == MLPA_SigUsed)
	{
		*storage = 1; /* 0.3.5 (C1): el puerto de mensajes del dispositivo (CreateMsgPort en au_paula.c y au_ahi.c); solo lo del plugin, no lo que gaste audio.device o ahi.device */
		return ML_OK;
	}
	if (attr == MLPA_Threading)
	{
		*storage = MLPT_OPENER; /* 0.3.5 (C2): guarda algo ligado a la tarea que hizo Open; solo se llama desde ella */
		return ML_OK;
	}
	return MLERR_UNSUPPORTED;
}

/* 5. SetAttrsTagList: solo el volumen, con el flujo en marcha. */
static LONG AUD_SetAttrsTagList(ML_REG(a0) struct MLAudio *a, ML_REG(a1) struct TagItem *tags)
{
	ULONG v;

	if (!a)
		return MLERR_BADPARAM;
	if (au_tag_data(tags, MLAA_TestTone, 2) != 2)
		a->TestTone = au_tag_data(tags, MLAA_TestTone, 0) ? TRUE : FALSE;
	v = au_tag_data(tags, MLAA_Volume, 101);
	if (v <= 100)
	{
		a->Volume = v;
		au_output.SetVolume(a, v);
	}
	return ML_OK;
}

/* ---- Funciones de la clase (posicion 17 en adelante) ----------------------------------------------- */

/* 17. GetCaps: que sabe hacer este plugin en esta maquina. */
static LONG AUD_GetCaps(ML_REG(a0) struct MLAudioCaps *caps)
{
	LONG rc;

	if (!caps || caps->Size < sizeof(struct MLAudioCaps))
		return MLERR_BADPARAM;
	if (!libs_open())
		return MLERR_NODEVICE;
	rc = au_output.Probe(caps);
	libs_close();
	return rc;
}

/* 18. Play: un paquete Opus (o un hueco si length es 0). */
static LONG AUD_Play(ML_REG(a0) struct MLAudio *a, ML_REG(a1) UBYTE *data, ML_REG(d0) LONG length)
{
	LONG n, i, t0;
	WORD *pcm;

	if (!a)
		return MLERR_BADPARAM;
	pcm = a->Pcm;
	t0 = (LONG)now(a);
	n = opus_ms_decode(a->Decoder, length > 0 ? data : 0, length > 0 ? length : 0, pcm, AU_MAX_FRAME, 0);
	a->DecodeTicks += (ULONG)((LONG)now(a) - t0);
	a->DecodeCount++;
	if (n < 0)
	{
		a->Stats.DecodeErrors++;
		return MLERR_STREAM;
	}
	if (n == 0)
		return ML_OK;
	if (a->Channels == 1) /* mono: se repite a los dos lados, de atras adelante para hacerlo sobre el mismo buffer */
		for (i = n - 1; i >= 0; i--)
			pcm[2 * i] = pcm[2 * i + 1] = pcm[i];
	if (a->TestTone) /* diagnostico: cuadrada de 440 Hz (109 muestras por ciclo a 48000 Hz) al 50 % */
		for (i = 0; i < n; i++)
		{
			pcm[2 * i] = pcm[2 * i + 1] = (a->TonePos % 109) < 55 ? 16000 : -16000;
			a->TonePos++;
		}
	if (a->Stats.PacketsPlayed < 100) /* diagnostico: hay senal o solo ceros */
		for (i = 0; i < 2 * n; i++)
		{
			LONG v = pcm[i] < 0 ? -(LONG)pcm[i] : (LONG)pcm[i];

			if ((ULONG)v > a->Stats.PeakLevel)
				a->Stats.PeakLevel = (ULONG)v;
		}
	a->Stats.PacketsPlayed++;
	return au_output.Write(a, pcm, (ULONG)n);
}

/* 19. GetStats: los contadores, hasta el tamano que pida quien llama. */
static LONG AUD_GetStats(ML_REG(a0) struct MLAudio *a, ML_REG(a1) struct MLAudioStats *stats)
{
	ULONG i, size, per_ms;

	if (!a || !stats || stats->Size < sizeof(ULONG))
		return MLERR_BADPARAM;
	/* microsegundos por paquete: ticks medios * 1000000 / ticks por segundo, sin desbordar 32 bits */
	per_ms = a->TimerFreq / 1000;
	a->Stats.DecodeMicros = (a->DecodeCount && per_ms) ? (a->DecodeTicks / a->DecodeCount) * 1000 / per_ms : 0;
	size = stats->Size < sizeof(a->Stats) ? stats->Size : sizeof(a->Stats);
	a->Stats.Size = sizeof(a->Stats);
	for (i = 0; i < size; i++)
		((UBYTE *)stats)[i] = ((UBYTE *)&a->Stats)[i];
	stats->Size = size;
	return ML_OK;
}

/* ---- La tabla (orden = sfd/mlaudio.sfd; no se cambia nunca) -------------------------------------------- */

const APTR ml_functable[] = {
    ML_CORE_FUNCS,
    (APTR)AUD_GetInfo,         /* 1  -30  */
    (APTR)AUD_OpenTagList,     /* 2  -36  */
    (APTR)AUD_Close,           /* 3  -42  */
    (APTR)AUD_GetAttr,         /* 4  -48  */
    (APTR)AUD_SetAttrsTagList, /* 5  -54  */
    ML_RESERVED_6_TO_16,       /* 6..16   */
    (APTR)AUD_GetCaps,         /* 17 -126 */
    (APTR)AUD_Play,            /* 18 -132 */
    (APTR)AUD_GetStats,        /* 19 -138 */
    ML_FUNCS_END,
};
