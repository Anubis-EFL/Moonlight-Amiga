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
 * gui_prefs.c - ver gui_prefs.h.
 *
 * El reparto (include/moonlight/gui_plugin.h): el plugin dibuja y deja
 * cambiar valores; el programa comprueba y guarda. Si las reglas que cruzan
 * varias preferencias no se cumplen, el programa lo dice con un aviso del
 * propio plugin y vuelve a abrir el editor con la copia de trabajo tal como
 * la dejo el usuario, senalando la preferencia culpable (MLGA_BadPref).
 *
 * SIN PROBAR en el Amiga (ver CHANGELOG.md).
 */
#include <exec/types.h>
#include <utility/tagitem.h>

#include <moonlight/types.h>
#include <moonlight/gui_plugin.h>
#include <moonlight/plugin_calls.h>

#include "mlprefs.h"
#include "plugin.h"
#include "gui_prefs.h"
#include "gui_main.h" /* 0.4.7: GUIM_ScreenName */
#include "stream/mlloc.h"

/*
 * Las propuestas de las preferencias de plugin: los que de verdad hay en PROGDIR:Plugins, por clase (0.1.110, docs/PREFERENCIAS.md 4b).
 * Se arman en la copia de trabajo, justo antes de abrir el editor, para que un plugin nuevo aparezca solo.
 */
static void fill_plugin_lists(struct MLPrefs *prefs)
{
	char names[MLP_PLUG_MAX][PLG_LIST_NAME];
	CONST_STRPTR ptrs[MLP_PLUG_MAX];
	ULONG kind, n, i;

	for (kind = MLMK_Video; kind <= MLMK_Pad; kind++)
	{
		n = PLG_List(kind, names, MLP_PLUG_MAX);
		for (i = 0; i < n; i++)
			ptrs[i] = (CONST_STRPTR)names[i];
		MLP_SetPluginNames(prefs, kind, ptrs, n);
	}
}

CONST_STRPTR GUIP_ReasonText(ULONG bad_id, CONST_STRPTR reason)
{
	switch (bad_id)
	{
	case MLPID_VideoWidth:     return (CONST_STRPTR)MLLoc_Str(MSG_PREF_BAD_WIDTH);
	case MLPID_VideoHeight:    return (CONST_STRPTR)MLLoc_Str(MSG_PREF_BAD_HEIGHT);
	case MLPID_VideoBitrate:   return (CONST_STRPTR)MLLoc_Str(MSG_PREF_BAD_BITRATE);
	case MLPID_AudioOutputRate: return (CONST_STRPTR)MLLoc_Str(MSG_PREF_BAD_RATE);
	}
	return reason;
}

static LONG edit_prefs(struct MLPrefs *prefs, CONST_STRPTR gui_name, LONG *action)
{
	struct MLPlugin plugin;
	struct MLPrefs *work;
	APTR gui;
	LONG err = ML_OK, rc, result = ML_OK;
	struct TagItem open_tags[3];
	struct TagItem edit_tags[2];
	char screen[MLG_SCREENNAME]; /* 0.4.7: la pantalla de la ventana principal, si hay una abierta */

	*action = MLGR_Cancel;
	rc = PLG_Open(MLMK_Gui, gui_name, &plugin);
	if (rc != ML_OK)
		return rc;

	open_tags[0].ti_Tag = MLPA_ErrorPtr;
	open_tags[0].ti_Data = (ULONG)&err;
	/* 0.4.7: el editor se abre en la pantalla en la que esta ahora la ventana principal (en MUI es otra aplicacion y no hereda su pantalla) */
	open_tags[1].ti_Tag = GUIM_ScreenName(screen, sizeof(screen)) ? MLGA_PubScreen : TAG_IGNORE;
	open_tags[1].ti_Data = (ULONG)screen;
	open_tags[2].ti_Tag = TAG_DONE;
	open_tags[2].ti_Data = 0;
	gui = MLPlug_OpenTagList(plugin.Base, open_tags);
	if (!gui)
	{
		PLG_Close(&plugin);
		return err != ML_OK ? err : MLERR_NODEVICE;
	}

	/* La copia de trabajo: si se cancela, las preferencias en uso no se tocan. */
	work = MLP_Create();
	if (!work)
	{
		MLPlug_Close(plugin.Base, gui);
		PLG_Close(&plugin);
		return MLERR_NOMEM;
	}
	MLP_Copy(work, prefs);
	fill_plugin_lists(work);

	edit_tags[0].ti_Tag = MLGA_BadPref;
	edit_tags[0].ti_Data = 0;
	edit_tags[1].ti_Tag = TAG_DONE;
	edit_tags[1].ti_Data = 0;

	for (;;)
	{
		ULONG bad_id = 0;
		CONST_STRPTR reason = 0;
		struct TagItem msg_tags[2];

		rc = MLGui_EditPrefsTagList(plugin.Base, gui, &work->Set, edit_tags);
		if (rc < 0)
		{
			result = rc; /* el plugin no pudo (sin memoria, sin pantalla...) */
			break;
		}
		if (rc == MLGR_Cancel)
			break;

		if (MLP_Check(work, &bad_id, &reason) == ML_OK)
		{
			MLP_Copy(prefs, work);
			*action = rc;
			break;
		}
		/* No vale: aviso, y se vuelve a abrir el editor sobre lo que el usuario dejo. */
		msg_tags[0].ti_Tag = MLGA_MessageKind;
		msg_tags[0].ti_Data = MLGM_Error;
		msg_tags[1].ti_Tag = TAG_DONE;
		msg_tags[1].ti_Data = 0;
		MLGui_MessageTagList(plugin.Base, gui, GUIP_ReasonText(bad_id, reason), msg_tags);
		edit_tags[0].ti_Data = bad_id;
	}

	MLP_Free(work);
	MLPlug_Close(plugin.Base, gui);
	PLG_Close(&plugin);
	return result;
}

/* 0.1.248: el catalogo de idioma vale mientras dure la edicion (los motivos de rechazo salen de el). */
LONG GUIP_EditPrefs(struct MLPrefs *prefs, CONST_STRPTR gui_name, LONG *action)
{
	LONG r;

	MLLoc_Open();
	r = edit_prefs(prefs, gui_name, action);
	MLLoc_Close();
	return r;
}
