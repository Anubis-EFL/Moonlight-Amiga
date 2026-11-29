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
 * plugcore.c - el esqueleto de biblioteca de AmigaOS que comparten todos los
 * plugins (.mlplug). Cada plugin lo enlaza tal cual y solo aporta lo que
 * declara moonlight/plugdef.h.
 *
 * Que hace una biblioteca de AmigaOS, en pocas lineas:
 *
 *   1. Al hacer OpenLibrary(), el sistema carga el fichero y busca dentro la
 *      ficha "Resident" (la que lleva el numero magico 0x4AFC).
 *   2. Con RTF_AUTOINIT, el sistema reserva la base de la biblioteca, escribe
 *      delante la tabla de saltos (las funciones) y llama a LibInit().
 *   3. Cada OpenLibrary() posterior llama a LibOpen(); cada CloseLibrary() a
 *      LibClose(). Cuando nadie la usa y falta memoria, el sistema llama a
 *      LibExpunge() y la biblioteca se va.
 *
 * Los cuatro primeros huecos de la tabla (Open, Close, Expunge, Reserved) los
 * pone el sistema operativo; las funciones de Moonlight empiezan en la
 * posicion 1 (desplazamiento -30), ver docs/API_PLUGINS.md.
 *
 * Una variable global (SysBase) esta bien aqui: la biblioteca existe una sola
 * vez en memoria para todos los que la abren.
 *
 * SIN PROBAR con vbcc ni en el Amiga (ver CHANGELOG.md).
 */
#include <exec/types.h>
#include <exec/libraries.h>
#include <exec/resident.h>
#include <exec/execbase.h>
#include <exec/memory.h>
#include <proto/exec.h>

#include <moonlight/version.h>
#include <moonlight/plugdef.h>

struct ExecBase *SysBase;

/* Fin del codigo, de plugend.s. */
extern const UBYTE ml_end;

/* La base de la biblioteca: la estructura del sistema y lo nuestro detras. */
struct MLPlugBase
{
	struct Library Lib;
	ULONG SegList; /* para devolverla al descargar */
};

static const APTR init_table[4];

/* La ficha que busca AmigaOS. RTF_AUTOINIT: el sistema hace el trabajo de crear la base. */
const struct Resident ml_resident = {
    RTC_MATCHWORD,
    (struct Resident *)&ml_resident,
    (APTR)&ml_end,
    RTF_AUTOINIT,
    (UBYTE)ML_LIB_VERSION,
    NT_LIBRARY,
    0, /* prioridad en la lista de residentes: no importa para un fichero en disco */
    (char *)ml_libname,
    (char *)ml_libid,
    (APTR)init_table,
};

/* ---- Las cuatro funciones del sistema ------------------------------------------------ */

static struct Library *LibInit(ML_REG(d0) struct MLPlugBase *base, ML_REG(a0) ULONG seglist,
                              ML_REG(a6) struct ExecBase *sys)
{
	SysBase = sys;
	base->SegList = seglist;
	base->Lib.lib_Revision = (UWORD)ML_LIB_REVISION;
	if (ml_plugdef.Init && ml_plugdef.Init() != ML_OK)
	{
		/* Fallo al iniciar: se devuelve la memoria de la base y se avisa al sistema con NULL. */
		FreeMem((APTR)((UBYTE *)base - base->Lib.lib_NegSize), (ULONG)base->Lib.lib_NegSize + base->Lib.lib_PosSize);
		return NULL;
	}
	return &base->Lib;
}

/* Un OpenLibrary() mas: se cuenta y se anula una descarga pendiente. */
struct Library *ml_LibOpen(ML_REG(d0) ULONG version, ML_REG(a6) struct Library *lib)
{
	struct MLPlugBase *base = (struct MLPlugBase *)lib;

	base->Lib.lib_OpenCnt++;
	base->Lib.lib_Flags &= (UBYTE)~LIBF_DELEXP;
	return &base->Lib;
}

/* Descargar la biblioteca; si alguien la usa, se aplaza hasta el ultimo CloseLibrary(). */
ULONG ml_LibExpunge(ML_REG(a6) struct Library *lib)
{
	struct MLPlugBase *base = (struct MLPlugBase *)lib;
	ULONG seg = base->SegList;

	if (base->Lib.lib_OpenCnt > 0)
	{
		base->Lib.lib_Flags |= LIBF_DELEXP;
		return 0;
	}
	Forbid();
	Remove(&base->Lib.lib_Node);
	Permit();
	if (ml_plugdef.Exit)
		ml_plugdef.Exit();
	FreeMem((APTR)((UBYTE *)base - base->Lib.lib_NegSize), (ULONG)base->Lib.lib_NegSize + base->Lib.lib_PosSize);
	return seg; /* el sistema descarga el fichero con esta lista de segmentos */
}

/* Un CloseLibrary() menos; el ultimo, con descarga pendiente, descarga. */
ULONG ml_LibClose(ML_REG(a6) struct Library *lib)
{
	struct MLPlugBase *base = (struct MLPlugBase *)lib;


	if (base->Lib.lib_OpenCnt > 0)
		base->Lib.lib_OpenCnt--;
	if (base->Lib.lib_OpenCnt == 0 && (base->Lib.lib_Flags & LIBF_DELEXP))
		return ml_LibExpunge(lib);
	return 0;
}

/* Las posiciones 6 a 16 de la tabla: un plugin de la API 1.0 las ofrece, y dicen que no. */
LONG ml_Reserved(void)
{
	return MLERR_UNSUPPORTED;
}

/* El cuarto hueco de la tabla, reservado por el sistema. */
ULONG ml_LibNull(void)
{
	return 0;
}

/*
 * La tabla de inicio de RTF_AUTOINIT: tamano de la base, tabla de funciones,
 * datos de inicio (no hay) y LibInit. La tabla de funciones es la de cada plugin.
 */
static const APTR init_table[4] = {
    (APTR)sizeof(struct MLPlugBase),
    (APTR)ml_functable,
    (APTR)0,
    (APTR)LibInit,
};
