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
 * prefs.c - las preferencias en memoria: crear, buscar, leer, cambiar, pasar
 * de texto a valor, comprobar reglas y listar.
 *
 * Codigo puro: no llama al sistema (la memoria la pide con ML_ALLOC, ver
 * platform.h), asi que se prueba en un PC con tests/host/.
 *
 * Como esta guardado un juego (struct MLPrefs): un solo bloque de memoria
 * con tres partes seguidas,
 *
 *   [ struct MLPrefs ][ Count x struct MLPrefValue ][ Count x struct MLPrefDesc ][ buferes de texto ]
 *
 * y los punteros de los valores de texto apuntan dentro de la cuarta parte. La tercera es una COPIA de la tabla (0.1.110): asi las
 * propuestas de plugin (MLP_SetPluginNames) son de este juego y la tabla constante no se toca.
 * Por eso MLP_Free() es un solo ML_FREE().
 */
#include <stdio.h>

#include "mlprefs.h"
#include "platform.h"

/* ---- Ayudas de texto (ASCII, sin depender de la libreria de C) ------------------------ */

static ULONG text_length(CONST_STRPTR s)
{
	ULONG n = 0;

	while (s[n])
		n++;
	return n;
}

static UBYTE lower(UBYTE c)
{
	return (c >= 'A' && c <= 'Z') ? (UBYTE)(c + ('a' - 'A')) : c;
}

/* TRUE si los dos textos son iguales sin distinguir mayusculas. */
static BOOL same_text(CONST_STRPTR a, CONST_STRPTR b)
{
	while (*a && *b)
	{
		if (lower((UBYTE)*a) != lower((UBYTE)*b))
			return FALSE;
		a++;
		b++;
	}
	return *a == 0 && *b == 0;
}

/* Copia @from en @to, que tiene sitio para @room caracteres mas el cero. */
static void copy_text(STRPTR to, CONST_STRPTR from, ULONG room)
{
	ULONG i = 0;

	while (from[i] && i < room)
	{
		to[i] = from[i];
		i++;
	}
	to[i] = 0;
}

/* ---- Crear y liberar ------------------------------------------------------------------------ */

struct MLPrefs *MLP_Create(void)
{
	ULONG count, i, text_bytes = 0, total;
	const struct MLPrefDesc *table = MLP_GetTable(&count);
	struct MLPrefs *prefs;
	struct MLPrefDesc *own;
	STRPTR text;

	for (i = 0; i < count; i++)
		if (table[i].Type == MLPT_String)
			text_bytes += table[i].MaxLength + 1;

	total = (ULONG)sizeof(struct MLPrefs) + count * (ULONG)sizeof(struct MLPrefValue) + count * (ULONG)sizeof(struct MLPrefDesc) + text_bytes;
	prefs = (struct MLPrefs *)ML_ALLOC(total);
	if (!prefs)
		return 0;
	for (i = 0; i < total; i++)
		((UBYTE *)prefs)[i] = 0; /* sin nombres de plugin, sin texto: todo a cero antes de rellenar */

	prefs->Set.Size = sizeof(struct MLPrefSet);
	prefs->Set.Count = count;
	prefs->Set.DescSize = sizeof(struct MLPrefDesc);
	prefs->Set.Values = (struct MLPrefValue *)(prefs + 1);

	/* La copia de la tabla, detras de los valores. */
	own = (struct MLPrefDesc *)(prefs->Set.Values + count);
	for (i = 0; i < count; i++)
		own[i] = table[i];
	prefs->Set.Descs = own;

	text = (STRPTR)(own + count);
	for (i = 0; i < count; i++)
	{
		if (table[i].Type == MLPT_String)
		{
			prefs->Set.Values[i].String = text;
			text += table[i].MaxLength + 1;
		}
	}

	MLP_SetDefaults(prefs);
	return prefs;
}

