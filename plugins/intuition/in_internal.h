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
 * in_internal.h - lo que comparten los ficheros de intuition.mlplug.
 *
 *   in_plugin.c   ficha, abrir/cerrar, Poll y la tabla de funciones
 *   in_keymap.c   rawkey de Amiga -> VK de Windows
 *
 * Que hace el plugin y por que.
 *
 * SIN PROBAR en el Amiga.
 */
#ifndef IN_INTERNAL_H
#define IN_INTERNAL_H

#include <exec/types.h>
#include <exec/ports.h>
#include <intuition/intuition.h>
#include <moonlight/types.h>
#include <moonlight/input_plugin.h>

/* Una fuente de entrada abierta (lo que devuelve MLI_OpenTagList). */
struct MLInput
{
	struct Window *Win;      /* la ventana de la que se lee */
	struct MsgPort *Port;    /* nuestro puerto IDCMP, con la tarea y el bit del programa */
	BOOL ReportMouseWas;     /* WFLG_REPORTMOUSE que tenia la ventana, para devolverla como estaba */
	UWORD *Sprite;           /* puntero invisible en memoria chip, o NULL */

	ULONG KeysDown[4];       /* un bit por rawkey (0 a 127) pulsada ahora */
	ULONG ButtonsDown;       /* un bit por MLIB_* pulsado ahora (1 a 3) */
	BOOL Releasing;          /* se perdio el activo: soltando lo que seguia pulsado */
	BOOL QuitUpPending;      /* se dio MLIT_Quit con Q pulsada: hay que tragarse su subida */
	BOOL ClickGrab;          /* MLIA_ClickToGrab (API 1.20): captura al pulsar dentro de la ventana */
	BOOL Captured;           /* con ClickGrab: el raton esta capturado ahora */
	BOOL ReleaseReq;         /* se pulso Ctrl+Alt+Mayus+R: soltar al acabar el mensaje */
	BOOL SwallowUp;          /* la subida del boton izquierdo del clic que capturo no se manda */
	struct MsgPort *WarpPort; /* 0.1.191: input.device abierto mientras esta capturado, para devolver el puntero al centro */
	struct IOStdReq *WarpIO;
	BOOL WarpSent;           /* se mando un salto al centro: el proximo movimiento enorme es ese salto y no se manda */
	ULONG WarpAge;           /* movimientos vistos desde el salto sin que llegase (se olvida a los 16) */
	BOOL Debug;              /* MLPLUGDEBUG: escribir el rawkey de cada tecla */
};

/* in_keymap.c: el VK de un rawkey (0 a 127), o 0 si no se traduce. */
UBYTE in_vk_from_raw(UBYTE raw);

#endif /* IN_INTERNAL_H */
