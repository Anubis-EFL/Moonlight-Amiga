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
 * ra_editor.c - el editor de preferencias de reaction.mlplug (MLG_EditPrefsTagList). Es el port a ReAction de mui_editor.c.
 *
 * No sabe que preferencias hay: recorre la tabla del programa (MLPrefSet) y crea un control por cada una segun su tipo:
 *
 *   MLPT_Number   integer.gadget con los limites Min..Max
 *   MLPT_Bool     checkbox.gadget
 *   MLPT_Choice   chooser.gadget (desplegable) con las opciones de la descripcion
 *   MLPT_String   string.gadget
 *   MLPT_String con MLPF_PluginList   desplegable CERRADO: "Automatico (el de mayor prioridad)", "Ninguno" (si MLPF_AllowOff), cada
 *                 plugin de Suggestions y, si lo guardado ya no esta, "nombre (no encontrado)" (docs/PREFERENCIAS.md 4b)
 *
 * Las preferencias se reparten en paginas por su grupo (MLPG_*), con pestanas: un clicktab.gadget que lleva dentro el page.gadget,
 * como el ejemplo oficial NDK3.2/Examples/Page.c (CLICKTAB_Labels con una lista de nodos, CLICKTAB_PageGroup, GA_RelVerify y
 * LAYOUT_DeferLayout). Los nodos se piden con AllocClickTabNodeA (-36) y se sueltan con FreeClickTabNode (-42), como dice
 * NDK3.2/FD/clicktab_lib.fd. Cada pagina va en un virtual.gadget con barras de desplazamiento.
 *
 * La ventana tiene su propio puerto. Al cerrar con Usar o Guardar se leen los controles y se escriben en set->Values, recortando los
 * numeros a Min..Max y los textos a MaxLength. No toca el disco ni comprueba reglas que cruzan varias preferencias: eso es del
 * programa, que puede volver a llamar con MLGA_BadPref para senalar la que no valia (se abre en su pagina).
 *
 * SIN COMPILAR NI PROBAR con vbcc ni en el Amiga (ver CHANGELOG.md).
 */
#include <exec/types.h>
#include <exec/memory.h>
#include <exec/lists.h>
#include <exec/nodes.h>
#include <dos/dos.h>
#include <proto/exec.h>
#include <intuition/intuition.h>
#include <intuition/gadgetclass.h>
#include <proto/intuition.h>

#include <reaction/reaction.h>
#include <classes/window.h>
#include <gadgets/layout.h>
#include <gadgets/page.h>
#include <gadgets/button.h>
#include <gadgets/checkbox.h>
#include <gadgets/clicktab.h>
#include <gadgets/chooser.h>
#include <gadgets/integer.h>
#include <gadgets/string.h>
#include <gadgets/virtual.h>
#include <images/label.h>

#include <moonlight/version.h>

#include "ra_internal.h"

/* Numeros que devuelven los botones y el desplegable de grupos (GA_ID). */
#define ID_USE 1
#define ID_SAVE 2
#define ID_CANCEL 3
#define ID_TABS 4

#define NUM_GROUPS 8 /* MLPG_Host..MLPG_Misc son 1..7; el 0 no se usa */
#define PAGE_MIN_W 380
#define PAGE_MIN_H 200

/* Un control y lo que hay que soltar con el. */
struct EdControl
{
	Object *Obj;
	STRPTR *Labels;     /* MLPT_Choice y selector de plugin: etiquetas del desplegable, terminadas en NULL */
	char *LabelText;    /* el texto de la etiqueta del control (ReAction no copia: tiene que durar tanto como la ventana) */
	const char **Values; /* selector de plugin: el valor que se guarda para cada etiqueta (mismo orden que Labels) */
	ULONG NumValues;
	char *Missing;      /* nombre + " (no encontrado)": el nombre en [0..MaxLength], la etiqueta detras */
	UBYTE Group;        /* pagina (1..NUM_GROUPS-1) */
};

