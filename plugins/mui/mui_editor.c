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
 * mui_editor.c - el editor de preferencias de mui.mlplug.
 *
 * No sabe que preferencias hay: recorre la tabla del programa (MLPrefSet) y
 * crea un control por cada una segun su tipo:
 *
 *   MLPT_Number   campo de texto que solo admite cifras y signo
 *   MLPT_Bool     casilla
 *   MLPT_Choice   selector con las opciones de la descripcion
 *   MLPT_String   campo de texto (las propuestas, si las hay, van en la ayuda)
 *   MLPT_String con MLPF_PluginList (0.1.110)  selector CERRADO: "Automatico (el de mayor prioridad)",
 *                 "Ninguno" (si MLPF_AllowOff), cada plugin de Suggestions y, si lo guardado ya no esta,
 *                 "nombre (no encontrado)". Nadie escribe un nombre a mano (docs/PREFERENCIAS.md 4b).
 *
 * Las preferencias se reparten en paginas por su grupo (MLPG_*). Al cerrar
 * la ventana con Usar o Guardar, el editor lee los controles y los escribe en
 * set->Values, recortando los numeros a Min..Max y los textos a MaxLength.
 * No toca el disco ni comprueba las reglas que cruzan varias preferencias:
 * eso es del programa, que puede volver a llamar con MLGA_BadPref para que
 * se senale la que no valia.
 *
 * Los textos de las etiquetas son, por ahora, los nombres estables de las
 * preferencias ("video.width"); la traduccion con catalogos esta pendiente.
 *
 * SIN PROBAR con vbcc ni en el Amiga (ver CHANGELOG.md).
 */
#include <exec/types.h>
#include <exec/memory.h>
#include <dos/dos.h>
#include <proto/exec.h>

#include <moonlight/version.h>

#include "mui_calls.h"
#include "mui_internal.h"

/* Numeros que devuelven los botones con MUIM_Application_ReturnID. */
#define ID_USE 1
#define ID_SAVE 2
#define ID_CANCEL 3

#define NUM_GROUPS 8 /* MLPG_Host..MLPG_Misc son 1..7; el 0 no se usa */

/* Un control y lo que hay que soltar con el. */
struct EdControl
{
	Object *Obj;
	STRPTR *Labels; /* MLPT_Choice: las etiquetas para MUIA_Cycle_Entries, terminadas en NULL */
	char *Help;     /* texto de la ayuda emergente, o NULL */
	/* Selector de plugin: el valor que se guarda para cada etiqueta (mismo orden que Labels), y el sitio del nombre guardado-ausente. */
	const char **Values;
	ULONG NumValues;
	char *Missing; /* nombre + " (no encontrado)": el nombre en [0..MaxLength], la etiqueta detras */
};

