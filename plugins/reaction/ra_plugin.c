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
 * ra_plugin.c - reaction.mlplug: el sabor ReAction de la interfaz grafica de Moonlight. Plugin de la clase MLMK_Gui
 * (include/moonlight/gui_plugin.h, sfd/mlgui.sfd, docs/API_PLUGINS.md, docs/REACTION.md).
 *
 * Aqui estan la ficha (GetInfo), abrir/cerrar, los atributos, el aviso (Message) y la tabla de funciones. La
 * ventana principal es ra_main.c. El editor de preferencias es ra_editor.c.
 *
 * Prioridad -10: con module.gui = auto gana siempre mui.mlplug (prioridad 0). Para usar este hay que poner
 * module.gui = reaction.
 *
 * Abrir el plugin abre intuition.library y las bibliotecas de clases de ReAction; cerrarlo las cierra.
 *
 * SIN COMPILAR NI PROBAR con vbcc ni en el Amiga (ver CHANGELOG.md).
 */
#include <exec/types.h>
#include <exec/memory.h>
#include <proto/exec.h>
#include <intuition/intuition.h>
#include <intuition/intuitionbase.h>
#include <proto/intuition.h>

#include <moonlight/version.h>
#include <moonlight/plugdef.h>

#include "ra_internal.h"

extern struct ExecBase *SysBase;
struct IntuitionBase *IntuitionBase;
static ULONG open_count; /* cuantos MLG_OpenTagList() siguen vivos */

/* Lo que pide plugdef.h a cada plugin. */
const char ml_libname[] = "reaction.mlplug";
const char ml_libid[] = ML_VERSTAG("reaction.mlplug");

#define RA_PRIORITY (-10) /* por debajo de mui (0): "auto" sigue eligiendo MUI */

static LONG plug_init(void)
{
	return ML_OK; /* nada que hacer: lo propio va en Open */
}

const struct MLPlugDef ml_plugdef = {plug_init, 0};

/* ---- Ayudas ---------------------------------------------------------------------------- */

ULONG ml_tag_data(const struct TagItem *tags, ULONG id, ULONG def)
{
	while (tags)
	{
		switch (tags->ti_Tag)
		{
		case TAG_DONE:
			return def;
		case TAG_MORE:
			tags = (const struct TagItem *)tags->ti_Data;
			continue;
		case TAG_SKIP:
			tags += tags->ti_Data + 1;
			continue;
		case TAG_IGNORE:
			break;
		default:
			if (tags->ti_Tag == id)
				return tags->ti_Data;
			break;
		}
		tags++;
	}
	return def;
}

char *ml_ltoa(char *buf, LONG value)
{
	char tmp[12];
	ULONG v = value < 0 ? (ULONG)(-value) : (ULONG)value;
	int n = 0;

	if (value < 0)
		*buf++ = '-';
	do
	{
		tmp[n++] = (char)('0' + v % 10);
		v /= 10;
	} while (v);
	while (n)
		*buf++ = tmp[--n];
	*buf = 0;
	return buf;
}

/* ---- Funciones comunes (posiciones 1 a 5) ------------------------------------------------------ */

/* 1. GetInfo: la ficha del plugin. No toca nada del sistema. */
static LONG GUI_GetInfo(ML_REG(a0) struct MLPlugInfo *info)
{
	static const char name[] = "reaction";
	static const char desc[] = "Interfaz ReAction para Moonlight";
	ULONG i;

	if (!info || info->Size < sizeof(struct MLPlugInfo))
		return MLERR_BADPARAM;
	info->Magic = ML_PLUG_MAGIC;
	info->ApiMajor = ML_API_MAJOR;
	info->ApiMinor = ML_API_MINOR;
	info->Kind = MLMK_Gui;
	for (i = 0; i < sizeof(info->Name); i++)
		info->Name[i] = i < sizeof(name) ? (UBYTE)name[i] : 0;
	for (i = 0; i < sizeof(info->Description); i++)
		info->Description[i] = i < sizeof(desc) ? (UBYTE)desc[i] : 0;
	info->Priority = RA_PRIORITY;
	return ML_OK;
}

