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
 * mui_main.c - la ventana principal de mui.mlplug (API 1.5; Buscar y estado de los servidores
 * desde la API 1.15, apartado 5; rediseno M5 con fichas desde la API 1.17, apartado 7).
 *
 * El programa le da una lista de servidores y de aplicaciones (struct MLGuiMain); la ventana deja elegir y editar
 * los servidores y devuelve el boton que se pulso (MLGX_*). El plugin no toca el disco ni la red: guardar la lista,
 * emparejar y lanzar la sesion es cosa del programa (src/gui_main.c).
 *
 * La ventana (boceto aprobado por el usuario el 19.11.2026):
 *
 *   izquierda   la lista de servidores (Listview) y los botones Buscar, Anadir, Quitar y Editar
 *   derecha     la cabecera, tres vistas (PageMode: las aplicaciones en fichas de 3 columnas con barra de desplazamiento,
 *               "sin emparejar" con el boton Emparejar y "sin conexion") y los botones Actualizar, Cerrar app,
 *               Renovar caratulas e Iniciar/Reanudar
 *   abajo       la linea de estado, Preferencias y Salir
 *   aparte      la ventana "Servidor" (Nombre, Direccion, Puerto) de Anadir y Editar
 *
 * Tres funciones:
 *
 *   mui_main_run     abre (o rehace) la ventana y espera a un boton de accion. Anadir, Quitar, Editar y elegir una
 *                    aplicacion se resuelven aqui dentro, sin volver al programa.
 *   mui_main_status  cambia el texto de estado y deja a MUI atender lo pendiente una vez, sin esperar.
 *   mui_main_close   cierra y suelta todo.
 *
 * La ventana se rehace entera (se destruye la aplicacion MUI y se crea otra) cada vez que cambian las listas;
 * se conserva la posicion de la ventana.
 *
 * SIN PROBAR con vbcc ni en el Amiga (ver CHANGELOG.md).
 */
#include <stddef.h>

#include <exec/types.h>
#include <exec/memory.h>
#include <proto/exec.h>
#include <utility/hooks.h>
#include <intuition/classes.h>
#include <proto/intuition.h> /* NextObject() para recorrer los hijos en el gancho de la rejilla */

#include <moonlight/version.h>

#include "mui_calls.h"
#include <MUI/Guigfx_mcc.h> /* Guigfx.mcc del paquete MCC_Guigfx (GG_INC en Makefile.mk) */
#include "mui_internal.h"

/* Numeros que devuelven los controles con MUIM_Application_ReturnID. */
enum
{
	ID_CLOSE = 1, /* cerrar la ventana: Salir */
	ID_ADD,       /* Anadir: un servidor nuevo y la ventana "Servidor" para rellenarlo */
	ID_EDIT,      /* Editar: la ventana "Servidor" con el servidor elegido */
	ID_REMOVE,
	ID_CONNECT,
	ID_PAIR,
	ID_REFRESH,
	ID_CLOSEAPP,
	ID_PREFS,
	ID_EXIT,
	ID_FIND,        /* Buscar (1.15) */
	ID_ART,         /* Renovar caratulas (1.16) */
	ID_STOP,        /* Desconectar: solo con la sesion en marcha (1.18) */
	ID_ABOUT,       /* menu Proyecto: Acerca de (0.1.164) */
	ID_ABOUT_OK,    /* cerrar la ventana Acerca de (0.1.168) */
	ID_QUSE,        /* preferencias rapidas: Usar (1.19) */
	ID_QSAVE,       /* preferencias rapidas: Grabar (1.19) */
	ID_EDIT_OK,     /* Aceptar en la ventana "Servidor" */
	ID_EDIT_CANCEL, /* Cancelar o cerrar la ventana "Servidor" */
	ID_DEPS,        /* menu Proyecto: Buscar dependencias (1.28, 0.1.300) */
	ID_DEPS_OK,     /* Cerrar en la ventana de dependencias */
	ID_NOTICE_CANCEL, /* Cancelar (o cerrar) la ventana del PIN (1.27, 0.1.298) */
	ID_SCREEN,      /* la ventana principal se ha (re)abierto: puede estar en otra pantalla (1.34, 0.4.8) */
	ID_CARD = 100,                      /* ficha i elegida: ID_CARD + i */
	ID_CARDOFF = ID_CARD + MLG_MAX_APPS, /* ficha i soltada con otro clic: ID_CARDOFF + i */
	ID_SRV = 200,                        /* bloque de servidor i elegido: ID_SRV + i (0.1.160) */
	ID_SRVOFF = ID_SRV + MLG_MAX_SERVERS /* bloque i soltado con otro clic: ID_SRVOFF + i */
};

#define DEFAULT_PORT 47989
#define ART_W 96 /* tamano de la caratula en la ficha (3:4, como las de Sunshine) */
#define ART_H 128
#define CARD_COLUMNS 3 /* minimo de fichas por fila de la rejilla */
#define CARD_NAME_WRAP 12 /* nombres de mas letras se parten en dos lineas si tienen un espacio */
#define GRID_GAP 4     /* separacion entre fichas, en pixeles */
#define STATUS_SIZE 160
#define HEAD_SIZE 200
#define SRV_TEXT_SIZE 200 /* bloque de servidor: nombre (31) + direccion (63) + puerto + estado + codigos de formato */

/* Las tres vistas de la zona derecha (MUIA_Group_ActivePage). */
#define PAGE_APPS 0
#define PAGE_UNPAIRED 1
#define PAGE_OFFLINE 2

/* La ventana y lo que cuelga de ella. Una por sabor abierto (gui->Main). */
struct MainWin
{
	Object *App;
	Object *Win;
	Object *EditWin;    /* la ventana "Servidor" */
	Object *AboutWin;   /* la ventana "Acerca de": sin bloquear, asi tambien sale durante la sesion (0.1.168) */
	Object *NoticeWin;  /* la ventana del PIN al emparejar (MLGA_Notice, 0.1.297): sin boton ni cierre, la abre y la cierra el programa */
	Object *NoticeText;
	Object *DepsWin;    /* la ventana de dependencias (MLGA_Deps, 0.1.300): el contenido se rehace en cada comprobacion */
	Object *DepsHolder; /* grupo de la ventana que sostiene el contenido */
	Object *DepsContent;
	Object *NoticeLine; /* el contador de la ventana del PIN (1.27) */
	Object *NoticeBtn;  /* su boton (Cancelar; Cerrar en un aviso informativo, 1.29) */
	BOOL NoticeInfo;    /* 1.29: la ventana abierta es un aviso informativo (MLGA_NoticeButton): su boton y su cierre solo la cierran */
	BOOL NoticeBtnSet;  /* el boton lleva ya la etiqueta de un aviso informativo (hay que devolverle la suya al volver al PIN) */
	char NoticeBuf[256]; /* copia del texto del aviso: el que manda el programa puede ser de pila */
	char NoticeBtnBuf[48];
	Object *Controls;   /* el grupo que se deshabilita mientras el programa trabaja */
	Object *BarButtons; /* Preferencias: tambien se deshabilita */
	Object *BarExit;    /* Salir, en su propio grupo para ponerlo a la derecha (0.1.163) */
	Object *Head;       /* la cabecera de la zona derecha */
	Object *Pages;      /* las tres vistas (PageMode) */
	Object *AddBtn;     /* Anadir: se deshabilita con la lista llena */
	struct Hook GridHook; /* el gancho de la rejilla de fichas (0.1.170): tiene que durar tanto como la ventana */
	Object *Quick;      /* la zona de preferencias rapidas (1.19, 0.1.165); 0 si el programa no la da */
	Object *QCycle[MLG_QUICK_FIELDS];
	ULONG QCount[MLG_QUICK_FIELDS];
	UBYTE QText[MLG_QUICK_FIELDS][MLG_QUICK_MAX][MLG_QUICK_LABEL]; /* las etiquetas de los selectores (MUIA_Cycle_Entries no las copia) */
	STRPTR QPtr[MLG_QUICK_FIELDS][MLG_QUICK_MAX + 1];
	UBYTE QName[MLG_QUICK_FIELDS][MLG_QUICK_NAME + 1]; /* el nombre junto a cada selector (MUIO_Label no copia el texto) */
	Object *StopBtn;    /* Desconectar: solo habilitado con la sesion en marcha (0.1.162) */
	BOOL Session;       /* modo sesion (MLGA_Session) */
	Object *SrvPage;    /* el grupo que contiene la lista de bloques de servidor (se cambia su hijo, 0.1.160) */
	Object *SrvContent; /* ese hijo: Scrollgroup con los bloques */
	Object *AppsPage;   /* idem para las aplicaciones */
	Object *AppsContent;
	Object *SrvCards[MLG_MAX_SERVERS]; /* cada bloque: un boton de tres lineas */
	Object *SrvTexts[MLG_MAX_SERVERS];
	ULONG SrvCount;
	Object *Name;
	Object *Address;
	Object *Port;
	Object *Connect; /* Iniciar o Reanudar */
	Object *StatusText;
	Object *Cards[MLG_MAX_APPS]; /* la ficha entera: un solo boton (caratula y nombre) */
	Object *Names[MLG_MAX_APPS]; /* el texto de cada ficha (en negrita la elegida) */
	ULONG CardCount;
	ULONG SelApp; /* la aplicacion elegida (ficha) */
	BOOL Busy;
	Object *Small[24]; /* 0.4.4: los controles pequenos que se deshabilitan durante la sesion (botones, selectores de las preferencias rapidas) */
	ULONG SmallN;
	BOOL SmallOff;     /* estan deshabilitados por la sesion */
	ULONG QuickN;      /* 0.4.11: cuantos de los primeros de Small son los de la fila rapida (selectores, Usar y Grabar) */
	BOOL QuickOff;     /* 0.4.11: esos estan deshabilitados porque corre una accion que no deshabilita el cuerpo (Buscar, Actualizar, caratulas, Seleccionar) */
	BOOL ListsOff;     /* 0.4.5: el contenido de las listas (servidores y aplicaciones) esta deshabilitado por la sesion */
	BOOL AddFull;      /* la lista de servidores esta llena: Anadir queda deshabilitado */
	ULONG Hash;    /* main_hash() de lo que se ensena ahora (0.3.23) */
	BOOL HashOk;
	LONG Pending;  /* 0.3.24: el clic que llego durante una pasada (accion o sondeo en marcha); MainRun lo atiende al volver */
	BOOL HavePos;  /* hay una posicion guardada de la ventana anterior */
	LONG Left, Top;
	char Status[STATUS_SIZE];
	char Headline[HEAD_SIZE];
};

/* ---- Ayudas pequenas ------------------------------------------------------------------------------ */

/* Copia texto a un bufer de @size bytes (con el 0 final), recortando. */
static void copy_text(UBYTE *dst, ULONG size, const char *src)
{
	ULONG n = 0;

	if (src)
		for (; src[n] && n < size - 1; n++)
			dst[n] = (UBYTE)src[n];
	dst[n] = 0;
}

static BOOL text_empty(const UBYTE *s)
{
	return s[0] == 0;
}

/* El programa da la zona de preferencias rapidas (API 1.19) si su estructura llega hasta las etiquetas. */
/* Cuantos selectores da el programa (QuickUsed, 1.21), sin pasar del hueco reservado. */
static ULONG quick_n(const struct MLGuiMain *main)
{
	return main->QuickUsed < MLG_QUICK_FIELDS ? main->QuickUsed : MLG_QUICK_FIELDS;
}

static BOOL has_quick(const struct MLGuiMain *main)
{
	return main->Size >= offsetof(struct MLGuiMain, QuickLabel) + sizeof(main->QuickLabel);
}

static void clear_bytes(void *p, ULONG n)
{
	ULONG i;

	for (i = 0; i < n; i++)
		((UBYTE *)p)[i] = 0;
}

/* Anade @src al final de @dst (de @size bytes), recortando. */
static void append_text(char *dst, ULONG size, const char *src)
{
	ULONG n = 0;

	while (dst[n])
		n++;
	for (; *src && n < size - 1; src++)
		dst[n++] = *src;
	dst[n] = 0;
}

/* 0.3.35: el texto es exactamente ese (sin libc en los plugins) */
static BOOL name_is(const UBYTE *s, const char *t)
{
	while (*s && *t && *s == (UBYTE)*t)
	{
		s++;
		t++;
	}
	return *s == 0 && *t == 0;
}

/* El nombre de un servidor, o su direccion, o "(nuevo)". */
static const char *server_name(const struct MLGuiServer *s)
{
	/* 0.3.35: el servidor por omision se guarda con el nombre del idioma de entonces ("Servidor"); se muestra en el de ahora */
	if (name_is((const UBYTE *)s->Name, "Servidor") || name_is((const UBYTE *)s->Name, "Server") || name_is((const UBYTE *)s->Name, "Serveur"))
		return MLLoc_Str(MSG_GUI_DEFAULT_SERVER);
	return !text_empty(s->Name) ? (const char *)s->Name : (!text_empty(s->Address) ? (const char *)s->Address : MLLoc_Str(MSG_UI_NEW));
}

/* El programa dio el estado de los servidores (la estructura es de la API 1.15 o mayor). */
static BOOL has_state(const struct MLGuiMain *main)
{
	return main->Size >= offsetof(struct MLGuiMain, ThumbPath);
}

/*
 * El texto del bloque de un servidor (0.1.160), cuatro lineas (0.1.171): el nombre (en negrita si es el elegido), "direccion:puerto" y el
 * estado ("sin conexion", "en linea, emparejado", "en linea, sin emparejar", con ", en marcha" si hay un juego en marcha; "sin comprobar"
 * si el programa no dio el estado). MUI copia el texto (MUIA_Text_Contents, MUI_Text.doc).
 */
