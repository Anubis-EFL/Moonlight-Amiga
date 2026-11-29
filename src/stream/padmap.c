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
 * padmap.c - traduccion de sucesos de mando a ordenes para el nucleo (paso K3a). Ver padmap.h y docs/MANDOS.md 3.3.
 * Pura: sin Intuition, sin lowlevel y sin red; se prueba en el PC.
 */
#include <string.h>

#include "padmap.h"

/* Un MLIP_* del plugin a su ML_PM_*; la tabla va uno a uno para no depender de que los valores coincidan. */
static const struct { unsigned long Plugin; int Core; } button_table[] = {
	{MLIP_A, ML_PM_A},
	{MLIP_B, ML_PM_B},
	{MLIP_X, ML_PM_X},
	{MLIP_Y, ML_PM_Y},
	{MLIP_Up, ML_PM_UP},
	{MLIP_Down, ML_PM_DOWN},
	{MLIP_Left, ML_PM_LEFT},
	{MLIP_Right, ML_PM_RIGHT},
	{MLIP_Start, ML_PM_PLAY},
	{MLIP_Back, ML_PM_BACK},
	{MLIP_LeftShoulder, ML_PM_LB},
	{MLIP_RightShoulder, ML_PM_RB},
	{MLIP_LeftStick, ML_PM_LS_CLK},
	{MLIP_RightStick, ML_PM_RS_CLK},
	{MLIP_Guide, ML_PM_SPECIAL},
};
#define BUTTON_COUNT ((int)(sizeof(button_table) / sizeof(button_table[0])))

/* Lo que se dice al servidor que tiene un mando de este tipo (todo lo del Xbox salvo el boton Guia). */
#define SUPPORTED_BUTTONS                                                                                           \
	(ML_PM_A | ML_PM_B | ML_PM_X | ML_PM_Y | ML_PM_UP | ML_PM_DOWN | ML_PM_LEFT | ML_PM_RIGHT | ML_PM_LB | ML_PM_RB | \
	 ML_PM_PLAY | ML_PM_BACK | ML_PM_LS_CLK | ML_PM_RS_CLK)

static int map_buttons(unsigned long b)
{
	int out = 0, i;

	for (i = 0; i < BUTTON_COUNT; i++)
		if (b & button_table[i].Plugin)
			out |= button_table[i].Core;
	return out;
}

/* Un eje digital a partir de dos botones: positivo, negativo, o 0 si estan los dos o ninguno. */
static short digital_axis(int plus, int minus)
{
	if (plus && !minus)
		return 32767;
	if (minus && !plus)
		return -32768;
	return 0;
}

/* Raiz cuadrada entera por abajo de un valor de 32 bits (algoritmo por bits; 16 vueltas como mucho, sin multiplicaciones). */
static unsigned long isqrt32(unsigned long n)
{
	unsigned long r = 0, b = 1UL << 30;

	while (b > n)
		b >>= 2;
	while (b)
	{
		if (n >= r + b)
		{
			n -= r + b;
			r = (r >> 1) + b;
		}
		else
			r >>= 1;
		b >>= 2;
	}
	return r;
}

/* Un componente con signo a partir de su magnitud, limitado al rango de un short. */
static short signed_clamp(int negative, unsigned long mag)
{
	if (negative)
		return (short)(mag >= 32768UL ? -32768L : -(long)mag);
	return (short)(mag > 32767UL ? 32767UL : mag);
}

