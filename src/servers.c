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
 * servers.c - ver servers.h. Lo unico que habla con dos.library; el formato esta en servers_text.c.
 *
 * SIN PROBAR en el Amiga (ver CHANGELOG.md).
 */
#include <exec/types.h>
#include <dos/dos.h>
#include <proto/dos.h>

#include "servers.h"
#include "servers_text.h"

#define FILE_MAX 4096 /* 16 servidores de unos 110 bytes caben de sobra */

static char FileBuf[FILE_MAX];

/* 0.1.206: donde fallo el ultimo guardado y el IoErr() de dos.library en ese momento (ver servers.h). */
const char *SRV_FailStep = "";
LONG SRV_FailIoErr = 0;

/* Apunta el paso que fallo y el codigo de DOS (hay que llamarla justo despues de la llamada que fallo). */
static LONG fail(const char *step, LONG error)
{
	SRV_FailStep = step;
	SRV_FailIoErr = IoErr();
	return error;
}

/* Lee @path entero en FileBuf. Devuelve cuantos bytes, o -1 si no se pudo abrir. */
static LONG read_file(CONST_STRPTR path)
{
	BPTR file = Open((STRPTR)path, MODE_OLDFILE);
	LONG n;

	if (!file)
		return -1;
	n = Read(file, FileBuf, FILE_MAX);
	Close(file);
	return n < 0 ? 0 : n;
}

LONG SRV_Load(struct MLGuiMain *m)
{
	LONG n = read_file((CONST_STRPTR)SRV_FILE_ENV);

	m->ServerCount = 0;
	m->ServerSel = 0;
	if (n < 0)
		n = read_file((CONST_STRPTR)SRV_FILE_ENVARC);
	if (n > 0)
		SRV_Parse(FileBuf, (ULONG)n, m);
	return ML_OK;
}

/* Crea el cajon donde va @path ("ENVARC:Moonlight" para "ENVARC:Moonlight/Servers") si no existe. Un solo nivel. */
static void make_parent_drawer(CONST_STRPTR path)
{
	char drawer[128];
	ULONG i, last = 0, found = 0;

	for (i = 0; path[i] && i < sizeof(drawer) - 1; i++)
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

/*
 * Escribe FileBuf[0..length) en @path abriendo el propio fichero con MODE_NEWFILE (0.1.207): sin temporal ni Rename(), igual que las
 * preferencias (prefs_file.c, 0.1.113). Rename() sobre ENV:/ENVARC: fallaba con 203 (ERROR_OBJECT_EXISTS) aunque se borrase antes el
 * destino. Si la escritura falla a medias se borra el fichero para no dejarlo roto (la carga de una lista ausente da una lista vacia).
 */
static LONG write_file(CONST_STRPTR path, ULONG length)
{
	BPTR file;
	LONG written;

	make_parent_drawer(path);
	file = Open((STRPTR)path, MODE_NEWFILE);
	if (!file)
		return fail("crear el fichero", MLERR_IO);
	/* Una lista vacia es un fichero vacio; no se llama a Write() con 0 bytes. */
	written = length ? Write(file, FileBuf, (LONG)length) : 0;
	if (written != (LONG)length)
	{
		LONG e = fail("escribir el fichero", MLERR_IO);

		Close(file);
		DeleteFile((STRPTR)path);
		return e;
	}
	Close(file);
	return ML_OK;
}

LONG SRV_Save(const struct MLGuiMain *m)
{
	ULONG length = SRV_Format(m, FileBuf, FILE_MAX);
	LONG result;

	/* Una lista vacia se guarda como fichero vacio (si no, un servidor borrado volveria al leer el viejo). */
	result = write_file((CONST_STRPTR)SRV_FILE_ENVARC, length);
	if (result == ML_OK)
		write_file((CONST_STRPTR)SRV_FILE_ENV, length); /* la copia de ENV: no es critica */
	return result;
}