static void server_text(char *dst, ULONG size, const struct MLGuiMain *main, ULONG i, BOOL selected)
{
	const struct MLGuiServer *sv = &main->Servers[i];
	char num[12];
	ULONG state = has_state(main) ? main->ServerState[i] : MLGS_Unknown;
	ULONG paired = has_state(main) ? main->ServerPaired[i] : MLGP_Unknown;
	ULONG game = has_state(main) ? main->ServerGame[i] : 0;

	copy_text((UBYTE *)dst, size, selected ? "\33b" : "");
	append_text(dst, size, server_name(sv));
	append_text(dst, size, "\33n\n");
	if (!text_empty(sv->Address))
	{
		append_text(dst, size, (const char *)sv->Address);
		append_text(dst, size, ":");
		ml_ltoa(num, (LONG)(sv->Port ? sv->Port : DEFAULT_PORT));
		append_text(dst, size, num);
	}
	else
		append_text(dst, size, MLLoc_Str(MSG_UI_NOADDR));
	append_text(dst, size, "\n");
	if (state == MLGS_Online)
	{
		append_text(dst, size, MLLoc_Str(MSG_UI_ONLINE));
		if (paired == MLGP_Yes)
			append_text(dst, size, MLLoc_Str(MSG_UI_PAIRED));
		else if (paired == MLGP_No)
			append_text(dst, size, MLLoc_Str(MSG_UI_UNPAIRED));
		/* 0.1.171: cuarta linea con si hay algo en marcha, para que la tercera sea corta y el panel quepa mas estrecho */
		append_text(dst, size, "\n");
		append_text(dst, size, game != 0 ? MLLoc_Str(MSG_UI_RUNNING) : MLLoc_Str(MSG_UI_IDLE));
	}
	else
	{
		append_text(dst, size, state == MLGS_Offline ? MLLoc_Str(MSG_UI_OFFLINE) : MLLoc_Str(MSG_UI_UNCHECKED));
		append_text(dst, size, "\n "); /* la linea vacia no cuenta en el alto: un espacio mantiene las cuatro */
	}
}

/* El programa da la miniatura de la aplicacion elegida (API 1.16 o mayor): con ella se ofrece Renovar caratulas. */
static BOOL has_art(const struct MLGuiMain *main)
{
	return main->Size >= offsetof(struct MLGuiMain, AppThumb);
}

/* El programa da la caratula y el id de cada aplicacion (la estructura es de la API 1.17 o mayor). */
static BOOL has_cards(const struct MLGuiMain *main)
{
	return main->Size >= sizeof(struct MLGuiMain);
}

/* Pone a cero el estado del servidor @i (un servidor nuevo o en blanco). */
static void clear_state(struct MLGuiMain *main, ULONG i)
{
	if (has_state(main) && i < MLG_MAX_SERVERS)
	{
		main->ServerState[i] = MLGS_Unknown;
		main->ServerPaired[i] = MLGP_Unknown;
		main->ServerGame[i] = 0;
	}
}

/* Deja la lista de servidores con al menos una entrada y las selecciones dentro de su rango. */
static void normalize(struct MLGuiMain *main)
{
	if (main->ServerCount > MLG_MAX_SERVERS)
		main->ServerCount = MLG_MAX_SERVERS;
	if (main->ServerCount == 0)
	{
		clear_bytes(&main->Servers[0], sizeof(main->Servers[0]));
		clear_state(main, 0);
		main->ServerCount = 1; /* una entrada en blanco para rellenar */
	}
	if (main->ServerSel >= main->ServerCount)
		main->ServerSel = 0;
	if (main->AppCount > MLG_MAX_APPS)
		main->AppCount = MLG_MAX_APPS;
	if (main->AppSel >= main->AppCount)
		main->AppSel = 0;
}

/* Al volver al programa: una unica entrada en blanco no es un servidor. */
static void denormalize(struct MLGuiMain *main)
{
	if (main->ServerCount == 1 && text_empty(main->Servers[0].Name) && text_empty(main->Servers[0].Address))
	{
		main->ServerCount = 0;
		main->ServerSel = 0;
	}
}

/* ---- Lo que se sabe del servidor y de las aplicaciones ----------------------------------------------- */

/* El estado de las claves del servidor elegido: el comprobado por el programa o, si no hay, el de las claves locales. */
static ULONG eff_paired(const struct MLGuiMain *main)
{
	ULONG p = has_state(main) ? main->ServerPaired[main->ServerSel] : MLGP_Unknown;

	return p != MLGP_Unknown ? p : main->Paired;
}

/* Que vista de la zona derecha toca para el servidor elegido. */
static LONG server_page(const struct MLGuiMain *main)
{
	if (has_state(main) && main->ServerState[main->ServerSel] == MLGS_Offline)
		return PAGE_OFFLINE;
	if (eff_paired(main) == MLGP_No)
		return PAGE_UNPAIRED;
	return PAGE_APPS;
}

/* El id del juego en marcha en el servidor elegido, o 0. */
static ULONG running_game(const struct MLGuiMain *main)
{
	return has_state(main) ? main->ServerGame[main->ServerSel] : 0;
}

/* La aplicacion @i es la que esta en marcha. */
static BOOL app_running(const struct MLGuiMain *main, ULONG i)
{
	ULONG game = running_game(main);

	return has_cards(main) && game != 0 && i < main->AppCount && main->AppId[i] == game;
}

/* El texto del boton principal: Reanudar si la aplicacion elegida es la que esta en marcha, si no Iniciar. */
static const char *connect_label(const struct MainWin *mw, const struct MLGuiMain *main)
{
	return app_running(main, mw->SelApp) ? MLLoc_Str(MSG_UI_RESUME) : MLLoc_Str(MSG_UI_START);
}

/* La cabecera de la zona derecha: servidor, direccion, estado y juego en marcha (la version de Sunshine no se muestra). */
static void make_headline(struct MainWin *mw, const struct MLGuiMain *main)
{
	const struct MLGuiServer *s = &main->Servers[main->ServerSel];
	ULONG i, game = running_game(main);

	/* 0.1.169: solo el nombre del servidor y la aplicacion en curso; la direccion, el puerto y el estado ya estan en su bloque de la lista */
	mw->Headline[0] = 0; /* "Aplicaciones" es el titulo del marco (0.1.163) */
	append_text(mw->Headline, HEAD_SIZE, server_name(s));
	if (game != 0 && has_cards(main))
		for (i = 0; i < main->AppCount; i++)
			if (main->AppId[i] == game)
			{
				append_text(mw->Headline, HEAD_SIZE, MLLoc_Str(MSG_UI_APP_RUNNING));
				append_text(mw->Headline, HEAD_SIZE, (const char *)main->Apps[i]);
				break;
			}
}

/* ---- Pasar datos entre la estructura y la ventana "Servidor" -------------------------------------------- */

/* Pone en los campos de texto los datos del servidor elegido. */
static void load_fields(struct MainWin *mw, const struct MLGuiMain *main)
{
	const struct MLGuiServer *s = &main->Servers[main->ServerSel];

	ML_Set(mw->Name, MUIA_String_Contents, (ULONG)s->Name);
	ML_Set(mw->Address, MUIA_String_Contents, (ULONG)s->Address);
	ML_Set(mw->Port, MUIA_String_Integer, s->Port ? s->Port : DEFAULT_PORT);
}

/* Lee los campos de texto y los guarda en el servidor elegido. */
static void store_fields(struct MainWin *mw, struct MLGuiMain *main)
{
	struct MLGuiServer *s = &main->Servers[main->ServerSel];
	LONG port;

	copy_text(s->Name, sizeof(s->Name), (const char *)ML_Get(mw->Name, MUIA_String_Contents));
	copy_text(s->Address, sizeof(s->Address), (const char *)ML_Get(mw->Address, MUIA_String_Contents));
	port = (LONG)ML_Get(mw->Port, MUIA_String_Integer);
	s->Port = (port > 0 && port < 65536) ? (ULONG)port : 0;
}

/* ---- Armar y soltar la ventana ----------------------------------------------------------------------- */

static Object *make_button(const char *label, Object **out)
{
	*out = MUI_MakeObject(MUIO_Button, (ULONG)label);
	return *out;
}

static Object *make_label_obj(const char *text)
{
	return MUI_MakeObject(MUIO_Label, (ULONG)text, MUIO_Label_LeftAligned);
}

static Object *make_string(ULONG maxlen, ULONG accept_numbers)
{
	if (accept_numbers)
		return MUI_NewObject(MUIC_String, MUIA_Frame, MUIV_Frame_String, MUIA_String_Accept, (ULONG) "0123456789",
		                     MUIA_String_MaxLen, maxlen, MUIA_CycleChain, 1, TAG_DONE);
	return MUI_NewObject(MUIC_String, MUIA_Frame, MUIV_Frame_String, MUIA_String_MaxLen, maxlen, MUIA_CycleChain, 1,
	                     TAG_DONE);
}

/* Un texto fijo (MUI no lo copia: @text tiene que ser una cadena que no cambie), centrado si @centered. */
static Object *make_text(const char *text, BOOL centered)
{
	if (centered)
		return MUI_NewObject(MUIC_Text, MUIA_Text_PreParse, (ULONG) "\33c", MUIA_Text_SetMin, FALSE, MUIA_Text_Contents,
		                     (ULONG)text, TAG_DONE);
	return MUI_NewObject(MUIC_Text, MUIA_Text_Contents, (ULONG)text, TAG_DONE);
}

/* Un boton propio con el texto cambiable (Iniciar/Reanudar); sin tecla rapida. */
static Object *make_plain_button(const char *label)
{
	return MUI_NewObject(MUIC_Text, MUIA_Frame, MUIV_Frame_Button, MUIA_Font, MUIV_Font_Button, MUIA_Text_Contents,
	                     (ULONG)label, MUIA_Text_PreParse, (ULONG) "\33c", MUIA_InputMode, MUIV_InputMode_RelVerify,
	                     MUIA_Background, MUII_ButtonBack, MUIA_CycleChain, 1, TAG_DONE);
}

/* Suelta la aplicacion (y con ella las ventanas y los controles), guardando antes la posicion de la ventana. */
static void dispose_window(struct MainWin *mw)
{
	if (!mw->App)
		return;
	if (mw->Win && ML_Get(mw->Win, MUIA_Window_Open))
	{
		mw->Left = (LONG)ML_Get(mw->Win, MUIA_Window_LeftEdge);
		mw->Top = (LONG)ML_Get(mw->Win, MUIA_Window_TopEdge);
		mw->HavePos = TRUE;
	}
	MUI_DisposeObject(mw->App);
	mw->AboutWin = mw->NoticeWin = mw->NoticeText = mw->NoticeLine = mw->DepsWin = mw->DepsHolder = mw->DepsContent = 0;
	mw->NoticeBtn = 0;
	mw->NoticeInfo = mw->NoticeBtnSet = FALSE;
	mw->App = mw->Win = mw->EditWin = mw->Controls = mw->BarButtons = mw->BarExit = mw->Name = mw->Address = mw->Port =
	    mw->Connect = mw->StatusText = mw->Head = mw->Pages = mw->AddBtn = mw->StopBtn = mw->Quick = mw->SrvPage = mw->SrvContent = mw->AppsPage =
	        mw->AppsContent = 0;
	mw->CardCount = 0;
	mw->SmallN = 0;
	mw->SmallOff = FALSE;
	mw->QuickN = 0;
	mw->QuickOff = FALSE;
	mw->ListsOff = FALSE;
	mw->SrvCount = 0;
	clear_bytes(mw->QCycle, sizeof(mw->QCycle));
}

/*
 * El texto de la ficha @i: el nombre y, en una segunda linea, "EN MARCHA" si es la aplicacion en marcha (si no, una linea en
 * blanco, para que todas las fichas midan lo mismo). La ficha elegida va en negrita. MUI copia el texto (MUIA_Text_Contents).
 */
static void card_text(char *dst, ULONG size, const struct MLGuiMain *main, ULONG i, BOOL selected)
{
	const char *name = (const char *)main->Apps[i];
	ULONG len = 0, pos, best = 0, k;
	char one[2];

	while (name[len])
		len++;
	copy_text((UBYTE *)dst, size, selected ? "\33b" : "");
	/* 0.1.171: un nombre largo con espacios se parte en dos lineas por el espacio mas cercano al centro, para que la ficha no sea mas ancha que
	 * la caratula (como Desktop o Stray) y todas midan igual */
	if (len > CARD_NAME_WRAP)
	{
		for (k = 0; k < len; k++)
			if (name[k] == ' ' && (best == 0 || (k > len / 2 ? k - len / 2 : len / 2 - k) < (best > len / 2 ? best - len / 2 : len / 2 - best)))
				best = k;
	}
	one[1] = 0;
	for (pos = 0; pos < len; pos++)
	{
		if (best != 0 && pos == best)
			append_text(dst, size, "\n");
		else
		{
			one[0] = name[pos];
			append_text(dst, size, one);
		}
	}
	if (best == 0)
		append_text(dst, size, "\n "); /* sin partir: una linea de relleno, para que todas las fichas tengan tres lineas y midan lo mismo */
	append_text(dst, size, "\33n\n");
	append_text(dst, size, app_running(main, i) ? MLLoc_Str(MSG_UI_RUNNING_CAP) : " ");
}