void MLP_SetPluginNames(struct MLPrefs *prefs, ULONG kind, CONST_STRPTR const *names, ULONG count)
{
	ULONG i;

	if (!prefs || kind < 1 || kind >= MLP_PLUG_KINDS)
		return;
	if (count > MLP_PLUG_MAX)
		count = MLP_PLUG_MAX;
	for (i = 0; i < count; i++)
	{
		copy_text(prefs->PlugNames[kind][i], names[i], MLP_PLUG_NAME - 1);
		prefs->PlugList[kind][i] = prefs->PlugNames[kind][i];
	}
	prefs->PlugList[kind][count] = 0;
	for (i = 0; i < prefs->Set.Count; i++)
	{
		struct MLPrefDesc *d = (struct MLPrefDesc *)MLP_DESC(&prefs->Set, i); /* es la copia de este juego: se puede escribir */

		if ((d->Flags & MLPF_PluginList) && d->PluginKind == kind)
			d->Suggestions = prefs->PlugList[kind];
	}
}

void MLP_Free(struct MLPrefs *prefs)
{
	if (prefs)
		ML_FREE(prefs);
}

void MLP_SetDefaults(struct MLPrefs *prefs)
{
	ULONG i;

	for (i = 0; i < prefs->Set.Count; i++)
	{
		const struct MLPrefDesc *d = MLP_DESC(&prefs->Set, i);
		struct MLPrefValue *v = &prefs->Set.Values[i];

		if (d->Type == MLPT_String)
			copy_text(v->String, d->DefaultString ? d->DefaultString : "", d->MaxLength);
		else
			v->Number = d->Default;
	}
}

void MLP_Copy(struct MLPrefs *dst, const struct MLPrefs *src)
{
	ULONG i;

	for (i = 0; i < dst->Set.Count && i < src->Set.Count; i++)
	{
		const struct MLPrefDesc *d = MLP_DESC(&dst->Set, i);

		if (d->Type == MLPT_String)
			copy_text(dst->Set.Values[i].String, src->Set.Values[i].String, d->MaxLength);
		else
			dst->Set.Values[i].Number = src->Set.Values[i].Number;
	}
}

/* ---- Buscar ---------------------------------------------------------------------------------- */

LONG MLP_FindId(const struct MLPrefs *prefs, ULONG id)
{
	ULONG i;

	for (i = 0; i < prefs->Set.Count; i++)
		if (MLP_DESC(&prefs->Set, i)->Id == id)
			return (LONG)i;
	return -1;
}

LONG MLP_FindName(const struct MLPrefs *prefs, CONST_STRPTR name)
{
	ULONG i;

	/* Nombre antiguo que se sigue entendiendo (0.1.110): audio.ahimode era la unidad de AHI, ahora audio.ahiunit. */
	if (same_text(name, "audio.ahimode"))
		name = "audio.ahiunit";
	for (i = 0; i < prefs->Set.Count; i++)
		if (same_text(MLP_DESC(&prefs->Set, i)->Name, name))
			return (LONG)i;
	return -1;
}

/* ---- Leer y cambiar un valor -------------------------------------------------------------------- */

LONG MLP_GetNumber(const struct MLPrefs *prefs, ULONG id)
{
	LONG i = MLP_FindId(prefs, id);

	if (i < 0 || MLP_DESC(&prefs->Set, (ULONG)i)->Type == MLPT_String)
		return 0;
	return prefs->Set.Values[i].Number;
}

CONST_STRPTR MLP_GetString(const struct MLPrefs *prefs, ULONG id)
{
	LONG i = MLP_FindId(prefs, id);

	if (i < 0 || MLP_DESC(&prefs->Set, (ULONG)i)->Type != MLPT_String)
		return "";
	return prefs->Set.Values[i].String;
}

/* TRUE si @value es un valor valido para la preferencia descrita por @d. */
static BOOL number_is_valid(const struct MLPrefDesc *d, LONG value)
{
	ULONG i;

	switch (d->Type)
	{
	case MLPT_Number:
		return value >= d->Min && value <= d->Max;
	case MLPT_Bool:
		return value == 0 || value == 1;
	case MLPT_Choice:
		for (i = 0; i < d->NumChoices; i++)
			if (d->Choices[i].Value == value)
				return TRUE;
		return FALSE;
	default:
		return FALSE;
	}
}

