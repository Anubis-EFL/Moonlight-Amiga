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
 * art_file.c - ver art_file.h. SIN COMPILAR NI PROBAR en el Amiga.
 *
 * Los nombres de las funciones propias empiezan por ML_Art para no chocar con las macros de proto/dos.h (PutStr, Write,
 * Open...; vbcc, 0.1.119).
 */
#include <string.h>

#include <exec/types.h>
#include <exec/memory.h>
#include <dos/dos.h>
#include <proto/exec.h>
#include <proto/dos.h>

#include "art_file.h"

void *ML_ArtAlloc(unsigned long size)
{
	return AllocVec(size, MEMF_ANY);
}

void ML_ArtFree(void *p)
{
	if (p != NULL)
		FreeVec(p);
}

long ML_ArtFileSize(const char *path)
{
	BPTR fh = Open((STRPTR)path, MODE_OLDFILE);
	LONG size;

	if (fh == 0)
		return -1;
	if (Seek(fh, 0, OFFSET_END) < 0) {
		Close(fh);
		return -1;
	}
	size = Seek(fh, 0, OFFSET_BEGINNING); /* devuelve la posicion de antes: el final */
	Close(fh);
	return size;
}

/* Escribe @len bytes en @path (lo crea de nuevo; si falla lo borra). 0 o ML_ART_E_IO. */
int ML_ArtSavePng(const char *path, const void *data, unsigned long len)
{
	BPTR fh = Open((STRPTR)path, MODE_NEWFILE);
	LONG n;

	if (fh == 0)
		return ML_ART_E_IO;
	n = Write(fh, (APTR)data, (LONG)len);
	Close(fh);
	if (n != (LONG)len) {
		DeleteFile((STRPTR)path);
		return ML_ART_E_IO;
	}
	return 0;
}

/* Firma de un PNG. */
static const unsigned char PngSig[8] = {0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A};

int ML_ArtPngOk(const char *path)
{
	unsigned char head[8];
	BPTR fh;
	long size = ML_ArtFileSize(path);
	LONG n;

	if (size <= 8)
		return 0;
	fh = Open((STRPTR)path, MODE_OLDFILE);
	if (fh == 0)
		return 0;
	n = Read(fh, head, 8);
	Close(fh);
	return n == 8 && memcmp(head, PngSig, 8) == 0;
}

int ML_ArtEnsureDir(const char *dir)
{
	char buf[256];
	int n = (int)strlen(dir), i;

	if (n <= 0 || n >= (int)sizeof(buf))
		return ML_ART_E_ARGS;
	strcpy(buf, dir);
	for (i = 0; i <= n; i++) {
		if (buf[i] == '/' || buf[i] == 0) {
			char save = buf[i];
			BPTR lock;

			buf[i] = 0;
			if (i > 0 && buf[i - 1] != ':') {
				lock = Lock((STRPTR)buf, ACCESS_READ);
				if (lock != 0) {
					UnLock(lock);
				} else {
					lock = CreateDir((STRPTR)buf);
					if (lock == 0)
						return ML_ART_E_IO;
					UnLock(lock);
				}
			}
			buf[i] = save;
		}
	}
	return 0;
}
