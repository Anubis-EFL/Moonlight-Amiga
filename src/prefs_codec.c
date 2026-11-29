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
 * prefs_codec.c - el bloque MLPR: las preferencias pasadas a bytes y de
 * vuelta, sin tocar el disco.
 *
 * Formato (docs/PREFERENCIAS.md, apartado 2): una sucesion de registros,
 *
 *   4 bytes  identificador (MLPID_*)
 *   2 bytes  tipo (MLPT_*)
 *   2 bytes  longitud del valor
 *   n bytes  valor: un LONG para numero, logico y opcion; el texto sin cero
 *            final para texto
 *   0 o 1    relleno para que el siguiente registro empiece en direccion par
 *
 * Todo en orden de bytes del Amiga (el mas significativo primero). Se escribe
 * y se lee byte a byte, sin suponer nada del procesador, para que el mismo
 * codigo valga en el Amiga y en la prueba del PC.
 *
 * Reglas de lectura: un identificador que esta version no conoce se ignora;
 * un registro conocido con otro tipo o un valor fuera de limites tambien (se
 * cuenta, no es un error); lo que no aparece conserva su valor.
 */
#include "mlprefs.h"

/* Tamano de la cabecera de cada registro. */
#define RECORD_HEADER 8

static void put32(UBYTE *p, ULONG v)
{
	p[0] = (UBYTE)(v >> 24);
	p[1] = (UBYTE)(v >> 16);
	p[2] = (UBYTE)(v >> 8);
	p[3] = (UBYTE)v;
}

static void put16(UBYTE *p, ULONG v)
{
	p[0] = (UBYTE)(v >> 8);
	p[1] = (UBYTE)v;
}

static ULONG get32(const UBYTE *p)
{
	return ((ULONG)p[0] << 24) | ((ULONG)p[1] << 16) | ((ULONG)p[2] << 8) | (ULONG)p[3];
}

static ULONG get16(const UBYTE *p)
{
	return ((ULONG)p[0] << 8) | (ULONG)p[1];
}

static ULONG text_length(CONST_STRPTR s)
{
	ULONG n = 0;

	while (s[n])
		n++;
	return n;
}

/* Bytes que ocupa el valor de la preferencia @i. */
static ULONG value_length(const struct MLPrefs *prefs, ULONG i)
{
	if (MLP_DESC(&prefs->Set, i)->Type == MLPT_String)
		return text_length(prefs->Set.Values[i].String);
	return 4;
}

LONG MLP_Encode(const struct MLPrefs *prefs, UBYTE *buf, ULONG size, ULONG *used)
{
	ULONG i, pos = 0;

	for (i = 0; i < prefs->Set.Count; i++)
	{
		const struct MLPrefDesc *d = MLP_DESC(&prefs->Set, i);
		const struct MLPrefValue *v = &prefs->Set.Values[i];
		ULONG len = value_length(prefs, i);
		ULONG padded = len + (len & 1);

		if (buf)
		{
			ULONG k;

			if (pos + RECORD_HEADER + padded > size)
				return MLERR_BADPARAM;
			put32(buf + pos, d->Id);
			put16(buf + pos + 4, d->Type);
			put16(buf + pos + 6, len);
			if (d->Type == MLPT_String)
				for (k = 0; k < len; k++)
					buf[pos + RECORD_HEADER + k] = (UBYTE)v->String[k];
			else
				put32(buf + pos + RECORD_HEADER, (ULONG)v->Number);
			if (padded != len)
				buf[pos + RECORD_HEADER + len] = 0;
		}
		pos += RECORD_HEADER + padded;
	}

	if (used)
		*used = pos;
	return ML_OK;
}

/* Aplica un registro ya separado. TRUE si se aplico; FALSE si no vale (se ignora). */
static BOOL apply_record(struct MLPrefs *prefs, LONG index, ULONG type, const UBYTE *value, ULONG len)
{
	const struct MLPrefDesc *d = MLP_DESC(&prefs->Set, (ULONG)index);

	/* 0.1.110: audio.ahiunit pasó de numero a opcion; un fichero anterior lo trae como numero. Los dos son un LONG y MLP_SetNumber()
	 * comprueba que sea una de las opciones. */
	if (d->Type != type && !(d->Type == MLPT_Choice && type == MLPT_Number))
		return FALSE;

	if (type == MLPT_String)
	{
		UBYTE text[256];
		ULONG k;

		if (len > d->MaxLength || len >= sizeof(text))
			return FALSE;
		for (k = 0; k < len; k++)
			text[k] = value[k];
		text[len] = 0;
		return MLP_SetString(prefs, d->Id, (CONST_STRPTR)text) == ML_OK;
	}

	if (len != 4)
		return FALSE;
	return MLP_SetNumber(prefs, d->Id, (LONG)get32(value)) == ML_OK;
}

LONG MLP_Decode(struct MLPrefs *prefs, const UBYTE *buf, ULONG length, struct MLPDecodeStats *stats)
{
	struct MLPDecodeStats local;
	ULONG pos = 0;

	if (!stats)
		stats = &local;
	stats->Applied = 0;
	stats->Unknown = 0;
	stats->Rejected = 0;

	while (pos < length)
	{
		ULONG id, type, len, padded;
		LONG index;

		if (length - pos < RECORD_HEADER)
			return MLERR_IO; /* cabecera cortada */
		id = get32(buf + pos);
		type = get16(buf + pos + 4);
		len = get16(buf + pos + 6);
		padded = len + (len & 1);
		if (length - pos - RECORD_HEADER < len)
			return MLERR_IO; /* valor cortado */

		index = MLP_FindId(prefs, id);
		if (index < 0)
			stats->Unknown++;
		else if (apply_record(prefs, index, type, buf + pos + RECORD_HEADER, len))
			stats->Applied++;
		else
			stats->Rejected++;

		pos += RECORD_HEADER + padded;
	}
	return ML_OK;
}
