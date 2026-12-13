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
 * moonlight/video_plugin.h - interfaz de un plugin de video (<nombre>.mlplug).
 *
 * Un plugin de video es una biblioteca compartida de AmigaOS que recibe el
 * video comprimido tal como llega de la red, lo decodifica y lo muestra.
 * El programa no sabe que hay debajo: hoy videocodec.library (VideoCore de
 * la Raspberry Pi), manana otra biblioteca u otro decodificador. Cambiar de
 * decodificador es cambiar de plugin, no tocar el programa.
 *
 * Por que decodificar y mostrar van juntos: el decodificador por hardware
 * escribe la imagen directamente en la memoria de la pantalla, sin que el
 * 68k copie un solo pixel. Por eso la pantalla (o la ventana) la abre el
 * plugin y el programa se la pide con MLV_GetAttr() para leer de ella el
 * teclado y el raton.
 *
 * Las cinco funciones comunes (GetInfo, OpenTagList, Close, GetAttr,
 * SetAttrsTagList) estan definidas una sola vez en docs/API_PLUGINS.md; aqui
 * se dice que significan para el video.
 *
 * Las funciones estan en sfd/mlvideo.sfd y descritas una a una en
 * docs/INTERFACES.md. API de plugins 1.0 (docs/API_PLUGINS.md).
 *
 * Orden de uso:
 *
 *   MLV_GetInfo()        quien eres
 *   MLV_QueryCodec()     que codecs decodificas y hasta que tamano
 *   MLV_OpenTagList()    abre pantalla y decodificador para un flujo
 *   MLV_Submit()         una vez por fotograma recibido
 *   MLV_Close()
 */
#ifndef MOONLIGHT_VIDEO_PLUGIN_H
#define MOONLIGHT_VIDEO_PLUGIN_H

#include <moonlight/types.h>

struct MLVideo; /* un flujo abierto; su contenido es cosa del plugin */

/* ---- Lo que el plugin sabe hacer -------------------------------------------- */

/* Una fila por codec: MLV_QueryCodec() con indice 0, 1, 2... hasta que falle. */
struct MLVideoCodecCaps
{
	ULONG Size;      /* ponerlo a sizeof(struct MLVideoCodecCaps) antes de llamar */
	ULONG Codec;     /* MLCODEC_* */
	ULONG Flags;     /* MLVCF_* */
	ULONG MaxWidth;  /* mayor imagen que decodifica, en pixeles */
	ULONG MaxHeight;
	ULONG MaxFps;    /* fotogramas por segundo que aguanta a ese tamano; 0 = sin medir */
};

#define MLVCF_Hardware (1UL << 0)       /* decodifica por hardware */
#define MLVCF_DirectToScreen (1UL << 1) /* escribe en la pantalla sin copia del 68k */
#define MLVCF_10Bit (1UL << 2)          /* acepta 10 bits por componente (HDR) */

/* ---- Un fotograma comprimido -------------------------------------------------- */

/* Que contiene un trozo (MLVideoBuffer.Type). */
#define MLVBT_Picture 0 /* datos de imagen */
#define MLVBT_SPS 1     /* cabecera de secuencia */
#define MLVBT_PPS 2     /* cabecera de imagen */
#define MLVBT_VPS 3     /* cabecera de video (solo H.265) */

/*
 * Un trozo del fotograma. Los datos van en formato Annex-B, con sus codigos
 * de inicio, tal como los entrega el protocolo. El plugin NO se queda con
 * el puntero: lo que necesite despues de MLV_Submit() lo copia.
 */
struct MLVideoBuffer
{
	struct MLVideoBuffer *Next; /* el siguiente trozo, o NULL */
	UBYTE *Data;
	ULONG Length; /* bytes */
	ULONG Type;   /* MLVBT_* */
};

/* Tipo de fotograma (MLVideoUnit.FrameType). */
#define MLVFT_Delta 0 /* depende de los anteriores */
#define MLVFT_Key 1   /* fotograma clave (IDR): se puede empezar a decodificar aqui */
#define MLVFT_Flush 2 /* (API 1.1) fin del flujo: no hay trozos; el decodificador saca lo que le quede dentro */