/* Todo lo que reserva un editor, para soltarlo junto al final. */
struct Editor
{
	struct EdControl *Controls; /* set->Count */
	ULONG Count;
	Object *Win;
	Object *Root;
	Object *Pages;     /* page.gadget con una pagina por grupo con preferencias */
	Object *Tabs;      /* clicktab.gadget (solo la fila; el page.gadget va debajo, desde la 0.1.211) */
	struct List TabList; /* los nodos de las pestanas (los libera la aplicacion, no el gadget) */
	struct Node *TabNode[NUM_GROUPS];
	ULONG PageOf[NUM_GROUPS]; /* orden de la pagina del grupo dentro del page.gadget */
	ULONG NumPages;
	UBYTE GroupOfPage[NUM_GROUPS];
};

static const char *group_title(ULONG group)
{
	switch (group)
	{
	case MLPG_Host:
		return MLLoc_Str(MSG_UI_SERVER);
	case MLPG_Video:
		return MLLoc_Str(MSG_UI_TAB_VIDEO);
	case MLPG_Audio:
		return MLLoc_Str(MSG_UI_TAB_AUDIO);
	case MLPG_Input:
		return MLLoc_Str(MSG_UI_TAB_INPUT);
	case MLPG_Network:
		return MLLoc_Str(MSG_UI_TAB_NET);
	case MLPG_Modules:
		return MLLoc_Str(MSG_UI_TAB_GUI); /* queda module.gui; los demas selectores estan en la pagina de su tema */
	default:
		return MLLoc_Str(MSG_UI_TAB_MISC);
	}
}

/* ---- Ayudas pequenas --------------------------------------------------------------------------- */

static ULONG text_length(const char *s)
{
	ULONG n = 0;

	while (s[n])
		n++;
	return n;
}

static char *append(char *dst, const char *src)
{
	while (*src)
		*dst++ = *src++;
	*dst = 0;
	return dst;
}

static BOOL same_ascii(const char *a, const char *b)
{
	while (*a && *a == *b)
	{
		a++;
		b++;
	}
	return *a == 0 && *b == 0;
}

static void clear_bytes(void *p, ULONG n)
{
	ULONG i;

	for (i = 0; i < n; i++)
		((UBYTE *)p)[i] = 0;
}

/* TRUE si la descripcion trae los campos de 0.1.110 y es una preferencia de plugin. */
static BOOL is_plugin_pref(const struct MLPrefDesc *d)
{
	return d->Type == MLPT_String && ML_HAS_FIELD(d->Size, struct MLPrefDesc, PluginKind) && (d->Flags & MLPF_PluginList);
}

/* El texto de la etiqueta de una preferencia: su nombre y, si es un numero, "(Min..Max)". NULL si falta memoria. */
static char *make_label_text(const struct MLPrefDesc *d)
{
	char *text = (char *)AllocVec(text_length((const char *)d->Name) + 40, MEMF_PUBLIC | MEMF_CLEAR);
	char *p;

	if (!text)
		return 0;
	p = append(text, (const char *)d->Name);
	if (d->Type == MLPT_Number)
	{
		p = append(p, " (");
		p = ml_ltoa(p, d->Min);
		p = append(p, "..");
		p = ml_ltoa(p, d->Max);
		append(p, ")");
	}
	return text;
}

/* ---- Crear un control ---------------------------------------------------------------------------- */

static Object *make_number(const struct MLPrefDesc *d, LONG value)
{
	return RA_New(RA.Integer, GA_TabCycle, TRUE, INTEGER_MaxChars, 12, INTEGER_Minimum, d->Min, INTEGER_Maximum, d->Max, INTEGER_Number,
	              value, INTEGER_MinVisible, 8, TAG_DONE);
}

static Object *make_bool(LONG value)
{
	return RA_New(RA.Checkbox, GA_TabCycle, TRUE, GA_Selected, value != 0, TAG_DONE);
}

static Object *make_dropdown(struct EdControl *c, ULONG active)
{
	return RA_New(RA.Chooser, GA_TabCycle, TRUE, CHOOSER_PopUp, TRUE, CHOOSER_LabelArray, (ULONG)c->Labels, CHOOSER_Active, active, TAG_DONE);
}

