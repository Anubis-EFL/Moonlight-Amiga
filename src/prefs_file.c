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
 * prefs_file.c - el fichero de preferencias, en IFF.
 *
 * Es la unica parte de las preferencias que habla con AmigaOS: abre el
 * fichero con dos.library y lo lee y escribe con iffparse.library, que es
 * como lo hacen las preferencias del sistema. El contenido (el bloque MLPR)
 * lo prepara y lo interpreta prefs_codec.c.
 *
 *   FORM PREF
 *     PRHD   cabecera estandar de preferencias
 *     MLPR   las preferencias de Moonlight
 *
 * Al escribir se abre el fichero con MODE_NEWFILE (se vacia si existia) y se escribe directamente, como hacen las preferencias
 * del sistema y ArexxIde 0.5.22 (0.1.113): sin temporal ni Rename(), que en ENV: fallaba con el codigo 203.
 *
 * SIN PROBAR en el Amiga (ver CHANGELOG.md, "Pendiente de probar").
 */
#include <dos/dos.h>
#include <libraries/iffparse.h>
#include <prefs/prefhdr.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <proto/iffparse.h>

#include "mlprefs.h"
#include "platform.h"

/* El bloque de las preferencias de Moonlight. */
#define ID_MLPR MAKE_ID('M', 'L', 'P', 'R')

/* Base de iffparse.library: se abre dentro de cada llamada y se cierra antes de volver. */
struct Library *IFFParseBase;

/* Mas largo que esto no cabe en el nombre del fichero ni en el del cajon. */
#define MAX_PATH 256

BOOL MLP_FileExists(CONST_STRPTR path)
{
	BPTR lock = Lock((STRPTR)path, ACCESS_READ);

	if (!lock)
		return FALSE;
	UnLock(lock);
	return TRUE;
}

/* ---- Leer --------------------------------------------------------------------------------------- */

LONG MLP_LoadFile(struct MLPrefs *prefs, CONST_STRPTR path, struct MLPDecodeStats *stats)
{
	LONG result = MLERR_IO;
	BPTR file;
	struct IFFHandle *iff;

	IFFParseBase = OpenLibrary("iffparse.library", 37);
	if (!IFFParseBase)
		return MLERR_NODEVICE;

	file = Open((STRPTR)path, MODE_OLDFILE);
	if (!file)
	{
		CloseLibrary(IFFParseBase);
		return MLERR_IO;
	}

	iff = AllocIFF();
	if (!iff)
	{
		Close(file);
		CloseLibrary(IFFParseBase);
		return MLERR_NOMEM;
	}

	iff->iff_Stream = (ULONG)file;
	InitIFFasDOS(iff);

	if (OpenIFF(iff, IFFF_READ) == 0)
	{
		/* Se para al llegar al bloque MLPR dentro de un FORM PREF. */
		if (StopChunk(iff, ID_PREF, ID_MLPR) == 0 && ParseIFF(iff, IFFPARSE_SCAN) == 0)
		{
			struct ContextNode *node = CurrentChunk(iff);

			if (node && node->cn_Size > 0)
			{
				UBYTE *data = (UBYTE *)ML_ALLOC((ULONG)node->cn_Size);

				if (!data)
					result = MLERR_NOMEM;
				else
				{
					if (ReadChunkBytes(iff, data, node->cn_Size) == node->cn_Size)
						result = MLP_Decode(prefs, data, (ULONG)node->cn_Size, stats);
					ML_FREE(data);
				}
			}
		}
		CloseIFF(iff);
	}

	FreeIFF(iff);
	Close(file);
	CloseLibrary(IFFParseBase);
	return result;
}

/* ---- Escribir ------------------------------------------------------------------------------------- */

/* Crea el cajon donde va @path si no existe ("ENV:Moonlight" para "ENV:Moonlight/x.prefs"). Un solo nivel. */
static void make_parent_drawer(CONST_STRPTR path)
{
	char drawer[MAX_PATH];
	ULONG i, last = 0, found = 0;

	for (i = 0; path[i] && i < MAX_PATH - 1; i++)
	{
		drawer[i] = path[i];
		if (path[i] == '/')
		{
			last = i;
			found = 1;
		}
	}
	if (!found)
		return;
	drawer[last] = 0;

	{
		BPTR lock = Lock((STRPTR)drawer, ACCESS_READ);

		if (lock)
			UnLock(lock);
		else if ((lock = CreateDir((STRPTR)drawer)) != 0)
			UnLock(lock);
	}
}