/* Un fotograma completo: lo que recibe MLV_Submit(). */
struct MLVideoUnit
{
	ULONG Size;                     /* sizeof(struct MLVideoUnit) */
	ULONG FrameNumber;              /* numero de orden que da el protocolo */
	ULONG FrameType;                /* MLVFT_* */
	ULONG FullLength;               /* suma de los Length de todos los trozos */
	struct MLVideoBuffer *Buffers;  /* la lista de trozos, en orden */
};

/* ---- Contadores, para diagnostico y para la pantalla de estadisticas ----------- */

struct MLVideoStats
{
	ULONG Size;             /* sizeof(struct MLVideoStats) antes de llamar */
	ULONG UnitsSubmitted;   /* fotogramas entregados con MLV_Submit() */
	ULONG FramesShown;      /* imagenes que han llegado a la pantalla */
	ULONG FramesDropped;    /* imagenes descartadas por ir con retraso */
	ULONG KeyFramesNeeded;  /* veces que se devolvio MLERR_NEEDKEYFRAME */
	ULONG Width, Height;    /* tamano real del flujo, segun el decodificador */
	/* Desde la API 1.7: tiempos en us. Un plugin anterior no los rellena: quien llama pone a cero la estructura. */
	ULONG DecodeCount;      /* imagenes que salieron del decodificador con tiempo medido */
	ULONG DecodeSumUs;      /* suma de (salida del decodificador - entrada en MLV_Submit); da la vuelta: restar entre lecturas */
	ULONG DecodeMaxUs;      /* el mayor desde abrir */
	ULONG PresentSumUs;     /* suma del tiempo de mostrar una parte (RyOffset + ScrollVPort) */
	ULONG PresentMaxUs;     /* el mayor */
	/* Desde la API 1.8: fotogramas dentro del decodificador. Un plugin anterior no los rellena. */
	ULONG InflightSum;      /* suma, en cada imagen que sale, de los fotogramas entrados y aun sin salir (ella incluida); media = InflightSum / DecodeCount */
	ULONG InflightMax;      /* el mayor */
	/* Desde la API 1.10: cola de presentacion por refresco (MLVA_Pacing). Un plugin anterior no los rellena. */
	ULONG PacedDeferred;    /* imagenes que esperaron un refresco porque el intervalo ya estaba ocupado */
	ULONG PacedWaitSumUs;   /* suma de lo que esperaron (us); media = PacedWaitSumUs / PacedDeferred */
	ULONG PacedWaitMaxUs;   /* la mayor espera */
	ULONG PacedDropped;     /* imagenes tiradas por la cola (llego otra antes de que les tocase) */
	/* Desde la API 1.23: el overlay de estadisticas (MLVA_OverlayText). Un plugin anterior no los rellena. */
	ULONG OverlayCount;     /* veces que se pinto */
	ULONG OverlaySumUs;     /* suma del tiempo de pintarlo (us) */
	ULONG OverlayMaxUs;     /* el mayor */
};

/* ---- Etiquetas ------------------------------------------------------------------ */

#define MLVA_Base (TAG_USER | 0x4D560000UL) /* 'MV' */

