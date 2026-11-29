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
 * plugin.c - el cargador de plugins. Ver plugin.h.
 *
 * Habla con AmigaOS (dos.library, exec.library): no entra en la prueba del
 * PC (hosttest).
 *
 * SIN PROBAR en el Amiga. Dudas abiertas:
 *   - que OpenLibrary("PROGDIR:Plugins/x.mlplug") cargue una biblioteca
 *     cuyo Resident lleva solo el nombre "x.mlplug";
 *   - que una segunda llamada a OpenLibrary con la misma ruta reutilice la
 *     biblioteca ya cargada en lugar de leerla otra vez.
 */
#include <exec/types.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <proto/exec.h>
#include <proto/dos.h>

#include <moonlight/types.h>
#include <moonlight/plugin_calls.h>

#include "plugin.h"

#define MAX_CANDIDATES 32

/*
 * Cuantas posiciones de la tabla tiene que tener, como minimo, un plugin de
 * cada clase (docs/API_PLUGINS.md, apartado 5). Las clases cuyo plugin aun
 * no existe piden solo las cinco comunes; se ajustara al congelar su API.
 */
static ULONG min_positions(ULONG kind)
{
	switch (kind)
	{
	case MLMK_Gui:
		return 18; /* ... MLG_EditPrefsTagList (17) y MLG_MessageTagList (18) */
	case MLMK_Video:
		return 19; /* ... MLV_QueryCodec (17), MLV_Submit (18) y MLV_GetStats (19) */
	case MLMK_Audio:
		return 19; /* ... MLA_GetCaps (17), MLA_Play (18) y MLA_GetStats (19) */
	case MLMK_Input:
	case MLMK_Pad:
		return 18; /* ... MLI_Poll (17) y MLI_Rumble (18): la clase de mandos usa la misma tabla (0.1.109) */
	default:
		return 5;
	}
}

/* Los cuatro primeros huecos (Open, Close, Expunge, Reserved) mas @positions entradas de 6 bytes. */
static ULONG min_neg_size(ULONG positions)
{
	return (4 + positions) * 6;
}

static BOOL same_name(const UBYTE *a, CONST_STRPTR b)
{
	while (*a && *b)
	{
		UBYTE x = *a, y = (UBYTE)*b;

		if (x >= 'A' && x <= 'Z')
			x = (UBYTE)(x + 32);
		if (y >= 'A' && y <= 'Z')
			y = (UBYTE)(y + 32);
		if (x != y)
			return FALSE;
		a++;
		b++;
	}
	return *a == 0 && *b == 0;
}

/* TRUE si @wanted pide "el de mayor prioridad": NULL, "" o "auto" (docs/PREFERENCIAS.md 4b). */
static BOOL wants_auto(CONST_STRPTR wanted)
{
	return !wanted || !wanted[0] || same_name((const UBYTE *)"auto", wanted);
}

/* TRUE si el nombre @a va antes que @b en orden alfabetico (sin distinguir mayusculas). Desempata la prioridad: el orden del disco no decide. */
static BOOL name_before(const UBYTE *a, const UBYTE *b)
{
	while (*a && *b)
	{
		UBYTE x = *a, y = *b;

		if (x >= 'A' && x <= 'Z')
			x = (UBYTE)(x + 32);
		if (y >= 'A' && y <= 'Z')
			y = (UBYTE)(y + 32);
		if (x != y)
			return x < y;
		a++;
		b++;
	}
	return *a == 0 && *b != 0;
}

/* TRUE si @name termina en ".mlplug" (sin distinguir mayusculas). */
static BOOL has_suffix(CONST_STRPTR name)
{
	static const char suffix[] = ML_PLUG_SUFFIX;
	ULONG n = 0, s = sizeof(suffix) - 1, i;

	while (name[n])
		n++;
	if (n <= s)
		return FALSE;
	for (i = 0; i < s; i++)
	{
		char c = name[n - s + i];

		if (c >= 'A' && c <= 'Z')
			c = (char)(c + 32);
		if (c != suffix[i])
			return FALSE;
	}
	return TRUE;
}

/* "PROGDIR:Plugins/" + name en dest (128 bytes). FALSE si no cabe. */
static BOOL make_path(char *dest, CONST_STRPTR name)
{
	static const char drawer[] = ML_PLUG_DRAWER "/";
	ULONG n = 0, i;

	for (i = 0; drawer[i]; i++)
		dest[n++] = drawer[i];
	for (i = 0; name[i]; i++)
	{
		if (n >= 127)
			return FALSE;
		dest[n++] = name[i];
	}
	dest[n] = 0;
	return TRUE;
}

