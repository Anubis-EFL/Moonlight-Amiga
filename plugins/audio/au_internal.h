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
 * au_internal.h - lo que comparten los ficheros de los plugins de audio.
 *
 *   au_plugin.c   ficha comun, abrir/cerrar, decodificar Opus, la tabla de
 *                 funciones (se compila UNA vez y sirve a los dos plugins)
 *   au_ahi.c      la salida por AHI (ahi.device); da ml_libname "ahi.mlplug"
 *   au_paula.c    la salida por el audio nativo (audio.device); da
 *                 ml_libname "paula.mlplug"
 *
 * Cada plugin es au_plugin.o + su salida. La salida es una "pareja de
 * funciones": recibe PCM estereo de 16 bits a 48000 Hz ya decodificado y lo
 * pone en el altavoz (adaptando frecuencia y resolucion si hace falta).
 * Decodificar es igual para las dos; por eso vive aparte.
 *
 * Reglas comunes:
 *   - Se abre, se envia y se cierra desde la MISMA tarea.
 *   - Si la salida va con retraso se TIRAN paquetes antes que acumular
 *     latencia (MLAudioStats.PacketsDropped).
 *   - Solo estereo por ahora (MLAudioCaps.MaxChannels = 2): AHI por
 *     dispositivo y Paula no tienen 5.1.
 *
 * SIN PROBAR en el Amiga.
 */
#ifndef AU_INTERNAL_H
#define AU_INTERNAL_H

#include <exec/types.h>
#include <utility/tagitem.h>
#include <moonlight/types.h>
#include <moonlight/audio_plugin.h>

#include "au_calls.h"

#define AU_RATE 48000   /* frecuencia del flujo que anuncia el servidor */
#define AU_MAX_FRAME 5760 /* mayor paquete Opus: 120 ms a 48000 Hz, muestras por canal */

/* Un flujo abierto. Lo que empieza por "Out" es de la salida. */
struct MLAudio
{
	/* lo pedido */
	ULONG Channels, Streams, Coupled, SamplesPerFrame;
	ULONG Volume; /* 0 a 100 */
	BOOL TestTone;  /* diagnostico: tono de 440 Hz en lugar del sonido */
	ULONG TonePos;  /* posicion en el tono, en muestras */

	/* el decodificador */
	APTR Decoder;
	WORD *Pcm; /* AU_MAX_FRAME * 2 muestras: decodificado, siempre estereo al entregarlo a la salida */

	/* el reloj, para medir lo que tarda decodificar */
	struct timerequest *TimerReq;
	struct Device *Timer;
	ULONG TimerFreq;
	ULONG DecodeTicks; /* suma de lo que tardo cada paquete */
	ULONG DecodeCount;

	struct MLAudioStats Stats;

	APTR Out; /* la salida guarda aqui lo suyo */
};

/* La salida: ahi o paula. Una sola esta enlazada en cada plugin. */
struct AuOutput
{
	const char *Name;        /* "ahi" o "paula" */
	const char *Description; /* una linea para el usuario */

	/* Comprueba que la salida existe y rellena MaxChannels, Flags, MaxRate y Bits. MLERR_NODEVICE si no. */
	LONG (*Probe)(struct MLAudioCaps *caps);
	/* Abre la salida para @a. Lee las etiquetas que le interesan (MLAA_AHIMode, MLAA_OutputRate...). */
	LONG (*Open)(struct MLAudio *a, const struct TagItem *tags);
	/* Para, espera a que se devuelvan los bloques y libera. */
	void (*Close)(struct MLAudio *a);
	/* @frames muestras por canal de PCM estereo entrelazado a 48000 Hz. MLERR_NODEVICE si la salida ha fallado. */
	LONG (*Write)(struct MLAudio *a, const WORD *pcm, ULONG frames);
	/* Volumen 0 a 100, con el flujo en marcha. */
	void (*SetVolume)(struct MLAudio *a, ULONG percent);
};

extern const struct AuOutput au_output;

/* ---- Ayudas que da au_plugin.c a las salidas ----------------------------------------- */

/* Valor de una etiqueta de la lista, o @def. Sigue TAG_MORE, TAG_SKIP e TAG_IGNORE. */
ULONG au_tag_data(const struct TagItem *tags, ULONG id, ULONG def);

/* Ticks por segundo del reloj del Amiga para el audio nativo: 3546895 (PAL) o 3579545 (NTSC). */
ULONG au_paula_clock(void);

#endif /* AU_INTERNAL_H */