/*
 * Una ficha: UN SOLO BOTON (Group con MUIA_InputMode Toggle, como dice MUI_Area.doc: «you can create rather
 * complex buttons consisting of many other display elements») con la caratula y debajo el nombre y la marca "EN MARCHA". Elegida,
 * MUI la pinta hundida y con el fondo de seleccion (MUIA_ShowSelState por omision), y el nombre sale en negrita. La caratula es un
 * Guigfx.mcc (MCC_Guigfx, escalado libre con la proporcion conservada, como en la 0.1.134); sin imagen, un recuadro vacio del mismo
 * tamano. La ficha mide lo que miden su caratula y su texto (0.1.159: sin espacios que la estiren). NULL si falta memoria.
 */
static Object *make_card(struct MainWin *mw, const struct MLGuiMain *main, ULONG i)
{
	char text[96];
	Object *cover = 0, *name, *card;

	if (has_cards(main) && main->AppThumb[i][0])
		cover = MUI_NewObject((CONST_STRPTR)MUIC_Guigfx, MUIA_Frame, MUIV_Frame_Text, MUIA_Guigfx_FileName,
		                      (ULONG)main->AppThumb[i], MUIA_Guigfx_ScaleMode, NISMF_SCALEFREE | NISMF_KEEPASPECT_PICTURE,
		                      MUIA_Guigfx_Quality, MUIV_Guigfx_Quality_Medium, MUIA_FixWidth, ART_W, MUIA_FixHeight, ART_H,
		                      TAG_DONE);
	if (!cover) /* sin imagen, o MUI no encuentra Guigfx.mcc o sus librerias */
		cover = MUI_NewObject(MUIC_Rectangle, MUIA_Frame, MUIV_Frame_Text, MUIA_FixWidth, ART_W, MUIA_FixHeight, ART_H,
		                      TAG_DONE);
	card_text(text, sizeof(text), main, i, i == mw->SelApp);
	name = MUI_NewObject(MUIC_Text, MUIA_Text_Contents, (ULONG)text, MUIA_Text_PreParse, (ULONG) "\33c", TAG_DONE);
	mw->Names[i] = name;
	if (!cover || !name)
		return 0;
	/* el fondo de seleccion se pone aqui y se cambia al elegir (en la captura de la 0.1.158 el aspecto hundido de la ficha elegida no se apreciaba) */
	card = MUI_NewObject(MUIC_Group, MUIA_Frame, MUIV_Frame_Button, MUIA_Background,
	                     i == mw->SelApp ? MUII_SelectedBack : MUII_ButtonBack, MUIA_InputMode,
	                     MUIV_InputMode_Toggle, MUIA_Selected, i == mw->SelApp, MUIA_CycleChain, 1, MUIA_Group_Child,
	                     (ULONG)cover, MUIA_Group_Child, (ULONG)name, TAG_DONE);
	mw->Cards[i] = card;
	return card;
}

/*
 * El gancho de la rejilla de fichas (0.1.170, MUI_Group.doc MUIA_Group_LayoutHook, MUILM_MINMAX y MUILM_LAYOUT): las fichas se colocan de izquierda
 * a derecha y, cuando no caben, pasan a la fila de abajo, con un MINIMO de CARD_COLUMNS por fila. Todas las celdas miden lo que la ficha mas ancha y
 * mas alta; cada ficha se queda en su tamano minimo dentro de su celda. El grupo es un Virtgroup: MUI da la anchura y la altura de la parte
 * visible y nosotros devolvemos en lm_Layout las que de verdad hacen falta (la barra de desplazamiento se ajusta sola).
 * SIN COMPROBAR: que las coordenadas de MUI_Layout() son relativas al grupo (no esta dicho en MUI_Group.doc).
 */
static ULONG grid_layout(__reg("a0") struct Hook *hook, __reg("a2") Object *group, __reg("a1") struct MUI_LayoutMsg *msg)
{
	Object *child, *state;
	LONG cw = 0, ch = 0, n = 0, cols, i, w, rows;

	state = (Object *)msg->lm_Children->mlh_Head;
	while ((child = (Object *)NextObject(&state)) != 0)
	{
		if (_minwidth(child) > cw)
			cw = _minwidth(child);
		if (_minheight(child) > ch)
			ch = _minheight(child);
		n++;
	}
	cols = n < CARD_COLUMNS ? n : CARD_COLUMNS;
	if (msg->lm_Type == MUILM_MINMAX)
	{
		msg->lm_MinMax.MinWidth = cols > 0 ? (WORD)(cols * cw + (cols - 1) * GRID_GAP) : 0;
		msg->lm_MinMax.MinHeight = (WORD)ch; /* una fila: el resto se ve con la barra */
		msg->lm_MinMax.MaxWidth = MUI_MAXMAX;
		msg->lm_MinMax.MaxHeight = MUI_MAXMAX;
		msg->lm_MinMax.DefWidth = msg->lm_MinMax.MinWidth;
		msg->lm_MinMax.DefHeight = msg->lm_MinMax.MinHeight;
		return 0;
	}
	if (msg->lm_Type == MUILM_LAYOUT)
	{
		w = msg->lm_Layout.Width;
		if (n > 0)
		{
			cols = (w + GRID_GAP) / (cw + GRID_GAP);
			if (cols < CARD_COLUMNS)
				cols = CARD_COLUMNS;
			if (cols > n)
				cols = n;
		}
		else
			cols = 1;
		i = 0;
		state = (Object *)msg->lm_Children->mlh_Head;
		while ((child = (Object *)NextObject(&state)) != 0)
		{
			/* 0.1.173: cada ficha con SU tamano (en la 0.1.172 se estiraron a la celda y las caratulas dejaron de pintarse) y centrada en su celda */
			MUI_Layout(child, (i % cols) * (cw + GRID_GAP) + (cw - _minwidth(child)) / 2, (i / cols) * (ch + GRID_GAP), _minwidth(child), _minheight(child), 0);
			i++;
		}
		rows = n > 0 ? (n + cols - 1) / cols : 0;
		if (n > 0 && cols * cw + (cols - 1) * GRID_GAP > w)
			msg->lm_Layout.Width = cols * cw + (cols - 1) * GRID_GAP;
		msg->lm_Layout.Height = rows > 0 ? rows * ch + (rows - 1) * GRID_GAP : 0;
		return 1;
	}
	return (ULONG)MUILM_UNKNOWN;
}

/* La vista de las aplicaciones: las fichas en una rejilla que se adapta al ancho (minimo CARD_COLUMNS por fila), con barra de desplazamiento. */
static Object *make_apps_page(struct MainWin *mw, const struct MLGuiMain *main)
{
	Object *virt, *card;
	ULONG i;

	mw->CardCount = 0;
	if (main->AppCount == 0)
		return MUI_NewObject(MUIC_Group, MUIA_Group_Child, (ULONG)MUI_MakeObject(MUIO_VSpace, 0), MUIA_Group_Child,
		                     (ULONG)make_text(MLLoc_Str(MSG_UI_PRESS_REFRESH), TRUE), MUIA_Group_Child,
		                     (ULONG)MUI_MakeObject(MUIO_VSpace, 0), TAG_DONE);
	/* 0.1.170: las fichas cuelgan directamente de un Virtgroup con gancho de colocacion (grid_layout): se adapta al ancho, con minimo CARD_COLUMNS
	 * por fila; el Virtgroup va en el Scrollgroup (MUI_Virtgroup.doc) */
	mw->GridHook.h_Entry = (HOOKFUNC)grid_layout;
	mw->GridHook.h_SubEntry = 0;
	mw->GridHook.h_Data = 0;
	virt = MUI_NewObject(MUIC_Virtgroup, MUIA_Group_LayoutHook, (ULONG)&mw->GridHook, MUIA_Background, MUII_ListBack, TAG_DONE);
	if (!virt)
		return 0;
	for (i = 0; i < main->AppCount; i++)
	{
		card = make_card(mw, main, i);
		if (!card)
			return 0;
		ML_DoMethod(virt, OM_ADDMEMBER, (ULONG)card); /* un grupo admite hijos nuevos mientras no esta en una ventana */
		mw->CardCount = i + 1;
	}
	return MUI_NewObject(MUIC_Scrollgroup, MUIA_Frame, MUIV_Frame_ReadList, MUIA_Scrollgroup_FreeHoriz, FALSE, MUIA_Scrollgroup_Contents, (ULONG)virt,
	                     TAG_DONE);
}

/*
 * Un bloque de servidor (0.1.160): UN BOTON de tres lineas (nombre, direccion:puerto, estado) con marco propio, para distinguir un
 * servidor de otro. Mismo patron que las fichas: Group con MUIA_InputMode Toggle y fondo de seleccion en el elegido (ServerSel).
 */
static Object *make_server_card(struct MainWin *mw, const struct MLGuiMain *main, ULONG i)
{
	char text[SRV_TEXT_SIZE];
	Object *name, *card;
	BOOL sel = i == main->ServerSel;

	server_text(text, sizeof(text), main, i, sel);
	name = MUI_NewObject(MUIC_Text, MUIA_Text_Contents, (ULONG)text, MUIA_Text_PreParse, (ULONG) "\33l", TAG_DONE);
	mw->SrvTexts[i] = name;
	if (!name)
		return 0;
	card = MUI_NewObject(MUIC_Group, MUIA_Frame, MUIV_Frame_Button, MUIA_Background, sel ? MUII_SelectedBack : MUII_ButtonBack,
	                     MUIA_InputMode, MUIV_InputMode_Toggle, MUIA_Selected, sel, MUIA_CycleChain, 1, MUIA_Group_Child,
	                     (ULONG)name, TAG_DONE);
	mw->SrvCards[i] = card;
	return card;
}

/* La lista de servidores: los bloques en columna, pegados arriba, con barra de desplazamiento (Scrollgroup + Virtgroup). */
static Object *make_servers_content(struct MainWin *mw, const struct MLGuiMain *main)
{
	Object *col, *virt, *card;
	ULONG i;

	mw->SrvCount = 0;
	col = MUI_NewObject(MUIC_Group, TAG_DONE);
	if (!col)
		return 0;
	for (i = 0; i < main->ServerCount; i++)
	{
		card = make_server_card(mw, main, i);
		if (!card)
			return 0;
		ML_DoMethod(col, OM_ADDMEMBER, (ULONG)card);
		mw->SrvCount = i + 1;
	}
	virt = MUI_NewObject(MUIC_Virtgroup, MUIA_Background, MUII_ListBack, MUIA_Group_Child, (ULONG)col, MUIA_Group_Child,
	                     (ULONG)MUI_MakeObject(MUIO_VSpace, 0), TAG_DONE);
	if (!virt)
		return 0;
	return MUI_NewObject(MUIC_Scrollgroup, MUIA_Frame, MUIV_Frame_ReadList, MUIA_Scrollgroup_FreeHoriz, FALSE, MUIA_Scrollgroup_Contents, (ULONG)virt,
	                     TAG_DONE);
}

/* Avisos de las fichas y de los bloques: se piden al crearlos (la aplicacion ya existe) y otra vez al cambiarlos. */
static void hook_server_cards(struct MainWin *mw)
{
	ULONG i;

	for (i = 0; i < mw->SrvCount; i++)
	{
		ML_DoMethod(mw->SrvCards[i], MUIM_Notify, MUIA_Selected, TRUE, (ULONG)mw->App, 2, MUIM_Application_ReturnID, ID_SRV + i);
		ML_DoMethod(mw->SrvCards[i], MUIM_Notify, MUIA_Selected, FALSE, (ULONG)mw->App, 2, MUIM_Application_ReturnID,
		            ID_SRVOFF + i);
	}
}

static void hook_app_cards(struct MainWin *mw)
{
	ULONG i;

	for (i = 0; i < mw->CardCount; i++)
	{
		ML_DoMethod(mw->Cards[i], MUIM_Notify, MUIA_Selected, TRUE, (ULONG)mw->App, 2, MUIM_Application_ReturnID, ID_CARD + i);
		ML_DoMethod(mw->Cards[i], MUIM_Notify, MUIA_Selected, FALSE, (ULONG)mw->App, 2, MUIM_Application_ReturnID,
		            ID_CARDOFF + i);
	}
}

/*
 * Cambia el hijo de @holder por @neu (MUI_Group.doc: MUIM_Group_InitChange, OM_REMMEMBER, OM_ADDMEMBER, MUIM_Group_ExitChange; vale con la
 * ventana abierta) y suelta el viejo. FALSE si MUI no deja cambiar el grupo (el nuevo se suelta y el viejo se queda).
 */
static BOOL swap_child(Object *holder, Object *old, Object *neu)
{
	if (!ML_DoMethod(holder, MUIM_Group_InitChange))
	{
		MUI_DisposeObject(neu);
		return FALSE;
	}
	ML_DoMethod(holder, OM_REMMEMBER, (ULONG)old);
	ML_DoMethod(holder, OM_ADDMEMBER, (ULONG)neu);
	ML_DoMethod(holder, MUIM_Group_ExitChange);
	MUI_DisposeObject(old);
	return TRUE;
}

/* Rehace SOLO la lista de bloques de servidor con los datos de @main (la ventana no se cierra). */
static BOOL replace_servers(struct MainWin *mw, const struct MLGuiMain *main)
{
	Object *neu = make_servers_content(mw, main);

	if (!neu || !swap_child(mw->SrvPage, mw->SrvContent, neu))
	{
		mw->SrvCount = 0; /* los punteros de SrvCards ya no valen: no se atiende ningun bloque */
		return FALSE;
	}
	mw->SrvContent = neu;
	hook_server_cards(mw);
	return TRUE;
}

