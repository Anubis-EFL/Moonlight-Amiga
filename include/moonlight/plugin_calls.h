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
 * moonlight/plugin_calls.h - como el PROGRAMA llama a las funciones de un
 * plugin ya abierto con OpenLibrary().
 *
 * Una llamada a una biblioteca de AmigaOS es "jsr -desplazamiento(a6)" con
 * la base en A6 y los argumentos en los registros del SFD. En vbcc se
 * declara con una funcion cuyo cuerpo es esa instruccion. Estas
 * declaraciones se pueden escribir una sola vez para las cinco funciones
 * comunes porque ocupan las mismas posiciones en las cuatro clases
 * (docs/API_PLUGINS.md, apartado 5).
 *
 * Son las que genera sfdc a partir de sfd/*.sfd; mientras no haya
 * generador elegido estan escritas a mano y tienen que coincidir con el SFD.
 *
 *   posicion  desplazamiento  funcion
 *      1          -30         GetInfo           (A0)
 *      2          -36         OpenTagList       (A0)
 *      3          -42         Close             (A0)
 *      4          -48         GetAttr           (A0,D0,A1)
 *      5          -54         SetAttrsTagList   (A0,A1)
 *   17 (gui)     -126         EditPrefsTagList  (A0,A1,A2)
 *   18 (gui)     -132         MessageTagList    (A0,A1,A2)
 *   19 (gui)     -138         MainRunTagList    (A0,A1,A2)   desde 1.5
 *   20 (gui)     -144         MainStatusTagList (A0,A1,A2)   desde 1.5
 *   21 (gui)     -150         MainClose         (A0)         desde 1.5
 *   17 (audio)   -126         GetCaps           (A0)
 *   18 (audio)   -132         Play              (A0,A1,D0)
 *   19 (audio)   -138         GetStats          (A0,A1)
 *   17 (video)   -126         QueryCodec        (D0,A0)
 *   18 (video)   -132         Submit            (A0,A1)
 *   19 (video)   -138         GetStats          (A0,A1)
 *   17 (input)   -126         Poll              (A0,A1)
 *   18 (input)   -132         Rumble            (A0,D0,D1,D2)
 *   19 (input)   -138         RumbleTriggers    (A0,D0,D1,D2)   desde 1.31, OPCIONAL
 *
 * SIN PROBAR con vbcc.
 */
#ifndef MOONLIGHT_PLUGIN_CALLS_H
#define MOONLIGHT_PLUGIN_CALLS_H

#include <exec/libraries.h>
#include <moonlight/types.h>
#include <moonlight/prefs.h>
#include <moonlight/video_plugin.h>
#include <moonlight/audio_plugin.h>
#include <moonlight/input_plugin.h>
#include <moonlight/gui_plugin.h>

#ifndef __VBCC__
#error "plugin_calls.h esta escrito para vbcc"
#endif

/* ---- Las cinco comunes: valen para cualquier clase de plugin --------------------- */

LONG MLPlug_GetInfo(__reg("a6") struct Library *base, __reg("a0") struct MLPlugInfo *info) = "\tjsr\t-30(a6)";

APTR MLPlug_OpenTagList(__reg("a6") struct Library *base, __reg("a0") struct TagItem *tags) = "\tjsr\t-36(a6)";

void MLPlug_Close(__reg("a6") struct Library *base, __reg("a0") APTR handle) = "\tjsr\t-42(a6)";

LONG MLPlug_GetAttr(__reg("a6") struct Library *base, __reg("a0") APTR handle, __reg("d0") ULONG attr,
                    __reg("a1") ULONG *storage) = "\tjsr\t-48(a6)";

LONG MLPlug_SetAttrsTagList(__reg("a6") struct Library *base, __reg("a0") APTR handle,
                            __reg("a1") struct TagItem *tags) = "\tjsr\t-54(a6)";

/* ---- Clase de interfaz grafica (MLMK_Gui): desde la posicion 17 ------------------------ */

LONG MLGui_EditPrefsTagList(__reg("a6") struct Library *base, __reg("a0") APTR handle,
                            __reg("a1") struct MLPrefSet *set, __reg("a2") struct TagItem *tags) = "\tjsr\t-126(a6)";

LONG MLGui_MessageTagList(__reg("a6") struct Library *base, __reg("a0") APTR handle, __reg("a1") CONST_STRPTR text,
                          __reg("a2") struct TagItem *tags) = "\tjsr\t-132(a6)";