static Object *make_choice(const struct MLPrefDesc *d, LONG value, struct EdControl *c)
{
	ULONG i, active = 0;

	c->Labels = (STRPTR *)AllocVec((d->NumChoices + 1) * sizeof(STRPTR), MEMF_PUBLIC | MEMF_CLEAR);
	if (!c->Labels)
		return 0;
	for (i = 0; i < d->NumChoices; i++)
	{
		c->Labels[i] = (STRPTR)d->Choices[i].Label;
		if (d->Choices[i].Value == value)
			active = i;
	}
	return make_dropdown(c, active);
}

/* Desplegable cerrado de plugin. Etiquetas y valores: auto, [off], cada plugin, [guardado que ya no esta]. */
static Object *make_plugin_choice(const struct MLPrefDesc *d, const struct MLPrefValue *v, struct EdControl *c)
{
	const char *suffix = MLLoc_Str(MSG_UI_NOT_FOUND);   /* 0.1.251: del catalogo */
	const char *cur = v->String ? v->String : "";
	ULONG n = 0, i, k = 0, active = 0, max;
	BOOL found = FALSE;

	if (d->Suggestions)
		while (d->Suggestions[n])
			n++;
	max = n + 3; /* auto, off y el ausente */
	c->Labels = (STRPTR *)AllocVec((max + 1) * sizeof(STRPTR), MEMF_PUBLIC | MEMF_CLEAR);
	c->Values = (const char **)AllocVec((max + 1) * sizeof(char *), MEMF_PUBLIC | MEMF_CLEAR);
	c->Missing = (char *)AllocVec(d->MaxLength + 1 + text_length(suffix) + 1 + d->MaxLength, MEMF_PUBLIC | MEMF_CLEAR);
	if (!c->Labels || !c->Values || !c->Missing)
		return 0;

	c->Labels[k] = (STRPTR) MLLoc_Str(MSG_UI_AUTO);
	c->Values[k++] = MLP_PLUGIN_AUTO;
	if (d->Flags & MLPF_AllowOff)
	{
		c->Labels[k] = (STRPTR) MLLoc_Str(MSG_UI_NONE);
		c->Values[k++] = MLP_PLUGIN_OFF;
	}
	for (i = 0; i < n; i++)
	{
		c->Labels[k] = (STRPTR)d->Suggestions[i];
		c->Values[k++] = (const char *)d->Suggestions[i];
	}
	/* El valor guardado: uno de la lista, o un nombre que ya no esta (se muestra tal cual, para no perderlo sin querer). */
	for (i = 0; i < k; i++)
		if (same_ascii(c->Values[i], cur))
		{
			active = i;
			found = TRUE;
		}
	if (!found && cur[0])
	{
		char *p = c->Missing, *lab = c->Missing + d->MaxLength + 1;
		ULONG m, j = 0;

		for (m = 0; cur[m] && m < d->MaxLength; m++)
			p[m] = cur[m];
		p[m] = 0;
		for (i = 0; p[i]; i++)
			lab[j++] = p[i];
		for (i = 0; suffix[i]; i++)
			lab[j++] = suffix[i];
		lab[j] = 0;
		c->Labels[k] = (STRPTR)lab;
		c->Values[k] = c->Missing;
		active = k++;
	}
	c->NumValues = k;
	return make_dropdown(c, active);
}

static Object *make_string(const struct MLPrefDesc *d, const struct MLPrefValue *v)
{
	return RA_New(RA.String, GA_TabCycle, TRUE, STRINGA_MaxChars, d->MaxLength + 1, STRINGA_MinVisible, 20, STRINGA_TextVal,
	              (ULONG)(v->String ? v->String : (STRPTR) ""), TAG_DONE);
}