/* Idem para las fichas de las aplicaciones. */
static BOOL replace_apps(struct MainWin *mw, const struct MLGuiMain *main)
{
	Object *neu = make_apps_page(mw, main);

	if (!neu || !swap_child(mw->AppsPage, mw->AppsContent, neu))
	{
		mw->CardCount = 0;
		return FALSE;
	}
	mw->AppsContent = neu;
	hook_app_cards(mw);
	return TRUE;
}

/* Marca el bloque elegido y suelta los demas, con el fondo y la negrita (como en las fichas). */
static void show_server_selection(struct MainWin *mw, const struct MLGuiMain *main)
{
	ULONG j;
	char text[SRV_TEXT_SIZE];

	for (j = 0; j < mw->SrvCount; j++)
	{
		BOOL sel = j == main->ServerSel;

		if (!sel)
			ML_Set(mw->SrvCards[j], MUIA_Selected, FALSE);
		ML_Set(mw->SrvCards[j], MUIA_Background, sel ? MUII_SelectedBack : MUII_ButtonBack);
		server_text(text, sizeof(text), main, j, sel);
		ML_Set(mw->SrvTexts[j], MUIA_Text_Contents, (ULONG)text);
	}
}

/*
 * 0.4.6: que se deshabilita mientras dura la sesion. MUI le pone el patron fantasma a cada objeto deshabilitado (MUI_Area.doc,
 * MUIA_Disabled), y con el cuerpo entero deshabilitado (0.4.2) redimensionar la ventana cortaba el stream; sin deshabilitar el cuerpo (0.4.3) no
 * cortaba. Se deshabilitan solo: los botones (menos Desconectar), los selectores y botones de las preferencias rapidas (no su marco) y el contenido
 * de la lista de servidores y el de la lista de aplicaciones (solo esos objetos, no lo que los rodea: marcos, titulos, Balance). Lo que se pulse en
 * ellos se ignora: el bucle de sesion solo atiende Desconectar, Salir y las ventanas. Probado por Anubis en la 0.4.5 (modo "lists"): no corta al
 * redimensionar, y si hay algun corte es muy puntual.
 */

/* Apunta un control pequeno (se ignora un NULL o si no cabe). */
static void small_add(struct MainWin *mw, Object *obj)
{
	if (obj && mw->SmallN < sizeof(mw->Small) / sizeof(mw->Small[0]))
		mw->Small[mw->SmallN++] = obj;
}

/* Deshabilita (@off) o habilita los controles pequenos; Anadir vuelve a su estado (lista llena o no). */
static void small_set(struct MainWin *mw, BOOL off)
{
	ULONG i;

	for (i = 0; i < mw->SmallN; i++)
		ML_Set(mw->Small[i], MUIA_Disabled, off);
	if (!off && mw->AddBtn)
		ML_Set(mw->AddBtn, MUIA_Disabled, mw->AddFull);
	mw->SmallOff = off;
}

/*
 * 0.4.11: mientras corre una accion que no deshabilita el cuerpo (Buscar, Actualizar, caratulas y Seleccionar, gui_main.c 0.3.23) la fila rapida se
 * queda con el patron fantasma, igual que en la sesion pero solo sus selectores y botones (no el marco ni el resto del cuerpo). Sin esto, un selector
 * cambiado durante la accion se perdia al volver: el programa rellena la fila desde sus preferencias y la ventana se refresca si cambio algo.
 * Con la sesion ya los tiene deshabilitados small_set(); la sesion no empieza con una de estas acciones en curso (MainRun la cierra antes).
 */
static void quick_set(struct MainWin *mw, BOOL off)
{
	ULONG i;

	if (off && mw->SmallOff)
		return;
	for (i = 0; i < mw->QuickN && i < mw->SmallN; i++)
		ML_Set(mw->Small[i], MUIA_Disabled, off);
	mw->QuickOff = off;
}

/* Deshabilita (@off) o habilita el contenido de las listas: el Scrollgroup de servidores y el de aplicaciones. */
static void lists_set(struct MainWin *mw, BOOL off)
{
	if (mw->SrvContent)
		ML_Set(mw->SrvContent, MUIA_Disabled, off);
	if (mw->AppsContent)
		ML_Set(mw->AppsContent, MUIA_Disabled, off);
	mw->ListsOff = off;
}

/* La ventana para la sesion que empieza o sigue. */
static void body_for_session(struct MainWin *mw)
{
	ML_Set(mw->Controls, MUIA_Disabled, FALSE);
	small_set(mw, TRUE);
	lists_set(mw, TRUE);
}

/* Al acabar la sesion (o al refrescar la ventana): los controles pequenos vuelven a su estado. El cuerpo lo deja el resto del codigo (Busy). */
static void body_after_session(struct MainWin *mw)
{
	if (mw->SmallOff)
		small_set(mw, FALSE);
	if (mw->ListsOff)
		lists_set(mw, FALSE);
}

/* Preferencias y Salir se habilitan o deshabilitan juntos (estan en grupos distintos desde la 0.1.163). */
static void set_bar_disabled(const struct MainWin *mw, ULONG v)
{
	ML_Set(mw->BarButtons, MUIA_Disabled, v);
	ML_Set(mw->BarExit, MUIA_Disabled, v);
}

/* Pone la ventana al dia con @main sin cerrarla ni rehacerla (0.1.160). FALSE si falta memoria. */
static BOOL refresh_window(struct MainWin *mw, const struct MLGuiMain *main)
{
	BOOL ok;

	mw->SelApp = main->AppSel < main->AppCount ? main->AppSel : 0;
	make_headline(mw, main);
	ML_Set(mw->Head, MUIA_Text_Contents, (ULONG)mw->Headline);
	ok = replace_servers(mw, main);
	ok = replace_apps(mw, main) && ok;
	ML_Set(mw->Pages, MUIA_Group_ActivePage, (ULONG)server_page(main));
	ML_Set(mw->Connect, MUIA_Text_Contents, (ULONG)connect_label(mw, main));
	mw->AddFull = main->ServerCount >= MLG_MAX_SERVERS;
	ML_Set(mw->AddBtn, MUIA_Disabled, mw->AddFull);
	ML_Set(mw->StatusText, MUIA_Text_Contents, (ULONG)mw->Status);
	ML_Set(mw->Controls, MUIA_Disabled, mw->Busy);
	body_after_session(mw);
	if (mw->Quick && has_quick(main))
	{
		ULONG f;

		ML_Set(mw->Quick, MUIA_ShowMe, main->QuickOn ? TRUE : FALSE);
		for (f = 0; f < quick_n(main); f++)
			if (mw->QCycle[f] && main->QuickSel[f] < mw->QCount[f])
				ML_Set(mw->QCycle[f], MUIA_Cycle_Active, main->QuickSel[f]);
	}
	set_bar_disabled(mw, mw->Busy);
	mw->Session = FALSE; /* el programa vuelve a esperar al usuario: la sesion acabo */
	ML_Set(mw->StopBtn, MUIA_Disabled, TRUE);
	return ok;
}

/* Un objeto que se queda en su tamano minimo (MUIA_Weight 0, MUI_Area.doc): asi la fila no ensancha la ventana ni se estira. */
static Object *fixed_size(Object *obj)
{
	if (!obj)
		return 0;
	return MUI_NewObject(MUIC_Group, MUIA_Weight, 0, MUIA_Group_Child, (ULONG)obj, TAG_DONE);
}

/*
 * La zona de preferencias rapidas (0.1.165): un marco con cinco selectores (resolucion, profundidad, fps, mando, audio) y los botones
 * Usar y Grabar, todo en una fila (0.1.167) con cada objeto en su tamano minimo. Las etiquetas se copian a la ventana (el selector guarda el puntero). NULL si falta algo.
 */
static Object *make_quick(struct MainWin *mw, const struct MLGuiMain *main, Object *b_use, Object *b_save)
{
	Object *grid;
	ULONG f, i;

	grid = MUI_NewObject(MUIC_Group, MUIA_Group_Horiz, TRUE, TAG_DONE);
	if (!grid)
		return 0;
	for (f = 0; f < quick_n(main); f++)
	{
		ULONG n = main->QuickCount[f] < MLG_QUICK_MAX ? main->QuickCount[f] : MLG_QUICK_MAX;

		if (n == 0)
			n = 1;
		for (i = 0; i < n; i++)
		{
			copy_text(mw->QText[f][i], MLG_QUICK_LABEL, (const char *)main->QuickLabel[f][i]);
			mw->QPtr[f][i] = (STRPTR)mw->QText[f][i];
		}
		mw->QPtr[f][n] = 0;
		mw->QCount[f] = n;
		mw->QCycle[f] = MUI_NewObject(MUIC_Cycle, MUIA_Cycle_Entries, (ULONG)mw->QPtr[f], MUIA_Cycle_Active,
		                              main->QuickSel[f] < n ? main->QuickSel[f] : 0, MUIA_CycleChain, 1, TAG_DONE);
		if (!mw->QCycle[f])
			return 0;
		copy_text((char *)mw->QName[f], MLG_QUICK_NAME, (const char *)main->QuickName[f]);
		ML_DoMethod(grid, OM_ADDMEMBER, (ULONG)fixed_size(make_label_obj((const char *)mw->QName[f])));
		ML_DoMethod(grid, OM_ADDMEMBER, (ULONG)fixed_size(mw->QCycle[f]));
	}
	ML_DoMethod(grid, OM_ADDMEMBER, (ULONG)fixed_size(b_use));
	ML_DoMethod(grid, OM_ADDMEMBER, (ULONG)fixed_size(b_save));
	ML_DoMethod(grid, OM_ADDMEMBER, (ULONG)MUI_MakeObject(MUIO_HSpace, 0)); /* el espacio que sobra */
	return MUI_NewObject(MUIC_Group, MUIA_Frame, MUIV_Frame_Group, MUIA_FrameTitle, (ULONG) MLLoc_Str(MSG_UI_QUICK_TITLE), MUIA_ShowMe,
	                     main->QuickOn ? TRUE : FALSE, MUIA_Group_Child, (ULONG)grid, TAG_DONE);
}

/*
 * Crea la ventana con los datos de @main. FALSE si algo no se pudo crear. Lo creado que ya colgaba de un grupo o de la
 * aplicacion se suelta con dispose_window(); si falta memoria a medias, algun control suelto puede perderse (solo con
 * memoria agotada; MUI deshace por si mismo un grupo cuyo hijo es NULL).
 */
