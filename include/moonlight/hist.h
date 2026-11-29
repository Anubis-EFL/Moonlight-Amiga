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
 * hist.h - histograma de intervalos de tiempo en milisegundos (paso J3e, 0.1.57).
 *
 * Sirve para ver si los fotogramas llegan, esperan o se muestran a un ritmo regular. 24 tramos de
 * ML_HIST_STEP_MS ms: el tramo i guarda los intervalos desde i*STEP hasta i*STEP+STEP-1 ms; el
 * ultimo recoge todo lo que pase de su inicio. Ademas cuenta, minimo y maximo.
 *
 * Solo funciones static inline y ninguna llamada a AmigaOS: la usan MLStream y el plugin de
 * video (que no enlaza con src/) y se prueba en el PC (tests/host/stream/test_hist.c).
 *
 * Una sola tarea escribe cada histograma; se lee cuando ya ha dejado de escribirse.
 */
#ifndef MOONLIGHT_HIST_H
#define MOONLIGHT_HIST_H

#define ML_HIST_BINS 24
#define ML_HIST_STEP_MS 4

typedef struct
{
	unsigned long bin[ML_HIST_BINS];
	unsigned long count; /* intervalos anotados */
	unsigned long min;   /* el menor (vale 0 si count es 0) */
	unsigned long max;   /* el mayor */
} ML_Hist;

static inline void ML_HistInit(ML_Hist *h)
{
	int i;

	for (i = 0; i < ML_HIST_BINS; i++)
		h->bin[i] = 0;
	h->count = 0;
	h->min = 0;
	h->max = 0;
}

/* Anota un intervalo de @ms milisegundos. */
static inline void ML_HistAdd(ML_Hist *h, unsigned long ms)
{
	unsigned long i = ms / ML_HIST_STEP_MS;

	if (i >= ML_HIST_BINS)
		i = ML_HIST_BINS - 1;
	h->bin[i]++;
	if (h->count == 0 || ms < h->min)
		h->min = ms;
	if (ms > h->max)
		h->max = ms;
	h->count++;
}

/* Donde empieza el tramo @i, en ms. */
static inline unsigned long ML_HistBinStart(int i)
{
	return (unsigned long)i * ML_HIST_STEP_MS;
}

/*
 * Percentil @pct (1 a 100) en ms (0.1.81, L1): el final del tramo donde se alcanza esa fraccion de los intervalos, sin pasar
 * del maximo visto. Precision de ML_HIST_STEP_MS. Con el histograma vacio da 0.
 */
static inline unsigned long ML_HistPercentile(const ML_Hist *h, unsigned long pct)
{
	unsigned long acc = 0, need, end;
	int i;

	if (h->count == 0)
		return 0;
	if (pct > 100)
		pct = 100;
	need = (h->count * pct + 99) / 100; /* hacia arriba: p100 de 8 intervalos necesita los 8 */
	for (i = 0; i < ML_HIST_BINS; i++) {
		acc += h->bin[i];
		if (acc >= need)
			break;
	}
	if (i >= ML_HIST_BINS)
		i = ML_HIST_BINS - 1;
	end = ML_HistBinStart(i) + ML_HIST_STEP_MS - 1;
	return (end > h->max || i == ML_HIST_BINS - 1) ? h->max : end;
}

#endif /* MOONLIGHT_HIST_H */
