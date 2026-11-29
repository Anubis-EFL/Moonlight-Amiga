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
 * cadence.h - analisis de la cadencia por refresco (paso F4, 0.1.92).
 *
 * Recibe las horas (microsegundos, ULONG que da la vuelta: solo se restan) de los pulsos de refresco y de las presentaciones de
 * imagen, las dos en orden creciente, y cuenta: pulsos tardios, refrescos repetidos / normales / dobles, imagenes perdidas, y cuanto
 * espera cada imagen al pulso siguiente. Solo funciones static inline y ninguna llamada a AmigaOS: la usa la sesion y se prueba en el PC
 * (tests/host/stream/test_cadence.c). Supone que el cambio de una presentacion se ve en el PULSO SIGUIENTE (hipotesis, ver CADENCIA.md 1).
 */
#ifndef MOONLIGHT_CADENCE_H
#define MOONLIGHT_CADENCE_H

#define ML_CAD_BINS 10        /* esperas al pulso: tramos de 2 ms; el ultimo recoge 18 ms o mas */
#define ML_CAD_BIN_US 2000UL

struct ML_Cadence
{
	/* pulsos */
	unsigned long Pulses;
	unsigned long PulseMeanUs, PulseMinUs, PulseMaxUs;
	unsigned long PulseLate;      /* intervalos de mas de 1,5 veces la media */
	/* refrescos entre la primera y la ultima presentacion */
	unsigned long Slots;
	unsigned long Zero;           /* sin imagen nueva: se repite la anterior */
	unsigned long One;            /* una imagen */
	unsigned long TwoPlus;        /* dos o mas */
	unsigned long Lost;           /* imagenes que no llegan a verse (n-1 por cada refresco con n >= 2) */
	unsigned long MaxZeroRun;     /* mas refrescos repetidos seguidos */
	/* presentaciones dentro del rango de pulsos */
	unsigned long Presents;
	unsigned long Outside;        /* fuera del rango de pulsos (no cuentan) */
	unsigned long WaitSumUs, WaitMaxUs;
	unsigned long WaitBin[ML_CAD_BINS];
};

/* Resta con vuelta de 32 bits: b - a, para b "despues" de a. */
static inline unsigned long ML_CadDiff(unsigned long b, unsigned long a)
{
	return (b - a) & 0xFFFFFFFFUL;
}

/* Anota un refresco con @cnt imagenes. @run lleva la racha de refrescos repetidos. */
static inline void ML_CadSlot(struct ML_Cadence *c, unsigned long cnt, unsigned long *run)
{
	c->Slots++;
	if (cnt == 0)
	{
		c->Zero++;
		(*run)++;
		if (*run > c->MaxZeroRun)
			c->MaxZeroRun = *run;
		return;
	}
	*run = 0;
	if (cnt == 1)
		c->One++;
	else
	{
		c->TwoPlus++;
		c->Lost += cnt - 1;
	}
}

/*
 * @pulse[0..np-1], @pres[0..nr-1]: horas en us, crecientes. Rellena @c. Una presentacion cae en el refresco k (1 a np-1) si
 * pulse[k-1] < p <= pulse[k]; las que quedan antes o justo en el primer pulso, o despues del ultimo, no cuentan (Outside). Los refrescos que se
 * cuentan van del de la primera presentacion al de la ultima. Con menos de 2 pulsos solo se rellena Pulses.
 */
static inline void ML_CadenceAnalyse(const unsigned long *pulse, unsigned long np, const unsigned long *pres, unsigned long nr,
                                     struct ML_Cadence *c)
{
	unsigned long i, k = 1, cur = 0, cnt = 0, run = 0, sum = 0, thr, span;
	unsigned char *raw = (unsigned char *)c;

	for (i = 0; i < sizeof(*c); i++)
		raw[i] = 0;
	c->Pulses = np;
	if (np < 2)
		return;
	for (i = 1; i < np; i++)
	{
		unsigned long d = ML_CadDiff(pulse[i], pulse[i - 1]);

		sum += d;
		if (i == 1 || d < c->PulseMinUs)
			c->PulseMinUs = d;
		if (d > c->PulseMaxUs)
			c->PulseMaxUs = d;
	}
	c->PulseMeanUs = sum / (np - 1);
	thr = c->PulseMeanUs + c->PulseMeanUs / 2;
	for (i = 1; i < np; i++)
		if (ML_CadDiff(pulse[i], pulse[i - 1]) > thr)
			c->PulseLate++;

	span = ML_CadDiff(pulse[np - 1], pulse[0]);
	for (i = 0; i < nr; i++)
	{
		unsigned long dp = ML_CadDiff(pres[i], pulse[0]), wait, bin;

		if ((dp & 0x80000000UL) != 0 || dp == 0 || dp > span)
		{
			c->Outside++;
			continue;
		}
		while (k < np - 1 && ML_CadDiff(pulse[k], pulse[0]) < dp)
			k++;
		wait = ML_CadDiff(pulse[k], pres[i]);
		bin = wait / ML_CAD_BIN_US;
		if (bin >= ML_CAD_BINS)
			bin = ML_CAD_BINS - 1;
		c->WaitBin[bin]++;
		c->WaitSumUs += wait;
		if (wait > c->WaitMaxUs)
			c->WaitMaxUs = wait;
		c->Presents++;
		if (cur == 0)
		{
			cur = k;
			cnt = 1;
		}
		else if (k == cur)
			cnt++;
		else
		{
			unsigned long s;

			ML_CadSlot(c, cnt, &run);
			for (s = cur + 1; s < k; s++)
				ML_CadSlot(c, 0, &run);
			cur = k;
			cnt = 1;
		}
	}
	if (cur != 0)
		ML_CadSlot(c, cnt, &run);
}

#endif /* MOONLIGHT_CADENCE_H */