static BOOL build_window(struct MainWin *mw, struct MLGui *gui, const struct MLGuiMain *main)
{
	Object *b_aboutok, *b_noticecancel = 0, *b_quse = 0, *b_qsave = 0, *quick = 0, *body, *mi_about, *mi_deps, *mi_quit, *menu, *strip, *b_stop, *b_find, *b_add, *b_remove, *b_edit, *b_refresh, *b_closeapp, *b_prefs, *b_exit, *b_pair, *b_ok, *b_cancel;
	Object *b_art = 0, *srv_content, *apps_content, *left, *head, *exit_wrap, *bal, *page_apps, *page_unpaired, *page_offline, *pages;
	Object *buttons, *right, *middle, *bar_btns, *bar, *root, *edit_form, *edit_btns, *edit_root;
	ULONG i;

	mw->SelApp = main->AppSel < main->AppCount ? main->AppSel : 0;
	make_headline(mw, main);

	/* la lista de servidores: un bloque de tres lineas por servidor (0.1.160), en un grupo cuyo hijo se cambia sin cerrar la ventana */
	srv_content = make_servers_content(mw, main);
	if (!srv_content)
		return FALSE;
	mw->SrvContent = srv_content;
	mw->SrvPage = MUI_NewObject(MUIC_Group, MUIA_Group_Child, (ULONG)srv_content, TAG_DONE);
	if (!mw->SrvPage)
		return FALSE;

	/* MUIA_Text_SetMin FALSE: el ancho minimo no es el del texto (MUI_Text.doc), si no una linea larga ensancha la ventana */
	mw->StatusText = MUI_NewObject(MUIC_Text, MUIA_Frame, MUIV_Frame_Text, MUIA_Text_SetMin, FALSE, MUIA_Text_Contents,
	                               (ULONG)mw->Status, TAG_DONE);
	mw->Connect = make_plain_button(connect_label(mw, main));
	head = MUI_NewObject(MUIC_Text, MUIA_Text_SetMin, FALSE, MUIA_Text_Contents, (ULONG)mw->Headline, TAG_DONE);
	mw->Head = head;
	if (!mw->StatusText || !mw->Connect || !head)
		return FALSE;

	if (!make_button(MLLoc_Str(MSG_UI_B_FIND), &b_find) || !make_button(MLLoc_Str(MSG_UI_B_ADD), &b_add) || !make_button(MLLoc_Str(MSG_UI_B_REMOVE), &b_remove) ||
	    !make_button(MLLoc_Str(MSG_UI_B_EDIT), &b_edit) || !make_button(MLLoc_Str(MSG_UI_B_REFRESH), &b_refresh) ||
	    !make_button(MLLoc_Str(MSG_UI_B_CLOSEAPP), &b_closeapp) || !make_button(MLLoc_Str(MSG_UI_B_PAIR), &b_pair) ||
	    !make_button(MLLoc_Str(MSG_UI_B_PREFS), &b_prefs) || !make_button(MLLoc_Str(MSG_UI_B_EXIT), &b_exit) || !make_button(MLLoc_Str(MSG_UI_B_STOP), &b_stop))
		return FALSE;
	if (has_art(main) && !make_button(MLLoc_Str(MSG_UI_B_ART), &b_art))
		return FALSE;
	mw->StopBtn = b_stop;
	ML_Set(b_stop, MUIA_Disabled, TRUE); /* se habilita en modo sesion */
	if (has_quick(main))
	{
		if (!make_button(MLLoc_Str(MSG_UI_B_USE), &b_quse) || !make_button(MLLoc_Str(MSG_UI_B_QSAVE), &b_qsave))
			return FALSE;
		quick = make_quick(mw, main, b_quse, b_qsave);
		if (!quick)
			return FALSE;
		mw->Quick = quick;
	}
	/* "Anadir" no tiene sitio si la lista esta llena */
	mw->AddBtn = b_add;
	mw->AddFull = main->ServerCount >= MLG_MAX_SERVERS;
	if (mw->AddFull)
		ML_Set(b_add, MUIA_Disabled, TRUE);

	/* izquierda: los servidores */
	/* 0.1.176: peso 0 = tamano minimo (MUI_Area.doc): la Balance no guarda su sitio, asi que se arranca con Servidores lo mas estrecho posible */
	left = MUI_NewObject(MUIC_Group, MUIA_HorizWeight, 0, MUIA_Frame, MUIV_Frame_Group, MUIA_FrameTitle, (ULONG) MLLoc_Str(MSG_UI_SERVERS),
	                     MUIA_Group_Child,
	                     (ULONG)mw->SrvPage, MUIA_Group_Child,
	                     (ULONG)MUI_NewObject(MUIC_Group, MUIA_Frame, MUIV_Frame_Group, MUIA_Group_Columns, 2, MUIA_Group_Child, (ULONG)b_find,
	                                          MUIA_Group_Child, (ULONG)b_add, MUIA_Group_Child, (ULONG)b_remove,
	                                          MUIA_Group_Child, (ULONG)b_edit, TAG_DONE),
	                     TAG_DONE);

	/* derecha: tres vistas */
	apps_content = make_apps_page(mw, main);
	if (!apps_content)
		return FALSE;
	mw->AppsContent = apps_content;
	page_apps = MUI_NewObject(MUIC_Group, MUIA_Group_Child, (ULONG)apps_content, TAG_DONE);
	mw->AppsPage = page_apps;
	page_unpaired = MUI_NewObject(
	    MUIC_Group, MUIA_Group_Child, (ULONG)MUI_MakeObject(MUIO_VSpace, 0), MUIA_Group_Child,
	    (ULONG)make_text(MLLoc_Str(MSG_UI_PAIR_THIS), TRUE), MUIA_Group_Child,
	    (ULONG)make_text(MLLoc_Str(MSG_UI_PAIR_PIN), TRUE),
	    MUIA_Group_Child,
	    (ULONG)MUI_NewObject(MUIC_Group, MUIA_Group_Horiz, TRUE, MUIA_Group_Child, (ULONG)MUI_MakeObject(MUIO_HSpace, 0),
	                         MUIA_Group_Child, (ULONG)b_pair, MUIA_Group_Child, (ULONG)MUI_MakeObject(MUIO_HSpace, 0), TAG_DONE),
	    MUIA_Group_Child, (ULONG)MUI_MakeObject(MUIO_VSpace, 0), TAG_DONE);
	page_offline = MUI_NewObject(
	    MUIC_Group, MUIA_Group_Child, (ULONG)MUI_MakeObject(MUIO_VSpace, 0), MUIA_Group_Child,
	    (ULONG)make_text(MLLoc_Str(MSG_UI_OFFLINE_TITLE), TRUE), MUIA_Group_Child,
	    (ULONG)make_text(MLLoc_Str(MSG_UI_OFFLINE_HELP), TRUE),
	    MUIA_Group_Child, (ULONG)MUI_MakeObject(MUIO_VSpace, 0), TAG_DONE);
	if (!left || !page_apps || !page_unpaired || !page_offline)
		return FALSE;
	pages = MUI_NewObject(MUIC_Group, MUIA_Group_PageMode, TRUE, MUIA_Group_ActivePage,
	                      server_page(main), MUIA_Group_Child, (ULONG)page_apps, MUIA_Group_Child, (ULONG)page_unpaired,
	                      MUIA_Group_Child, (ULONG)page_offline, TAG_DONE);
	/* dos columnas (0.1.161): en una sola fila los cuatro botones fijaban un ancho minimo grande de la ventana */
	buttons = MUI_NewObject(MUIC_Group, MUIA_Frame, MUIV_Frame_Group, MUIA_Group_Columns, 2, MUIA_Group_Child, (ULONG)b_refresh, MUIA_Group_Child,
	                        (ULONG)b_closeapp, TAG_DONE);
	mw->Pages = pages;
	if (!pages || !buttons)
		return FALSE;
	ML_DoMethod(buttons, OM_ADDMEMBER, b_art ? (ULONG)b_art : (ULONG)MUI_MakeObject(MUIO_HSpace, 0));
	ML_DoMethod(buttons, OM_ADDMEMBER, (ULONG)mw->Connect);
	right = MUI_NewObject(MUIC_Group, MUIA_HorizWeight, 70, MUIA_Frame, MUIV_Frame_Group, MUIA_FrameTitle,
	                      (ULONG) MLLoc_Str(MSG_UI_APPS), MUIA_Group_Child, (ULONG)head, MUIA_Group_Child, (ULONG)pages,
	                      MUIA_Group_Child, (ULONG)buttons, TAG_DONE);

	/* fila central (se deshabilita mientras el programa trabaja) y barra de abajo */
	bal = MUI_NewObject(MUIC_Balance, TAG_DONE); /* la barra para repartir el ancho entre servidores y aplicaciones */
	middle = MUI_NewObject(MUIC_Group, MUIA_Group_Horiz, TRUE, MUIA_Group_Child, (ULONG)left, MUIA_Group_Child, (ULONG)bal, MUIA_Group_Child, (ULONG)right,
	                       TAG_DONE);
	body = MUI_NewObject(MUIC_Group, MUIA_Disabled, mw->Busy, TAG_DONE); /* lo que se deshabilita mientras el programa trabaja */
	if (body && quick)
		ML_DoMethod(body, OM_ADDMEMBER, (ULONG)quick);
	if (body && middle)
		ML_DoMethod(body, OM_ADDMEMBER, (ULONG)middle);
	mw->Controls = body;
	/* 0.4.4: los controles que se deshabilitan solos durante la sesion */
	mw->SmallN = 0;
	if (quick)
	{
		ULONG qf;

		for (qf = 0; qf < quick_n(main); qf++)
			small_add(mw, mw->QCycle[qf]);
		small_add(mw, b_quse);
		small_add(mw, b_qsave);
	}
	mw->QuickN = mw->SmallN; /* 0.4.11: los de arriba son los de la fila rapida */
	small_add(mw, b_find);
	small_add(mw, b_add);
	small_add(mw, b_remove);
	small_add(mw, b_edit);
	small_add(mw, b_refresh);
	small_add(mw, b_closeapp);
	small_add(mw, b_pair);
	small_add(mw, b_art);
	small_add(mw, mw->Connect);
	/* abajo (0.1.163): una fila de botones (Preferencias a la izquierda; Desconectar y Salir a la derecha) y, sola, la linea de estado */
	bar_btns = MUI_NewObject(MUIC_Group, MUIA_Group_Horiz, TRUE, MUIA_Group_Child, (ULONG)b_prefs, MUIA_Disabled, mw->Busy, TAG_DONE);
	mw->BarButtons = bar_btns;
	exit_wrap = MUI_NewObject(MUIC_Group, MUIA_Group_Horiz, TRUE, MUIA_Group_Child, (ULONG)b_exit, MUIA_Disabled, mw->Busy, TAG_DONE);
	mw->BarExit = exit_wrap;
	bar = MUI_NewObject(MUIC_Group, MUIA_Frame, MUIV_Frame_Group, MUIA_Group_Horiz, TRUE, MUIA_Group_Child, (ULONG)bar_btns, MUIA_Group_Child,
	                    (ULONG)MUI_MakeObject(MUIO_HSpace, 0), MUIA_Group_Child, (ULONG)b_stop, MUIA_Group_Child, (ULONG)exit_wrap,
	                    TAG_DONE);
	root = MUI_NewObject(MUIC_Group, MUIA_Group_Child, (ULONG)body, MUIA_Group_Child, (ULONG)bar, MUIA_Group_Child,
	                     (ULONG)mw->StatusText, TAG_DONE);
	if (!right || !middle || !body || !bal || !bar_btns || !exit_wrap || !bar || !root)
		return FALSE;

	/* la ventana "Servidor": Nombre, Direccion y Puerto de Anadir y Editar */
	mw->Name = make_string(sizeof(main->Servers[0].Name), 0);
	mw->Address = make_string(sizeof(main->Servers[0].Address), 0);
	mw->Port = make_string(6, 1); /* MaxLen cuenta el 0 final: para 5 cifras hacen falta 6 (con 5 el puerto 47989 salia 4798) */
	if (!mw->Name || !mw->Address || !mw->Port || !make_button(MLLoc_Str(MSG_UI_B_OK), &b_ok) || !make_button(MLLoc_Str(MSG_UI_B_CANCEL), &b_cancel))
		return FALSE;
	edit_form = MUI_NewObject(MUIC_Group, MUIA_Group_Columns, 2, MUIA_Group_Child, (ULONG)make_label_obj(MLLoc_Str(MSG_UI_L_NAME)),
	                          MUIA_Group_Child, (ULONG)mw->Name, MUIA_Group_Child, (ULONG)make_label_obj(MLLoc_Str(MSG_UI_L_ADDR)),
	                          MUIA_Group_Child, (ULONG)mw->Address, MUIA_Group_Child, (ULONG)make_label_obj(MLLoc_Str(MSG_UI_L_PORT)),
	                          MUIA_Group_Child, (ULONG)mw->Port, TAG_DONE);
	edit_btns = MUI_NewObject(MUIC_Group, MUIA_Group_Horiz, TRUE, MUIA_Group_Child, (ULONG)b_ok, MUIA_Group_Child,
	                          (ULONG)MUI_MakeObject(MUIO_HSpace, 0), MUIA_Group_Child, (ULONG)b_cancel, TAG_DONE);
	edit_root = MUI_NewObject(MUIC_Group, MUIA_Group_Child, (ULONG)edit_form, MUIA_Group_Child, (ULONG)edit_btns, TAG_DONE);
	if (!edit_form || !edit_btns || !edit_root)
		return FALSE;
	mw->EditWin = MUI_NewObject(MUIC_Window, MUIA_Window_Title, (ULONG) MLLoc_Str(MSG_UI_SERVER), MUIA_Window_ID, 0x4D4C4553UL /* 'MLES' */,
	                            MUIA_Window_PublicScreen, (ULONG)gui->PubScreen, MUIA_Window_RootObject, (ULONG)edit_root,
	                            TAG_DONE);

	/* el menu Proyecto (0.1.164): Acerca de y Salir (Amiga derecha + ? y + Q) */
	mi_about = MUI_NewObject(MUIC_Menuitem, MUIA_Menuitem_Title, (ULONG)MLLoc_Str(MSG_UI_ABOUT_MENU), MUIA_Menuitem_Shortcut, (ULONG) "?", TAG_DONE);
	mi_deps = MUI_NewObject(MUIC_Menuitem, MUIA_Menuitem_Title, (ULONG)MLLoc_Str(MSG_UI_DEPS_MENU), TAG_DONE);
	mi_quit = MUI_NewObject(MUIC_Menuitem, MUIA_Menuitem_Title, (ULONG) MLLoc_Str(MSG_UI_QUIT), MUIA_Menuitem_Shortcut, (ULONG) "Q", TAG_DONE);
	menu = MUI_NewObject(MUIC_Menu, MUIA_Menu_Title, (ULONG) MLLoc_Str(MSG_UI_PROJECT), MUIA_Family_Child, (ULONG)mi_about, MUIA_Family_Child,
	                     (ULONG)mi_deps, MUIA_Family_Child, (ULONG)mi_quit, TAG_DONE);
	strip = MUI_NewObject(MUIC_Menustrip, MUIA_Family_Child, (ULONG)menu, TAG_DONE);
	if (!mi_about || !mi_deps || !mi_quit || !menu || !strip)
		return FALSE;

	if (mw->HavePos)
		mw->Win = MUI_NewObject(MUIC_Window, MUIA_Window_Title, (ULONG)gui->Title, MUIA_Window_ID, 0x4D4C4D4EUL /* 'MLMN' */,
		                        MUIA_Window_PublicScreen, (ULONG)gui->PubScreen, MUIA_Window_LeftEdge, (ULONG)mw->Left,
		                        MUIA_Window_TopEdge, (ULONG)mw->Top, MUIA_Window_Menustrip, (ULONG)strip, MUIA_Window_RootObject,
		                        (ULONG)root, TAG_DONE);
	else
		mw->Win = MUI_NewObject(MUIC_Window, MUIA_Window_Title, (ULONG)gui->Title, MUIA_Window_ID, 0x4D4C4D4EUL,
		                        MUIA_Window_PublicScreen, (ULONG)gui->PubScreen, MUIA_Window_Menustrip, (ULONG)strip,
		                        MUIA_Window_RootObject, (ULONG)root, TAG_DONE);
	/* Acerca de (0.1.168): ventana normal en vez de MUI_RequestA, que espera dentro de la llamada y pararia la sesion de video */
	b_aboutok = 0;
	mw->AboutWin = MUI_NewObject(
	    MUIC_Window, MUIA_Window_Title, (ULONG) "Acerca de Moonlight-Amiga", MUIA_Window_PublicScreen, (ULONG)gui->PubScreen,
	    MUIA_Window_RootObject,
	    (ULONG)MUI_NewObject(
	        MUIC_Group, MUIA_Group_Child,
	        (ULONG)MUI_NewObject(MUIC_Group, MUIA_Frame, MUIV_Frame_Group, /* 0.1.299: el texto enmarcado */
	                             MUIA_Group_Child,
	                             (ULONG)MUI_NewObject(MUIC_Text, MUIA_Text_PreParse, (ULONG) "\33c", MUIA_Text_Contents,
	                                                  (ULONG) "\33bMoonlight-Amiga\33n\nVersion " ML_VERSION_STRING " (" ML_VERSION_DATE ")\n\n"
	                                                          "Direccion y testing: Anubis\nCodigo: Claude",
	                                                  TAG_DONE),
	                             TAG_DONE),
	        MUIA_Group_Child, (ULONG)make_button("_Aceptar", &b_aboutok), TAG_DONE),
	    TAG_DONE);
	/* Ventana del PIN (0.1.297, con contador y Cancelar en la 0.1.298): como el Acerca de, no bloquea; la abre y la cierra el programa */
	mw->NoticeText = MUI_NewObject(MUIC_Text, MUIA_Text_PreParse, (ULONG) "\33c", MUIA_Text_Contents, (ULONG) " ", TAG_DONE);
	mw->NoticeLine = MUI_NewObject(MUIC_Text, MUIA_Text_PreParse, (ULONG) "\33c", MUIA_Frame, MUIV_Frame_Text, MUIA_Text_Contents, (ULONG) " ", TAG_DONE);
	mw->NoticeWin = (mw->NoticeText && mw->NoticeLine && make_button(MLLoc_Str(MSG_UI_B_CANCEL), &b_noticecancel))
	                    ? MUI_NewObject(MUIC_Window, MUIA_Window_Title, (ULONG)MLLoc_Str(MSG_UI_PIN_TITLE), MUIA_Window_PublicScreen, (ULONG)gui->PubScreen,
	                                    MUIA_Window_LeftEdge, (ULONG)MUIV_Window_LeftEdge_Centered, MUIA_Window_TopEdge, (ULONG)MUIV_Window_TopEdge_Centered,
	                                    MUIA_Window_RootObject,
	                                    (ULONG)MUI_NewObject(MUIC_Group, MUIA_Group_Child,
	                                                         (ULONG)MUI_NewObject(MUIC_Group, MUIA_Frame, MUIV_Frame_Group, /* 0.1.299: el PIN enmarcado */
	                                                                              MUIA_Group_Child, (ULONG)mw->NoticeText, TAG_DONE),
	                                                         MUIA_Group_Child, (ULONG)mw->NoticeLine,
	                                                         MUIA_Group_Child, (ULONG)b_noticecancel, TAG_DONE),
	                                    TAG_DONE)
	                    : 0;
	/* Dependencias (0.1.300): la ventana existe desde el principio con un hueco; el informe se monta en cada comprobacion (swap_child) */
	mw->DepsContent = MUI_NewObject(MUIC_Group, TAG_DONE);
	mw->DepsHolder = MUI_NewObject(MUIC_Group, MUIA_Group_Child, (ULONG)mw->DepsContent, TAG_DONE);
	mw->DepsWin = mw->DepsHolder && mw->DepsContent
	                  ? MUI_NewObject(MUIC_Window, MUIA_Window_Title, (ULONG)MLLoc_Str(MSG_UI_DEPS_TITLE), MUIA_Window_PublicScreen, (ULONG)gui->PubScreen,
	                                  MUIA_Window_LeftEdge, (ULONG)MUIV_Window_LeftEdge_Centered, MUIA_Window_TopEdge, (ULONG)MUIV_Window_TopEdge_Centered,
	                                  MUIA_Window_Height, (ULONG)MUIV_Window_Height_Visible(60), MUIA_Window_RootObject, (ULONG)mw->DepsHolder, TAG_DONE)
	                  : 0;
	if (!mw->Win || !mw->EditWin || !mw->AboutWin || !b_aboutok || !mw->NoticeWin || !b_noticecancel || !mw->DepsWin || !mi_deps)
		return FALSE;
	mw->App = MUI_NewObject(MUIC_Application, MUIA_Application_Title, (ULONG) "Moonlight", MUIA_Application_Base,
	                        (ULONG) "MOONLIGHTGUI", /* 0.1.278: no "MOONLIGHT": MUI abre su propio puerto ARexx BASE.n y chocaba con el de rexx.c */ MUIA_Application_UseRexx, FALSE, /* 0.1.285: el puerto ARexx es del programa (rexx.c), no de MUI: uno solo y sobrevive al cambio de interfaz */
	                        MUIA_Application_Author, (ULONG) "Anubis",
	                        MUIA_Application_Version, (ULONG)ML_VERSTAG("mui.mlplug"), MUIA_Application_Description,
	                        (ULONG) "Cliente de streaming", MUIA_Application_Window, (ULONG)mw->Win, MUIA_Application_Window,
	                        (ULONG)mw->EditWin, MUIA_Application_Window, (ULONG)mw->AboutWin, MUIA_Application_Window, (ULONG)mw->NoticeWin, MUIA_Application_Window, (ULONG)mw->DepsWin, TAG_DONE);
	mw->NoticeBtn = b_noticecancel;                   /* 1.29: para cambiarle la etiqueta en un aviso informativo */
	if (!mw->App)
		return FALSE;

	/* Botones y cierre de ventana -> numero que devuelve MUIM_Application_NewInput */
	ML_DoMethod(mw->Win, MUIM_Notify, MUIA_Window_CloseRequest, TRUE, (ULONG)mw->App, 2, MUIM_Application_ReturnID, ID_CLOSE);
	/* 0.4.8 (API 1.34): MUI cierra y reabre las ventanas al iconizar y al cambiar las preferencias (MUI_Application.doc, MUIA_Application_Window); MUIA_Window_Open es
	 * [.SG] y se puede vigilar con MUIM_Notify (MUI_Window.doc, MUI_Notify.doc). Al pasar a TRUE se devuelve ID_SCREEN: el programa vuelve a mirar la pantalla
	 * (MLGA_ScreenName) y solo si cambio mueve el video en ventana. */
	ML_DoMethod(mw->Win, MUIM_Notify, MUIA_Window_Open, TRUE, (ULONG)mw->App, 2, MUIM_Application_ReturnID, ID_SCREEN);
	ML_DoMethod(mw->EditWin, MUIM_Notify, MUIA_Window_CloseRequest, TRUE, (ULONG)mw->App, 2, MUIM_Application_ReturnID,
	            ID_EDIT_CANCEL);
	ML_DoMethod(mw->AboutWin, MUIM_Notify, MUIA_Window_CloseRequest, TRUE, (ULONG)mw->App, 2, MUIM_Application_ReturnID, ID_ABOUT_OK);
	ML_DoMethod(b_aboutok, MUIM_Notify, MUIA_Pressed, FALSE, (ULONG)mw->App, 2, MUIM_Application_ReturnID, ID_ABOUT_OK);
	ML_DoMethod(mw->NoticeWin, MUIM_Notify, MUIA_Window_CloseRequest, TRUE, (ULONG)mw->App, 2, MUIM_Application_ReturnID, ID_NOTICE_CANCEL);
	ML_DoMethod(mw->DepsWin, MUIM_Notify, MUIA_Window_CloseRequest, TRUE, (ULONG)mw->App, 2, MUIM_Application_ReturnID, ID_DEPS_OK);
	ML_DoMethod(mi_deps, MUIM_Notify, MUIA_Menuitem_Trigger, MUIV_EveryTime, (ULONG)mw->App, 2, MUIM_Application_ReturnID, ID_DEPS);
	ML_DoMethod(b_noticecancel, MUIM_Notify, MUIA_Pressed, FALSE, (ULONG)mw->App, 2, MUIM_Application_ReturnID, ID_NOTICE_CANCEL);
	ML_DoMethod(b_find, MUIM_Notify, MUIA_Pressed, FALSE, (ULONG)mw->App, 2, MUIM_Application_ReturnID, ID_FIND);
	ML_DoMethod(b_add, MUIM_Notify, MUIA_Pressed, FALSE, (ULONG)mw->App, 2, MUIM_Application_ReturnID, ID_ADD);
	ML_DoMethod(b_remove, MUIM_Notify, MUIA_Pressed, FALSE, (ULONG)mw->App, 2, MUIM_Application_ReturnID, ID_REMOVE);
	ML_DoMethod(b_edit, MUIM_Notify, MUIA_Pressed, FALSE, (ULONG)mw->App, 2, MUIM_Application_ReturnID, ID_EDIT);
	ML_DoMethod(mw->Connect, MUIM_Notify, MUIA_Pressed, FALSE, (ULONG)mw->App, 2, MUIM_Application_ReturnID, ID_CONNECT);
	ML_DoMethod(b_pair, MUIM_Notify, MUIA_Pressed, FALSE, (ULONG)mw->App, 2, MUIM_Application_ReturnID, ID_PAIR);
	ML_DoMethod(b_refresh, MUIM_Notify, MUIA_Pressed, FALSE, (ULONG)mw->App, 2, MUIM_Application_ReturnID, ID_REFRESH);
	ML_DoMethod(b_closeapp, MUIM_Notify, MUIA_Pressed, FALSE, (ULONG)mw->App, 2, MUIM_Application_ReturnID, ID_CLOSEAPP);
	ML_DoMethod(b_prefs, MUIM_Notify, MUIA_Pressed, FALSE, (ULONG)mw->App, 2, MUIM_Application_ReturnID, ID_PREFS);
	ML_DoMethod(b_exit, MUIM_Notify, MUIA_Pressed, FALSE, (ULONG)mw->App, 2, MUIM_Application_ReturnID, ID_EXIT);
	if (b_quse && b_qsave)
	{
		ML_DoMethod(b_quse, MUIM_Notify, MUIA_Pressed, FALSE, (ULONG)mw->App, 2, MUIM_Application_ReturnID, ID_QUSE);
		ML_DoMethod(b_qsave, MUIM_Notify, MUIA_Pressed, FALSE, (ULONG)mw->App, 2, MUIM_Application_ReturnID, ID_QSAVE);
	}
	ML_DoMethod(mi_about, MUIM_Notify, MUIA_Menuitem_Trigger, MUIV_EveryTime, (ULONG)mw->App, 2, MUIM_Application_ReturnID, ID_ABOUT);
	ML_DoMethod(mi_quit, MUIM_Notify, MUIA_Menuitem_Trigger, MUIV_EveryTime, (ULONG)mw->App, 2, MUIM_Application_ReturnID, ID_EXIT);
	ML_DoMethod(b_stop, MUIM_Notify, MUIA_Pressed, FALSE, (ULONG)mw->App, 2, MUIM_Application_ReturnID, ID_STOP);
	ML_DoMethod(b_ok, MUIM_Notify, MUIA_Pressed, FALSE, (ULONG)mw->App, 2, MUIM_Application_ReturnID, ID_EDIT_OK);
	ML_DoMethod(b_cancel, MUIM_Notify, MUIA_Pressed, FALSE, (ULONG)mw->App, 2, MUIM_Application_ReturnID, ID_EDIT_CANCEL);
	if (b_art)
		ML_DoMethod(b_art, MUIM_Notify, MUIA_Pressed, FALSE, (ULONG)mw->App, 2, MUIM_Application_ReturnID, ID_ART);
	hook_app_cards(mw);
	hook_server_cards(mw);
	load_fields(mw, main);
	return TRUE;
}

