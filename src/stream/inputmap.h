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
 * inputmap.h - de un suceso del plugin de entrada a lo que hay que mandar al nucleo (paso K2).
 *
 * El plugin de entrada (intuition.mlplug) entrega MLInputEvent; el nucleo (Limelight.h) quiere
 * LiSendKeyboardEvent, LiSendMouseMoveEvent, LiSendMouseButtonEvent o LiSendScrollEvent. Esta capa hace la
 * traduccion y NADA MAS: no llama al nucleo ni a Intuition. Asi se prueba en el PC (tests/host/stream/test_im.c,
 * "make hoststream") todo lo que se puede equivocar: codigos, modificadores, limites de la rueda.
 *
 * Los valores de salida son los de Limelight.h; session.c comprueba al compilar que coinciden (ML_IM_* contra
 * KEY_ACTION_*, MODIFIER_*, BUTTON_*), de modo que esta cabecera no necesita incluirla.
 */
#ifndef MOONLIGHT_INPUTMAP_H
#define MOONLIGHT_INPUTMAP_H

#include <moonlight/input_plugin.h>

/* Que hay que hacer con el suceso. */
#define ML_IC_NONE 0     /* nada: no es para el servidor (o no vale) */
#define ML_IC_KEY 1      /* LiSendKeyboardEvent(Code, Action, Modifiers) */
#define ML_IC_MOVE 2     /* LiSendMouseMoveEvent(Dx, Dy) */
#define ML_IC_BUTTON 3   /* LiSendMouseButtonEvent(Action, Button) */
#define ML_IC_SCROLL 4   /* LiSendScrollEvent(Clicks) */
#define ML_IC_QUIT 5     /* terminar la sesion (no se manda al servidor) */
#define ML_IC_PAD 6      /* un mando: K3; se cuenta y se tira */

/* Valores de Limelight.h (comprobados en session.c). */
#define ML_IM_KEY_DOWN 0x03
#define ML_IM_KEY_UP 0x04
#define ML_IM_MOD_SHIFT 0x01
#define ML_IM_MOD_CTRL 0x02
#define ML_IM_MOD_ALT 0x04
#define ML_IM_MOD_META 0x08
#define ML_IM_BTN_PRESS 0x07
#define ML_IM_BTN_RELEASE 0x08
#define ML_IM_BTN_LEFT 0x01
#define ML_IM_BTN_MIDDLE 0x02
#define ML_IM_BTN_RIGHT 0x03

/* El prefijo que el protocolo pone a los codigos de tecla virtual de Windows. */
#define ML_IM_KEY_PREFIX 0x8000

struct ML_InputCmd
{
	int Kind;        /* ML_IC_* */
	short Code;      /* ML_IC_KEY: 0x8000 | VK */
	char Action;     /* ML_IC_KEY: ML_IM_KEY_*; ML_IC_BUTTON: ML_IM_BTN_PRESS o _RELEASE */
	char Modifiers;  /* ML_IC_KEY: ML_IM_MOD_* */
	int Button;      /* ML_IC_BUTTON: ML_IM_BTN_LEFT/MIDDLE/RIGHT */
	short Dx, Dy;    /* ML_IC_MOVE */
	signed char Clicks; /* ML_IC_SCROLL: -127 a 127, positivo hacia arriba */
};

/* Rellena cmd (siempre) con lo que hay que hacer con ev. Devuelve cmd->Kind. */
int ML_InputMap(const struct MLInputEvent *ev, struct ML_InputCmd *cmd);

#endif /* MOONLIGHT_INPUTMAP_H */