/*
 * Abre el fichero y comprueba su ficha. Si vale, lo deja abierto y devuelve
 * ML_OK; si no, lo cierra y devuelve el motivo.
 */
static LONG probe(CONST_STRPTR path, ULONG kind, struct MLPlugin *found)
{
	struct Library *lib;
	struct MLPlugInfo *info = &found->Info;
	LONG rc;
	ULONG i;

	lib = OpenLibrary((CONST_STRPTR)path, 0);
	if (!lib)
		return MLERR_NODEVICE;

	for (i = 0; i < sizeof(*info); i++)
		((UBYTE *)info)[i] = 0;
	info->Size = sizeof(*info);
	rc = MLPlug_GetInfo(lib, info);
	if (rc != ML_OK || info->Magic != ML_PLUG_MAGIC)
	{
		CloseLibrary(lib);
		return MLERR_BADPARAM; /* no es un plugin de Moonlight */
	}
	if (info->ApiMajor != ML_API_MAJOR)
	{
		CloseLibrary(lib);
		return MLERR_API;
	}
	if (info->Kind != kind)
	{
		CloseLibrary(lib);
		return MLERR_BADPARAM; /* es de otra clase: no es un fallo, solo no sirve para esto */
	}
	if ((ULONG)lib->lib_NegSize < min_neg_size(min_positions(kind)))
	{
		CloseLibrary(lib); /* tabla demasiado corta: declara una API que no cumple */
		return MLERR_API;
	}
	found->Base = lib;
	return ML_OK;
}

LONG PLG_Open(ULONG kind, CONST_STRPTR wanted, struct MLPlugin *out)
{
	BPTR lock;
	struct FileInfoBlock *fib;
	struct MLPlugin best;
	LONG best_priority = 0, result = MLERR_NODEVICE;
	BOOL have_best = FALSE;
	ULONG seen = 0;

	out->Base = 0;
	best.Base = 0;
	lock = Lock((CONST_STRPTR)ML_PLUG_DRAWER, ACCESS_READ);
	if (!lock)
		return MLERR_NODEVICE;
	fib = (struct FileInfoBlock *)AllocDosObject(DOS_FIB, 0);
	if (!fib)
	{
		UnLock(lock);
		return MLERR_NOMEM;
	}

	if (Examine(lock, fib))
		while (ExNext(lock, fib) && seen < MAX_CANDIDATES)
		{
			struct MLPlugin cand;
			LONG rc;

			if (fib->fib_DirEntryType >= 0 || !has_suffix((CONST_STRPTR)fib->fib_FileName))
				continue;
			seen++;
			if (!make_path(cand.File, (CONST_STRPTR)fib->fib_FileName))
				continue;
			rc = probe((CONST_STRPTR)cand.File, kind, &cand);
			if (rc == MLERR_API && result == MLERR_NODEVICE)
				result = MLERR_API; /* habia uno, pero de otra generacion */
			if (rc != ML_OK)
				continue;

			if (!wants_auto(wanted))
			{
				if (!same_name(cand.Info.Name, wanted))
				{
					CloseLibrary(cand.Base);
					continue;
				}
				/* el que se pidio por su nombre: ese */
				if (have_best)
					CloseLibrary(best.Base);
				best = cand;
				have_best = TRUE;
				break;
			}
			if (!have_best || cand.Info.Priority > best_priority ||
			    (cand.Info.Priority == best_priority && name_before(cand.Info.Name, best.Info.Name)))
			{
				if (have_best)
					CloseLibrary(best.Base);
				best = cand;
				best_priority = cand.Info.Priority;
				have_best = TRUE;
			}
			else
				CloseLibrary(cand.Base);
		}

	FreeDosObject(DOS_FIB, fib);
	UnLock(lock);
	if (!have_best)
		return result;
	*out = best;
	return ML_OK;
}

/* TRUE si el candidato @a va antes que @b en el orden de eleccion: mayor prioridad y, en un empate, nombre menor. */
static BOOL cand_before(const struct MLPlugin *a, const struct MLPlugin *b)
{
	if (a->Info.Priority != b->Info.Priority)
		return a->Info.Priority > b->Info.Priority;
	return name_before(a->Info.Name, b->Info.Name);
}