/* Crea el control de la preferencia @i y apunta su grupo. FALSE si falta memoria; un tipo desconocido se salta. */
static BOOL add_control(struct Editor *ed, const struct MLPrefSet *set, ULONG i)
{
	const struct MLPrefDesc *d = MLP_DESC(set, i);
	struct MLPrefValue *v = &set->Values[i];
	struct EdControl *c = &ed->Controls[i];

	switch (d->Type)
	{
	case MLPT_Number:
		c->Obj = make_number(d, v->Number);
		break;
	case MLPT_Bool:
		c->Obj = make_bool(v->Number);
		break;
	case MLPT_Choice:
		c->Obj = make_choice(d, v->Number, c);
		break;
	case MLPT_String:
		c->Obj = is_plugin_pref(d) ? make_plugin_choice(d, v, c) : make_string(d, v);
		break;
	default:
		return TRUE;
	}
	if (!c->Obj)
		return FALSE;
	c->Group = (UBYTE)((d->Group >= 1 && d->Group < NUM_GROUPS) ? d->Group : MLPG_Misc);
	c->LabelText = make_label_text(d);
	return c->LabelText != 0;
}

/* ---- Leer los controles al cerrar -------------------------------------------------------------------- */

static void read_back(struct Editor *ed, struct MLPrefSet *set)
{
	ULONG i, n;

	for (i = 0; i < set->Count; i++)
	{
		const struct MLPrefDesc *d = MLP_DESC(set, i);
		struct MLPrefValue *v = &set->Values[i];
		Object *o = ed->Controls[i].Obj;

		if (!o)
			continue;
		switch (d->Type)
		{
		case MLPT_Number:
		{
			LONG x = (LONG)RA_Get(o, INTEGER_Number);

			v->Number = x < d->Min ? d->Min : (x > d->Max ? d->Max : x);
			break;
		}
		case MLPT_Bool:
			v->Number = RA_Get(o, GA_Selected) ? 1 : 0;
			break;
		case MLPT_Choice:
		{
			ULONG active = RA_Get(o, CHOOSER_Active);

			if (active < d->NumChoices)
				v->Number = d->Choices[active].Value;
			break;
		}
		case MLPT_String:
		{
			const char *text;

			if (ed->Controls[i].Values)
			{
				ULONG active = RA_Get(o, CHOOSER_Active);

				text = active < ed->Controls[i].NumValues ? ed->Controls[i].Values[active] : 0;
			}
			else
				text = (const char *)RA_Get(o, STRINGA_TextVal);

			if (v->String && text)
			{
				for (n = 0; text[n] && n < d->MaxLength; n++)
					v->String[n] = text[n];
				v->String[n] = 0;
			}
			break;
		}
		}
	}
}

/* ---- Armar la ventana ------------------------------------------------------------------------------ */

/* Una pagina: un grupo vertical con un control por preferencia del grupo @g, dentro de un virtual.gadget. 0 si falta memoria. */
static Object *make_page(struct Editor *ed, const struct MLPrefSet *set, ULONG g)
{
	struct TagItem *tl;
	ULONG i, n = 0, count = 0;
	Object *label, *col;

	for (i = 0; i < set->Count; i++)
		if (ed->Controls[i].Obj && ed->Controls[i].Group == g)
			count++;
	tl = (struct TagItem *)AllocVec((4 * count + 6) * sizeof(struct TagItem), MEMF_PUBLIC | MEMF_CLEAR);
	if (!tl)
		return 0;
	tl[n].ti_Tag = LAYOUT_Orientation, tl[n++].ti_Data = LAYOUT_ORIENT_VERT;
	tl[n].ti_Tag = LAYOUT_SpaceOuter, tl[n++].ti_Data = TRUE;
	for (i = 0; i < set->Count; i++)
		if (ed->Controls[i].Obj && ed->Controls[i].Group == g)
		{
			label = RA_New(RA.Label, LABEL_Justification, LJ_LEFT, LABEL_Text, (ULONG)ed->Controls[i].LabelText, TAG_DONE);
			if (!label)
			{
				FreeVec(tl);
				return 0;
			}
			tl[n].ti_Tag = LAYOUT_AddChild, tl[n++].ti_Data = (ULONG)ed->Controls[i].Obj;
			tl[n].ti_Tag = CHILD_Label, tl[n++].ti_Data = (ULONG)label;
			tl[n].ti_Tag = CHILD_WeightedHeight, tl[n++].ti_Data = 0;
		}
	tl[n].ti_Tag = LAYOUT_AddChild, tl[n++].ti_Data = (ULONG)RA_New(RA.Layout, TAG_DONE); /* relleno al final */
	tl[n].ti_Tag = TAG_DONE, tl[n].ti_Data = 0;
	col = (Object *)NewObjectA(RA.Layout, 0, tl);
	FreeVec(tl);
	if (!col)
		return 0;
	return RA_New(RA.Virtual, VIRTUALA_Contents, (ULONG)col, TAG_DONE);
}

