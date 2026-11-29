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
 * vc_pacer.h - la logica de la cola de presentacion por refresco (0.1.94).
 *
 * Solo decide, no toca la pantalla ni el decodificador: asi se prueba en el PC (tests/host/stream/test_pacer.c). Estado y reglas:
 *   - Shown: ya se presento una imagen en este intervalo (entre el pulso k y el k+1). Se pone a 0 en cada pulso.
 *   - Ready: la parte que espera su turno (-1 = ninguna). Como mucho UNA (PACING.md 5: cuentan las 4 partes de pantalla).
 *
 * vcp_arrive(): una imagen sale del decodificador. Si el intervalo esta libre se presenta AL MOMENTO (como sin pacing); si no, espera en Ready
 *   y, si ya habia otra esperando, la vieja se tira (se devuelve su parte en *dropped para que el plugin se la devuelva al decodificador).
 * vcp_pulse(): ha llegado un pulso de refresco. Abre el intervalo y, si hay una imagen esperando, la saca para presentarla ya.
 *
 * Con la hipotesis de PACING.md 2 (el cambio se ve en el refresco siguiente a la llamada), a lo sumo una presentacion por intervalo
 * da una imagen nueva por refresco sin perder ninguna mientras Ready aguante.
 */
#ifndef MOONLIGHT_VC_PACER_H
#define MOONLIGHT_VC_PACER_H

#define VCP_NOW 0          /* presentar ya */
#define VCP_QUEUED 1       /* espera en Ready */
#define VCP_QUEUED_DROP 2  /* espera en Ready; la que esperaba se tira (*dropped) */

struct VCPacer
{
	int Shown;             /* 1 = ya se presento una en este intervalo */
	int Ready;             /* parte que espera, o -1 */
	unsigned long Pulses;  /* pulsos vistos */
};

static inline void vcp_init(struct VCPacer *p)
{
	p->Shown = 0;
	p->Ready = -1;
	p->Pulses = 0;
}

static inline int vcp_arrive(struct VCPacer *p, int part, int *dropped)
{
	int r = VCP_QUEUED;

	*dropped = -1;
	if (!p->Shown)
	{
		p->Shown = 1;
		return VCP_NOW;
	}
	if (p->Ready >= 0)
	{
		*dropped = p->Ready;
		r = VCP_QUEUED_DROP;
	}
	p->Ready = part;
	return r;
}

/* Devuelve la parte a presentar ya, o -1 si no hay ninguna esperando. */
static inline int vcp_pulse(struct VCPacer *p)
{
	int part = p->Ready;

	p->Pulses++;
	p->Shown = 0;
	if (part >= 0)
	{
		p->Ready = -1;
		p->Shown = 1;
	}
	return part;
}

#endif /* MOONLIGHT_VC_PACER_H */