/* Crea la ventana con los datos de @main y la abre (la primera vez, o tras MLG_MainClose). Devuelve ML_OK o un MLERR_*. */
static LONG open_window(struct MainWin *mw, struct MLGui *gui, const struct MLGuiMain *main)
{
	dispose_window(mw);
	if (!build_window(mw, gui, main))
	{
		dispose_window(mw);
		return MLERR_NOMEM;
	}
	ML_Set(mw->Win, MUIA_Window_Open, TRUE);
	if (!ML_Get(mw->Win, MUIA_Window_Open))
	{
		dispose_window(mw);
		return MLERR_NODEVICE; /* sin pantalla o sin memoria */
	}
	return ML_OK;
}

/* ---- Las tres funciones ---------------------------------------------------------------------------------- */

/* Pone el texto de estado en el bufer propio (MUI no lo copia). */
static void set_status_text(struct MainWin *mw, CONST_STRPTR text)
{
	copy_text((UBYTE *)mw->Status, STATUS_SIZE, (const char *)text);
	if (mw->StatusText)
		ML_Set(mw->StatusText, MUIA_Text_Contents, (ULONG)mw->Status);
}

/* Cierra del todo lo que quede de la ventana principal. */
void mui_main_close(struct MLGui *gui)
{
	if (!gui->Main)
		return;
	dispose_window(gui->Main);
	FreeVec(gui->Main);
	gui->Main = 0;
}

/* Rellena la estructura con lo que el usuario dejo y devuelve la accion. */
static LONG finish(struct MainWin *mw, struct MLGuiMain *main, LONG action)
{
	if (main->AppCount > 0 && mw->SelApp < main->AppCount)
		main->AppSel = mw->SelApp;
	if (mw->Quick && has_quick(main))
	{
		ULONG f;

		for (f = 0; f < quick_n(main); f++)
			if (mw->QCycle[f])
				main->QuickSel[f] = ML_Get(mw->QCycle[f], MUIA_Cycle_Active);
	}
	/* 0.4.11: ya leida la fila rapida, se deja en fantasma mientras corre una accion que no deshabilita el cuerpo */
	if (action == MLGX_Find || action == MLGX_Refresh || action == MLGX_Art || action == MLGX_Select)
		quick_set(mw, TRUE);
	denormalize(main);
	return action;
}