static Object *make_button(ULONG id, const char *label)
{
	return RA_New(RA.Button, GA_ID, id, GA_RelVerify, TRUE, GA_Text, (ULONG)label, BUTTON_TextPadding, TRUE, TAG_DONE);
}

static BOOL build_window(struct Editor *ed, struct MLGui *gui, struct MLPrefSet *set, ULONG bad_id)
{
	ULONG g, i, n, first = 0;
	struct TagItem *pt;
	Object *b_use, *b_save, *b_cancel, *bar, *pg;

	for (i = 0; i < set->Count; i++)
		if (MLP_DESC(set, i)->Group != MLPG_Host && !add_control(ed, set, i)) /* 0.1.179: host.* se eligen en la ventana principal */
			return FALSE;

	/* El page.gadget: una pagina por grupo con preferencias, en el orden de los grupos */
	pt = (struct TagItem *)AllocVec((NUM_GROUPS + 4) * sizeof(struct TagItem), MEMF_PUBLIC | MEMF_CLEAR);
	if (!pt)
		return FALSE;
	n = 0;
	for (g = 1; g < NUM_GROUPS; g++)
	{
		BOOL any = FALSE;

		for (i = 0; i < set->Count; i++)
			if (ed->Controls[i].Obj && ed->Controls[i].Group == g)
				any = TRUE;
		if (!any)
			continue;
		pg = make_page(ed, set, g);
		if (!pg)
		{
			FreeVec(pt);
			return FALSE;
		}
		pt[n].ti_Tag = PAGE_Add, pt[n++].ti_Data = (ULONG)pg;
		ed->PageOf[g] = ed->NumPages;
		ed->GroupOfPage[ed->NumPages] = (UBYTE)g;
		{
			struct TagItem nt[5];

			/* como NDK3.2/Examples/ClickTab.c: con TNA_Enabled y TNA_Spacing 6 (sin ellos la 0.1.209 no dibujaba ni la fila de pestanas) */
			nt[0].ti_Tag = TNA_Text, nt[0].ti_Data = (ULONG)group_title(g); /* cadena literal: dura lo que el programa */
			nt[1].ti_Tag = TNA_Number, nt[1].ti_Data = ed->NumPages;
			nt[2].ti_Tag = TNA_Enabled, nt[2].ti_Data = TRUE;
			nt[3].ti_Tag = TNA_Spacing, nt[3].ti_Data = 6;
			nt[4].ti_Tag = TAG_DONE, nt[4].ti_Data = 0;
			ed->TabNode[ed->NumPages] = RA_AllocTab(nt);
			if (!ed->TabNode[ed->NumPages])
			{
				FreeVec(pt);
				return FALSE;
			}
			AddTail(&ed->TabList, ed->TabNode[ed->NumPages]);
		}
		ed->NumPages++;
	}
	if (ed->NumPages == 0)
	{
		FreeVec(pt);
		return FALSE;
	}
	/* la preferencia que el programa rechazo: se abre en su pagina */
	if (bad_id)
		for (i = 0; i < set->Count; i++)
			if (MLP_DESC(set, i)->Id == bad_id && ed->Controls[i].Obj)
				first = ed->PageOf[ed->Controls[i].Group];
	pt[n].ti_Tag = LAYOUT_DeferLayout, pt[n++].ti_Data = TRUE; /* como Page.c: la pagina se rehace al cambiar de pestana */
	pt[n].ti_Tag = LAYOUT_BevelStyle, pt[n++].ti_Data = BVS_GROUP; /* el marco de la pagina (sin PageGroup no lo pone el clicktab) */
	pt[n].ti_Tag = PAGE_Current, pt[n++].ti_Data = first;
	pt[n].ti_Tag = TAG_DONE, pt[n].ti_Data = 0;
	ed->Pages = (Object *)NewObjectA(RA.Page, 0, pt);
	FreeVec(pt);
	if (!ed->Pages)
		return FALSE;

	/* 0.1.211: el clicktab va SOLO (como Examples/ClickTab.c) y la pagina debajo; con CLICKTAB_PageGroup (0.1.201 a 0.1.210) la fila de pestanas no salia */
	ed->Tabs = RA_New(RA.ClickTab, GA_ID, ID_TABS, GA_RelVerify, TRUE, CLICKTAB_Labels, (ULONG)&ed->TabList, CLICKTAB_Current, first, TAG_DONE);
	b_use = make_button(ID_USE, MLLoc_Str(MSG_UI_B_USE));
	b_save = make_button(ID_SAVE, MLLoc_Str(MSG_UI_B_SAVE));
	b_cancel = make_button(ID_CANCEL, MLLoc_Str(MSG_UI_B_CANCEL));
	if (!ed->Tabs || !b_use || !b_save || !b_cancel)
		return FALSE;
	bar = RA_New(RA.Layout, LAYOUT_Orientation, LAYOUT_ORIENT_HORIZ, LAYOUT_EvenSize, TRUE, LAYOUT_AddChild, (ULONG)b_use, LAYOUT_AddChild,
	             (ULONG)b_save, LAYOUT_AddChild, (ULONG)b_cancel, TAG_DONE);
	ed->Root = RA_New(RA.Layout, LAYOUT_Orientation, LAYOUT_ORIENT_VERT, LAYOUT_DeferLayout, TRUE, LAYOUT_SpaceOuter, TRUE, LAYOUT_AddChild,
	                  (ULONG)ed->Tabs, CHILD_WeightedHeight, 0, LAYOUT_AddChild, (ULONG)ed->Pages, CHILD_MinWidth, PAGE_MIN_W, CHILD_MinHeight, PAGE_MIN_H,
	                  LAYOUT_AddChild, (ULONG)bar, CHILD_WeightedHeight, 0,
	                  TAG_DONE);
	if (!bar || !ed->Root)
		return FALSE;

	ed->Win = RA_New(RA.Window, WA_Title, (ULONG) "Preferencias de Moonlight " ML_VERSION_STRING, WA_CloseGadget, TRUE, WA_DragBar, TRUE, WA_DepthGadget, TRUE, WA_SizeGadget, TRUE,
	                 WA_Activate, TRUE, WA_IDCMP, IDCMP_GADGETUP | IDCMP_CLOSEWINDOW | IDCMP_VANILLAKEY,
	                 gui->PubScreen ? WA_PubScreenName : TAG_IGNORE, (ULONG)gui->PubScreen, WA_PubScreenFallBack, TRUE, WINDOW_Position,
	                 (ULONG)WPOS_CENTERSCREEN, WINDOW_ParentGroup, (ULONG)ed->Root, TAG_DONE);
	return ed->Win != 0;
}