/* Todo lo que reserva un editor, para soltarlo junto al final. */
struct Editor
{
	struct EdControl *Controls; /* set->Count */
	ULONG Count;
	Object *App;
	Object *Win;
	Object *Register;
	Object *Pages[NUM_GROUPS]; /* una por grupo con preferencias */
	LONG PageIndex[NUM_GROUPS]; /* orden de esa pagina dentro del Register */
	STRPTR Titles[NUM_GROUPS + 1];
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
		return MLLoc_Str(MSG_UI_TAB_GUI); /* queda module.gui; los demas selectores estan en la pagina de su tema (0.1.110) */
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

/* Ayuda de un numero: "Min .. Max". */
static char *make_range_help(const struct MLPrefDesc *d)
{
	char *help = (char *)AllocVec(40, MEMF_PUBLIC | MEMF_CLEAR);
	char *p = help;

	if (help)
	{
		p = ml_ltoa(p, d->Min);
		p = append(p, " .. ");
		ml_ltoa(p, d->Max);
	}
	return help;
}

/* Ayuda de un texto con propuestas: "Propuestas: a, b, c". */
static char *make_suggestion_help(const struct MLPrefDesc *d)
{
	ULONG size = 16, i;
	char *help, *p;

	if (!d->Suggestions || !d->Suggestions[0])
		return 0;
	for (i = 0; d->Suggestions[i]; i++)
		size += text_length((const char *)d->Suggestions[i]) + 2;
	help = (char *)AllocVec(size, MEMF_PUBLIC | MEMF_CLEAR);
	if (!help)
		return 0;
	p = append(help, MLLoc_Str(MSG_UI_PROPOSALS));
	for (i = 0; d->Suggestions[i]; i++)
	{
		if (i)
			p = append(p, ", ");
		p = append(p, (const char *)d->Suggestions[i]);
	}
	return help;
}

/* ---- Crear un control ---------------------------------------------------------------------------- */

static Object *make_number(const struct MLPrefDesc *d, LONG value, struct EdControl *c)
{
	c->Help = make_range_help(d);
	return StringObject, StringFrame, MUIA_String_Accept, (ULONG) "0123456789-", MUIA_String_MaxLen, 12,
	       MUIA_String_Integer, (ULONG)value, MUIA_CycleChain, 1, MUIA_ShortHelp, (ULONG)c->Help, End;
}

static Object *make_bool(LONG value, struct EdControl *c)
{
	return CheckMark(value != 0);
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
	return CycleObject, MUIA_Cycle_Entries, (ULONG)c->Labels, MUIA_Cycle_Active, active, MUIA_CycleChain, 1, End;
}

/* TRUE si la descripcion trae los campos de 0.1.110 y es una preferencia de plugin. */
static BOOL is_plugin_pref(const struct MLPrefDesc *d)
{
	return d->Type == MLPT_String && ML_HAS_FIELD(d->Size, struct MLPrefDesc, PluginKind) && (d->Flags & MLPF_PluginList);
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

/* Selector cerrado de plugin. Etiquetas y valores: auto, [off], cada plugin, [guardado que ya no esta]. */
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
		char *p = c->Missing;
		ULONG m = 0;

		for (m = 0; cur[m] && m < d->MaxLength; m++)
			p[m] = cur[m];
		p[m] = 0;
		/* etiqueta = nombre + sufijo, pegados: se arma en la segunda mitad del bloque */
		{
			char *lab = c->Missing + d->MaxLength + 1;
			ULONG j = 0;

			for (i = 0; p[i]; i++)
				lab[j++] = p[i];
			for (i = 0; suffix[i]; i++)
				lab[j++] = suffix[i];
			lab[j] = 0;
			c->Labels[k] = (STRPTR)lab;
		}
		c->Values[k] = c->Missing;
		active = k++;
	}
	c->NumValues = k;
	c->Help = 0;
	return CycleObject, MUIA_Cycle_Entries, (ULONG)c->Labels, MUIA_Cycle_Active, active, MUIA_CycleChain, 1, End;
}

static Object *make_string(const struct MLPrefDesc *d, const struct MLPrefValue *v, struct EdControl *c)
{
	c->Help = make_suggestion_help(d);
	return StringObject, StringFrame, MUIA_String_MaxLen, d->MaxLength + 1, MUIA_String_Contents,
	       (ULONG)(v->String ? v->String : (STRPTR) ""), MUIA_CycleChain, 1, MUIA_ShortHelp, (ULONG)c->Help, End;
}