/* Para MLV_OpenTagList(). Entre corchetes, el valor por omision. */
#define MLVA_Codec (MLVA_Base + 1)      /* MLCODEC_*, obligatoria */
#define MLVA_Width (MLVA_Base + 2)      /* ancho del flujo en pixeles, obligatoria */
#define MLVA_Height (MLVA_Base + 3)     /* alto del flujo, obligatoria */
#define MLVA_Fps (MLVA_Base + 4)        /* fotogramas por segundo pedidos al servidor [60] */
#define MLVA_DisplayID (MLVA_Base + 5)  /* ModeID de la pantalla a abrir [INVALID_ID: el modo que mejor encaje] */
#define MLVA_Windowed (MLVA_Base + 6)   /* BOOL: en una ventana de una pantalla publica [FALSE: pantalla propia] */
#define MLVA_PubScreen (MLVA_Base + 7)  /* STRPTR: nombre de la pantalla publica, con MLVA_Windowed [la de omision]. Desde 1.34 tambien con SetAttrs: pasa la ventana a esa pantalla sin parar la sesion (si el interior queda igual; si no, la ventana no se mueve y SetAttrs devuelve un error) */
#define MLVA_KeepAspect (MLVA_Base + 8) /* BOOL: conservar la proporcion al escalar [TRUE] */
#define MLVA_Depth (MLVA_Base + 9)      /* ULONG: bits por pixel de la pantalla, 16 o 32 [16] (desde 1.6); otro valor: MLERR_BADPARAM; un plugin 1.5 la ignora */
#define MLVA_LowLatency (MLVA_Base + 10) /* BOOL: el flujo no lleva B-frames; el plugin reduce al minimo la cola del decodificador [FALSE] (desde 1.9); un plugin anterior la ignora */
#define MLVA_Pacing (MLVA_Base + 11)    /* BOOL: cola de presentacion de una imagen por refresco [FALSE] (desde 1.10). El programa llama a MLV_Pulse() en cada refresco. Con MLV_GetAttr da si quedo activa (el plugin la rechaza si no tiene 4 partes de pantalla); un plugin anterior la ignora */
#define MLVA_ErrorPtr MLPA_ErrorPtr     /* LONG *: recibe el MLERR_* si la apertura falla (etiqueta comun) */

/* Para MLV_GetAttr(): lo que el plugin ha abierto. Validas hasta MLV_Close(). */
#define MLVA_Window (MLVA_Base + 20) /* struct Window *: de aqui lee el plugin de entrada teclado y raton */
#define MLVA_Screen (MLVA_Base + 21) /* struct Screen *: la pantalla donde esta esa ventana */
#define MLVA_StatusText (MLVA_Base + 23) /* STRPTR, con SetAttrs (desde 1.22): texto de estado (lineas separadas por '\n') que el plugin dibuja en un cuadro centrado de su pantalla o ventana mientras llega el primer fotograma. Lo copia o lo dibuja al momento; despues de la primera imagen lo ignora. Un plugin anterior no lo conoce y no hace nada */
#define MLVA_OverlayText (MLVA_Base + 24) /* STRPTR, con SetAttrs (desde 1.23): texto (lineas separadas por '\n') que el plugin pinta en la esquina de arriba a la izquierda de CADA imagen mostrada; NULL o "" lo apaga. Lo copia al momento. Un plugin anterior no la conoce y no pinta nada */
#define MLVA_WarnText (MLVA_Base + 26) /* STRPTR, con SetAttrs (desde 1.29): el aviso de "mala conexion" que el plugin pinta en rojo en la esquina de ABAJO a la izquierda de CADA imagen mostrada, aunque las estadisticas esten apagadas; NULL o "" lo quita. Una sola linea; lo copia al momento. Solo se manda desde la tarea que abrio el flujo. Un plugin anterior no la conoce y no pinta nada */
#define MLVA_StatusRefText (MLVA_Base + 25) /* STRPTR, con SetAttrs (desde 1.24): los textos MAS LARGOS que saldran en el cuadro de estado (lineas separadas por '\n'; cada una se mide con el tipo de letra del paso); con ellos el plugin calcula el tamano FIJO del cuadro. Se manda UNA vez, antes del primer MLVA_StatusText; lo copia (hasta 1000 bytes). Sin ella (o en un plugin anterior) el plugin usa sus textos de referencia en español */
#define MLVA_SigMask (MLVA_Base + 22) /* ULONG, con GetAttr (desde 1.4): mascara de la senal que da el plugin cuando tiene algo que hacer en MLV_Service. 0 si no usa ninguna. Es una senal de la tarea que abrio el flujo */

#endif /* MOONLIGHT_VIDEO_PLUGIN_H */