/* 2. OpenTagList: abre intuition.library y las clases de ReAction y apunta los datos del sabor. */
static struct MLGui *GUI_OpenTagList(ML_REG(a0) struct TagItem *tags)
{
	struct MLGui *gui;
	LONG *err = (LONG *)ml_tag_data(tags, MLPA_ErrorPtr, 0);

	if (open_count == 0)
	{
		IntuitionBase = (struct IntuitionBase *)OpenLibrary((CONST_STRPTR) "intuition.library", 40);
		if (!IntuitionBase || !ra_open_classes())
		{
			if (IntuitionBase)
				CloseLibrary((struct Library *)IntuitionBase);
			IntuitionBase = 0;
			if (err)
				*err = MLERR_NODEVICE; /* sin ReAction (AmigaOS 3.2 o ReAction 3.9 instalado) */
			return 0;
		}
	}
	gui = (struct MLGui *)AllocVec(sizeof(struct MLGui), MEMF_PUBLIC | MEMF_CLEAR);
	if (!gui)
	{
		if (open_count == 0)
		{
			ra_close_classes();
			CloseLibrary((struct Library *)IntuitionBase);
			IntuitionBase = 0;
		}
		if (err)
			*err = MLERR_NOMEM;
		return 0;
	}
	gui->PubScreen = (CONST_STRPTR)ml_tag_data(tags, MLGA_PubScreen, 0);
	gui->Title = (CONST_STRPTR)ml_tag_data(tags, MLGA_Title, (ULONG) "Moonlight");
	MLLoc_Open(); /* 0.1.251: textos en el idioma del usuario; el catalogo vive mientras viva este sabor */
	open_count++;
	return gui;
}

/* 3. Close: libera el sabor; con el ultimo, cierra las bibliotecas. */
static void GUI_Close(ML_REG(a0) struct MLGui *gui)
{
	if (!gui)
		return;
	ra_main_close(gui); /* por si el programa se olvido de cerrar la ventana principal */
	FreeVec(gui);
	MLLoc_Close();
	if (open_count > 0 && --open_count == 0)
	{
		ra_close_classes();
		CloseLibrary((struct Library *)IntuitionBase);
		IntuitionBase = 0;
	}
}

/* 4. GetAttr: este sabor todavia no publica atributos. */
static LONG GUI_GetAttr(ML_REG(a0) struct MLGui *gui, ML_REG(d0) ULONG attr, ML_REG(a1) ULONG *storage)
{
	if (attr == MLPA_Threading && storage)
	{
		*storage = MLPT_OPENER; /* 0.3.5 (C2): sus objetos son de la tarea que lo abrio. MLPA_SigUsed NO se declara: no esta medido y el programa no lo necesita para este plugin */
		return ML_OK;
	}
	return MLERR_UNSUPPORTED;
}

/* 5. SetAttrsTagList: etiquetas desconocidas se ignoran (regla de la API). */
static LONG GUI_SetAttrsTagList(ML_REG(a0) struct MLGui *gui, ML_REG(a1) struct TagItem *tags)
{
	if (!gui)
		return MLERR_BADPARAM;
	if (ml_tag_data(tags, MLGA_Title, 0))
		gui->Title = (CONST_STRPTR)ml_tag_data(tags, MLGA_Title, 0);
	return ML_OK;
}

/* ---- Funciones de la clase (posicion 17 en adelante) --------------------------------------------- */

/* 17. EditPrefsTagList: el editor; vuelve al cerrar la ventana. */
static LONG GUI_EditPrefsTagList(ML_REG(a0) struct MLGui *gui, ML_REG(a1) struct MLPrefSet *set,
                                 ML_REG(a2) struct TagItem *tags)
{
	if (!gui || !set)
		return MLERR_BADPARAM;
	return ra_edit_prefs(gui, set, tags);
}