void ML_PadDeadZone(short *x, short *y, unsigned long dzRaw)
{
	unsigned long ax, ay, mag2, mag, out;
	int nx, ny;

	if (dzRaw == 0)
		return;
	nx = *x < 0;
	ny = *y < 0;
	ax = nx ? (unsigned long)(-(long)*x) : (unsigned long)*x;   /* 0 a 32768 */
	ay = ny ? (unsigned long)(-(long)*y) : (unsigned long)*y;
	mag2 = ax * ax + ay * ay;                                   /* como mucho 2 * 32768^2 = 2^31: cabe */
	if (mag2 <= dzRaw * dzRaw)
	{
		*x = 0;
		*y = 0;
		return;
	}
	mag = isqrt32(mag2);                                        /* >= dzRaw, y > 0 */
	out = (mag - dzRaw) * 32767UL / (32767UL - dzRaw);          /* la magnitud nueva; sin recortar (esquinas cuadradas) */
	*x = signed_clamp(nx, (ax * out + mag / 2) / mag);
	*y = signed_clamp(ny, (ay * out + mag / 2) / mag);
}

void ML_PadMapSetDeadZone(struct ML_PadMap *m, int percent)
{
	if (percent < 0)
		percent = 0;
	if (percent > 50)
		percent = 50;
	m->DeadRaw = (unsigned long)percent * 32767UL / 100UL;
}

/* Rellena el estado de cmd a partir de lo que dio el plugin, aplicando la opcion de la direccion. */
static void fill_state(const struct ML_PadMap *m, const struct MLInputPad *p, struct ML_PadCmd *cmd)
{
	int buttons = map_buttons(p->Buttons);
	int up = (buttons & ML_PM_UP) != 0, down = (buttons & ML_PM_DOWN) != 0;
	int left = (buttons & ML_PM_LEFT) != 0, right = (buttons & ML_PM_RIGHT) != 0;

	cmd->Lt = p->LeftTrigger;
	cmd->Rt = p->RightTrigger;
	cmd->Lx = p->LeftX;
	cmd->Ly = p->LeftY;
	cmd->Rx = p->RightX;
	cmd->Ry = p->RightY;
	ML_PadDeadZone(&cmd->Lx, &cmd->Ly, m->DeadRaw);   /* antes de padstick: una palanca en reposo ya da 0 */
	ML_PadDeadZone(&cmd->Rx, &cmd->Ry, m->DeadRaw);

	if (m->StickMode == ML_PM_STICK_LEFT || m->StickMode == ML_PM_STICK_BOTH)
	{
		/* Solo manda la direccion cuando la palanca de ese eje esta en reposo: si el mando tiene palanca de verdad, manda ella. */
		if (cmd->Lx == 0)
			cmd->Lx = digital_axis(right, left);
		if (cmd->Ly == 0)
			cmd->Ly = digital_axis(up, down);
		if (m->StickMode == ML_PM_STICK_LEFT)
			buttons &= ~(ML_PM_UP | ML_PM_DOWN | ML_PM_LEFT | ML_PM_RIGHT);
	}
	cmd->Buttons = buttons;
}

static int same_state(const struct ML_PadCmd *a, const struct ML_PadCmd *b)
{
	return a->Buttons == b->Buttons && a->Lt == b->Lt && a->Rt == b->Rt && a->Lx == b->Lx && a->Ly == b->Ly &&
	       a->Rx == b->Rx && a->Ry == b->Ry;
}

void ML_PadMapInit(struct ML_PadMap *m, int stickMode)
{
	memset(m, 0, sizeof(*m));
	m->StickMode = (stickMode == ML_PM_STICK_LEFT || stickMode == ML_PM_STICK_BOTH) ? stickMode : ML_PM_STICK_DPAD;
}

unsigned short ML_PadMaskForCount(unsigned long count)
{
	if (count >= ML_PM_MAX)
		return 0xFFFF;
	return (unsigned short)((1UL << count) - 1UL);
}

/* El numero que tiene un Index del plugin, o -1. */
static int find_number(const struct ML_PadMap *m, unsigned short index)
{
	int n;

	for (n = 0; n < ML_PM_MAX; n++)
		if (m->Used[n] && m->PluginIndex[n] == index)
			return n;
	return -1;
}