LONG PLG_OpenAll(ULONG kind, CONST_STRPTR wanted, struct MLPlugin *out, ULONG max, ULONG *count)
{
	BPTR lock;
	struct FileInfoBlock *fib;
	LONG result = MLERR_NODEVICE;
	ULONG n = 0, seen = 0;

	*count = 0;
	if (!max)
		return MLERR_BADPARAM;
	lock = Lock((CONST_STRPTR)ML_PLUG_DRAWER, ACCESS_READ);
	if (!lock)
		return MLERR_NODEVICE;
	fib = (struct FileInfoBlock *)AllocDosObject(DOS_FIB, 0);
	if (!fib)
	{
		UnLock(lock);
		return MLERR_NOMEM;
	}

	if (Examine(lock, fib))
		while (ExNext(lock, fib) && seen < MAX_CANDIDATES)
		{
			struct MLPlugin cand;
			ULONG i, k;
			LONG rc;

			if (fib->fib_DirEntryType >= 0 || !has_suffix((CONST_STRPTR)fib->fib_FileName))
				continue;
			seen++;
			if (!make_path(cand.File, (CONST_STRPTR)fib->fib_FileName))
				continue;
			rc = probe((CONST_STRPTR)cand.File, kind, &cand);
			if (rc == MLERR_API && result == MLERR_NODEVICE)
				result = MLERR_API; /* habia uno, pero de otra generacion */
			if (rc != ML_OK)
				continue;
			if (!wants_auto(wanted) && !same_name(cand.Info.Name, wanted))
			{
				CloseLibrary(cand.Base);
				continue;
			}

			/* Insercion ordenada. Si la lista esta llena, entra solo si va antes que el ultimo, que se cierra. */
			for (i = 0; i < n && !cand_before(&cand, &out[i]); i++)
				;
			if (i >= max)
			{
				CloseLibrary(cand.Base);
				continue;
			}
			if (n == max)
			{
				CloseLibrary(out[n - 1].Base);
				n--;
			}
			for (k = n; k > i; k--)
				out[k] = out[k - 1];
			out[i] = cand;
			n++;
			if (!wants_auto(wanted))
				break; /* el que se pidio por su nombre: ese */
		}

	FreeDosObject(DOS_FIB, fib);
	UnLock(lock);
	if (!n)
		return result;
	*count = n;
	return ML_OK;
}

ULONG PLG_List(ULONG kind, char (*names)[PLG_LIST_NAME], ULONG max)
{
	BPTR lock;
	struct FileInfoBlock *fib;
	ULONG count = 0, seen = 0;

	lock = Lock((CONST_STRPTR)ML_PLUG_DRAWER, ACCESS_READ);
	if (!lock)
		return 0;
	fib = (struct FileInfoBlock *)AllocDosObject(DOS_FIB, 0);
	if (!fib)
	{
		UnLock(lock);
		return 0;
	}
	if (Examine(lock, fib))
		while (ExNext(lock, fib) && seen < MAX_CANDIDATES)
		{
			struct MLPlugin cand;
			ULONG i, k, c;

			if (fib->fib_DirEntryType >= 0 || !has_suffix((CONST_STRPTR)fib->fib_FileName))
				continue;
			seen++;
			if (!make_path(cand.File, (CONST_STRPTR)fib->fib_FileName))
				continue;
			if (probe((CONST_STRPTR)cand.File, kind, &cand) != ML_OK)
				continue;
			/* Solo la ficha: se copia el nombre y se cierra. Las palabras reservadas no valen como nombre. */
			if (count < max && cand.Info.Name[0] && !same_name(cand.Info.Name, "auto") && !same_name(cand.Info.Name, "off") &&
			    !same_name(cand.Info.Name, "none"))
			{
				/* Insercion ordenada por nombre: la lista sale siempre en el mismo orden. */
				for (i = 0; i < count && !name_before(cand.Info.Name, (const UBYTE *)names[i]); i++)
					;
				for (k = count; k > i; k--)
					for (c = 0; c < PLG_LIST_NAME; c++)
						names[k][c] = names[k - 1][c];
				for (k = 0; k < PLG_LIST_NAME - 1 && cand.Info.Name[k]; k++)
					names[i][k] = (char)cand.Info.Name[k];
				names[i][k] = 0;
				count++;
			}
			CloseLibrary(cand.Base);
		}
	FreeDosObject(DOS_FIB, fib);
	UnLock(lock);
	return count;
}

void PLG_Close(struct MLPlugin *plugin)
{
	if (plugin && plugin->Base)
	{
		CloseLibrary(plugin->Base);
		plugin->Base = 0;
	}
}