/* Escribe @data dentro de @iff como FORM PREF con PRHD y MLPR. 0 si todo fue bien. */
static LONG write_prefs_form(struct IFFHandle *iff, const UBYTE *data, ULONG length)
{
	struct PrefHeader header;

	header.ph_Version = 0;
	header.ph_Type = 0;
	header.ph_Flags = 0;

	if (PushChunk(iff, ID_PREF, ID_FORM, IFFSIZE_UNKNOWN) != 0)
		return MLERR_IO;
	if (PushChunk(iff, 0, ID_PRHD, sizeof(struct PrefHeader)) != 0)
		return MLERR_IO;
	if (WriteChunkBytes(iff, &header, sizeof(struct PrefHeader)) != (LONG)sizeof(struct PrefHeader))
		return MLERR_IO;
	if (PopChunk(iff) != 0)
		return MLERR_IO;
	if (PushChunk(iff, 0, ID_MLPR, (LONG)length) != 0)
		return MLERR_IO;
	if (WriteChunkBytes(iff, (APTR)data, (LONG)length) != (LONG)length)
		return MLERR_IO;
	if (PopChunk(iff) != 0)
		return MLERR_IO;
	if (PopChunk(iff) != 0)
		return MLERR_IO;
	return ML_OK;
}

/* Donde fallo el ultimo MLP_SaveFile y que dijo dos.library en ese momento (0.1.110): para que un "no se pudo escribir" diga por que. */
static const char *save_step = "";
static LONG save_dos = 0;

const char *MLP_SaveWhy(LONG *dos_error)
{
	if (dos_error)
		*dos_error = save_dos;
	return save_step;
}

static void save_failed(const char *step)
{
	if (!save_step[0])
	{
		save_step = step;
		save_dos = IoErr();
	}
}

LONG MLP_SaveFile(const struct MLPrefs *prefs, CONST_STRPTR path)
{
	ULONG i, length = 0;
	UBYTE *data;
	LONG result;
	BPTR file;
	struct IFFHandle *iff;

	save_step = "";
	save_dos = 0;
	for (i = 0; path[i]; i++)
		if (i >= MAX_PATH - 1)
			return MLERR_BADPARAM; /* nombre demasiado largo */

	result = MLP_Encode(prefs, 0, 0, &length);
	if (result != ML_OK)
	{
		save_failed("no se codifican las preferencias");
		return result;
	}
	data = (UBYTE *)ML_ALLOC(length);
	if (!data)
	{
		save_failed("sin memoria para el bloque");
		return MLERR_NOMEM;
	}
	result = MLP_Encode(prefs, data, length, &length);
	if (result != ML_OK)
	{
		save_failed("no se codifican las preferencias");
		ML_FREE(data);
		return result;
	}

	IFFParseBase = OpenLibrary("iffparse.library", 37);
	if (!IFFParseBase)
	{
		save_failed("no se abre iffparse.library");
		ML_FREE(data);
		return MLERR_NODEVICE;
	}

	make_parent_drawer(path);
	result = MLERR_IO;
	file = Open((STRPTR)path, MODE_NEWFILE);
	if (!file)
		save_failed("no se crea el fichero");
	iff = file ? AllocIFF() : 0;
	if (file && !iff)
		save_failed("AllocIFF sin memoria");
	if (iff)
	{
		iff->iff_Stream = (ULONG)file;
		InitIFFasDOS(iff);
		if (OpenIFF(iff, IFFF_WRITE) == 0)
		{
			result = write_prefs_form(iff, data, length);
			if (result != ML_OK)
				save_failed("falla la escritura IFF");
			CloseIFF(iff);
		}
		else
			save_failed("OpenIFF falla");
		FreeIFF(iff);
	}
	if (file)
		Close(file);

	/* Si la escritura fallo a medias no se deja un fichero roto: se borra y la proxima carga usa los valores por omision. */
	if (result != ML_OK && file)
		DeleteFile((STRPTR)path);

	CloseLibrary(IFFParseBase);
	ML_FREE(data);
	return result;
}
