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
 * inputmap.c - traduccion de sucesos de entrada a ordenes para el nucleo (paso K2). Ver inputmap.h.
 * Pura: sin Intuition ni red; se prueba en el PC.
 */
#include <string.h>

#include "inputmap.h"

/* Los MLIM_* del plugin a los MODIFIER_* del nucleo, uno a uno (hoy valen lo mismo, pero no se depende de eso). */
static char map_modifiers(ULONG m)
{
	int out = 0;

	if (m & MLIM_Shift) out |= ML_IM_MOD_SHIFT;
	if (m & MLIM_Ctrl)  out |= ML_IM_MOD_CTRL;
	if (m & MLIM_Alt)   out |= ML_IM_MOD_ALT;
	if (m & MLIM_Meta)  out |= ML_IM_MOD_META;
	return (char)out;
}

int ML_InputMap(const struct MLInputEvent *ev, struct ML_InputCmd *cmd)
{
	memset(cmd, 0, sizeof(*cmd));
	cmd->Kind = ML_IC_NONE;
	if (ev == NULL)
		return cmd->Kind;

	switch (ev->Type)
	{
	case MLIT_Key:
		if (ev->u.Key.Code == 0)
			break;                                  /* sin traduccion: no vale */
		cmd->Kind = ML_IC_KEY;
		cmd->Code = (short)(ML_IM_KEY_PREFIX | ev->u.Key.Code);
		cmd->Action = (char)(ev->u.Key.Down ? ML_IM_KEY_DOWN : ML_IM_KEY_UP);
		cmd->Modifiers = map_modifiers(ev->u.Key.Modifiers);
		break;

	case MLIT_MouseMove:
		if (ev->u.Move.DeltaX == 0 && ev->u.Move.DeltaY == 0)
			break;
		cmd->Kind = ML_IC_MOVE;
		cmd->Dx = (short)ev->u.Move.DeltaX;
		cmd->Dy = (short)ev->u.Move.DeltaY;
		break;

	case MLIT_MouseButton:
		switch (ev->u.Button.Button)
		{
		case MLIB_Left:   cmd->Button = ML_IM_BTN_LEFT; break;
		case MLIB_Middle: cmd->Button = ML_IM_BTN_MIDDLE; break;
		case MLIB_Right:  cmd->Button = ML_IM_BTN_RIGHT; break;
		default:          return cmd->Kind;         /* boton desconocido: se descarta */
		}
		cmd->Kind = ML_IC_BUTTON;
		cmd->Action = (char)(ev->u.Button.Down ? ML_IM_BTN_PRESS : ML_IM_BTN_RELEASE);
		break;

	case MLIT_MouseWheel:
	{
		int a = (int)ev->u.Wheel.Amount;

		if (a == 0)
			break;
		if (a > 127)  a = 127;
		if (a < -127) a = -127;
		cmd->Kind = ML_IC_SCROLL;
		cmd->Clicks = (signed char)a;
		break;
	}

	case MLIT_Quit:
		cmd->Kind = ML_IC_QUIT;
		break;

	case MLIT_Pad:
	case MLIT_PadArrival:
		cmd->Kind = ML_IC_PAD;
		break;

	default:
		break;
	}
	return cmd->Kind;
}
