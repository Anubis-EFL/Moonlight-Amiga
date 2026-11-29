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
 * stat.h - acumulador de medidas: cuenta, suma, minimo y maximo (paso L1b, 0.1.84).
 *
 * Solo funciones static inline y ninguna llamada a AmigaOS: se prueba en el PC
 * (tests/host/stream/test_stat.c). Una sola tarea escribe cada acumulador.
 * La suma es de 32 bits: con medidas en decimas de ms o en us da para sesiones largas
 * de las pruebas (unos 4 000 s de 1 000 000 us); no se usa para horas.
 */
#ifndef MOONLIGHT_STAT_H
#define MOONLIGHT_STAT_H

typedef struct
{
	unsigned long count;
	unsigned long sum;
	unsigned long min; /* vale 0 si count es 0 */
	unsigned long max;
} ML_Stat;

static inline void ML_StatInit(ML_Stat *s)
{
	s->count = 0;
	s->sum = 0;
	s->min = 0;
	s->max = 0;
}

static inline void ML_StatAdd(ML_Stat *s, unsigned long v)
{
	if (s->count == 0 || v < s->min)
		s->min = v;
	if (v > s->max)
		s->max = v;
	s->sum += v;
	s->count++;
}

/* Media entera (redondeo hacia abajo); 0 si no hay medidas. */
static inline unsigned long ML_StatAvg(const ML_Stat *s)
{
	return s->count ? s->sum / s->count : 0;
}

#endif /* MOONLIGHT_STAT_H */