/* 18. MessageTagList: un aviso con un boton "Aceptar" o, con MLGM_Ask (1.21), una pregunta Si/No que devuelve 1 o 0: requester.class de ReAction, o EasyRequest de Intuition si no esta. */
static LONG GUI_MessageTagList(ML_REG(a0) struct MLGui *gui, ML_REG(a1) CONST_STRPTR text, ML_REG(a2) struct TagItem *tags)
{
	struct EasyStruct es;
	ULONG params[1];
	BOOL ask;
	LONG r;

	if (!gui || !text)
		return MLERR_BADPARAM;
	ask = ml_tag_data(tags, MLGA_MessageKind, MLGM_Info) == MLGM_Ask;
	/* 0.1.222: el requester de ReAction (requester.class) sobre la ventana principal; sin la clase, el EasyRequest de siempre */
	r = RA_Request(ra_main_window(gui), gui->PubScreen, (CONST_STRPTR)ml_tag_data(tags, MLGA_Title, (ULONG)gui->Title), text,
	               ask ? (CONST_STRPTR) "_Si|_No" : (CONST_STRPTR) "_Aceptar");
	if (r != RA_REQ_NONE)
		return ask ? (r == 1 ? 1 : 0) : ML_OK;
	es.es_StructSize = sizeof(es);
	es.es_Flags = 0;
	es.es_Title = (UBYTE *)ml_tag_data(tags, MLGA_Title, (ULONG)gui->Title);
	es.es_TextFormat = (UBYTE *)"%s";
	params[0] = (ULONG)text;
	if (ask) /* Si (1) y No (0, el ultimo) */
	{
		es.es_GadgetFormat = (UBYTE *)"Si|No";
		return EasyRequestArgs(0, &es, 0, params) == 1 ? 1 : 0;
	}
	es.es_GadgetFormat = (UBYTE *)"Aceptar";
	EasyRequestArgs(0, &es, 0, params);
	return ML_OK;
}

/* 19. MainRunTagList (desde 1.5): la ventana principal; vuelve al pulsar una accion. */
static LONG GUI_MainRunTagList(ML_REG(a0) struct MLGui *gui, ML_REG(a1) struct MLGuiMain *main, ML_REG(a2) struct TagItem *tags)
{
	if (!gui || !main)
		return MLERR_BADPARAM;
	return ra_main_run(gui, main, tags);
}

/* 20. MainStatusTagList (desde 1.5): texto de estado y una pasada de eventos. */
static LONG GUI_MainStatusTagList(ML_REG(a0) struct MLGui *gui, ML_REG(a1) CONST_STRPTR text, ML_REG(a2) struct TagItem *tags)
{
	if (!gui)
		return MLERR_BADPARAM;
	return ra_main_status(gui, text, tags);
}

/* 21. MainClose (desde 1.5): cierra la ventana principal. */
static void GUI_MainClose(ML_REG(a0) struct MLGui *gui)
{
	if (gui)
		ra_main_close(gui);
}

/* ---- La tabla de funciones --------------------------------------------------------------------------- */

/* Orden = sfd/mlgui.sfd. No se cambia nunca (docs/API_PLUGINS.md). */
const APTR ml_functable[] = {
    ML_CORE_FUNCS,
    (APTR)GUI_GetInfo,           /* 1  -30  */
    (APTR)GUI_OpenTagList,       /* 2  -36  */
    (APTR)GUI_Close,             /* 3  -42  */
    (APTR)GUI_GetAttr,           /* 4  -48  */
    (APTR)GUI_SetAttrsTagList,   /* 5  -54  */
    ML_RESERVED_6_TO_16,         /* 6..16   */
    (APTR)GUI_EditPrefsTagList,  /* 17 -126 */
    (APTR)GUI_MessageTagList,    /* 18 -132 */
    (APTR)GUI_MainRunTagList,    /* 19 -138 (desde 1.5) */
    (APTR)GUI_MainStatusTagList, /* 20 -144 (desde 1.5) */
    (APTR)GUI_MainClose,         /* 21 -150 (desde 1.5) */
    ML_FUNCS_END,
};
