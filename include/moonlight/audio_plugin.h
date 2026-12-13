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
 * moonlight/audio_plugin.h - interfaz de un plugin de audio (<nombre>.mlplug).
 *
 * Un plugin de audio es una biblioteca compartida que recibe los paquetes de
 * audio tal como llegan de la red (Opus), los decodifica y los reproduce.
 * Otro decodificador u otra salida es otro plugin. Hay dos previstos, y el
 * usuario elige entre ellos en las preferencias:
 *
 *   ahi.mlplug    decodifica con opusfile.library y reproduce por AHI
 *   paula.mlplug  decodifica igual y reproduce por el audio nativo del
 *                  Amiga (Paula), a traves de audio.device, sin AHI
 *
 * La frecuencia y la resolucion de la salida son cosa de cada plugin: el
 * programa siempre describe el flujo tal como lo anuncia el servidor
 * (48000 Hz) y el plugin lo adapta a lo que su salida admite.
 *
 * Las funciones estan en sfd/mlaudio.sfd y descritas en docs/INTERFACES.md.
 * API de plugins 1.0 (docs/API_PLUGINS.md).
 *
 * Orden de uso:
 *
 *   MLA_GetInfo()       quien eres
 *   MLA_GetCaps()       cuantos canales admites
 *   MLA_OpenTagList()   abre decodificador y salida para un flujo
 *   MLA_Play()          una vez por paquete recibido
 *   MLA_Close()
 */
#ifndef MOONLIGHT_AUDIO_PLUGIN_H
#define MOONLIGHT_AUDIO_PLUGIN_H

#include <moonlight/types.h>

struct MLAudio; /* un flujo abierto; su contenido es cosa del plugin */

/* Lo que el plugin sabe hacer. */
struct MLAudioCaps
{
	ULONG Size;        /* ponerlo a sizeof(struct MLAudioCaps) antes de llamar */
	ULONG MaxChannels; /* 2 estereo, 6 para 5.1, 8 para 7.1 */
	ULONG Flags;       /* MLACF_* */
	ULONG MaxRate;     /* mayor frecuencia de salida, en Hz: 48000 por AHI, menos por el audio nativo */
	ULONG Bits;        /* resolucion de la salida: 16, 14 u 8 */
};

#define MLACF_Hardware (1UL << 0) /* decodifica por hardware (hoy ninguno lo hace) */
#define MLACF_Resamples (1UL << 1) /* la salida no llega a 48000 Hz: el plugin baja la frecuencia */

/* Contadores, para diagnostico. */
struct MLAudioStats
{
	ULONG Size;           /* sizeof(struct MLAudioStats) antes de llamar */
	ULONG PacketsPlayed;  /* paquetes decodificados y enviados a la salida */
	ULONG PacketsDropped; /* paquetes descartados por ir con retraso */
	ULONG DecodeErrors;   /* paquetes que el decodificador rechazo */
	ULONG DecodeMicros;   /* tiempo medio de decodificar un paquete, en microsegundos; 0 = sin medir */
	/* A partir de la API 1.2 (diagnostico; un plugin anterior no los rellena): */
	ULONG PeakLevel;      /* mayor valor absoluto de una muestra PCM (0..32768) en los primeros 100 paquetes; 0 = silencio */
	ULONG BlocksSent;     /* bloques entregados al dispositivo de audio */
	ULONG BlocksDone;     /* bloques que el dispositivo ha devuelto */
	ULONG BlocksFailed;   /* de ellos, los devueltos con io_Error distinto de 0 */
	LONG LastIoError;     /* ultimo io_Error distinto de 0 que devolvio el dispositivo; 0 = ninguno */
};

/* ---- Etiquetas -------------------------------------------------------------------- */

#define MLAA_Base (TAG_USER | 0x4D410000UL) /* 'MA' */

/*
 * Para MLA_OpenTagList(). Describen el flujo Opus multicanal que anuncia el
 * servidor; el programa las copia de la configuracion que le da el protocolo.
 */
#define MLAA_SampleRate (MLAA_Base + 1)      /* muestras por segundo: 48000, obligatoria */
#define MLAA_Channels (MLAA_Base + 2)        /* canales: 2, 6 u 8, obligatoria */
#define MLAA_Streams (MLAA_Base + 3)         /* flujos Opus dentro de cada paquete, obligatoria */
#define MLAA_CoupledStreams (MLAA_Base + 4)  /* de ellos, cuantos son pares estereo, obligatoria */
#define MLAA_Mapping (MLAA_Base + 5)         /* UBYTE *: un byte por canal, a que flujo va; se copia en la apertura, obligatoria */
#define MLAA_SamplesPerFrame (MLAA_Base + 6) /* muestras por canal que trae cada paquete, obligatoria */
#define MLAA_AHIMode (MLAA_Base + 7)         /* solo plugins de AHI: UNIDAD de AHI, 0 a 3 [0] (con la interfaz de dispositivo no se elige el modo de audio) */
#define MLAA_ErrorPtr MLPA_ErrorPtr          /* LONG *: recibe el MLERR_* si la apertura falla (etiqueta comun) */
#define MLAA_OutputRate (MLAA_Base + 9)      /* frecuencia de salida deseada en Hz [0: la mejor que de la salida] */
#define MLAA_HighQuality (MLAA_Base + 10)    /* BOOL, solo audio nativo: 14 bits uniendo canales en lugar de 8 bits [FALSE] */
#define MLAA_SwapChannels (MLAA_Base + 12)   /* BOOL, solo plugins de AHI (API 1.32): intercambia el canal izquierdo y el derecho antes de escribir en AHI [FALSE]. Un plugin que no la conoce la ignora */

/* Para MLA_SetAttrsTagList(), con el flujo en marcha. */
#define MLAA_TestTone (MLAA_Base + 11)       /* BOOL, solo diagnostico (API 1.3): sustituye el sonido por un tono de 440 Hz fuerte; se puede dar con MLA_SetAttrsTagList [FALSE] */
#define MLAA_Volume (MLAA_Base + 20) /* 0 a 100 [100] */

#endif /* MOONLIGHT_AUDIO_PLUGIN_H */