/* Suelta todo lo del editor. Soltar la ventana suelta los grupos y controles que cuelgan de ella. */
static void release_editor(struct Editor *ed)
{
	ULONG i;

	if (ed->Win)
	{
		RA_DoMethod(ed->Win, WM_CLOSE, 0);
		DisposeObject(ed->Win);
	}
	for (i = 0; i < NUM_GROUPS; i++)
		if (ed->TabNode[i])
		{
			Remove(ed->TabNode[i]);
			RA_FreeTab(ed->TabNode[i]);
		}
	if (ed->Controls)
	{
		for (i = 0; i < ed->Count; i++)
		{
			if (ed->Controls[i].Labels)
				FreeVec(ed->Controls[i].Labels);
			if (ed->Controls[i].LabelText)
				FreeVec(ed->Controls[i].LabelText);
			if (ed->Controls[i].Values)
				FreeVec((APTR)ed->Controls[i].Values);
			if (ed->Controls[i].Missing)
				FreeVec(ed->Controls[i].Missing);
		}
		FreeVec(ed->Controls);
	}
}

/* ---- El bucle: lo que hay detras de MLG_EditPrefsTagList() -------------------------------------------- */

/* Atiende lo pendiente de la ventana y devuelve el primer boton pulsado (ID_USE, ID_SAVE, ID_CANCEL) o 0. */
static LONG next_event(struct Editor *ed)
{
	for (;;)
	{
		UWORD code = 0;
		ULONG r = RA_DoMethod(ed->Win, WM_HANDLEINPUT, (ULONG)&code);

		if (r == WMHI_LASTMSG)
			return 0;
		if (r == WMHI_IGNORE)
			continue;
		switch (r & WMHI_CLASSMASK)
		{
		case WMHI_CLOSEWINDOW:
			return ID_CANCEL;
		case WMHI_GADGETUP:
			switch (r & WMHI_GADGETMASK)
			{
			case ID_USE:
			case ID_SAVE:
			case ID_CANCEL:
				return (LONG)(r & WMHI_GADGETMASK);
			case ID_TABS:
			{
				/* otra pestana: se pone esa pagina y se reparte la ventana (el clicktab ya no lleva el page.gadget dentro) */
				struct Window *w = (struct Window *)RA_Get(ed->Win, WINDOW_Window);

				RA_SetG(ed->Pages, w, PAGE_Current, RA_Get(ed->Tabs, CLICKTAB_Current));
				RA_Rethink(ed->Root, w);
				break;
			}
			}
			break;
		default:
			break;
		}
	}
}