LONG MLP_SetNumber(struct MLPrefs *prefs, ULONG id, LONG value)
{
	LONG i = MLP_FindId(prefs, id);

	if (i < 0 || !number_is_valid(MLP_DESC(&prefs->Set, (ULONG)i), value))
		return MLERR_BADPARAM;
	prefs->Set.Values[i].Number = value;
	return ML_OK;
}

LONG MLP_SetString(struct MLPrefs *prefs, ULONG id, CONST_STRPTR text)
{
	LONG i = MLP_FindId(prefs, id);
	const struct MLPrefDesc *d;

	if (i < 0 || !text)
		return MLERR_BADPARAM;
	d = MLP_DESC(&prefs->Set, (ULONG)i);
	if (d->Type != MLPT_String || text_length(text) > d->MaxLength)
		return MLERR_BADPARAM;
	if (d->Flags & MLPF_PluginList)
	{
		/* Preferencia de plugin (0.1.110, docs/PREFERENCIAS.md 4b): vacio = el valor por omision (asi se leen los ficheros de antes);
		 * auto y off se guardan siempre en minusculas, none vale como off, y off solo donde se admite. */
		if (text[0] == 0)
			text = d->DefaultString ? d->DefaultString : MLP_PLUGIN_AUTO;
		else if (same_text(text, MLP_PLUGIN_AUTO))
			text = MLP_PLUGIN_AUTO;
		else if (same_text(text, MLP_PLUGIN_OFF) || same_text(text, "none"))
		{
			if (!(d->Flags & MLPF_AllowOff))
				return MLERR_BADPARAM;
			text = MLP_PLUGIN_OFF;
		}
	}
	copy_text(prefs->Set.Values[i].String, text, d->MaxLength);
	return ML_OK;
}

/* ---- De texto a valor -------------------------------------------------------------------------------- */

/*
 * Lee un numero entero con signo: decimal, o hexadecimal con $ o 0x delante.
 * No acepta mas de 2147483647 en valor absoluto ni texto sobrante.
 */
static BOOL parse_number(CONST_STRPTR s, LONG *out)
{
	BOOL negative = FALSE;
	ULONG base = 10, value = 0, digits = 0;

	if (*s == '-')
	{
		negative = TRUE;
		s++;
	}
	else if (*s == '+')
		s++;

	if (*s == '$')
	{
		base = 16;
		s++;
	}
	else if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X'))
	{
		base = 16;
		s += 2;
	}

	for (; *s; s++)
	{
		ULONG d;

		if (*s >= '0' && *s <= '9')
			d = (ULONG)(*s - '0');
		else if (base == 16 && *s >= 'a' && *s <= 'f')
			d = (ULONG)(*s - 'a') + 10;
		else if (base == 16 && *s >= 'A' && *s <= 'F')
			d = (ULONG)(*s - 'A') + 10;
		else
			return FALSE;

		if (value > (2147483647UL - d) / base)
			return FALSE; /* se saldria de un LONG */
		value = value * base + d;
		digits++;
	}
	if (digits == 0)
		return FALSE;

	*out = negative ? -(LONG)value : (LONG)value;
	return TRUE;
}

static BOOL parse_bool(CONST_STRPTR s, LONG *out)
{
	static const CONST_STRPTR yes[] = {"1", "yes", "y", "on", "true", 0};
	static const CONST_STRPTR no[] = {"0", "no", "n", "off", "false", 0};
	ULONG i;

	for (i = 0; yes[i]; i++)
		if (same_text(s, yes[i]))
		{
			*out = 1;
			return TRUE;
		}
	for (i = 0; no[i]; i++)
		if (same_text(s, no[i]))
		{
			*out = 0;
			return TRUE;
		}
	return FALSE;
}

