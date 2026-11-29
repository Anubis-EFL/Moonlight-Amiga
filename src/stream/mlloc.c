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
 * mlloc.c - los textos en el idioma del usuario (ver mlloc.h). SIN compilar con vbcc ni probar.
 *
 * Consultado en el NDK 3.2: locale.doc (OpenCatalog: busca en PROGDIR:Catalogs/<idioma>/ y en LOCALE:Catalogs/<idioma>/; sin OC_BuiltInLanguage
 * el idioma integrado se da por "english"; con pr_WindowPtr = -1 no sale el requester de DOS si falta un volumen; GetCatalogStr devuelve la
 * cadena por omision si el catalogo es NULL o falta el numero), libraries/locale.h (OC_BuiltInLanguage, OC_BuiltInCodeSet) y
 * locale_lib.fd (OpenCatalogA, GetCatalogStr, CloseCatalog; locale.library V38 o mas).
 */
#include <exec/types.h>
#include <dos/dosextens.h>
#include <utility/tagitem.h>
#include <libraries/locale.h>
#include <proto/exec.h>
#include <proto/locale.h>

#define MLSTRINGS_TABLE
#include "mlloc.h"

struct LocaleBase *LocaleBase = NULL;  /* proto/locale.h la declara extern */

static struct Catalog *Cat = NULL;
static LONG OpenCount = 0;

void MLLoc_Open(void)
{
	struct TagItem tags[3];
	struct Task *t;
	APTR oldwin = NULL;
	BOOL isproc;

	if (OpenCount++ > 0)
		return;
	LocaleBase = (struct LocaleBase *)OpenLibrary((CONST_STRPTR) "locale.library", 38);
	if (!LocaleBase)
		return;
	/* el idioma integrado es el español; OC_BuiltInCodeSet siempre 0 (locale.doc) */
	tags[0].ti_Tag = OC_BuiltInLanguage;  tags[0].ti_Data = (ULONG)"espa\361ol";
	tags[1].ti_Tag = OC_BuiltInCodeSet;   tags[1].ti_Data = 0;
	tags[2].ti_Tag = TAG_DONE;            tags[2].ti_Data = 0;
	t = FindTask(NULL);
	isproc = t && t->tc_Node.ln_Type == NT_PROCESS;
	if (isproc)
	{
		oldwin = ((struct Process *)t)->pr_WindowPtr;
		((struct Process *)t)->pr_WindowPtr = (APTR)-1;      /* sin requester de "inserta el volumen" (locale.doc, OpenCatalog) */
	}
	Cat = OpenCatalogA(NULL, (CONST_STRPTR) "Moonlight.catalog", tags);
	if (isproc)
		((struct Process *)t)->pr_WindowPtr = oldwin;
}

void MLLoc_Close(void)
{
	if (OpenCount <= 0 || --OpenCount > 0)
		return;
	if (LocaleBase)
	{
		if (Cat)
			CloseCatalog(Cat);
		CloseLibrary((struct Library *)LocaleBase);
	}
	Cat = NULL;
	LocaleBase = NULL;
}

const char *MLLoc_Str(long id)
{
	const char *def = "";
	unsigned long i;

	for (i = 0; i < MLSTR_COUNT; i++)
	{
		if (MLStrTable[i].id == id)
		{
			def = MLStrTable[i].str;
			break;
		}
	}
	if (Cat && LocaleBase)
		return (const char *)GetCatalogStr(Cat, id, (CONST_STRPTR)def);
	return def;
}