LONG ra_edit_prefs(struct MLGui *gui, struct MLPrefSet *set, const struct TagItem *tags)
{
	struct Editor ed;
	ULONG bad_id = ml_tag_data(tags, MLGA_BadPref, 0);
	LONG result = MLGR_Cancel;
	BOOL running = TRUE;

	if (set->Size < sizeof(struct MLPrefSet))
		return MLERR_BADPARAM;
	clear_bytes(&ed, sizeof(ed));
	ed.TabList.lh_Head = (struct Node *)&ed.TabList.lh_Tail; /* lista vacia (NewList es de amiga.lib) */
	ed.TabList.lh_Tail = 0;
	ed.TabList.lh_TailPred = (struct Node *)&ed.TabList.lh_Head;
	ed.Count = set->Count;
	ed.Controls = (struct EdControl *)AllocVec((set->Count + 1) * sizeof(struct EdControl), MEMF_PUBLIC | MEMF_CLEAR);
	if (!ed.Controls)
		return MLERR_NOMEM;
	if (!build_window(&ed, gui, set, bad_id))
	{
		release_editor(&ed);
		return MLERR_NOMEM;
	}
	if (!RA_DoMethod(ed.Win, WM_OPEN, 0))
	{
		release_editor(&ed);
		return MLERR_NODEVICE; /* sin pantalla o sin memoria */
	}

	while (running)
	{
		LONG id = next_event(&ed);

		if (id == ID_USE)
			result = MLGR_Use, running = FALSE;
		else if (id == ID_SAVE)
			result = MLGR_Save, running = FALSE;
		else if (id == ID_CANCEL)
			result = MLGR_Cancel, running = FALSE;
		else
		{
			ULONG signals;

			ra_main_pump(); /* la ventana principal sigue abierta debajo: que se repinte */
			signals = Wait(RA_Get(ed.Win, WINDOW_SigMask) | ra_main_signals() | SIGBREAKF_CTRL_C);

			if (signals & SIGBREAKF_CTRL_C)
				running = FALSE; /* Ctrl-C se toma como Cancelar */
		}
	}

	if (result != MLGR_Cancel)
		read_back(&ed, set);
	release_editor(&ed);
	return result;
}