/* Acerca de: la ventana se abre y se cierra por notificacion (ID_ABOUT, ID_ABOUT_OK); version y fecha salen de version.h. */
static void about_open(const struct MainWin *mw, BOOL open)
{
	ML_Set(mw->AboutWin, MUIA_Window_Open, open ? TRUE : FALSE);
}

void mui_main_objects(struct MLGui *gui, APTR *app, APTR *win)
{
	struct MainWin *mw = gui ? gui->Main : 0;

	*app = mw ? (APTR)mw->App : 0;
	*win = mw && mw->App ? (APTR)mw->Win : 0;
}

/* 0.3.23: una suma de todo lo que la ventana ensena (FNV-1a sobre la estructura entera). Si el programa vuelve a llamar (el sondeo automatico, el
 * puerto ARexx) y no ha cambiado nada, la ventana abierta no se rehace: no parpadea ni pierde el desplazamiento. Con un cambio cualquiera la suma
 * difiere y se hace como siempre. */
static ULONG main_hash(const struct MLGuiMain *main)
{
	const UBYTE *p = (const UBYTE *)main;
	ULONG h = 2166136261UL, n = main->Size;

	while (n--)
		h = (h ^ *p++) * 16777619UL;
	return h;
}

LONG mui_main_run(struct MLGui *gui, struct MLGuiMain *main, const struct TagItem *tags)
{
	struct MainWin *mw = gui->Main;
	CONST_STRPTR status = (CONST_STRPTR)ml_tag_data(tags, MLGA_Status, 0);
	ULONG signals = 0;
	ULONG extra = ml_tag_data(tags, MLGA_ExtraSigMask, 0); /* 1.25: senales del programa (puerto ARexx) */
	LONG rc;
	BOOL wasBusy;

	if (main->Size < offsetof(struct MLGuiMain, ServerState)) /* el tamano de la API 1.5 a 1.14 tambien vale */
		return MLERR_BADPARAM;
	if (!mw)
	{
		mw = (struct MainWin *)AllocVec(sizeof(struct MainWin), MEMF_PUBLIC | MEMF_CLEAR);
		if (!mw)
			return MLERR_NOMEM;
		gui->Main = mw;
	}
	if (status)
		set_status_text(mw, status);
	wasBusy = mw->Busy;
	mw->Busy = FALSE; /* se vuelve a esperar al usuario: los controles se habilitan */
	if (mw->QuickOff && mw->App)
		quick_set(mw, FALSE); /* 0.4.11: acabo la accion (Buscar...): la fila rapida vuelve a poder tocarse */
	normalize(main);
	if (!mw->App)
	{
		rc = open_window(mw, gui, main);
		if (rc != ML_OK)
			return rc;
	}
	else if (!wasBusy && !mw->Session && mw->HashOk && main_hash(main) == mw->Hash)
	{
		/* 0.3.23: nada ha cambiado desde la ultima vez: la ventana se queda como esta */
	}
	else if (!refresh_window(mw, main)) /* 0.1.160: la ventana abierta se pone al dia, no se rehace */
		return MLERR_NOMEM;
	mw->Hash = main_hash(main);
	mw->HashOk = TRUE;
	{
		/* Accion que el programa pide nada mas abrir (buscar servidores con la ventana a la vista) */
		ULONG start = ml_tag_data(tags, MLGA_StartAction, 0);

		if (start != 0 && start != MLGX_Exit)
			return finish(mw, main, (LONG)start);
	}

	for (;;)
	{
		LONG id;

		if (mw->Pending)
		{
			id = mw->Pending; /* 0.3.24: un clic de durante una pasada */
			mw->Pending = 0;
		}
		else
			id = (LONG)ML_DoMethod(mw->App, MUIM_Application_NewInput, (ULONG)&signals);

		if (id >= ID_SRV && id < ID_SRV + (LONG)MLG_MAX_SERVERS)
		{
			/* otro bloque de servidor: el programa comprueba su estado (y, si esta emparejado, pide sus aplicaciones) */
			ULONG i = (ULONG)(id - ID_SRV);

			if (i < mw->SrvCount && i < main->ServerCount && i != main->ServerSel)
			{
				main->ServerSel = i;
				show_server_selection(mw, main);
				return finish(mw, main, MLGX_Select);
			}
			continue;
		}
		if (id >= ID_SRVOFF && id < ID_SRVOFF + (LONG)MLG_MAX_SERVERS)
		{
			/* un clic en el bloque ya elegido lo suelta: vuelve a marcarse (siempre hay un servidor elegido) */
			ULONG i = (ULONG)(id - ID_SRVOFF);

			if (i == main->ServerSel && i < mw->SrvCount)
				ML_Set(mw->SrvCards[i], MUIA_Selected, TRUE);
			continue;
		}
		if (id >= ID_CARD && id < ID_CARD + (LONG)MLG_MAX_APPS)
		{
			/* una ficha elegida: se sueltan las demas (el programa lo lee al volver) y cambia Iniciar/Reanudar */
			ULONG i = (ULONG)(id - ID_CARD), j;

			if (i < mw->CardCount)
			{
				mw->SelApp = i;
				for (j = 0; j < mw->CardCount; j++)
				{
					char text[96];

					if (j != i)
						ML_Set(mw->Cards[j], MUIA_Selected, FALSE);
					ML_Set(mw->Cards[j], MUIA_Background, j == i ? MUII_SelectedBack : MUII_ButtonBack);
					card_text(text, sizeof(text), main, j, j == i); /* en negrita solo la elegida (MUI copia el texto) */
					ML_Set(mw->Names[j], MUIA_Text_Contents, (ULONG)text);
				}
				ML_Set(mw->Connect, MUIA_Text_Contents, (ULONG)connect_label(mw, main));
			}
			continue;
		}
		if (id >= ID_CARDOFF && id < ID_CARDOFF + (LONG)MLG_MAX_APPS)
		{
			/* un clic en la ficha ya elegida la suelta: vuelve a marcarse (siempre hay una aplicacion elegida) */
			ULONG i = (ULONG)(id - ID_CARDOFF);

			if (i == mw->SelApp && i < mw->CardCount)
				ML_Set(mw->Cards[i], MUIA_Selected, TRUE);
			continue;
		}

		switch (id)
		{
		case ID_CLOSE:
		case ID_EXIT:
		case MUIV_Application_ReturnID_Quit:
			return finish(mw, main, MLGX_Exit);
		case ID_SCREEN:                              /* 1.34: fuera de la sesion no hay nada que seguir */
			continue;
		case ID_ABOUT:
			about_open(mw, TRUE);
			continue;
		case ID_ABOUT_OK:
			about_open(mw, FALSE);
			continue;
		case ID_DEPS:
			return finish(mw, main, MLGX_Deps);
		case ID_DEPS_OK:
			ML_Set(mw->DepsWin, MUIA_Window_Open, FALSE);
			continue;
		case ID_NOTICE_CANCEL:                       /* 1.29: un aviso informativo que sigue abierto (el motivo del fin de la sesion): se cierra */
			ML_Set(mw->NoticeWin, MUIA_Window_Open, FALSE);
			continue;
		case ID_QUSE:
			return finish(mw, main, MLGX_QuickUse);
		case ID_QSAVE:
			return finish(mw, main, MLGX_QuickSave);
		case ID_CONNECT:
			return finish(mw, main, MLGX_Connect);
		case ID_PAIR:
			return finish(mw, main, MLGX_Pair);
		case ID_REFRESH:
			return finish(mw, main, MLGX_Refresh);
		case ID_CLOSEAPP:
			return finish(mw, main, MLGX_CloseApp);
		case ID_PREFS:
			return finish(mw, main, MLGX_Prefs);
		case ID_FIND:
			return finish(mw, main, MLGX_Find);
		case ID_ART:
			return finish(mw, main, MLGX_Art);

		case ID_EDIT:
			load_fields(mw, main);
			ML_Set(mw->EditWin, MUIA_Window_Open, TRUE);
			break;
		case ID_EDIT_OK:
			store_fields(mw, main);
			if (!text_empty(main->Servers[main->ServerSel].Name) || !text_empty(main->Servers[main->ServerSel].Address))
			{
				ML_Set(mw->EditWin, MUIA_Window_Open, FALSE);
				if (!refresh_window(mw, main)) /* la lista ensena el nombre nuevo */
					return MLERR_NOMEM;
				return finish(mw, main, MLGX_Select); /* el programa guarda la lista y comprueba el servidor */
			}
			ML_Set(mw->EditWin, MUIA_Window_Open, FALSE);
			break;
		case ID_EDIT_CANCEL:
			ML_Set(mw->EditWin, MUIA_Window_Open, FALSE);
			break;
		case ID_ADD:
			if (main->ServerCount < MLG_MAX_SERVERS)
			{
				clear_bytes(&main->Servers[main->ServerCount], sizeof(struct MLGuiServer));
				clear_state(main, main->ServerCount);
				copy_text(main->Servers[main->ServerCount].Name, sizeof(main->Servers[0].Name), MLLoc_Str(MSG_UI_NEW_NAME));
				main->ServerSel = main->ServerCount++;
				if (!refresh_window(mw, main))
					return MLERR_NOMEM;
				load_fields(mw, main);
				ML_Set(mw->EditWin, MUIA_Window_Open, TRUE); /* para rellenar el servidor nuevo */
			}
			continue;
		case ID_REMOVE:
		{
			ULONG i;

			for (i = main->ServerSel; i + 1 < main->ServerCount; i++)
			{
				main->Servers[i] = main->Servers[i + 1];
				if (has_state(main))
				{
					main->ServerState[i] = main->ServerState[i + 1];
					main->ServerPaired[i] = main->ServerPaired[i + 1];
					main->ServerGame[i] = main->ServerGame[i + 1];
				}
			}
			if (main->ServerCount > 0)
				clear_state(main, main->ServerCount - 1);
			if (main->ServerCount > 0)
				main->ServerCount--;
			normalize(main); /* si no queda ninguno, una entrada en blanco */
			if (!refresh_window(mw, main))
				return MLERR_NOMEM;
			return finish(mw, main, MLGX_Select); /* el programa guarda la lista (si no, el servidor quitado volvia al arrancar) y comprueba el que queda elegido */
		}
		}
		if (signals)
		{
			signals = Wait(signals | SIGBREAKF_CTRL_C | extra);
			if (signals & SIGBREAKF_CTRL_C)
				return finish(mw, main, MLGX_Exit); /* Ctrl-C se toma como Salir */
			if (extra && (signals & extra))
				return finish(mw, main, MLGX_Signal); /* el programa atiende su senal (puerto ARexx) y vuelve */
		}
	}
}

/*
 * La ventana de dependencias (MLGA_Deps, 0.1.300). Arriba, fuera del desplazamiento, "Falta o falla" con lo que no esta bien (o "No falta nada");
 * debajo, un marco por categoria dentro de un Scrollgroup + Virtgroup, y Cerrar. El informe se COPIA aqui: los Text apuntan a estas cadenas,
 * que tienen que seguir vivas mientras la ventana lo este.
 */
static struct MLGuiDeps DepsCopy;

static void deps_row(Object *grp, const struct MLGuiDep *it)
{
	ML_DoMethod(grp, OM_ADDMEMBER, (ULONG)make_text((const char *)it->Name, FALSE));
	ML_DoMethod(grp, OM_ADDMEMBER, (ULONG)make_text((const char *)it->Value, FALSE));
	if (it->Note[0])
	{
		ML_DoMethod(grp, OM_ADDMEMBER, (ULONG)MUI_NewObject(MUIC_Rectangle, TAG_DONE));
		ML_DoMethod(grp, OM_ADDMEMBER, (ULONG)make_text((const char *)it->Note, FALSE));
	}
}

static Object *deps_frame(const char *title)
{
	if (title)
		return MUI_NewObject(MUIC_Group, MUIA_Group_Columns, 2, MUIA_Frame, MUIV_Frame_Group, MUIA_FrameTitle, (ULONG)title, TAG_DONE);
	return MUI_NewObject(MUIC_Group, MUIA_Group_Columns, 2, MUIA_Frame, MUIV_Frame_Group, TAG_DONE);
}

