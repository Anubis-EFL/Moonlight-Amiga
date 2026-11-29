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
 * au_calls.h - las llamadas a opusfile.library y a timer.device que usan los
 * plugins de audio (ahi.mlplug y paula.mlplug), escritas a mano para vbcc con
 * los registros de sus SFD (mismo metodo que plugins/videocodec/vc_calls.h).
 *
 *   opusfile.library (opusfile_lib.sfd, bias 30; 74 funciones):
 *     -438 opus_multistream_decoder_create(Fs d0, channels d1, streams d2,
 *                                          coupled d3, mapping a0, error a1)
 *     -450 opus_multistream_decoder_destroy(st a0)
 *     -456 opus_multistream_decode(st a0, data a1, len d0, pcm a2,
 *                                  frame_size d1, decode_fec d2)
 *
 *   timer.device:
 *     -60  ReadEClock(ev a0)   devuelve los ticks por segundo del reloj E
 *
 * Los desplazamientos se calcularon contando las funciones del SFD (cada una
 * ocupa 6 bytes desde -30; opus_get_version_string() no lleva registros pero
 * ocupa su hueco). Si opusfile.library cambia de version, recalcularlos.
 *
 * Todo lo de salida de audio (AHI, audio.device) se usa por su interfaz de
 * dispositivo (OpenDevice, SendIO; BeginIO para audio.device), que no necesita
 * llamadas de biblioteca.
 */
#ifndef AU_CALLS_H
#define AU_CALLS_H

#include <exec/types.h>
#include <exec/libraries.h>
#include <exec/io.h>
#include <devices/timer.h>

extern struct Library *OpusFileBase;

APTR ML_opus_ms_decoder_create(__reg("a6") struct Library *b, __reg("d0") LONG fs, __reg("d1") LONG channels,
                               __reg("d2") LONG streams, __reg("d3") LONG coupled, __reg("a0") const UBYTE *mapping,
                               __reg("a1") LONG *error) = "\tjsr\t-438(a6)";
void ML_opus_ms_decoder_destroy(__reg("a6") struct Library *b, __reg("a0") APTR st) = "\tjsr\t-450(a6)";
LONG ML_opus_ms_decode(__reg("a6") struct Library *b, __reg("a0") APTR st, __reg("a1") const UBYTE *data,
                       __reg("d0") LONG len, __reg("a2") WORD *pcm, __reg("d1") LONG frame_size,
                       __reg("d2") LONG decode_fec) = "\tjsr\t-456(a6)";

#define opus_ms_decoder_create(fs, ch, st, cp, map, err) \
	ML_opus_ms_decoder_create(OpusFileBase, (fs), (ch), (st), (cp), (map), (err))
#define opus_ms_decoder_destroy(d) ML_opus_ms_decoder_destroy(OpusFileBase, (d))
#define opus_ms_decode(d, data, len, pcm, fsz, fec) \
	ML_opus_ms_decode(OpusFileBase, (d), (data), (len), (pcm), (fsz), (fec))

/* timer.device -60: ReadEClock(ev a0); la base es la del dispositivo (io_Device de la peticion). */
ULONG ML_ReadEClock(__reg("a6") struct Device *b, __reg("a0") struct EClockVal *ev) = "\tjsr\t-60(a6)";

/*
 * BeginIO de un dispositivo: vector -30 del dispositivo, con la peticion en A1
 * y el dispositivo en A6. audio.device HAY QUE usarlo asi y no con SendIO():
 * SendIO() pone io_Flags a cero y con ello se pierde ADIOF_PERVOL, y entonces
 * audio.device ignora el periodo y el volumen de la peticion y toca con los
 * que tuviera el canal (periodo minimo, volumen 0: DMA en marcha y silencio).
 * Por eso el RKM usa BeginIO en sus ejemplos de audio. (0.1.22)
 */
void ML_BeginIO(__reg("a6") struct Device *b, __reg("a1") struct IORequest *io) = "\tjsr\t-30(a6)";
#define BeginIOReq(io) ML_BeginIO((io)->io_Device, (io))

#endif /* AU_CALLS_H */