/* El primer numero libre, o -1 si estan todos. */
static int first_free(const struct ML_PadMap *m)
{
	int n;

	for (n = 0; n < ML_PM_MAX; n++)
		if (!m->Used[n])
			return n;
	return -1;
}

/* Da un numero a un Index nuevo y rellena cmd como llegada. Devuelve el numero, o -1 si no cabe. */
static int do_arrival(struct ML_PadMap *m, unsigned short index, struct ML_PadCmd *cmd)
{
	int n = first_free(m);

	if (n < 0)
	{
		m->Discarded++;
		cmd->Kind = ML_PC_FULL;
		return -1;
	}
	m->Used[n] = 1;
	m->PluginIndex[n] = index;
	m->Mask = (unsigned short)(m->Mask | (1U << n));
	memset(&m->Last[n], 0, sizeof(m->Last[n]));
	m->Arrivals++;
	cmd->Kind = ML_PC_ARRIVAL;
	cmd->Number = (unsigned char)n;
	cmd->Mask = m->Mask;
	cmd->Type = ML_PM_CTYPE_XBOX;
	cmd->Supported = SUPPORTED_BUTTONS;
	cmd->Caps = 0;
	return n;
}

static void do_removal(struct ML_PadMap *m, int n, struct ML_PadCmd *cmd)
{
	m->Used[n] = 0;
	m->Mask = (unsigned short)(m->Mask & ~(1U << n));
	m->Removals++;
	cmd->Kind = ML_PC_REMOVE;
	cmd->Number = (unsigned char)n;
	cmd->Mask = m->Mask;
}

int ML_PadMapEvent(struct ML_PadMap *m, const struct MLInputEvent *ev, struct ML_PadCmd *cmd)
{
	int n;

	memset(cmd, 0, sizeof(*cmd));
	cmd->Kind = ML_PC_NONE;
	if (ev == NULL)
		return cmd->Kind;

	switch (ev->Type)
	{
	case MLIT_PadArrival:
		n = find_number(m, ev->u.Arrival.Index);
		if (ev->u.Arrival.Present)
		{
			if (n >= 0)
				break;                                  /* ya estaba: no se repite la llegada */
			do_arrival(m, ev->u.Arrival.Index, cmd);
		}
		else if (n >= 0)
			do_removal(m, n, cmd);
		break;

	case MLIT_Pad:
		n = find_number(m, ev->u.Pad.Index);
		if (n < 0)
		{
			/* Llegada implicita (como Moonlight Embedded): llegada y, a continuacion, el estado si no esta en reposo. */
			struct ML_PadCmd rest;

			n = do_arrival(m, ev->u.Pad.Index, cmd);
			if (n < 0)
				break;
			fill_state(m, &ev->u.Pad, cmd);
			memset(&rest, 0, sizeof(rest));
			cmd->AlsoState = same_state(cmd, &rest) ? 0 : 1;
			if (cmd->AlsoState)
			{
				m->Last[n] = *cmd;
				m->States++;
			}
		}
		else
		{
			struct ML_PadCmd now;

			memset(&now, 0, sizeof(now));
			fill_state(m, &ev->u.Pad, &now);
			if (same_state(&now, &m->Last[n]))
			{
				m->Repeated++;
				break;                                  /* sin cambios: no se manda */
			}
			*cmd = now;
			cmd->Kind = ML_PC_STATE;
			cmd->Number = (unsigned char)n;
			cmd->Mask = m->Mask;
			m->Last[n] = now;
			m->States++;
		}
		break;

	default:
		break;
	}
	return cmd->Kind;
}

int ML_PadMapNextRemoval(struct ML_PadMap *m, struct ML_PadCmd *cmd)
{
	int n;

	memset(cmd, 0, sizeof(*cmd));
	cmd->Kind = ML_PC_NONE;
	for (n = 0; n < ML_PM_MAX; n++)
		if (m->Used[n])
		{
			do_removal(m, n, cmd);
			return 1;
		}
	return 0;
}
