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
 * moonlight/input_plugin.h - interfaz de un plugin de entrada (<nombre>.mlplug).
 *
 * Un plugin de entrada es una biblioteca compartida que recoge lo que hace
 * el usuario (teclado, raton, mandos) y lo entrega al programa como sucesos
 * ya traducidos. El programa los envia al servidor; el plugin no sabe nada
 * de la red. Puede haber varios abiertos a la vez (uno para teclado y raton,
 * otro para mandos).
 *
 * No hay retrollamadas: el plugin senala a la tarea del programa cuando
 * tiene algo y el programa lo recoge con MLI_Poll(). El codigo del plugin
 * solo corre dentro de las llamadas que se le hacen.
 *
 * Las funciones estan en sfd/mlinput.sfd y descritas en docs/INTERFACES.md.
 * API de plugins 1.0 (docs/API_PLUGINS.md).
 */
#ifndef MOONLIGHT_INPUT_PLUGIN_H
#define MOONLIGHT_INPUT_PLUGIN_H

#include <moonlight/types.h>

struct MLInput; /* una fuente de entrada abierta; su contenido es cosa del plugin */

/* ---- Sucesos ------------------------------------------------------------------- */

/* Clases de suceso (MLInputEvent.Type). */
#define MLIT_None 0
#define MLIT_Key 1         /* una tecla baja o sube: u.Key */
#define MLIT_MouseMove 2   /* el raton se mueve, relativo: u.Move */
#define MLIT_MouseButton 3 /* un boton del raton baja o sube: u.Button */
#define MLIT_MouseWheel 4  /* la rueda gira: u.Wheel */
#define MLIT_Pad 5         /* el estado completo de un mando: u.Pad */
#define MLIT_PadArrival 6  /* un mando se conecta o se desconecta: u.Arrival */
#define MLIT_Quit 7        /* el usuario pide salir (combinacion de teclas del plugin) */

/* Modificadores (MLInputKey.Modifiers). */
#define MLIM_Shift (1UL << 0)
#define MLIM_Ctrl (1UL << 1)
#define MLIM_Alt (1UL << 2)
#define MLIM_Meta (1UL << 3) /* tecla Amiga, que viaja como tecla Windows */

/* Botones del raton (MLInputButton.Button). */
#define MLIB_Left 1
#define MLIB_Middle 2
#define MLIB_Right 3

/* Botones de un mando (MLInputPad.Buttons): un bit cada uno. */
#define MLIP_A (1UL << 0)
#define MLIP_B (1UL << 1)
#define MLIP_X (1UL << 2)
#define MLIP_Y (1UL << 3)
#define MLIP_Up (1UL << 4)
#define MLIP_Down (1UL << 5)
#define MLIP_Left (1UL << 6)
#define MLIP_Right (1UL << 7)
#define MLIP_Start (1UL << 8)
#define MLIP_Back (1UL << 9)
#define MLIP_LeftShoulder (1UL << 10)
#define MLIP_RightShoulder (1UL << 11)
#define MLIP_LeftStick (1UL << 12)
#define MLIP_RightStick (1UL << 13)
#define MLIP_Guide (1UL << 14)

struct MLInputKey
{
	UWORD Code;      /* codigo de tecla virtual de Windows (VK_*), SIN el prefijo 0x80 del protocolo (lo anade el programa al enviar); el plugin traduce el rawkey de Amiga por posicion de la tecla */
	UWORD Down;      /* TRUE baja, FALSE sube */
	ULONG Modifiers; /* MLIM_* pulsados en ese momento */
};

struct MLInputMove
{
	WORD DeltaX, DeltaY; /* desplazamiento desde el suceso anterior */
};

struct MLInputButton
{
	UWORD Button; /* MLIB_* */
	UWORD Down;   /* TRUE baja, FALSE sube */
};

struct MLInputWheel
{
	WORD Amount; /* positivo hacia arriba, en muescas */
};

struct MLInputPad
{
	UWORD Index;                     /* que mando: 0, 1, 2... */
	UWORD Reserved;
	ULONG Buttons;                   /* MLIP_* pulsados */
	UBYTE LeftTrigger, RightTrigger; /* 0 a 255 */
	WORD LeftX, LeftY;               /* palanca izquierda: -32768 a 32767 */
	WORD RightX, RightY;             /* palanca derecha */
};

struct MLInputArrival
{
	UWORD Index;   /* que mando */
	UWORD Present; /* TRUE se conecta, FALSE se desconecta */
};

/* Lo que rellena MLI_Poll(). */
struct MLInputEvent
{
	ULONG Type; /* MLIT_* */
	union
	{
		struct MLInputKey Key;
		struct MLInputMove Move;
		struct MLInputButton Button;
		struct MLInputWheel Wheel;
		struct MLInputPad Pad;
		struct MLInputArrival Arrival;
	} u;
};

/* ---- Etiquetas ------------------------------------------------------------------- */

#define MLIA_Base (TAG_USER | 0x4D490000UL) /* 'MI' */

/* Para MLI_OpenTagList(). */
#define MLIA_Window (MLIA_Base + 1)    /* struct Window *: la que dio el plugin de video; de ella se leen teclado y raton. Sin puerto IDCMP propio (UserPort NULL); se cierra el plugin ANTES que la ventana. [API 1.11: obligatoria para un plugin de teclado y raton; un plugin de mandos no la usa y el programa no se la da] */
#define MLIA_SigTask (MLIA_Base + 2)   /* struct Task *: a quien senalar [quien abre] */
#define MLIA_SigMask (MLIA_Base + 3)   /* mascara con UN solo bit de senal (el del AllocSignal del programa) que se activa cuando hay sucesos, obligatoria */
#define MLIA_GrabMouse (MLIA_Base + 4) /* BOOL: capturar el raton dentro de la ventana [TRUE] */
#define MLIA_ClickToGrab (MLIA_Base + 5) /* BOOL: (API 1.20) el raton se captura al pulsar DENTRO de la ventana (no en su barra) y se suelta con Ctrl+Alt+Mayus+R o al perder la ventana el activo; mientras no esta capturado no se manda nada al servidor y el puntero es el normal [FALSE: capturado desde el principio, como en pantalla propia]. Un plugin anterior la ignora */
#define MLIA_ErrorPtr MLPA_ErrorPtr    /* LONG *: recibe el MLERR_* si la apertura falla (etiqueta comun) */

/*
 * Para MLI_GetAttr() (solo lectura). API 1.11 (docs/MANDOS.md 3.1). Un plugin que no los conoce da MLERR_UNSUPPORTED y el
 * programa lo trata como "sin mandos".
 */
#define MLIA_PadCount (MLIA_Base + 5) /* ULONG: mandos presentes ahora (lo que el programa cuenta ANTES de /launch para la mascara) */
#define MLIA_PollMs (MLIA_Base + 6)   /* ULONG: cada cuantos milisegundos hay que llamar a MLI_Poll(); 0 = el plugin senala (MLIA_SigMask) como intuition. Un plugin de lowlevel pide 8 */

#define MLIA_Diag (MLIA_Base + 7)     /* [API 1.12, solo pruebas] ULONG: puntero a un texto ASCII terminado en 0 con contadores de diagnostico del plugin; valido hasta MLI_Close o la siguiente consulta. Un plugin que no lo conoce da MLERR_UNSUPPORTED */

#endif /* MOONLIGHT_INPUT_PLUGIN_H */