static Object *deps_build(struct MainWin *mw, Object **closeBtn)
{
	Object *top, *col, *virt, *scroll;
	ULONG g, i, nfail = 0;

	for (i = 0; i < DepsCopy.Count; i++)
		if (DepsCopy.Item[i].State == MLGD_Fail)
			nfail++;
	if (nfail)
	{
		top = deps_frame(MLLoc_Str(MSG_UI_DEPS_FAIL));
		if (!top)
			return 0;
		for (i = 0; i < DepsCopy.Count; i++)
			if (DepsCopy.Item[i].State == MLGD_Fail)
				deps_row(top, &DepsCopy.Item[i]);
	}
	else
		top = MUI_NewObject(MUIC_Group, MUIA_Frame, MUIV_Frame_Group, MUIA_Group_Child, (ULONG)make_text(MLLoc_Str(MSG_UI_DEPS_NONE), TRUE), TAG_DONE);
	col = deps_frame(0); /* 0.1.302: UNA cuadricula de 2 columnas para todo: los nombres comparten columna y los valores salen alineados */
	if (!top || !col)
		return 0;
	for (g = 0; g < DepsCopy.Groups && g < MLG_DEP_GROUPS; g++)
	{
		ULONG n = 0;

		for (i = 0; i < DepsCopy.Count; i++)
			if (DepsCopy.Item[i].Group == g)
				n++;
		if (!n)
			continue;
		/* el separador con el titulo de la categoria: una barra con titulo en la columna de nombres y una barra lisa en la de valores
		 * (MUIA_Rectangle_BarTitle V11 y MUIA_Rectangle_HBar V7, libraries/mui.h) */
		ML_DoMethod(col, OM_ADDMEMBER,
		            (ULONG)MUI_NewObject(MUIC_Rectangle, MUIA_Rectangle_HBar, TRUE, MUIA_Rectangle_BarTitle, (ULONG)DepsCopy.GroupTitle[g], TAG_DONE));
		ML_DoMethod(col, OM_ADDMEMBER, (ULONG)MUI_NewObject(MUIC_Rectangle, MUIA_Rectangle_HBar, TRUE, TAG_DONE));
		for (i = 0; i < DepsCopy.Count; i++)
			if (DepsCopy.Item[i].Group == g)
				deps_row(col, &DepsCopy.Item[i]);
	}
	virt = MUI_NewObject(MUIC_Virtgroup, MUIA_Group_Child, (ULONG)col, MUIA_Group_Child, (ULONG)MUI_MakeObject(MUIO_VSpace, 0), TAG_DONE);
	if (!virt)
		return 0;
	scroll = MUI_NewObject(MUIC_Scrollgroup, MUIA_Frame, MUIV_Frame_ReadList, MUIA_Scrollgroup_FreeHoriz, FALSE, MUIA_Scrollgroup_Contents, (ULONG)virt,
	                       TAG_DONE);
	if (!scroll || !make_button(MLLoc_Str(MSG_UI_B_CLOSE), closeBtn))
		return 0;
	(void)mw;
	return MUI_NewObject(MUIC_Group, MUIA_Group_Child, (ULONG)top, MUIA_Group_Child, (ULONG)scroll, MUIA_Group_Child, (ULONG)*closeBtn, TAG_DONE);
}

static void deps_show(struct MainWin *mw, const struct MLGuiDeps *rep)
{
	Object *neu, *btn = 0;

	if (rep->Size < sizeof(DepsCopy))
		return;
	ML_Set(mw->DepsWin, MUIA_Window_Open, FALSE);
	DepsCopy = *rep;
	neu = deps_build(mw, &btn);
	if (!neu || !swap_child(mw->DepsHolder, mw->DepsContent, neu))
		return;
	mw->DepsContent = neu;
	ML_DoMethod(btn, MUIM_Notify, MUIA_Pressed, FALSE, (ULONG)mw->App, 2, MUIM_Application_ReturnID, ID_DEPS_OK);
	ML_Set(mw->DepsWin, MUIA_Window_Open, TRUE);
}

/* La ventana del PIN (MLGA_Notice): un texto la abre con ese texto, "" la cierra. El texto se pone antes de abrir para que la ventana mida lo justo. */
/* Copia @src en @dst (de @size bytes) sin el '_' de la tecla rapida: la etiqueta se cambia con el boton ya creado y MUI no la reinterpreta. */
static void plain_label(char *dst, ULONG size, const char *src)
{
	ULONG i = 0;

	for (; *src && i + 1 < size; src++)
		if (*src != '_')
			dst[i++] = *src;
	dst[i] = 0;
}

/* @button != NULL (1.29): aviso INFORMATIVO: titulo de aviso, un solo boton con esa etiqueta y sin el contador; el boton y el cierre solo cierran la ventana. */
static void notice_show(struct MainWin *mw, const char *text, const char *button)
{
	ULONG i;

	if (text[0] == 0)
	{
		ML_Set(mw->NoticeWin, MUIA_Window_Open, FALSE);
		return;
	}
	ML_Set(mw->NoticeWin, MUIA_Window_Open, FALSE);
	for (i = 0; i + 1 < sizeof(mw->NoticeBuf) && text[i]; i++)
		mw->NoticeBuf[i] = text[i];
	mw->NoticeBuf[i] = 0;
	mw->NoticeInfo = button != NULL;
	if (button != NULL)
	{
		plain_label(mw->NoticeBtnBuf, sizeof(mw->NoticeBtnBuf), button);
		ML_Set(mw->NoticeBtn, MUIA_Text_Contents, (ULONG)mw->NoticeBtnBuf);
		mw->NoticeBtnSet = TRUE;
	}
	else if (mw->NoticeBtnSet)
	{
		plain_label(mw->NoticeBtnBuf, sizeof(mw->NoticeBtnBuf), MLLoc_Str(MSG_UI_B_CANCEL));   /* de vuelta al PIN: Cancelar */
		ML_Set(mw->NoticeBtn, MUIA_Text_Contents, (ULONG)mw->NoticeBtnBuf);
		mw->NoticeBtnSet = FALSE;
	}
	ML_Set(mw->NoticeLine, MUIA_ShowMe, button == NULL ? TRUE : FALSE);
	ML_Set(mw->NoticeWin, MUIA_Window_Title, (ULONG)MLLoc_Str(button != NULL ? MSG_UI_NOTICE_TITLE : MSG_UI_PIN_TITLE));
	ML_Set(mw->NoticeText, MUIA_Text_Contents, (ULONG)mw->NoticeBuf);
	ML_Set(mw->NoticeLine, MUIA_Text_Contents, (ULONG) " ");
	ML_Set(mw->NoticeWin, MUIA_Window_Open, TRUE);
}

/*
 * 0.4.7 (API 1.33, MLGA_ScreenName): el nombre de la pantalla publica @scr, o "" si no se encuentra. Solo con llamadas documentadas para aplicaciones
 * (NDK3.2 intuition.doc): NextPubScreen() da el nombre de la siguiente pantalla publica en el ciclo ("para que las ventanas visitantes puedan saltar
 * entre pantallas publicas") y LockPubScreen()/UnlockPubScreen() dan su puntero. Se da la vuelta al ciclo desde @scr hasta que el nombre devuelto
 * corresponde a @scr. El orden del ciclo no esta definido (autodoc), por eso solo se compara el puntero y la vuelta tiene un tope. Si una pantalla del
 * ciclo desaparece o esta en modo privado, LockPubScreen() falla y se devuelve "" (el programa abre entonces en la pantalla por omision).
 * LockPubScreenList() NO se usa: el autodoc dice que esta pensada solo para el Public Screen Manager. @buf lleva MLG_SCREENNAME bytes.
 */
static void screen_name(const struct Screen *scr, UBYTE *buf)
{
	UBYTE name[MLG_SCREENNAME]; /* MAXPUBSCREENNAME + 1: el autodoc de NextPubScreen exige ese tamano */
	const struct Screen *from = scr;
	struct Screen *s;
	ULONG n, i;

	buf[0] = 0;
	if (!scr)
		return;
	for (n = 0; n < 32; n++)
	{
		if (!NextPubScreen(from, (STRPTR)name))
			return;
		s = LockPubScreen((CONST_STRPTR)name);
		if (!s)
			return;
		UnlockPubScreen(0, s);
		if (s == scr)
		{
			for (i = 0; i + 1 < MLG_SCREENNAME && name[i]; i++)
				buf[i] = name[i];
			buf[i] = 0;
			return;
		}
		from = s;
	}
}

LONG mui_main_status(struct MLGui *gui, CONST_STRPTR text, const struct TagItem *tags)
{
	struct MainWin *mw = gui->Main;
	ULONG busy = ml_tag_data(tags, MLGA_Busy, 2); /* 2 = sin cambio */
	ULONG session = ml_tag_data(tags, MLGA_Session, 2);
	ULONG *maskp = (ULONG *)ml_tag_data(tags, MLGA_SigMaskPtr, 0);
	const char *notice = (const char *)ml_tag_data(tags, MLGA_Notice, 0); /* 1.26: el aviso del PIN; "" lo cierra */
	const char *nline = (const char *)ml_tag_data(tags, MLGA_NoticeLine, 0); /* 1.27: el contador de la ventana del PIN */
	const char *nbutton = (const char *)ml_tag_data(tags, MLGA_NoticeButton, 0); /* 1.29: aviso informativo (solo este boton) */
	const struct MLGuiDeps *deps = (const struct MLGuiDeps *)ml_tag_data(tags, MLGA_Deps, 0); /* 1.28: el informe de dependencias */
	struct MLGuiMain *rmain = (struct MLGuiMain *)ml_tag_data(tags, MLGA_Refresh, 0); /* 0.3.27: ponerse al dia con estos datos */
	ULONG signals = 0;
	UBYTE *sname = (UBYTE *)ml_tag_data(tags, MLGA_ScreenName, 0); /* 1.33: pantalla de la ventana principal, para abrir otras ventanas en ella */
	LONG rc = ML_OK;

	if (!mw || !mw->App)
		return MLERR_BADPARAM;
	if (sname) /* MUIA_Window_Screen (MUI_Window.doc, [ISG]): la pantalla de la ventana; NULL si esta cerrada */
		screen_name(mw->Win ? (struct Screen *)ML_Get(mw->Win, MUIA_Window_Screen) : 0, sname);
	if (sname && !text && busy == 2 && session == 2 && !notice && !nline && !nbutton && !deps && !rmain)
		return ML_OK; /* 1.33: solo se pedia la pantalla: no se atiende a MUI, para no tragarse un clic que el programa tiene que recibir */
	if (text)
		set_status_text(mw, text);
	if (notice && mw->NoticeWin)
		notice_show(mw, notice, nbutton);
	if (deps && mw->DepsWin)
		deps_show(mw, deps);
	if (nline && mw->NoticeLine)
		ML_Set(mw->NoticeLine, MUIA_Text_Contents, (ULONG)nline);
	if (rmain && rmain->Size >= offsetof(struct MLGuiMain, ServerState))
	{
		BOOL ws = mw->Session;

		normalize(rmain);
		(void)refresh_window(mw, rmain); /* deja Session en FALSE y habilita lo de la ventana */
		mw->Hash = main_hash(rmain);
		mw->HashOk = TRUE;
		denormalize(rmain);
		if (ws)
		{
			mw->Session = TRUE; /* seguia la sesion: se vuelve a dejar como en modo sesion */
			ML_Set(mw->StopBtn, MUIA_Disabled, FALSE);
			body_for_session(mw);
			set_bar_disabled(mw, TRUE);
		}
	}
	if (busy != 2)
	{
		mw->Busy = busy ? TRUE : FALSE;
		ML_Set(mw->Controls, MUIA_Disabled, mw->Busy);
		set_bar_disabled(mw, mw->Busy);
	}
	if (session != 2)
	{
		mw->Session = session ? TRUE : FALSE;
		ML_Set(mw->StopBtn, MUIA_Disabled, !mw->Session);
		if (mw->Session)
		{
			body_for_session(mw);
			set_bar_disabled(mw, TRUE);
		}
		else
			body_after_session(mw);
	}
	if (mw->Session)
	{
		/* modo sesion (1.18): se atiende todo lo pendiente y se devuelve MLGX_Stop si se pulso Desconectar */
		LONG id;
		int moved = 0; /* 1.34: la ventana se reabrio (ID_SCREEN); Desconectar tiene prioridad */

		while ((id = (LONG)ML_DoMethod(mw->App, MUIM_Application_NewInput, (ULONG)&signals)) != 0)
		{
			if (id == ID_ABOUT)
				about_open(mw, TRUE);
			else if (id == ID_ABOUT_OK)
				about_open(mw, FALSE);
			else if (id == ID_DEPS_OK)
				ML_Set(mw->DepsWin, MUIA_Window_Open, FALSE);
			else if (id == ID_SCREEN)
				moved = 1;
			else if (id == ID_NOTICE_CANCEL && mw->NoticeInfo)
				ML_Set(mw->NoticeWin, MUIA_Window_Open, FALSE);   /* 1.29: el aviso se cierra solo, sin tocar la sesion */
			else if ((id == ID_STOP || id == ID_EXIT) && rc == ML_OK)
			{
				/* Desconectar corta la sesion; Salir del menu la corta y ademas el programa termina (MLGX_StopExit) */
				rc = id == ID_EXIT ? MLGX_StopExit : MLGX_Stop;
				ML_Set(mw->StopBtn, MUIA_Disabled, TRUE);
				set_status_text(mw, (CONST_STRPTR) MLLoc_Str(MSG_UI_DISCONNECTING));
			}
		}
		if (moved && rc == ML_OK)
			rc = MLGX_ScreenChanged; /* 1.34: el programa mira MLGA_ScreenName y mueve el video si hace falta */
	}
	else
	{
		/* Una pasada: repintar y mover la ventana. Lo que el usuario pulse mientras tanto se descarta, salvo Cancelar en la ventana del PIN (0.1.298). */
		LONG id;

		while ((id = (LONG)ML_DoMethod(mw->App, MUIM_Application_NewInput, (ULONG)&signals)) != 0)
			if (id == ID_NOTICE_CANCEL)
			{
				if (mw->NoticeInfo)
					ML_Set(mw->NoticeWin, MUIA_Window_Open, FALSE);   /* 1.29: aviso informativo: solo se cierra */
				else
					rc = MLGX_Cancel;
			}
			else if (id == ID_DEPS_OK)
				ML_Set(mw->DepsWin, MUIA_Window_Open, FALSE);
			else if (id == ID_SCREEN)
			{
				/* 1.34: sin sesion no hay nada que seguir; no es un clic y no se guarda */
			}
			else if (!mw->Busy && !mw->Pending)
			{
				mw->Pending = id; /* 0.3.25: ya no se descarta: lo atiende MainRun al volver (con los controles deshabilitados no llegan clics) */
				if (rc == ML_OK)
					rc = MLGX_Pending; /* 0.3.26: el programa sabe que hay un clic esperando (cancela el sondeo en curso) */
			}
	}
	if (maskp)
		*maskp = signals;
	return rc;
}