/* Desde la API 1.5: ventana principal. Antes de llamarlas, comprobar ApiMinor >= 5 y lib_NegSize (src/gui_main.c). */
LONG MLGui_MainRunTagList(__reg("a6") struct Library *base, __reg("a0") APTR handle, __reg("a1") struct MLGuiMain *main,
                          __reg("a2") struct TagItem *tags) = "\tjsr\t-138(a6)";

LONG MLGui_MainStatusTagList(__reg("a6") struct Library *base, __reg("a0") APTR handle, __reg("a1") CONST_STRPTR text,
                             __reg("a2") struct TagItem *tags) = "\tjsr\t-144(a6)";

void MLGui_MainClose(__reg("a6") struct Library *base, __reg("a0") APTR handle) = "\tjsr\t-150(a6)";

/* ---- Clase de video (MLMK_Video): desde la posicion 17 ---------------------------------- */

LONG MLVideo_QueryCodec(__reg("a6") struct Library *base, __reg("d0") ULONG index,
                        __reg("a0") struct MLVideoCodecCaps *caps) = "\tjsr\t-126(a6)";

LONG MLVideo_Submit(__reg("a6") struct Library *base, __reg("a0") struct MLVideo *video,
                    __reg("a1") struct MLVideoUnit *unit) = "\tjsr\t-132(a6)";

LONG MLVideo_GetStats(__reg("a6") struct Library *base, __reg("a0") struct MLVideo *video,
                      __reg("a1") struct MLVideoStats *stats) = "\tjsr\t-138(a6)";

/* Desde la API 1.4 (ApiMinor >= 4): un plugin anterior no tiene esta posicion; el programa lo comprueba antes de llamar. */
LONG MLVideo_Service(__reg("a6") struct Library *base, __reg("a0") struct MLVideo *video,
                     __reg("a1") ULONG *nextMs) = "\tjsr\t-144(a6)";

/* Desde la API 1.10 (ApiMinor >= 10): el programa la llama UNA vez por refresco de pantalla, desde la tarea que abrio el flujo, antes de recoger imagenes. Solo tiene efecto con MLVA_Pacing activa. */
VOID MLVideo_Pulse(__reg("a6") struct Library *base, __reg("a0") struct MLVideo *video) = "\tjsr\t-150(a6)";

/* ---- Clase de audio (MLMK_Audio): desde la posicion 17 ---------------------------------- */

LONG MLAudio_GetCaps(__reg("a6") struct Library *base, __reg("a0") struct MLAudioCaps *caps) = "\tjsr\t-126(a6)";

LONG MLAudio_Play(__reg("a6") struct Library *base, __reg("a0") struct MLAudio *audio, __reg("a1") UBYTE *data,
                  __reg("d0") LONG length) = "\tjsr\t-132(a6)";

LONG MLAudio_GetStats(__reg("a6") struct Library *base, __reg("a0") struct MLAudio *audio,
                      __reg("a1") struct MLAudioStats *stats) = "\tjsr\t-138(a6)";

/* ---- Clase de entrada (MLMK_Input) y de mandos (MLMK_Pad, 0.1.109: la misma tabla): desde la posicion 17 --------------------------------- */

LONG MLInput_Poll(__reg("a6") struct Library *base, __reg("a0") struct MLInput *input,
                  __reg("a1") struct MLInputEvent *event) = "\tjsr\t-126(a6)";

LONG MLInput_Rumble(__reg("a6") struct Library *base, __reg("a0") struct MLInput *input, __reg("d0") ULONG pad,
                    __reg("d1") ULONG lowFrequency, __reg("d2") ULONG highFrequency) = "\tjsr\t-132(a6)";

/* Desde la API 1.31 (ApiMinor >= 31), OPCIONAL: vibracion de los motores de impulso de los gatillos (0 a 65535 cada uno). Un plugin que no la tiene (su tabla acaba en la posicion 18) no se puede llamar: el programa comprueba ApiMinor >= 31 Y (4 + 19) * 6 <= lib_NegSize (MLInput_HasRumbleTriggers de session.c). */
LONG MLInput_RumbleTriggers(__reg("a6") struct Library *base, __reg("a0") struct MLInput *input, __reg("d0") ULONG pad,
                            __reg("d1") ULONG leftTrigger, __reg("d2") ULONG rightTrigger) = "\tjsr\t-138(a6)";

#endif /* MOONLIGHT_PLUGIN_CALLS_H */