static BOOL parse_choice(const struct MLPrefDesc *d, CONST_STRPTR s, LONG *out)
{
	ULONG i;

	for (i = 0; i < d->NumChoices; i++)
		if (same_text(s, d->Choices[i].Label))
		{
			*out = d->Choices[i].Value;
			return TRUE;
		}
	return parse_number(s, out); /* tambien vale el numero; MLP_SetNumber() comprueba que sea una opcion */
}

LONG MLP_SetFromText(struct MLPrefs *prefs, CONST_STRPTR name, CONST_STRPTR text)
{
	LONG i = MLP_FindName(prefs, name);
	const struct MLPrefDesc *d;
	LONG value;

	if (i < 0 || !text)
		return MLERR_BADPARAM;
	d = MLP_DESC(&prefs->Set, (ULONG)i);

	switch (d->Type)
	{
	case MLPT_String:
		return MLP_SetString(prefs, d->Id, text);
	case MLPT_Number:
		if (!parse_number(text, &value))
			return MLERR_BADPARAM;
		break;
	case MLPT_Bool:
		if (!parse_bool(text, &value))
			return MLERR_BADPARAM;
		break;
	case MLPT_Choice:
		if (!parse_choice(d, text, &value))
			return MLERR_BADPARAM;
		break;
	default:
		return MLERR_BADPARAM;
	}
	return MLP_SetNumber(prefs, d->Id, value);
}

/* ---- Reglas que cruzan varias preferencias ------------------------------------------------------------ */

LONG MLP_Check(const struct MLPrefs *prefs, ULONG *badId, CONST_STRPTR *reason)
{
	ULONG id = 0;
	CONST_STRPTR why = 0;
	LONG value;

	/* Los limites de cada una por separado ya los garantiza MLP_SetNumber(). */
	value = MLP_GetNumber(prefs, MLPID_VideoWidth);
	if (value % 32 != 0)
	{
		id = MLPID_VideoWidth;
		why = "el ancho tiene que ser multiplo de 32 (lo exige el decodificador)";
	}

	value = MLP_GetNumber(prefs, MLPID_VideoHeight);
	if (!why && value % 2 != 0)
	{
		id = MLPID_VideoHeight;
		why = "el alto tiene que ser par";
	}

	value = MLP_GetNumber(prefs, MLPID_VideoBitrate);
	if (!why && value != 0 && value < 500)
	{
		id = MLPID_VideoBitrate;
		why = "la tasa de bits es 0 (automatica) o al menos 500 kbit/s";
	}

	value = MLP_GetNumber(prefs, MLPID_AudioOutputRate);
	if (!why && value != 0 && value < 8000)
	{
		id = MLPID_AudioOutputRate;
		why = "la frecuencia de salida es 0 (la mejor posible) o al menos 8000 Hz";
	}

	if (!why)
		return ML_OK;
	if (badId)
		*badId = id;
	if (reason)
		*reason = why;
	return MLERR_BADPARAM;
}

/* ---- Listado -------------------------------------------------------------------------------------------- */

void MLP_Print(const struct MLPrefs *prefs)
{
	ULONG i, k;

	for (i = 0; i < prefs->Set.Count; i++)
	{
		const struct MLPrefDesc *d = MLP_DESC(&prefs->Set, i);
		const struct MLPrefValue *v = &prefs->Set.Values[i];

		switch (d->Type)
		{
		case MLPT_String:
			printf("%-18s = \"%s\"\n", d->Name, v->String);
			break;
		case MLPT_Bool:
			printf("%-18s = %s\n", d->Name, v->Number ? "yes" : "no");
			break;
		case MLPT_Choice:
			for (k = 0; k < d->NumChoices; k++)
				if (d->Choices[k].Value == v->Number)
					break;
			printf("%-18s = %s\n", d->Name, k < d->NumChoices ? d->Choices[k].Label : "?");
			break;
		default:
			printf("%-18s = %ld\n", d->Name, (long)v->Number);
			break;
		}
	}
}