/* Etiqueta + control en la pagina de su grupo. */
static BOOL add_control(struct Editor *ed, const struct MLPrefSet *set, ULONG i)
{
	const struct MLPrefDesc *d = MLP_DESC(set, i);
	struct MLPrefValue *v = &set->Values[i];
	struct EdControl *c = &ed->Controls[i];
	ULONG g = (d->Group >= 1 && d->Group < NUM_GROUPS) ? d->Group : MLPG_Misc;
	Object *label;

	switch (d->Type)
	{
	case MLPT_Number:
		c->Obj = make_number(d, v->Number, c);
		break;
	case MLPT_Bool:
		c->Obj = make_bool(v->Number, c);
		break;
	case MLPT_Choice:
		c->Obj = make_choice(d, v->Number, c);
		break;
	case MLPT_String:
		c->Obj = is_plugin_pref(d) ? make_plugin_choice(d, v, c) : make_string(d, v, c);
		break;
	default:
		return TRUE; /* tipo que este sabor no conoce: se salta, no es un error */
	}
	if (!c->Obj)
		return FALSE;
	label = MUI_MakeObject(MUIO_Label, (ULONG)d->Name, MUIO_Label_LeftAligned);
	if (!label)
		return FALSE;
	if (!ed->Pages[g])
	{
		ed->Pages[g] = MUI_NewObject(MUIC_Group, MUIA_Group_Columns, 2, TAG_DONE);
		if (!ed->Pages[g])
			return FALSE;
	}
	ML_DoMethod(ed->Pages[g], OM_ADDMEMBER, label);
	ML_DoMethod(ed->Pages[g], OM_ADDMEMBER, c->Obj);
	return TRUE;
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
			LONG x = (LONG)ML_Get(o, MUIA_String_Integer);

			v->Number = x < d->Min ? d->Min : (x > d->Max ? d->Max : x);
			break;
		}
		case MLPT_Bool:
			v->Number = ML_Get(o, MUIA_Selected) ? 1 : 0;
			break;
		case MLPT_Choice:
		{
			ULONG active = ML_Get(o, MUIA_Cycle_Active);

			if (active < d->NumChoices)
				v->Number = d->Choices[active].Value;
			break;
		}
		case MLPT_String:
		{
			const char *text;

			if (ed->Controls[i].Values)
			{
				ULONG active = ML_Get(o, MUIA_Cycle_Active);

				text = active < ed->Controls[i].NumValues ? ed->Controls[i].Values[active] : 0;
			}
			else
				text = (const char *)ML_Get(o, MUIA_String_Contents);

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

static BOOL build_window(struct Editor *ed, struct MLGui *gui, struct MLPrefSet *set, ULONG bad_id)
{
	ULONG g, i, pages = 0;
	Object *root, *bar, *b_use, *b_save, *b_cancel;

	for (i = 0; i < set->Count; i++)
		if (MLP_DESC(set, i)->Group != MLPG_Host && !add_control(ed, set, i)) /* 0.1.179: host.* se eligen en la ventana principal */
			return FALSE;

	/* Las paginas con contenido, en el orden de los grupos */
	ed->Register = 0;
	for (g = 1; g < NUM_GROUPS; g++)
		if (ed->Pages[g])
		{
			ed->PageIndex[g] = (LONG)pages;
			ed->Titles[pages++] = (STRPTR)group_title(g);
		}
	ed->Titles[pages] = 0;
	ed->Register = MUI_NewObject(MUIC_Register, MUIA_Register_Titles, (ULONG)ed->Titles, TAG_DONE);
	if (!ed->Register)
		return FALSE;
	for (g = 1; g < NUM_GROUPS; g++)
		if (ed->Pages[g])
			ML_DoMethod(ed->Register, OM_ADDMEMBER, ed->Pages[g]);

	b_use = MUI_MakeObject(MUIO_Button, (ULONG) MLLoc_Str(MSG_UI_B_USE));
	b_save = MUI_MakeObject(MUIO_Button, (ULONG) MLLoc_Str(MSG_UI_B_SAVE));
	b_cancel = MUI_MakeObject(MUIO_Button, (ULONG) MLLoc_Str(MSG_UI_B_CANCEL));
	bar = MUI_NewObject(MUIC_Group, MUIA_Group_Horiz, TRUE, MUIA_Group_Child, (ULONG)b_use, MUIA_Group_Child,
	                    (ULONG)b_save, MUIA_Group_Child, (ULONG)b_cancel, TAG_DONE);
	root = MUI_NewObject(MUIC_Group, MUIA_Group_Child, (ULONG)ed->Register, MUIA_Group_Child, (ULONG)bar, TAG_DONE);
	if (!b_use || !b_save || !b_cancel || !bar || !root)
		return FALSE; /* lo ya creado se suelta con el resto en release_editor */

	ed->Win = MUI_NewObject(MUIC_Window, MUIA_Window_Title, (ULONG)gui->Title, MUIA_Window_ID, 0x4D4C5052UL /* 'MLPR' */,
	                        MUIA_Window_PublicScreen, (ULONG)gui->PubScreen, MUIA_Window_RootObject, (ULONG)root,
	                        TAG_DONE);
	if (!ed->Win)
		return FALSE;
	ed->App = MUI_NewObject(MUIC_Application, MUIA_Application_Title, (ULONG) "Moonlight",
	                        MUIA_Application_Base, (ULONG) "MOONLIGHT-PREFS", MUIA_Application_Author,
	                        (ULONG) "Anubis", MUIA_Application_Version, (ULONG)ML_VERSTAG("mui.mlplug"),
	                        MUIA_Application_Description, (ULONG) "Preferencias de Moonlight", MUIA_Application_Window,
	                        (ULONG)ed->Win, TAG_DONE);
	if (!ed->App)
		return FALSE;

	/* Botones y cierre de ventana -> numero que devuelve MUIM_Application_NewInput */
	ML_DoMethod(ed->Win, MUIM_Notify, MUIA_Window_CloseRequest, TRUE, (ULONG)ed->App, 2, MUIM_Application_ReturnID,
	            ID_CANCEL);
	ML_DoMethod(b_use, MUIM_Notify, MUIA_Pressed, FALSE, (ULONG)ed->App, 2, MUIM_Application_ReturnID, ID_USE);
	ML_DoMethod(b_save, MUIM_Notify, MUIA_Pressed, FALSE, (ULONG)ed->App, 2, MUIM_Application_ReturnID, ID_SAVE);
	ML_DoMethod(b_cancel, MUIM_Notify, MUIA_Pressed, FALSE, (ULONG)ed->App, 2, MUIM_Application_ReturnID, ID_CANCEL);

	/* La preferencia que el programa rechazo: abrir en su pagina y con ella activa. */
	if (bad_id)
		for (i = 0; i < set->Count; i++)
			if (MLP_DESC(set, i)->Id == bad_id && ed->Controls[i].Obj)
			{
				const struct MLPrefDesc *d = MLP_DESC(set, i);
				ULONG gg = (d->Group >= 1 && d->Group < NUM_GROUPS) ? d->Group : MLPG_Misc;

				ML_Set(ed->Register, MUIA_Group_ActivePage, (ULONG)ed->PageIndex[gg]);
				ML_Set(ed->Win, MUIA_Window_ActiveObject, (ULONG)ed->Controls[i].Obj);
				break;
			}
	return TRUE;
}

/* Suelta todo lo del editor. Destruir la aplicacion destruye la ventana y todo lo que cuelga de ella. */
static void release_editor(struct Editor *ed)
{
	ULONG i;

	if (ed->App)
		MUI_DisposeObject(ed->App);
	/* Si la ventana no llego a colgar de la aplicacion, hay que soltarla aparte; si ni siquiera hay ventana, las paginas. */
	else if (ed->Win)
		MUI_DisposeObject(ed->Win);
	if (ed->Controls)
	{
		for (i = 0; i < ed->Count; i++)
		{
			if (ed->Controls[i].Labels)
				FreeVec(ed->Controls[i].Labels);
			if (ed->Controls[i].Help)
				FreeVec(ed->Controls[i].Help);
			if (ed->Controls[i].Values)
				FreeVec((APTR)ed->Controls[i].Values);
			if (ed->Controls[i].Missing)
				FreeVec(ed->Controls[i].Missing);
		}
		FreeVec(ed->Controls);
	}
}

/* ---- El bucle: lo que hay detras de MLG_EditPrefsTagList() -------------------------------------------- */

LONG mui_edit_prefs(struct MLGui *gui, struct MLPrefSet *set, const struct TagItem *tags)
{
	struct Editor ed;
	ULONG bad_id = ml_tag_data(tags, MLGA_BadPref, 0);
	ULONG signals = 0;
	LONG result = MLGR_Cancel;
	BOOL running = TRUE;
	ULONG i;

	if (set->Size < sizeof(struct MLPrefSet))
		return MLERR_BADPARAM;
	for (i = 0; i < sizeof(ed); i++)
		((UBYTE *)&ed)[i] = 0;
	ed.Count = set->Count;
	ed.Controls = (struct EdControl *)AllocVec((set->Count + 1) * sizeof(struct EdControl), MEMF_PUBLIC | MEMF_CLEAR);
	if (!ed.Controls)
		return MLERR_NOMEM;

	if (!build_window(&ed, gui, set, bad_id))
	{
		release_editor(&ed);
		return MLERR_NOMEM;
	}
	ML_Set(ed.Win, MUIA_Window_Open, TRUE);
	if (!ML_Get(ed.Win, MUIA_Window_Open))
	{
		release_editor(&ed);
		return MLERR_NODEVICE; /* no se pudo abrir la ventana: sin pantalla o sin memoria */
	}

	while (running)
	{
		LONG id = (LONG)ML_DoMethod(ed.App, MUIM_Application_NewInput, (ULONG)&signals);

		switch (id)
		{
		case ID_USE:
			result = MLGR_Use;
			running = FALSE;
			break;
		case ID_SAVE:
			result = MLGR_Save;
			running = FALSE;
			break;
		case ID_CANCEL:
		case MUIV_Application_ReturnID_Quit:
			result = MLGR_Cancel;
			running = FALSE;
			break;
		}
		if (running && signals)
		{
			signals = Wait(signals | SIGBREAKF_CTRL_C);
			if (signals & SIGBREAKF_CTRL_C)
				running = FALSE; /* Ctrl-C se toma como Cancelar */
		}
	}

	if (result != MLGR_Cancel)
		read_back(&ed, set);
	release_editor(&ed);
	return result;
}
