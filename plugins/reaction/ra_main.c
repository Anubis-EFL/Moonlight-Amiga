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
 * ra_main.c - la ventana principal de reaction.mlplug (API 1.5 a 1.19). Es el port a ReAction de mui_main.c: mismas funciones,
 * mismos textos y la misma distribucion, para que los dos sabores se parezcan lo mas posible (docs/REACTION.md).
 *
 *   izquierda   los servidores: una ficha de cuatro lineas por servidor (nombre, direccion:puerto, estado y si hay algo en marcha)
 *               y los botones Buscar, Anadir, Quitar y Editar
 *   derecha     la cabecera, tres vistas (page.gadget: las aplicaciones en fichas con barra de desplazamiento, "sin emparejar" con
 *               el boton Emparejar y "sin conexion") y los botones Actualizar, Cerrar app, Renovar caratulas e Iniciar/Reanudar
 *   arriba      la zona de preferencias rapidas (cinco selectores y Usar / Grabar), si el programa la da
 *   abajo       Preferencias, Desconectar y Salir, y la linea de estado
 *   aparte      las ventanas "Servidor" (Nombre, Direccion, Puerto) y "Acerca de Moonlight-Amiga"; menu Proyecto (Acerca de, Salir)
 *
 * Tres funciones, como en MUI:
 *
 *   ra_main_run     abre (o pone al dia) la ventana y espera a un boton de accion. Anadir, Quitar, Editar y elegir una aplicacion
 *                   se resuelven aqui dentro, sin volver al programa.
 *   ra_main_status  cambia el texto de estado y atiende una vez lo pendiente, sin esperar.
 *   ra_main_close   cierra y suelta todo.
 *
 * Diferencias con la ventana MUI (docs/REACTION.md apartado 9):
 *   - la caratula se estira a 72x96 sin conservar la proporcion;
 *   - el editor de preferencias (ra_editor.c) reparte los grupos con un desplegable en lugar de pestanas.
 *
 * Un grupo de ReAction se cambia con SetGadgetAttrs() (layout_gc.doc), con la ventana abierta o con NULL si esta cerrada.
 * Las ventanas comparten un solo puerto (WINDOW_SharedPort) y se atienden todas con WM_HANDLEINPUT.
 *
 * SIN COMPILAR NI PROBAR con vbcc ni en el Amiga (ver CHANGELOG.md).
 */
#include <stddef.h>

#include <exec/types.h>
#include <exec/memory.h>
#include <exec/ports.h>
#include <dos/dos.h>
#include <proto/exec.h>
#include <intuition/intuition.h>
#include <intuition/gadgetclass.h>
#include <intuition/imageclass.h>
#include <proto/intuition.h>
#include <graphics/text.h>
#include <libraries/gadtools.h>

#include <reaction/reaction.h>
#include <classes/window.h>
#include <gadgets/layout.h>
#include <gadgets/button.h>
#include <gadgets/chooser.h>
#include <gadgets/integer.h>
#include <gadgets/string.h>
#include <gadgets/virtual.h>
#include <images/label.h>
#include <images/bitmap.h>

#include <moonlight/version.h>

#include "ra_internal.h"

/* Numeros que devuelven los controles (GA_ID, 16 bits); los mismos nombres que en mui_main.c. */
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
	ID_FIND,
	ID_ART,
	ID_STOP,        /* Desconectar: solo con la sesion en marcha */
	ID_ABOUT,       /* menu Proyecto: Acerca de */
	ID_ABOUT_OK,    /* cerrar la ventana Acerca de */
	ID_QUSE,        /* preferencias rapidas: Usar */
	ID_QSAVE,       /* preferencias rapidas: Grabar */
	ID_EDIT_OK,     /* Aceptar en la ventana "Servidor" */
	ID_EDIT_CANCEL, /* Cancelar o cerrar la ventana "Servidor" */
	ID_DEPS,        /* menu Proyecto: Buscar dependencias (1.28, 0.1.300) */
	ID_DEPS_OK,     /* Cerrar en la ventana de dependencias */
	ID_NOTICE_CANCEL, /* Cancelar (o cerrar) la ventana del PIN (1.27, 0.1.298) */
	ID_EDIT_FIELD,  /* Intro en un campo de la ventana "Servidor": no hace nada */
	ID_RESIZE,      /* la ventana principal cambio de tamano: se rehace la rejilla de aplicaciones */
	ID_CARD = 100,                       /* ficha de aplicacion i: ID_CARD + i */
	ID_SRV = 200,                        /* ficha de servidor i: ID_SRV + i */
	ID_QSEL = 300                        /* selector de preferencias rapidas f: ID_QSEL + f */
};

#define DEFAULT_PORT 47989
#define CARD_COLUMNS 3     /* fichas por fila de la rejilla de aplicaciones antes de saber el ancho de la ventana */
#define CARD_COLUMNS_MAX 8
#define CARD_PITCH (CARD_W + 10) /* ancho que ocupa una ficha con su separacion */
#define GRID_MARGIN 8            /* lo que se resta al ancho visible de la rejilla */
#define MAX_CTL 24
#define CARD_NAME_WRAP 12  /* nombres de mas letras se parten en dos lineas si tienen un espacio */
#define STATUS_SIZE 160
#define HEAD_SIZE 200
#define SRV_NAME_SIZE 40
#define SRV_REST_SIZE 140
#define APP_NAME_SIZE 80
#define APP_MARK_SIZE 16
#define ART_W 72 /* tamano de la caratula en la ficha (3:4, como las de Sunshine) */
#define ART_H 96
#define CARD_W (ART_W + 28) /* tamano minimo de una ficha de aplicacion: caratula y tres lineas de texto */
#define CARD_H (ART_H + 48)
#define SRV_CARD_H 66 /* alto minimo de una ficha de servidor (cuatro lineas) */
#define SRV_PAD_W 24 /* lo que se suma al texto de la ficha de servidor: bordes del boton y un hueco, en pixeles */
#define SRV_MIN_W 240 /* tamano minimo de la lista de servidores y de la rejilla de aplicaciones, en pixeles */
#define SRV_MIN_H 150
#define APP_MIN_W 360
#define APP_MIN_H 200

/* Las tres vistas de la zona derecha (PAGE_Current). */
#define PAGE_APPS 0
#define PAGE_UNPAIRED 1
#define PAGE_OFFLINE 2

/* El menu Proyecto: Acerca de (item 0), Buscar dependencias (1), una barra (2) y Salir (3). Tiene que durar tanto como la ventana (WINDOW_NewMenu). */
static struct NewMenu ra_menu[] = {
    {NM_TITLE, 0 /* se pone en ra_menu_init() (0.1.251): el texto sale del catalogo, no vale en una tabla estatica */, 0, 0, 0, 0},
    {NM_ITEM, 0 /* Acerca de (0.3.35): se pone en ra_menu_init(); la ventana y su boton siguen en español */, (STRPTR) "?", 0, 0, 0},
    {NM_ITEM, 0 /* Buscar dependencias (0.1.300): se pone en ra_menu_init() */, 0, 0, 0, 0},
    {NM_ITEM, NM_BARLABEL, 0, 0, 0, 0},
    {NM_ITEM, 0 /* idem */, (STRPTR) "Q", 0, 0, 0},
    {NM_END, 0, 0, 0, 0, 0}};
#define MENU_ITEM_ABOUT 0
#define MENU_ITEM_DEPS 1
#define MENU_ITEM_QUIT 3

/* 0.1.251: los textos del menu en el idioma del usuario; antes de crear la ventana (el catalogo sigue abierto mientras viva el plugin). */
static void ra_menu_init(void)
{
	ra_menu[0].nm_Label = (STRPTR)MLLoc_Str(MSG_UI_PROJECT);
	ra_menu[1].nm_Label = (STRPTR)MLLoc_Str(MSG_UI_ABOUT_MENU);
	ra_menu[2].nm_Label = (STRPTR)MLLoc_Str(MSG_UI_DEPS_MENU);
	ra_menu[4].nm_Label = (STRPTR)MLLoc_Str(MSG_UI_QUIT);
}

/* La ventana y lo que cuelga de ella. Una por sabor abierto (gui->Main). */
struct MainWin
{
	struct MsgPort *Port; /* el puerto que comparten las tres ventanas */
	CONST_STRPTR PubName; /* la pantalla publica (para las caratulas) */
	Object *Win;          /* la ventana principal */
	Object *EditWin;      /* la ventana "Servidor" */
	Object *AboutWin;     /* la ventana "Acerca de" */
	Object *DepsWin;      /* la ventana de dependencias (MLGA_Deps, 0.1.300): se crea en cada comprobacion y se suelta al cerrarla */
	Object *NoticeWin;    /* la ventana del PIN al emparejar (MLGA_Notice, 0.1.297): se crea al abrirla y se suelta al cerrarla */
	char NoticeBuf[256];  /* su texto: tiene que durar tanto como la ventana */
	BOOL NoticeInfo;      /* 1.29: es un aviso informativo (MLGA_NoticeButton): un solo boton, sin contador, y el boton y el cierre solo la cierran */
	char NoticeBtnBuf[48]; /* la etiqueta de ese boton (ReAction no copia) */
	Object *NoticeLineBtn; /* el contador de la ventana del PIN (1.27) */
	char NoticeLineBuf[96]; /* su texto (ReAction no copia) */
	Object *Root;         /* el grupo raiz de la ventana principal */
	Object *Body;         /* el grupo del cuerpo (no se deshabilita: se deshabilita cada control) */
	Object *BarPrefs;     /* Preferencias y Salir tambien se deshabilitan */
	Object *BarExit;
	Object *StopBtn;      /* Desconectar: solo habilitado con la sesion en marcha */
	Object *AddBtn;       /* Anadir: se deshabilita con la lista llena */
	Object *Connect;      /* Iniciar o Reanudar */
	Object *Head;         /* la cabecera de la zona derecha */
	Object *StatusText;
	Object *Pages;        /* page.gadget con las tres vistas */
	Object *SrvHolder;    /* el grupo que contiene la lista de fichas de servidor (se cambia su hijo) */
	Object *SrvContent;
	Object *AppsHolder;   /* idem para las aplicaciones */
	Object *AppsContent;
	Object *Quick;        /* la zona de preferencias rapidas; 0 si el programa no la da */
	Object *QChoose[MLG_QUICK_FIELDS];
	Object *QUse, *QSave; /* 0.4.11: los botones Usar y Grabar de la fila rapida */
	BOOL QuickOff;        /* 0.4.11: la fila rapida esta deshabilitada porque corre una accion que no deshabilita el cuerpo (Buscar, Actualizar, caratulas, Seleccionar) */
	ULONG QCount[MLG_QUICK_FIELDS];
	UBYTE QText[MLG_QUICK_FIELDS][MLG_QUICK_MAX][MLG_QUICK_LABEL]; /* las etiquetas de los selectores (el selector guarda punteros) */
	STRPTR QPtr[MLG_QUICK_FIELDS][MLG_QUICK_MAX + 1];
	UBYTE QName[MLG_QUICK_FIELDS][MLG_QUICK_NAME + 2]; /* el nombre junto a cada selector (label.image no copia el texto) */
	Object *Name;         /* ventana "Servidor": campos */
	Object *Address;
	Object *PortField;
	Object *SrvCards[MLG_MAX_SERVERS];
	Object *Cards[MLG_MAX_APPS];
	/* Las etiquetas (label.image, con la caratula dentro) de las fichas: button.gadget NO suelta el GA_Image al destruirse (button_gc.doc,
	 * OM_DISPOSE: solo libera su pool), asi que las suelta el plugin con DisposeObject() tras soltar las fichas (0.1.215). */
	Object *SrvImgs[MLG_MAX_SERVERS];
	Object *AppImgs[MLG_MAX_APPS];
	ULONG SrvImgCount;
	ULONG AppImgCount;
	ULONG SrvCount;
	ULONG CardCount;
	ULONG SelApp; /* la aplicacion elegida */
	BOOL Session; /* modo sesion (MLGA_Session) */
	BOOL Busy;
	ULONG Hash;    /* main_hash() de lo que se ensena ahora (0.3.23) */
	BOOL HashOk;
	LONG Pending;  /* 0.3.24: el clic que llego durante una pasada (accion o sondeo en marcha); MainRun lo atiende al volver */
	BOOL AddFull;        /* la lista de servidores esta llena: Anadir se queda deshabilitado */
	ULONG Cols;          /* fichas por fila de la rejilla de aplicaciones */
	ULONG CurPage;       /* la vista de la derecha que se ve (PAGE_*) */
	Object *PairBtn;     /* Emparejar: vive en la vista "sin emparejar" */
	Object *Ctl[MAX_CTL]; /* botones y selectores que se deshabilitan mientras el programa trabaja o hay sesion */
	ULONG CtlCount;
	BOOL HavePos; /* hay una posicion guardada de la ventana anterior */
	LONG Left, Top;
	/* Los textos que ReAction no copia (GA_Text y LABEL_Text guardan el puntero): bufer propio y, para los que cambian con la
	 * ventana abierta, dos que se alternan (si el puntero no cambia, la clase puede no repintar). */
	char Status[2][STATUS_SIZE];
	char Headline[2][HEAD_SIZE];
	UBYTE StatusCur, HeadCur;
	char SrvName[MLG_MAX_SERVERS][SRV_NAME_SIZE]; /* ficha de servidor: primera linea (en negrita si es el elegido) */
	char SrvRest[MLG_MAX_SERVERS][SRV_REST_SIZE]; /* y las otras tres */
	char AppName[MLG_MAX_APPS][APP_NAME_SIZE];    /* ficha de aplicacion: nombre en dos lineas */
	char AppMark[MLG_MAX_APPS][APP_MARK_SIZE];    /* y la marca "EN MARCHA" */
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
static BOOL has_quick(const struct MLGuiMain *main)
{
	return main->Size >= offsetof(struct MLGuiMain, QuickLabel) + sizeof(main->QuickLabel);
}

/* Cuantos selectores da el programa (QuickUsed, 1.21), sin pasar del hueco reservado. */
static ULONG quick_n(const struct MLGuiMain *main)
{
	return main->QuickUsed < MLG_QUICK_FIELDS ? main->QuickUsed : MLG_QUICK_FIELDS;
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

/* El texto del boton principal: Reanudar si la aplicacion elegida es la que esta en marcha, si no Iniciar (cadenas fijas). */
static STRPTR connect_label(const struct MainWin *mw, const struct MLGuiMain *main)
{
	return (STRPTR)(app_running(main, mw->SelApp) ? MLLoc_Str(MSG_UI_RESUME) : MLLoc_Str(MSG_UI_START));
}

/* 0.3.35: el texto que da el ancho al boton de la cabecera, en el idioma del usuario (antes fijo en español). ReAction no copia: bufer estatico. */
static char *ra_head_domain(void)
{
	static char dom[96];

	dom[0] = 0;
	append_text(dom, sizeof(dom), MLLoc_Str(MSG_UI_SERVER));
	append_text(dom, sizeof(dom), MLLoc_Str(MSG_UI_APP_RUNNING));
	append_text(dom, sizeof(dom), MLLoc_Str(MSG_UI_APPS));
	return dom;
}

/* La cabecera de la zona derecha: el nombre del servidor y la aplicacion en curso, en el bufer que no esta en pantalla. */
static char *make_headline(struct MainWin *mw, const struct MLGuiMain *main)
{
	const struct MLGuiServer *s = &main->Servers[main->ServerSel];
	ULONG i, game = running_game(main);
	char *h;

	mw->HeadCur ^= 1;
	h = mw->Headline[mw->HeadCur];
	h[0] = 0;
	append_text(h, HEAD_SIZE, server_name(s));
	if (game != 0 && has_cards(main))
		for (i = 0; i < main->AppCount; i++)
			if (main->AppId[i] == game)
			{
				append_text(h, HEAD_SIZE, MLLoc_Str(MSG_UI_APP_RUNNING));
				append_text(h, HEAD_SIZE, (const char *)main->Apps[i]);
				break;
			}
	return h;
}

/* Pone el texto de estado en el bufer que no esta en pantalla y lo devuelve. */
static char *make_status(struct MainWin *mw, const char *text)
{
	mw->StatusCur ^= 1;
	copy_text((UBYTE *)mw->Status[mw->StatusCur], STATUS_SIZE, text);
	return mw->Status[mw->StatusCur];
}

#define NBSP "\240" /* espacio duro (Latin-1 160): una linea que solo lleva esto sigue midiendo una linea */
#define SRV_LINE_WIDTH 23 /* (0.1.212: 23 = "en linea, sin emparejar", la linea fija mas larga; antes 24) */

/* Rellena con espacios duros hasta @width caracteres la ultima linea de @dst (la que sigue al ultimo salto de linea). */
static void pad_last_line(char *dst, ULONG size, ULONG width)
{
	ULONG n = 0, start = 0, len;

	while (dst[n])
	{
		if (dst[n] == '\n')
			start = n + 1;
		n++;
	}
	len = n - start;
	while (len < width && n < size - 1)
	{
		dst[n++] = (char)0xA0;
		len++;
	}
	dst[n] = 0;
}

/*
 * Los textos de la ficha del servidor @i (cuatro lineas): la primera es el nombre (en negrita si es el elegido); la segunda,
 * "direccion:puerto"; la tercera, el estado ("sin conexion", "en linea, emparejado", "en linea, sin emparejar" o "sin comprobar" si
 * el programa no dio el estado) y la cuarta "en marcha" / "en reposo" (con una linea vacia de un espacio si no hay conexion, para
 * que las cuatro ocupen lo mismo).
 */
static void server_texts(struct MainWin *mw, const struct MLGuiMain *main, ULONG i)
{
	const struct MLGuiServer *sv = &main->Servers[i];
	char *name = mw->SrvName[i], *rest = mw->SrvRest[i];
	char num[12];
	ULONG state = has_state(main) ? main->ServerState[i] : MLGS_Unknown;
	ULONG paired = has_state(main) ? main->ServerPaired[i] : MLGP_Unknown;
	ULONG game = has_state(main) ? main->ServerGame[i] : 0;

	copy_text((UBYTE *)name, SRV_NAME_SIZE, server_name(sv));
	pad_last_line(name, SRV_NAME_SIZE - 1, SRV_LINE_WIDTH);
	append_text(name, SRV_NAME_SIZE, "\n");
	rest[0] = 0;
	if (!text_empty(sv->Address))
	{
		append_text(rest, SRV_REST_SIZE, (const char *)sv->Address);
		append_text(rest, SRV_REST_SIZE, ":");
		ml_ltoa(num, (LONG)(sv->Port ? sv->Port : DEFAULT_PORT));
		append_text(rest, SRV_REST_SIZE, num);
	}
	else
		append_text(rest, SRV_REST_SIZE, MLLoc_Str(MSG_UI_NOADDR));
	pad_last_line(rest, SRV_REST_SIZE - 1, SRV_LINE_WIDTH);
	append_text(rest, SRV_REST_SIZE, "\n");
	if (state == MLGS_Online)
	{
		append_text(rest, SRV_REST_SIZE, MLLoc_Str(MSG_UI_ONLINE));
		if (paired == MLGP_Yes)
			append_text(rest, SRV_REST_SIZE, MLLoc_Str(MSG_UI_PAIRED));
		else if (paired == MLGP_No)
			append_text(rest, SRV_REST_SIZE, MLLoc_Str(MSG_UI_UNPAIRED));
		pad_last_line(rest, SRV_REST_SIZE - 1, SRV_LINE_WIDTH);
		append_text(rest, SRV_REST_SIZE, "\n");
		append_text(rest, SRV_REST_SIZE, game != 0 ? MLLoc_Str(MSG_UI_RUNNING) : MLLoc_Str(MSG_UI_IDLE));
	}
	else
	{
		append_text(rest, SRV_REST_SIZE, state == MLGS_Offline ? MLLoc_Str(MSG_UI_OFFLINE) : MLLoc_Str(MSG_UI_UNCHECKED));
		pad_last_line(rest, SRV_REST_SIZE - 1, SRV_LINE_WIDTH);
		append_text(rest, SRV_REST_SIZE, "\n" NBSP);
	}
	pad_last_line(rest, SRV_REST_SIZE - 1, SRV_LINE_WIDTH);
}

/*
 * Los textos de la ficha de la aplicacion @i: el nombre en dos lineas (un nombre largo con espacios se parte por el espacio mas
 * cercano al centro; si no se parte, la segunda linea es de relleno) y, debajo, "EN MARCHA" si es la aplicacion en marcha (si no,
 * una linea de un espacio), para que todas las fichas midan lo mismo.
 */
static void app_texts(struct MainWin *mw, const struct MLGuiMain *main, ULONG i)
{
	const char *name = (const char *)main->Apps[i];
	char *dst = mw->AppName[i];
	ULONG len = 0, pos, best = 0, k;
	char one[2];

	while (name[len])
		len++;
	dst[0] = 0;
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
			append_text(dst, APP_NAME_SIZE, "\n");
		else
		{
			one[0] = name[pos];
			append_text(dst, APP_NAME_SIZE, one);
		}
	}
	if (best == 0)
		append_text(dst, APP_NAME_SIZE, "\n" NBSP);
	append_text(dst, APP_NAME_SIZE, "\n");
	copy_text((UBYTE *)mw->AppMark[i], APP_MARK_SIZE, app_running(main, i) ? MLLoc_Str(MSG_UI_RUNNING_CAP) : NBSP);
}

/* ---- Armar los objetos ---------------------------------------------------------------------------------- */

static struct Window *main_window(const struct MainWin *mw)
{
	return mw->Win ? (struct Window *)RA_Get(mw->Win, WINDOW_Window) : 0;
}

struct Window *ra_main_window(struct MLGui *gui)
{
	return gui && gui->Main ? main_window(gui->Main) : 0;
}

static void notice_close(struct MainWin *mw); /* 1.29: definida mas abajo, junto a notice_show */

static Object *make_button(ULONG id, const char *label)
{
	return RA_New(RA.Button, GA_ID, id, GA_RelVerify, TRUE, GA_Text, (ULONG)label, BUTTON_TextPadding, TRUE, TAG_DONE);
}

/* Un texto fijo como imagen (LAYOUT_AddImage / CHILD_Label); ReAction no copia @text: tiene que ser una cadena que no cambie. */
static Object *make_label(const char *text, ULONG justification)
{
	return RA_New(RA.Label, LABEL_Justification, justification, LABEL_Underscore, 1, LABEL_Text, (ULONG)text, TAG_DONE);
}

/* El relleno elastico entre dos botones: un grupo vacio. */
static Object *make_filler(void)
{
	return RA_New(RA.Layout, TAG_DONE);
}

/* Un grupo con una lista de etiquetas ya armada (los hijos de longitud variable se ponen asi, sin depender de OM_SET de LAYOUT_AddChild). */
static Object *new_layout_v(struct TagItem *tl)
{
	return (Object *)NewObjectA(RA.Layout, 0, tl);
}

/* Apunta una etiqueta en la lista y devuelve el indice siguiente. */
static ULONG tl_add(struct TagItem *tl, ULONG n, ULONG tag, ULONG data)
{
	tl[n].ti_Tag = tag;
	tl[n].ti_Data = data;
	return n + 1;
}

/*
 * Ancho de la lista de servidores: SRV_LINE_WIDTH caracteres de la fuente de la pantalla mas SRV_PAD_W (el texto va pegado a la
 * izquierda y solo queda el hueco necesario a la derecha). Sin pantalla, SRV_MIN_W.
 */
static ULONG srv_width(const struct MainWin *mw)
{
	struct Screen *scr = LockPubScreen((UBYTE *)mw->PubName);
	ULONG w = SRV_MIN_W;

	if (scr)
	{
		if (scr->RastPort.TxWidth > 0)
			w = (ULONG)scr->RastPort.TxWidth * SRV_LINE_WIDTH + SRV_PAD_W;
		UnlockPubScreen(0, scr);
	}
	return w;
}

/* Una ficha: UN SOLO BOTON que se queda hundido al elegirlo (GA_ToggleSelect) y lleva dentro la imagen de varias lineas. */
static Object *make_card(ULONG id, BOOL selected, Object *img)
{
	if (!img)
		return 0;
	return RA_New(RA.Button, GA_ID, id, GA_RelVerify, TRUE, GA_ToggleSelect, TRUE, GA_Selected, selected, GA_Image, (ULONG)img,
	              BUTTON_Justification, BCJ_LEFT, TAG_DONE);
}

/* La lista de servidores: las fichas en columna, pegadas arriba, en un virtual.gadget con barras de desplazamiento. */
static Object *make_servers_content(struct MainWin *mw, const struct MLGuiMain *main)
{
	struct TagItem tl[2 + 3 * MLG_MAX_SERVERS + 2 + 1];
	ULONG i, n = 0;
	Object *img, *card, *col;

	mw->SrvCount = 0;
	mw->SrvImgCount = 0;
	n = tl_add(tl, n, LAYOUT_Orientation, LAYOUT_ORIENT_VERT);
	for (i = 0; i < main->ServerCount; i++)
	{
		BOOL sel = i == main->ServerSel;

		server_texts(mw, main, i);
		img = RA_New(RA.Label, LABEL_Justification, LJ_LEFT, LABEL_Underscore, 1, LABEL_VerticalSpacing, 2, LABEL_SoftStyle, sel ? FSF_BOLD : FS_NORMAL, LABEL_Text,
		             (ULONG)mw->SrvName[i], LABEL_SoftStyle, FS_NORMAL, LABEL_Text, (ULONG)mw->SrvRest[i], TAG_DONE);
		if (img)
			mw->SrvImgs[mw->SrvImgCount++] = img;
		card = make_card(ID_SRV + i, sel, img);
		if (!card)
			return 0;
		mw->SrvCards[i] = card;
		mw->SrvCount = i + 1;
		n = tl_add(tl, n, LAYOUT_AddChild, (ULONG)card);
		n = tl_add(tl, n, CHILD_WeightedHeight, 0);
		n = tl_add(tl, n, CHILD_MinHeight, SRV_CARD_H);
	}
	n = tl_add(tl, n, LAYOUT_AddChild, (ULONG)make_filler());
	n = tl_add(tl, n, TAG_DONE, 0);
	col = new_layout_v(tl);
	if (!col)
		return 0;
	return RA_New(RA.Virtual, VIRTUALA_Contents, (ULONG)col, TAG_DONE);
}

/* La rejilla de aplicaciones: filas de CARD_COLUMNS fichas en un virtual.gadget con barras de desplazamiento. */
/* La caratula de la aplicacion @i, escalada a ART_W x ART_H (bitmap.image con IA_Scalable, V45); 0 si no hay PNG o no se pudo cargar. */
static Object *make_cover(struct Screen *scr, const struct MLGuiMain *main, ULONG i)
{
	if (!scr || !has_cards(main) || !main->AppThumb[i][0])
		return 0;
	return RA_New(RA.Bitmap, BITMAP_SourceFile, (ULONG)main->AppThumb[i], BITMAP_Screen, (ULONG)scr, IA_Scalable, TRUE, IA_Width, ART_W,
	              IA_Height, ART_H, TAG_DONE);
}

/* La rejilla de aplicaciones: filas de CARD_COLUMNS fichas (caratula y nombre) en un virtual.gadget con barras de desplazamiento. */
static Object *make_apps_content(struct MainWin *mw, const struct MLGuiMain *main)
{
	struct TagItem tl[2 + 3 * MLG_MAX_APPS + 2 + 1];
	struct TagItem rt[2 + 4 * CARD_COLUMNS_MAX + 2 + 1];
	ULONG rows, r, c, i, n = 0, k, cols = mw->Cols ? mw->Cols : CARD_COLUMNS;
	BOOL bold;
	Object *cell, *row, *col, *cover, *img;
	struct Screen *scr;

	mw->CardCount = 0;
	mw->AppImgCount = 0;
	if (main->AppCount == 0)
	{
		/* sin aplicaciones: un texto centrado */
		n = tl_add(tl, n, LAYOUT_Orientation, LAYOUT_ORIENT_VERT);
		n = tl_add(tl, n, LAYOUT_AddChild, (ULONG)make_filler());
		n = tl_add(tl, n, LAYOUT_AddImage, (ULONG)make_label(MLLoc_Str(MSG_UI_PRESS_REFRESH), LJ_CENTRE));
		n = tl_add(tl, n, LAYOUT_AddChild, (ULONG)make_filler());
		n = tl_add(tl, n, TAG_DONE, 0);
		return new_layout_v(tl);
	}
	scr = LockPubScreen((UBYTE *)mw->PubName);
	rows = (main->AppCount + cols - 1) / cols;
	n = tl_add(tl, n, LAYOUT_Orientation, LAYOUT_ORIENT_VERT);
	n = tl_add(tl, n, LAYOUT_SpaceOuter, TRUE);
	for (r = 0; r < rows; r++)
	{
		k = 0;
		k = tl_add(rt, k, LAYOUT_Orientation, LAYOUT_ORIENT_HORIZ);
		for (c = 0; c < cols; c++)
		{
			i = r * cols + c;
			if (i < main->AppCount)
			{
				app_texts(mw, main, i);
				bold = i == mw->SelApp;
				cover = make_cover(scr, main, i);
				if (cover) /* caratula arriba y, debajo, el nombre y la marca (un salto de linea las separa) */
					img = RA_New(RA.Label, LABEL_Justification, LJ_CENTRE, LABEL_Underscore, 1, LABEL_DisposeImage, TRUE, LABEL_Image, (ULONG)cover,
					             LABEL_Text, (ULONG) "\n", LABEL_SoftStyle, bold ? FSF_BOLD : FS_NORMAL, LABEL_Text, (ULONG)mw->AppName[i],
					             LABEL_SoftStyle, FS_NORMAL, LABEL_Text, (ULONG)mw->AppMark[i], TAG_DONE);
				else
					img = RA_New(RA.Label, LABEL_Justification, LJ_CENTRE, LABEL_Underscore, 1, LABEL_SoftStyle, bold ? FSF_BOLD : FS_NORMAL,
					             LABEL_Text, (ULONG)mw->AppName[i], LABEL_SoftStyle, FS_NORMAL, LABEL_Text, (ULONG)mw->AppMark[i], TAG_DONE);
				if (img)
					mw->AppImgs[mw->AppImgCount++] = img;
				cell = make_card(ID_CARD + i, i == mw->SelApp, img);
				if (!cell)
				{
					if (scr)
						UnlockPubScreen(0, scr);
					return 0;
				}
				mw->Cards[i] = cell;
				mw->CardCount = i + 1;
			}
			else
				cell = make_filler(); /* hueco de la ultima fila */
			k = tl_add(rt, k, LAYOUT_AddChild, (ULONG)cell);
			k = tl_add(rt, k, CHILD_MinWidth, CARD_W);
			k = tl_add(rt, k, CHILD_MinHeight, CARD_H);
			k = tl_add(rt, k, CHILD_WeightedWidth, 0);
		}
		k = tl_add(rt, k, LAYOUT_AddChild, (ULONG)make_filler()); /* el sobrante va a la derecha: las fichas no se estiran */
		k = tl_add(rt, k, TAG_DONE, 0);
		row = new_layout_v(rt);
		if (!row)
		{
			if (scr)
				UnlockPubScreen(0, scr);
			return 0;
		}
		n = tl_add(tl, n, LAYOUT_AddChild, (ULONG)row);
		n = tl_add(tl, n, CHILD_WeightedHeight, 0);
	}
	if (scr)
		UnlockPubScreen(0, scr);
	n = tl_add(tl, n, LAYOUT_AddChild, (ULONG)make_filler());
	n = tl_add(tl, n, TAG_DONE, 0);
	col = new_layout_v(tl);
	if (!col)
		return 0;
	return RA_New(RA.Virtual, VIRTUALA_Contents, (ULONG)col, TAG_DONE);
}

/*
 * Cambia el hijo de @holder por @neu (LAYOUT_ModifyChild + CHILD_ReplaceObject: layout_gc.doc; el hijo viejo se suelta y el nuevo
 * hereda sus tamanos minimos). Vale con la ventana abierta (@win) o cerrada (NULL). FALSE si falta @neu.
 */
static BOOL swap_child(Object *holder, Object *old, Object *neu, struct Window *win)
{
	if (!neu)
		return FALSE;
	RA_SetGV(holder, win, LAYOUT_ModifyChild, (ULONG)old, CHILD_ReplaceObject, (ULONG)neu, TAG_DONE);
	return TRUE;
}

/* Suelta @count etiquetas de ficha (con sus caratulas, LABEL_DisposeImage): solo despues de soltar las fichas que las usaban. */
static void dispose_imgs(Object **imgs, ULONG count)
{
	ULONG i;

	for (i = 0; i < count; i++)
		if (imgs[i])
			DisposeObject(imgs[i]);
}

/* Rehace SOLO la lista de fichas de servidor con los datos de @main (la ventana no se cierra). */
static BOOL replace_servers(struct MainWin *mw, const struct MLGuiMain *main)
{
	Object *old[MLG_MAX_SERVERS], *neu;
	ULONG oldn = mw->SrvImgCount, i;

	for (i = 0; i < oldn; i++)
		old[i] = mw->SrvImgs[i];
	neu = make_servers_content(mw, main);
	if (!swap_child(mw->SrvHolder, mw->SrvContent, neu, 0)) /* sin ventana: el RethinkLayout que sigue las coloca y las dibuja */
	{
		mw->SrvCount = 0; /* los punteros de SrvCards ya no valen: no se atiende ninguna ficha */
		mw->SrvImgCount = oldn; /* el contenido viejo sigue en la ventana con sus etiquetas */
		for (i = 0; i < oldn; i++)
			mw->SrvImgs[i] = old[i];
		return FALSE;
	}
	mw->SrvContent = neu;
	dispose_imgs(old, oldn); /* las fichas viejas ya se soltaron con el contenido viejo */
	return TRUE;
}

/* Idem para las fichas de las aplicaciones. */
static BOOL replace_apps(struct MainWin *mw, const struct MLGuiMain *main)
{
	Object *old[MLG_MAX_APPS], *neu;
	ULONG oldn = mw->AppImgCount, i;

	for (i = 0; i < oldn; i++)
		old[i] = mw->AppImgs[i];
	neu = make_apps_content(mw, main);
	if (!swap_child(mw->AppsHolder, mw->AppsContent, neu, 0))
	{
		mw->CardCount = 0;
		mw->AppImgCount = oldn;
		for (i = 0; i < oldn; i++)
			mw->AppImgs[i] = old[i];
		return FALSE;
	}
	mw->AppsContent = neu;
	dispose_imgs(old, oldn);
	return TRUE;
}

/* Apunta un control (boton o selector) para deshabilitarlo mientras el programa trabaja o hay sesion. */
static void ctl_add(struct MainWin *mw, Object *obj)
{
	if (obj && mw->CtlCount < MAX_CTL)
		mw->Ctl[mw->CtlCount++] = obj;
}

/*
 * 0.4.11: deshabilita (@dis) o habilita los selectores y los botones de la fila rapida (no su marco ni el resto del cuerpo). Con la ventana a NULL
 * si no se ven, como el resto de controles.
 */
static void quick_dis(struct MainWin *mw, struct Window *win, BOOL dis)
{
	ULONG f;

	if (!mw->Quick)
		return;
	for (f = 0; f < MLG_QUICK_FIELDS; f++)
		if (mw->QChoose[f])
			RA_SetG(mw->QChoose[f], win, GA_Disabled, dis);
	if (mw->QUse)
		RA_SetG(mw->QUse, win, GA_Disabled, dis);
	if (mw->QSave)
		RA_SetG(mw->QSave, win, GA_Disabled, dis);
}

/*
 * 0.4.11: mientras corre una accion que no deshabilita el cuerpo (Buscar, Actualizar, caratulas y Seleccionar, gui_main.c 0.3.23) la fila rapida se
 * queda deshabilitada, como en la sesion pero solo sus selectores y botones. Sin esto, un selector cambiado durante la accion se perdia al volver:
 * el programa rellena la fila desde sus preferencias y la ventana se refresca si cambio algo. Al volver (@off FALSE) queda como mande Busy/Session.
 */
static void quick_set(struct MainWin *mw, BOOL off)
{
	if (off && mw->Session)
		return; /* con sesion ya estan deshabilitados por apply_enabled() */
	mw->QuickOff = off;
	quick_dis(mw, main_window(mw), off || mw->Busy || mw->Session);
}

/*
 * Habilita o deshabilita todos los controles segun mw->Busy y mw->Session, uno a uno (el GA_Disabled del grupo no se nota en los
 * hijos): botones, selectores, fichas, Preferencias y Salir. Desconectar va aparte (solo vale con sesion). Anadir tambien se queda
 * deshabilitado con la lista llena.
 */
static void apply_enabled(struct MainWin *mw, BOOL fresh)
{
	struct Window *win = main_window(mw);
	BOOL dis = mw->Busy || mw->Session;
	ULONG j;

	/* Los controles de una vista oculta se cambian con la ventana a NULL: con ella ReAction los repinta en una posicion que no tienen
	 * (arriba a la izquierda de la ventana, dejando basura en el titulo). */
	for (j = 0; j < mw->CtlCount; j++)
		RA_SetG(mw->Ctl[j], mw->Ctl[j] == mw->PairBtn && mw->CurPage != PAGE_UNPAIRED ? 0 : win, GA_Disabled, dis);
	/* @fresh: las fichas se acaban de rehacer y aun no tienen sitio (falta el RethinkLayout): con la ventana a NULL no se repintan arriba a la izquierda */
	for (j = 0; j < mw->SrvCount; j++)
		RA_SetG(mw->SrvCards[j], fresh ? 0 : win, GA_Disabled, dis);
	for (j = 0; j < mw->CardCount; j++)
		RA_SetG(mw->Cards[j], fresh || mw->CurPage != PAGE_APPS ? 0 : win, GA_Disabled, dis);
	RA_SetG(mw->AddBtn, win, GA_Disabled, dis || mw->AddFull);
	RA_SetG(mw->BarPrefs, win, GA_Disabled, dis);
	RA_SetG(mw->BarExit, win, GA_Disabled, dis);
	if (mw->QuickOff)
		quick_dis(mw, win, TRUE); /* 0.4.11: la fila rapida sigue deshabilitada mientras dura la accion */
}

/*
 * Ajusta las columnas de la rejilla de aplicaciones al ancho visible que tiene ahora (VIRTUALA_VisibleX): las que
 * caben, entre 1 y CARD_COLUMNS_MAX. Si cambian, se rehacen las fichas. Con la ventana cerrada o la vista de aplicaciones oculta no hace nada.
 */
static void regrid(struct MainWin *mw, const struct MLGuiMain *main)
{
	struct Window *win = main_window(mw);
	LONG w, cols;

	if (!win || !mw->AppsHolder || main->AppCount == 0)
		return;
	w = (LONG)RA_Get(mw->AppsContent, VIRTUALA_VisibleX); /* el ancho visible del virtual.gadget (virtual_gc.doc) */
	if (w <= 0 && mw->AppsHolder)
		w = ((struct Gadget *)mw->AppsHolder)->Width;
	if (w <= GRID_MARGIN)
		return;
	cols = (w - GRID_MARGIN) / CARD_PITCH;
	if (cols < 1)
		cols = 1;
	if (cols > CARD_COLUMNS_MAX)
		cols = CARD_COLUMNS_MAX;
	if ((ULONG)cols == (mw->Cols ? mw->Cols : CARD_COLUMNS))
		return;
	mw->Cols = (ULONG)cols;
	if (replace_apps(mw, main))
	{
		apply_enabled(mw, TRUE);
		RA_Rethink(mw->AppsHolder, win); /* solo la zona de las aplicaciones: repartir toda la ventana en pleno cambio de tamano dejaba restos */
	}
}

/* Marca la ficha de servidor elegida y suelta las demas (el texto en negrita llega con el siguiente refresh_window). */
static void show_server_selection(struct MainWin *mw, const struct MLGuiMain *main)
{
	struct Window *win = main_window(mw);
	ULONG j;

	for (j = 0; j < mw->SrvCount; j++)
		RA_SetG(mw->SrvCards[j], win, GA_Selected, j == main->ServerSel);
}

/* Marca la ficha de aplicacion elegida y suelta las demas; cambia Iniciar / Reanudar. */
static void show_app_selection(struct MainWin *mw, const struct MLGuiMain *main)
{
	struct Window *win = main_window(mw);
	ULONG j;

	if (replace_apps(mw, main)) /* se rehacen las fichas: la elegida lleva el nombre en negrita */
	{
		apply_enabled(mw, TRUE);
		RA_Rethink(mw->Root, win);
	}
	else
		for (j = 0; j < mw->CardCount; j++)
			RA_SetG(mw->Cards[j], win, GA_Selected, j == mw->SelApp);
	RA_SetG(mw->Connect, win, GA_Text, (ULONG)connect_label(mw, main));
}

/* Pone el texto de estado (la ventana puede estar abierta o no). */
static void show_status(struct MainWin *mw, CONST_STRPTR text)
{
	char *s = make_status(mw, (const char *)text);

	if (mw->StatusText)
		RA_SetG(mw->StatusText, main_window(mw), GA_Text, (ULONG)s);
}

/* Pone la ventana al dia con @main sin cerrarla ni rehacerla. FALSE si falta memoria. */
static BOOL refresh_window(struct MainWin *mw, const struct MLGuiMain *main)
{
	struct Window *win = main_window(mw);
	BOOL ok;

	mw->SelApp = main->AppSel < main->AppCount ? main->AppSel : 0;
	RA_SetG(mw->Head, win, GA_Text, (ULONG)make_headline(mw, main));
	ok = replace_servers(mw, main);
	ok = replace_apps(mw, main) && ok;
	mw->CurPage = (ULONG)server_page(main);
	RA_SetG(mw->Pages, win, PAGE_Current, mw->CurPage);
	RA_SetG(mw->Connect, win, GA_Text, (ULONG)connect_label(mw, main));
	mw->AddFull = main->ServerCount >= MLG_MAX_SERVERS;
	if (mw->Quick && has_quick(main))
	{
		ULONG f;

		for (f = 0; f < quick_n(main); f++)
			if (mw->QChoose[f] && main->QuickSel[f] < mw->QCount[f])
				RA_SetG(mw->QChoose[f], win, CHOOSER_Active, main->QuickSel[f]);
	}
	mw->Session = FALSE; /* el programa vuelve a esperar al usuario: la sesion acabo */
	RA_SetG(mw->StopBtn, win, GA_Disabled, TRUE);
	apply_enabled(mw, TRUE);
	RA_Rethink(mw->Root, win);
	if (win)
		RefreshWindowFrame(win); /* repinta el marco y el titulo (tras el editor de preferencias quedaba un resto en la esquina) */
	return ok;
}

/* La zona de preferencias rapidas: un grupo con cinco selectores (resolucion, profundidad, fps, mando, audio) y los botones Usar y Grabar. */
static Object *make_quick(struct MainWin *mw, const struct MLGuiMain *main)
{
	struct TagItem tl[8 + MLG_QUICK_FIELDS * 6 + 10];
	ULONG f, i, n = 0;
	Object *b_use, *b_save;

	n = tl_add(tl, n, LAYOUT_Orientation, LAYOUT_ORIENT_HORIZ);
	n = tl_add(tl, n, LAYOUT_BevelStyle, BVS_GROUP);
	n = tl_add(tl, n, LAYOUT_Label, (ULONG) MLLoc_Str(MSG_UI_QUICK_TITLE));
	n = tl_add(tl, n, LAYOUT_SpaceOuter, TRUE);
	n = tl_add(tl, n, LAYOUT_VertAlignment, LALIGN_CENTER);
	for (f = 0; f < quick_n(main); f++)
	{
		ULONG cnt = main->QuickCount[f] < MLG_QUICK_MAX ? main->QuickCount[f] : MLG_QUICK_MAX;

		if (cnt == 0)
			cnt = 1;
		for (i = 0; i < cnt; i++)
		{
			copy_text(mw->QText[f][i], MLG_QUICK_LABEL, (const char *)main->QuickLabel[f][i]);
			mw->QPtr[f][i] = (STRPTR)mw->QText[f][i];
		}
		mw->QPtr[f][cnt] = 0;
		mw->QCount[f] = cnt;
		mw->QChoose[f] = RA_New(RA.Chooser, GA_ID, ID_QSEL + f, GA_RelVerify, TRUE, CHOOSER_PopUp, TRUE, CHOOSER_LabelArray,
		                        (ULONG)mw->QPtr[f], CHOOSER_Active, main->QuickSel[f] < cnt ? main->QuickSel[f] : 0, TAG_DONE);
		if (!mw->QChoose[f])
			return 0;
		ctl_add(mw, mw->QChoose[f]);
		copy_text(mw->QName[f] + (f ? 1 : 0), MLG_QUICK_NAME, (const char *)main->QuickName[f]);
		if (f)
			mw->QName[f][0] = ' '; /* un espacio de separacion con el selector anterior */
		n = tl_add(tl, n, LAYOUT_AddImage, (ULONG)make_label((const char *)mw->QName[f], LJ_LEFT)); /* el nombre a la izquierda del selector */
		n = tl_add(tl, n, CHILD_WeightedWidth, 0);
		n = tl_add(tl, n, CHILD_WeightedHeight, 0);
		n = tl_add(tl, n, LAYOUT_AddChild, (ULONG)mw->QChoose[f]); /* los selectores se reparten el ancho */
		n = tl_add(tl, n, CHILD_WeightedHeight, 0);
	}
	b_use = make_button(ID_QUSE, MLLoc_Str(MSG_UI_B_USE));
	b_save = make_button(ID_QSAVE, MLLoc_Str(MSG_UI_B_QSAVE));
	if (!b_use || !b_save)
		return 0;
	ctl_add(mw, b_use);
	ctl_add(mw, b_save);
	mw->QUse = b_use;
	mw->QSave = b_save;
	n = tl_add(tl, n, LAYOUT_AddChild, (ULONG)b_use);
	n = tl_add(tl, n, CHILD_WeightedWidth, 0);
	n = tl_add(tl, n, CHILD_WeightedHeight, 0);
	n = tl_add(tl, n, LAYOUT_AddChild, (ULONG)b_save);
	n = tl_add(tl, n, CHILD_WeightedWidth, 0);
	n = tl_add(tl, n, CHILD_WeightedHeight, 0);
	n = tl_add(tl, n, TAG_DONE, 0);
	return new_layout_v(tl);
}

/* Pasar datos entre la estructura y la ventana "Servidor". */
static void load_fields(struct MainWin *mw, const struct MLGuiMain *main)
{
	const struct MLGuiServer *s = &main->Servers[main->ServerSel];
	struct Window *win = mw->EditWin ? (struct Window *)RA_Get(mw->EditWin, WINDOW_Window) : 0;

	RA_SetG(mw->Name, win, STRINGA_TextVal, (ULONG)s->Name);
	RA_SetG(mw->Address, win, STRINGA_TextVal, (ULONG)s->Address);
	RA_SetG(mw->PortField, win, INTEGER_Number, s->Port ? s->Port : DEFAULT_PORT);
}

static void store_fields(struct MainWin *mw, struct MLGuiMain *main)
{
	struct MLGuiServer *s = &main->Servers[main->ServerSel];
	LONG port;

	copy_text(s->Name, sizeof(s->Name), (const char *)RA_Get(mw->Name, STRINGA_TextVal));
	copy_text(s->Address, sizeof(s->Address), (const char *)RA_Get(mw->Address, STRINGA_TextVal));
	port = (LONG)RA_Get(mw->PortField, INTEGER_Number);
	s->Port = (port > 0 && port < 65536) ? (ULONG)port : 0;
}

/* Las etiquetas comunes de las tres ventanas; @sizable pone el gadget de tamano. */
static Object *make_window(struct MainWin *mw, struct MLGui *gui, CONST_STRPTR title, Object *root, BOOL sizable, BOOL main_win)
{
	BOOL pos = main_win && mw->HavePos;

	ra_menu_init();
	return RA_New(RA.Window, WA_Title, (ULONG)title, WA_CloseGadget, TRUE, WA_DragBar, TRUE, WA_DepthGadget, TRUE, WA_SizeGadget, sizable,
	              WA_Activate, TRUE, WA_IDCMP, IDCMP_GADGETUP | IDCMP_CLOSEWINDOW | IDCMP_MENUPICK | IDCMP_VANILLAKEY | IDCMP_NEWSIZE,
	              gui->PubScreen ? WA_PubScreenName : TAG_IGNORE, (ULONG)gui->PubScreen, WA_PubScreenFallBack, TRUE,
	              WINDOW_SharedPort, (ULONG)mw->Port, pos ? WA_Left : WINDOW_Position, pos ? (ULONG)mw->Left : (ULONG)WPOS_CENTERSCREEN,
	              pos ? WA_Top : TAG_IGNORE, (ULONG)mw->Top, main_win ? WINDOW_NewMenu : TAG_IGNORE, (ULONG)ra_menu, WINDOW_ParentGroup,
	              (ULONG)root, TAG_DONE);
}

/* ---- Armar y soltar las ventanas -------------------------------------------------------------------------- */

/*
 * Crea las tres ventanas con los datos de @main. FALSE si algo no se pudo crear. Si falta memoria a medias, algun objeto suelto
 * puede perderse (solo con memoria agotada).
 */
static BOOL build_window(struct MainWin *mw, struct MLGui *gui, const struct MLGuiMain *main)
{
	Object *b_find, *b_add, *b_remove, *b_edit, *b_refresh, *b_closeapp, *b_pair, *b_art, *b_ok, *b_cancel, *b_aboutok;
	Object *srv_content, *apps_content, *left, *right, *srv_btns, *app_btns1, *app_btns2, *app_btns, *pages, *middle, *body, *bar, *root;
	Object *page_unpaired, *page_offline, *edit_form, *edit_btns, *edit_root, *about_root, *srv_holder, *apps_holder;
	struct TagItem tl[24];
	ULONG n;

	mw->SelApp = main->AppSel < main->AppCount ? main->AppSel : 0;
	mw->Port = CreateMsgPort();
	if (!mw->Port)
		return FALSE;

	/* las fichas de servidor y de aplicacion */
	srv_content = make_servers_content(mw, main);
	apps_content = make_apps_content(mw, main);
	if (!srv_content || !apps_content)
		return FALSE;
	mw->SrvContent = srv_content;
	mw->AppsContent = apps_content;
	srv_holder = RA_New(RA.Layout, LAYOUT_Orientation, LAYOUT_ORIENT_VERT, LAYOUT_BevelStyle, BVS_FIELD, LAYOUT_AddChild, (ULONG)srv_content, CHILD_MinWidth, srv_width(mw),
	                    CHILD_MinHeight, SRV_MIN_H, TAG_DONE);
	apps_holder = RA_New(RA.Layout, LAYOUT_Orientation, LAYOUT_ORIENT_VERT, LAYOUT_BevelStyle, BVS_FIELD, LAYOUT_AddChild, (ULONG)apps_content, CHILD_MinWidth, APP_MIN_W,
	                     CHILD_MinHeight, APP_MIN_H, TAG_DONE);
	if (!srv_holder || !apps_holder)
		return FALSE;
	mw->SrvHolder = srv_holder;
	mw->AppsHolder = apps_holder;

	/* botones y textos con nombre */
	b_find = make_button(ID_FIND, MLLoc_Str(MSG_UI_B_FIND));
	b_add = make_button(ID_ADD, MLLoc_Str(MSG_UI_B_ADD));
	b_remove = make_button(ID_REMOVE, MLLoc_Str(MSG_UI_B_REMOVE));
	b_edit = make_button(ID_EDIT, MLLoc_Str(MSG_UI_B_EDIT));
	b_refresh = make_button(ID_REFRESH, MLLoc_Str(MSG_UI_B_REFRESH));
	b_closeapp = make_button(ID_CLOSEAPP, MLLoc_Str(MSG_UI_B_CLOSEAPP));
	b_pair = make_button(ID_PAIR, MLLoc_Str(MSG_UI_B_PAIR));
	b_art = has_art(main) ? make_button(ID_ART, MLLoc_Str(MSG_UI_B_ART)) : make_filler();
	mw->Connect = make_button(ID_CONNECT, MLLoc_Str(MSG_UI_START));
	mw->BarPrefs = make_button(ID_PREFS, MLLoc_Str(MSG_UI_B_PREFS));
	mw->BarExit = make_button(ID_EXIT, MLLoc_Str(MSG_UI_B_EXIT));
	mw->StopBtn = RA_New(RA.Button, GA_ID, ID_STOP, GA_RelVerify, TRUE, GA_Text, (ULONG) MLLoc_Str(MSG_UI_B_STOP), BUTTON_TextPadding, TRUE, GA_Disabled, TRUE, TAG_DONE);
	mw->AddBtn = b_add;
	mw->Head = RA_New(RA.Button, GA_ReadOnly, TRUE, GA_Text, (ULONG)make_headline(mw, main), BUTTON_BevelStyle, BVS_NONE, BUTTON_Transparent,
	                  TRUE, BUTTON_Justification, BCJ_LEFT, BUTTON_TextPadding, TRUE, BUTTON_DomainString, (ULONG)ra_head_domain(), TAG_DONE);
	mw->StatusText = RA_New(RA.Button, GA_ReadOnly, TRUE, GA_Text, (ULONG)make_status(mw, mw->Status[mw->StatusCur]), BUTTON_BevelStyle, BVS_FIELD,
	                        BUTTON_Justification, BCJ_LEFT, BUTTON_DomainString, (ULONG) "Una linea de estado de longitud media para la ventana", TAG_DONE);
	if (!b_find || !b_add || !b_remove || !b_edit || !b_refresh || !b_closeapp || !b_pair || !b_art || !mw->Connect || !mw->BarPrefs ||
	    !mw->BarExit || !mw->StopBtn || !mw->Head || !mw->StatusText)
		return FALSE;
	mw->AddFull = main->ServerCount >= MLG_MAX_SERVERS;
	ctl_add(mw, b_find), ctl_add(mw, b_remove), ctl_add(mw, b_edit), ctl_add(mw, b_refresh), ctl_add(mw, b_closeapp), ctl_add(mw, b_pair);
	ctl_add(mw, b_art), ctl_add(mw, mw->Connect);

	/* izquierda: los servidores y sus cuatro botones (dos filas de dos) */
	srv_btns = RA_New(RA.Layout, LAYOUT_Orientation, LAYOUT_ORIENT_VERT, LAYOUT_EvenSize, TRUE, LAYOUT_AddChild,
	                  (ULONG)RA_New(RA.Layout, LAYOUT_Orientation, LAYOUT_ORIENT_HORIZ, LAYOUT_EvenSize, TRUE, LAYOUT_AddChild, (ULONG)b_find,
	                                LAYOUT_AddChild, (ULONG)b_add, TAG_DONE),
	                  LAYOUT_AddChild,
	                  (ULONG)RA_New(RA.Layout, LAYOUT_Orientation, LAYOUT_ORIENT_HORIZ, LAYOUT_EvenSize, TRUE, LAYOUT_AddChild, (ULONG)b_remove,
	                                LAYOUT_AddChild, (ULONG)b_edit, TAG_DONE),
	                  TAG_DONE);
	left = RA_New(RA.Layout, LAYOUT_Orientation, LAYOUT_ORIENT_VERT, LAYOUT_BevelStyle, BVS_GROUP, LAYOUT_Label, (ULONG) MLLoc_Str(MSG_UI_SERVERS),
	              LAYOUT_SpaceOuter, TRUE, LAYOUT_AddChild, (ULONG)srv_holder, LAYOUT_AddChild, (ULONG)srv_btns, CHILD_WeightedHeight, 0, TAG_DONE);

	/* derecha: las tres vistas */
	page_unpaired = RA_New(RA.Layout, LAYOUT_Orientation, LAYOUT_ORIENT_VERT, LAYOUT_AddChild, (ULONG)make_filler(), LAYOUT_AddImage,
	                       (ULONG)make_label(MLLoc_Str(MSG_UI_PAIR_THIS), LJ_CENTRE), LAYOUT_AddImage,
	                       (ULONG)make_label(MLLoc_Str(MSG_UI_PAIR_PIN), LJ_CENTRE),
	                       LAYOUT_AddChild,
	                       (ULONG)RA_New(RA.Layout, LAYOUT_Orientation, LAYOUT_ORIENT_HORIZ, LAYOUT_AddChild, (ULONG)make_filler(), LAYOUT_AddChild,
	                                     (ULONG)b_pair, CHILD_WeightedWidth, 0, LAYOUT_AddChild, (ULONG)make_filler(), TAG_DONE),
	                       CHILD_WeightedHeight, 0, LAYOUT_AddChild, (ULONG)make_filler(), TAG_DONE);
	page_offline = RA_New(RA.Layout, LAYOUT_Orientation, LAYOUT_ORIENT_VERT, LAYOUT_AddChild, (ULONG)make_filler(), LAYOUT_AddImage,
	                      (ULONG)make_label(MLLoc_Str(MSG_UI_OFFLINE_TITLE), LJ_CENTRE), LAYOUT_AddImage,
	                      (ULONG)make_label(MLLoc_Str(MSG_UI_OFFLINE_HELP),
	                                        LJ_CENTRE),
	                      LAYOUT_AddChild, (ULONG)make_filler(), TAG_DONE);
	if (!left || !page_unpaired || !page_offline)
		return FALSE;
	pages = RA_New(RA.Page, PAGE_Add, (ULONG)apps_holder, PAGE_Add, (ULONG)page_unpaired, PAGE_Add, (ULONG)page_offline, PAGE_Current,
	               (ULONG)server_page(main), TAG_DONE);
	if (!pages)
		return FALSE;
	mw->Pages = pages;
	mw->CurPage = (ULONG)server_page(main);
	mw->PairBtn = b_pair;
	app_btns1 = RA_New(RA.Layout, LAYOUT_Orientation, LAYOUT_ORIENT_HORIZ, LAYOUT_EvenSize, TRUE, LAYOUT_AddChild, (ULONG)b_refresh, LAYOUT_AddChild,
	                   (ULONG)b_closeapp, TAG_DONE);
	app_btns2 = RA_New(RA.Layout, LAYOUT_Orientation, LAYOUT_ORIENT_HORIZ, LAYOUT_EvenSize, TRUE, LAYOUT_AddChild, (ULONG)b_art, LAYOUT_AddChild,
	                   (ULONG)mw->Connect, TAG_DONE);
	app_btns = RA_New(RA.Layout, LAYOUT_Orientation, LAYOUT_ORIENT_VERT, LAYOUT_AddChild, (ULONG)app_btns1, LAYOUT_AddChild, (ULONG)app_btns2, TAG_DONE);
	right = RA_New(RA.Layout, LAYOUT_Orientation, LAYOUT_ORIENT_VERT, LAYOUT_BevelStyle, BVS_GROUP, LAYOUT_Label, (ULONG) MLLoc_Str(MSG_UI_APPS),
	               LAYOUT_SpaceOuter, TRUE, LAYOUT_AddChild, (ULONG)mw->Head, CHILD_WeightedHeight, 0, LAYOUT_AddChild, (ULONG)pages, LAYOUT_AddChild,
	               (ULONG)app_btns, CHILD_WeightedHeight, 0, TAG_DONE);
	if (!app_btns1 || !app_btns2 || !app_btns || !right)
		return FALSE;

	/* la fila central (servidores al minimo) y, encima, las preferencias rapidas */
	middle = RA_New(RA.Layout, LAYOUT_Orientation, LAYOUT_ORIENT_HORIZ, LAYOUT_AddChild, (ULONG)left, CHILD_WeightedWidth, 0,
	                LAYOUT_AddChild, (ULONG)right, TAG_DONE); /* sin barra de reparto: servidores al minimo, como en MUI */
	n = 0;
	n = tl_add(tl, n, LAYOUT_Orientation, LAYOUT_ORIENT_VERT);
	if (has_quick(main) && main->QuickOn)
	{
		mw->Quick = make_quick(mw, main);
		if (!mw->Quick)
			return FALSE;
		n = tl_add(tl, n, LAYOUT_AddChild, (ULONG)mw->Quick);
		n = tl_add(tl, n, CHILD_WeightedHeight, 0);
	}
	n = tl_add(tl, n, LAYOUT_AddChild, (ULONG)middle);
	n = tl_add(tl, n, TAG_DONE, 0);
	body = new_layout_v(tl);
	if (!middle || !body)
		return FALSE;
	mw->Body = body;

	/* abajo: Preferencias a la izquierda; Desconectar y Salir a la derecha; y, sola, la linea de estado */
	bar = RA_New(RA.Layout, LAYOUT_Orientation, LAYOUT_ORIENT_HORIZ, LAYOUT_AddChild, (ULONG)mw->BarPrefs, CHILD_WeightedWidth, 0, LAYOUT_AddChild,
	             (ULONG)make_filler(), LAYOUT_AddChild, (ULONG)mw->StopBtn, CHILD_WeightedWidth, 0, LAYOUT_AddChild, (ULONG)mw->BarExit,
	             CHILD_WeightedWidth, 0, TAG_DONE);
	root = RA_New(RA.Layout, LAYOUT_Orientation, LAYOUT_ORIENT_VERT, LAYOUT_SpaceOuter, TRUE, LAYOUT_AddChild, (ULONG)body, LAYOUT_AddChild, (ULONG)bar,
	              CHILD_WeightedHeight, 0, LAYOUT_AddChild, (ULONG)mw->StatusText, CHILD_WeightedHeight, 0, TAG_DONE);
	if (!bar || !root)
		return FALSE;
	mw->Root = root;

	/* la ventana "Servidor": Nombre, Direccion y Puerto de Anadir y Editar */
	mw->Name = RA_New(RA.String, GA_ID, ID_EDIT_FIELD, GA_RelVerify, TRUE, GA_TabCycle, TRUE, STRINGA_MaxChars, sizeof(main->Servers[0].Name),
	                  STRINGA_MinVisible, 24, TAG_DONE);
	mw->Address = RA_New(RA.String, GA_ID, ID_EDIT_FIELD, GA_RelVerify, TRUE, GA_TabCycle, TRUE, STRINGA_MaxChars, sizeof(main->Servers[0].Address),
	                     STRINGA_MinVisible, 24, TAG_DONE);
	mw->PortField = RA_New(RA.Integer, GA_ID, ID_EDIT_FIELD, GA_RelVerify, TRUE, GA_TabCycle, TRUE, INTEGER_MaxChars, 5, INTEGER_Minimum, 1,
	                       INTEGER_Maximum, 65535, INTEGER_Number, DEFAULT_PORT, INTEGER_MinVisible, 6, TAG_DONE);
	b_ok = make_button(ID_EDIT_OK, MLLoc_Str(MSG_UI_B_OK));
	b_cancel = make_button(ID_EDIT_CANCEL, MLLoc_Str(MSG_UI_B_CANCEL));
	if (!mw->Name || !mw->Address || !mw->PortField || !b_ok || !b_cancel)
		return FALSE;
	edit_form = RA_New(RA.Layout, LAYOUT_Orientation, LAYOUT_ORIENT_VERT, LAYOUT_AddChild, (ULONG)mw->Name, CHILD_Label,
	                   (ULONG)make_label(MLLoc_Str(MSG_UI_L_NAME), LJ_LEFT), LAYOUT_AddChild, (ULONG)mw->Address, CHILD_Label,
	                   (ULONG)make_label(MLLoc_Str(MSG_UI_L_ADDR), LJ_LEFT), LAYOUT_AddChild, (ULONG)mw->PortField, CHILD_Label,
	                   (ULONG)make_label(MLLoc_Str(MSG_UI_L_PORT), LJ_LEFT), TAG_DONE);
	edit_btns = RA_New(RA.Layout, LAYOUT_Orientation, LAYOUT_ORIENT_HORIZ, LAYOUT_AddChild, (ULONG)b_ok, LAYOUT_AddChild, (ULONG)make_filler(),
	                   LAYOUT_AddChild, (ULONG)b_cancel, TAG_DONE);
	edit_root = RA_New(RA.Layout, LAYOUT_Orientation, LAYOUT_ORIENT_VERT, LAYOUT_SpaceOuter, TRUE, LAYOUT_AddChild, (ULONG)edit_form,
	                   LAYOUT_AddChild, (ULONG)edit_btns, CHILD_WeightedHeight, 0, TAG_DONE);
	if (!edit_form || !edit_btns || !edit_root)
		return FALSE;

	/* Acerca de: ventana normal, sin bloquear (asi tambien sale durante la sesion) */
	b_aboutok = make_button(ID_ABOUT_OK, "_Aceptar");
	about_root = RA_New(RA.Layout, LAYOUT_Orientation, LAYOUT_ORIENT_VERT, LAYOUT_SpaceOuter, TRUE, LAYOUT_AddChild,
	                    (ULONG)RA_New(RA.Layout, LAYOUT_Orientation, LAYOUT_ORIENT_VERT, LAYOUT_BevelStyle, BVS_GROUP, /* 0.1.299: el texto enmarcado */
	                                  LAYOUT_SpaceOuter, TRUE, LAYOUT_AddImage,
	                                  (ULONG)RA_New(RA.Label, LABEL_Justification, LJ_CENTRE, LABEL_Underscore, 1, LABEL_SoftStyle, FSF_BOLD, LABEL_Text,
	                                                (ULONG) "Moonlight-Amiga\n", LABEL_SoftStyle, FS_NORMAL, LABEL_Text,
	                                                (ULONG) "Version " ML_VERSION_STRING " (" ML_VERSION_DATE ")\n\nDireccion y testing: Anubis\nCodigo: Claude",
	                                                TAG_DONE),
	                                  TAG_DONE),
	                    LAYOUT_AddChild, (ULONG)b_aboutok, CHILD_WeightedHeight, 0, TAG_DONE);
	if (!b_aboutok || !about_root)
		return FALSE;

	mw->Win = make_window(mw, gui, gui->Title, root, TRUE, TRUE);
	mw->EditWin = make_window(mw, gui, (CONST_STRPTR) MLLoc_Str(MSG_UI_SERVER), edit_root, FALSE, FALSE);
	mw->AboutWin = make_window(mw, gui, (CONST_STRPTR) "Acerca de Moonlight-Amiga", about_root, FALSE, FALSE);
	if (!mw->Win || !mw->EditWin || !mw->AboutWin)
		return FALSE;
	load_fields(mw, main);
	apply_enabled(mw, FALSE);
	return TRUE;
}

/* Cierra y suelta las ventanas (con ellas, sus grupos y controles), guardando antes la posicion de la ventana principal. */
static void dispose_window(struct MainWin *mw)
{
	if (mw->Win && RA_Get(mw->Win, WINDOW_Window))
	{
		mw->Left = (LONG)RA_Get(mw->Win, WA_Left);
		mw->Top = (LONG)RA_Get(mw->Win, WA_Top);
		mw->HavePos = TRUE;
	}
	if (mw->DepsWin)
	{
		RA_DoMethod(mw->DepsWin, WM_CLOSE, 0);
		DisposeObject(mw->DepsWin);
		mw->DepsWin = 0;
	}
	if (mw->NoticeWin)
	{
		RA_DoMethod(mw->NoticeWin, WM_CLOSE, 0);
		DisposeObject(mw->NoticeWin);
		mw->NoticeWin = 0;
		mw->NoticeLineBtn = 0;
	}
	if (mw->AboutWin)
	{
		RA_DoMethod(mw->AboutWin, WM_CLOSE, 0);
		DisposeObject(mw->AboutWin);
	}
	if (mw->EditWin)
	{
		RA_DoMethod(mw->EditWin, WM_CLOSE, 0);
		DisposeObject(mw->EditWin);
	}
	if (mw->Win)
	{
		RA_DoMethod(mw->Win, WM_CLOSE, 0);
		DisposeObject(mw->Win);
	}
	dispose_imgs(mw->SrvImgs, mw->SrvImgCount); /* con la ventana y sus botones ya soltados */
	dispose_imgs(mw->AppImgs, mw->AppImgCount);
	mw->SrvImgCount = mw->AppImgCount = 0;
	if (mw->Port)
		DeleteMsgPort(mw->Port);
	mw->Win = mw->EditWin = mw->AboutWin = mw->NoticeWin = mw->DepsWin = 0;
	mw->Port = 0;
	mw->Root = mw->Body = mw->BarPrefs = mw->BarExit = mw->StopBtn = mw->AddBtn = mw->Connect = mw->Head = mw->StatusText = mw->Pages = 0;
	mw->PairBtn = 0;
	mw->QUse = mw->QSave = 0;
	mw->QuickOff = FALSE;
	mw->SrvHolder = mw->SrvContent = mw->AppsHolder = mw->AppsContent = mw->Quick = mw->Name = mw->Address = mw->PortField = 0;
	mw->CardCount = 0;
	mw->SrvCount = 0;
	mw->CtlCount = 0;
	clear_bytes(mw->QChoose, sizeof(mw->QChoose));
}

/* Crea las ventanas con los datos de @main y abre la principal (la primera vez, o tras MLG_MainClose). Devuelve ML_OK o un MLERR_*. */
static LONG open_window(struct MainWin *mw, struct MLGui *gui, const struct MLGuiMain *main)
{
	dispose_window(mw);
	if (!build_window(mw, gui, main))
	{
		dispose_window(mw);
		return MLERR_NOMEM;
	}
	if (!RA_DoMethod(mw->Win, WM_OPEN, 0))
	{
		dispose_window(mw);
		return MLERR_NODEVICE; /* sin pantalla o sin memoria */
	}
	return ML_OK;
}

/* ---- Los eventos -------------------------------------------------------------------------------------------- */

/*
 * Atiende lo que haya en el puerto compartido y devuelve el primer evento que importa como un numero ID_* (o el GA_ID del control),
 * o 0 si no queda nada. Lo que sobre se atiende en la llamada siguiente.
 */
static LONG next_event(struct MainWin *mw)
{
	ULONG w;

	for (w = 0; w < 5; w++)
	{
		Object *obj = w == 0 ? mw->Win : (w == 1 ? mw->EditWin : (w == 2 ? mw->AboutWin : (w == 3 ? mw->NoticeWin : mw->DepsWin)));

		if (!obj || !RA_Get(obj, WINDOW_Window)) /* las cerradas no tienen mensajes */
			continue;
		for (;;)
		{
			UWORD code = 0;
			ULONG r = RA_DoMethod(obj, WM_HANDLEINPUT, (ULONG)&code);

			if (r == WMHI_LASTMSG)
				break;
			if (r == WMHI_IGNORE)
				continue;
			switch (r & WMHI_CLASSMASK)
			{
			case WMHI_CLOSEWINDOW:
				if (w == 3) /* cerrar la ventana del PIN = cancelar el emparejamiento (0.1.298) */
					return ID_NOTICE_CANCEL;
				if (w == 4)
					return ID_DEPS_OK;
				return w == 0 ? ID_CLOSE : (w == 1 ? ID_EDIT_CANCEL : ID_ABOUT_OK);
			case WMHI_NEWSIZE:
				if (w == 0)
					return ID_RESIZE;
				break;
			case WMHI_GADGETUP:
				if ((r & WMHI_GADGETMASK) != 0)
					return (LONG)(r & WMHI_GADGETMASK);
				break;
			case WMHI_MENUPICK:
			{
				ULONG m = r & WMHI_MENUMASK;

				if (m != MENUNULL && MENUNUM(m) == 0)
				{
					if (ITEMNUM(m) == MENU_ITEM_ABOUT)
						return ID_ABOUT;
					if (ITEMNUM(m) == MENU_ITEM_DEPS)
						return ID_DEPS;
					if (ITEMNUM(m) == MENU_ITEM_QUIT)
						return ID_EXIT;
				}
				break;
			}
			default:
				break;
			}
		}
	}
	return 0;
}

/* Las senales que hay que esperar para las tres ventanas (el puerto compartido). */
static ULONG window_signals(const struct MainWin *mw)
{
	return mw->Port ? (1UL << mw->Port->mp_SigBit) : 0;
}

/* La ventana principal abierta (una sola por programa): el editor de preferencias, que es otra instancia del plugin, la mantiene al dia. */
static struct MainWin *ActiveMain;

/* Las senales de la ventana principal, o 0 si no hay. */
ULONG ra_main_signals(void)
{
	return ActiveMain && ActiveMain->Win ? window_signals(ActiveMain) : 0;
}

/* Atiende lo pendiente de la ventana principal sin hacer nada con ello: asi se repinta (y se coloca) mientras el editor tiene el control. */
void ra_main_pump(void)
{
	if (ActiveMain && ActiveMain->Win)
		while (next_event(ActiveMain) != 0)
			;
}

/* Cierra del todo lo que quede de la ventana principal. */
void ra_main_close(struct MLGui *gui)
{
	if (!gui->Main)
		return;
	if (ActiveMain == gui->Main)
		ActiveMain = 0;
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
			if (mw->QChoose[f])
				main->QuickSel[f] = RA_Get(mw->QChoose[f], CHOOSER_Active);
	}
	/* 0.4.11: ya leida la fila rapida, se deja deshabilitada mientras corre una accion que no deshabilita el cuerpo */
	if (action == MLGX_Find || action == MLGX_Refresh || action == MLGX_Art || action == MLGX_Select)
		quick_set(mw, TRUE);
	denormalize(main);
	return action;
}

static void deps_close(struct MainWin *mw); /* abajo, con el resto de la ventana de dependencias (0.1.300) */

/* Acerca de: la ventana se abre y se cierra (ID_ABOUT, ID_ABOUT_OK); version y fecha salen de version.h. */
static void about_open(struct MainWin *mw, BOOL open)
{
	if (open)
		RA_DoMethod(mw->AboutWin, WM_OPEN, 0);
	else
		RA_DoMethod(mw->AboutWin, WM_CLOSE, 0);
}

static void edit_open(struct MainWin *mw, BOOL open)
{
	if (open)
		RA_DoMethod(mw->EditWin, WM_OPEN, 0);
	else
		RA_DoMethod(mw->EditWin, WM_CLOSE, 0);
}

/* ---- Las tres funciones ---------------------------------------------------------------------------------- */

/* 0.3.23: una suma de todo lo que la ventana ensena (FNV-1a sobre la estructura entera). Si el programa vuelve a llamar (el sondeo automatico, el
 * puerto ARexx) y no ha cambiado nada, la ventana abierta no se rehace: no parpadea ni pierde el desplazamiento. */
static ULONG main_hash(const struct MLGuiMain *main)
{
	const UBYTE *p = (const UBYTE *)main;
	ULONG h = 2166136261UL, n = main->Size;

	while (n--)
		h = (h ^ *p++) * 16777619UL;
	return h;
}

LONG ra_main_run(struct MLGui *gui, struct MLGuiMain *main, const struct TagItem *tags)
{
	struct MainWin *mw = gui->Main;
	CONST_STRPTR status = (CONST_STRPTR)ml_tag_data(tags, MLGA_Status, 0);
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
		ActiveMain = mw;
	}
	if (status)
		make_status(mw, (const char *)status);
	wasBusy = mw->Busy;
	mw->Busy = FALSE; /* se vuelve a esperar al usuario: los controles se habilitan */
	if (mw->QuickOff && mw->Win)
		quick_set(mw, FALSE); /* 0.4.11: acabo la accion (Buscar...): la fila rapida vuelve a poder tocarse */
	mw->PubName = gui->PubScreen;
	normalize(main);
	if (!mw->Win)
	{
		rc = open_window(mw, gui, main);
		if (rc != ML_OK)
			return rc;
	}
	else
	{
		if (status)
			show_status(mw, status);
		if (!wasBusy && !mw->Session && mw->HashOk && main_hash(main) == mw->Hash)
		{
			/* 0.3.23: nada ha cambiado desde la ultima vez: la ventana se queda como esta */
		}
		else if (!refresh_window(mw, main)) /* la ventana abierta se pone al dia, no se rehace */
			return MLERR_NOMEM;
	}
	mw->Hash = main_hash(main);
	mw->HashOk = TRUE;
	regrid(mw, main); /* con la ventana ya abierta se sabe el ancho de la rejilla */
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
			id = next_event(mw);

		if (id == 0)
		{
			ULONG signals;

			regrid(mw, main); /* por si la ventana cambio de tamano sin que llegase aviso de ello */
			signals = Wait(window_signals(mw) | SIGBREAKF_CTRL_C | extra);

			if (signals & SIGBREAKF_CTRL_C)
				return finish(mw, main, MLGX_Exit); /* Ctrl-C se toma como Salir */
			if (extra && (signals & extra))
				return finish(mw, main, MLGX_Signal); /* el programa atiende su senal (puerto ARexx) y vuelve */
			continue;
		}
		if (id >= ID_SRV && id < ID_SRV + (LONG)MLG_MAX_SERVERS)
		{
			/* otra ficha de servidor: el programa comprueba su estado (y, si esta emparejado, pide sus aplicaciones); un clic en la ya elegida solo la deja marcada */
			ULONG i = (ULONG)(id - ID_SRV);

			if (i < mw->SrvCount && i < main->ServerCount && i != main->ServerSel)
			{
				main->ServerSel = i;
				show_server_selection(mw, main);
				return finish(mw, main, MLGX_Select);
			}
			show_server_selection(mw, main);
			continue;
		}
		if (id >= ID_CARD && id < ID_CARD + (LONG)MLG_MAX_APPS)
		{
			/* una ficha de aplicacion elegida: se sueltan las demas (el programa lo lee al volver) y cambia Iniciar/Reanudar */
			ULONG i = (ULONG)(id - ID_CARD);

			if (i < mw->CardCount)
				mw->SelApp = i;
			show_app_selection(mw, main);
			continue;
		}
		if (id == ID_RESIZE)
			continue; /* la rejilla se ajusta cuando no queda nada pendiente (antes de esperar): una vez por cambio, no por cada aviso */
		if (id >= ID_QSEL && id < ID_QSEL + (LONG)MLG_QUICK_FIELDS)
			continue; /* los selectores se leen al volver (finish) */

		switch (id)
		{
		case ID_CLOSE:
		case ID_EXIT:
			return finish(mw, main, MLGX_Exit);
		case ID_ABOUT:
			about_open(mw, TRUE);
			continue;
		case ID_ABOUT_OK:
			about_open(mw, FALSE);
			continue;
		case ID_DEPS:
			return finish(mw, main, MLGX_Deps);
		case ID_DEPS_OK:
			deps_close(mw);
			continue;
		case ID_NOTICE_CANCEL:                       /* 1.29: un aviso informativo que sigue abierto (el motivo del fin de la sesion): se cierra */
			notice_close(mw);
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
			edit_open(mw, TRUE);
			break;
		case ID_EDIT_OK:
			store_fields(mw, main);
			edit_open(mw, FALSE);
			if (!text_empty(main->Servers[main->ServerSel].Name) || !text_empty(main->Servers[main->ServerSel].Address))
			{
				if (!refresh_window(mw, main)) /* la lista ensena el nombre nuevo */
					return MLERR_NOMEM;
				return finish(mw, main, MLGX_Select); /* el programa guarda la lista y comprueba el servidor */
			}
			break;
		case ID_EDIT_CANCEL:
			edit_open(mw, FALSE);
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
				edit_open(mw, TRUE); /* para rellenar el servidor nuevo */
			}
			break;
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
		default:
			break;
		}
	}
}

/*
 * La ventana de dependencias (MLGA_Deps, 0.1.300). Arriba "Falta o falla" (o "No falta nada"), fuera del desplazamiento; debajo, un marco por
 * categoria dentro de un RA.Virtual (barra de desplazamiento), y Cerrar. Cada marco son dos columnas de etiquetas (nombres | valores); la
 * nota de un componente va en la linea de debajo, en la columna de valores. ReAction no copia los textos: salen de DepsArena, que vive tanto
 * como la ventana (se rehace en cada comprobacion).
 */
#define DEPS_ARENA 32768
static char DepsArena[DEPS_ARENA];
static ULONG DepsUsed;
static struct MLGuiDeps DepsCopy;

static char *deps_buf(ULONG size)
{
	char *p;

	if (DepsUsed + size > DEPS_ARENA)
		return 0;
	p = DepsArena + DepsUsed;
	DepsUsed += size;
	p[0] = 0;
	return p;
}

static void deps_cat(char *dst, ULONG cap, const char *src)
{
	ULONG n = 0;

	while (dst[n])
		n++;
	while (*src && n + 1 < cap)
		dst[n++] = *src++;
	dst[n] = 0;
}

/* Las filas de @group, o las que fallan si @failOnly, anadidas a @names y @vals (una linea por fila; la nota, debajo, en la columna de valores con
 * una linea en blanco por cada una en la de nombres). Devuelve cuantas filas. */
static ULONG deps_rows(char *names, ULONG cap, char *vals, ULONG capv, int group, BOOL failOnly)
{
	ULONG i, rows = 0;

	for (i = 0; i < DepsCopy.Count; i++)
	{
		const struct MLGuiDep *it = &DepsCopy.Item[i];

		if (failOnly ? it->State != MLGD_Fail : it->Group != group)
			continue;
		deps_cat(names, cap, (const char *)it->Name);
		deps_cat(names, cap, "\n");
		deps_cat(vals, capv, (const char *)it->Value);
		deps_cat(vals, capv, "\n");
		if (it->Note[0])
		{
			const UBYTE *c;

			deps_cat(vals, capv, (const char *)it->Note);
			deps_cat(vals, capv, "\n");
			deps_cat(names, cap, "\n");
			for (c = it->Note; *c; c++)
				if (*c == '\n')
					deps_cat(names, cap, "\n");
		}
		rows++;
	}
	return rows;
}

/* Un marco con dos columnas de etiquetas (nombres | valores). Los nombres ocupan lo justo (CHILD_WeightedWidth 0) y los valores el resto. */
static Object *deps_two_cols(Object *namesLabel, Object *valsLabel, const char *title)
{
	if (!namesLabel || !valsLabel)
		return 0;
	return RA_New(RA.Layout, LAYOUT_Orientation, LAYOUT_ORIENT_HORIZ, LAYOUT_BevelStyle, BVS_GROUP, title ? LAYOUT_Label : TAG_IGNORE, (ULONG)title,
	              LAYOUT_SpaceOuter, TRUE, LAYOUT_AddImage, (ULONG)namesLabel, CHILD_WeightedWidth, 0, LAYOUT_AddImage, (ULONG)valsLabel, TAG_DONE);
}

/* "Falta o falla": las filas que no estan bien. NULL si no hay ninguna. */
static Object *deps_fail_frame(const char *title)
{
	ULONG cap = DepsCopy.Count * (MLG_DEP_NAME + 2) + 4, capv = DepsCopy.Count * (MLG_DEP_VALUE + MLG_DEP_NOTE + 4) + 4;
	char *names = deps_buf(cap), *vals = deps_buf(capv);

	if (!names || !vals || !deps_rows(names, cap, vals, capv, 0, TRUE))
		return 0;
	return deps_two_cols(RA_New(RA.Label, LABEL_Justification, LJ_LEFT, LABEL_Text, (ULONG)names, TAG_DONE),
	                     RA_New(RA.Label, LABEL_Justification, LJ_LEFT, LABEL_Text, (ULONG)vals, TAG_DONE), title);
}

/*
 * 0.1.302: TODAS las categorias en un solo marco con dos etiquetas (una columna de nombres y otra de valores), asi los valores salen alineados entre
 * categorias sin medir nada. La categoria es una linea en negrita ("--- Red ---") en la columna de nombres, con una linea en blanco en la de valores;
 * entre categorias, una linea en blanco en las dos. La etiqueta de nombres lleva sus trozos con LABEL_SoftStyle (como el Acerca de).
 */
static Object *deps_all_frame(void)
{
	struct TagItem nt[MLG_DEP_GROUPS * 4 + 4];
	ULONG capv = DepsCopy.Count * (MLG_DEP_VALUE + MLG_DEP_NOTE + 4) + MLG_DEP_GROUPS * 2 + 4;
	char *vals = deps_buf(capv);
	ULONG g, n = 0;
	Object *nl, *vl;

	if (!vals)
		return 0;
	n = tl_add(nt, n, LABEL_Justification, LJ_LEFT);
	for (g = 0; g < DepsCopy.Groups && g < MLG_DEP_GROUPS; g++)
	{
		ULONG ng = 0, k, gcap, gcapv;
		char *head, *rows, *gvals;

		for (k = 0; k < DepsCopy.Count; k++)
			if (DepsCopy.Item[k].Group == g)
				ng++;
		if (!ng)
			continue;
		gcap = ng * (MLG_DEP_NAME + 2) + 4; /* el espacio de esta categoria, no el de todas */
		gcapv = ng * (MLG_DEP_VALUE + MLG_DEP_NOTE + 4) + 4;
		head = deps_buf(MLG_DEP_TITLE + 12);
		rows = deps_buf(gcap);
		gvals = deps_buf(gcapv);
		if (!head || !rows || !gvals)
			return 0;
		deps_rows(rows, gcap, gvals, gcapv, (int)g, FALSE);
		if (n > 1)
		{
			deps_cat(head, MLG_DEP_TITLE + 12, "\n"); /* linea en blanco entre categorias */
			deps_cat(vals, capv, "\n");
		}
		deps_cat(head, MLG_DEP_TITLE + 12, "--- ");
		deps_cat(head, MLG_DEP_TITLE + 12, (const char *)DepsCopy.GroupTitle[g]);
		deps_cat(head, MLG_DEP_TITLE + 12, " ---\n");
		deps_cat(vals, capv, "\n"); /* la linea del titulo, vacia en valores */
		deps_cat(vals, capv, gvals);
		n = tl_add(nt, n, LABEL_SoftStyle, FSF_BOLD);
		n = tl_add(nt, n, LABEL_Text, (ULONG)head);
		n = tl_add(nt, n, LABEL_SoftStyle, FS_NORMAL);
		n = tl_add(nt, n, LABEL_Text, (ULONG)rows);
	}
	n = tl_add(nt, n, TAG_DONE, 0);
	nl = NewObjectA(RA.Label, 0, nt);
	vl = RA_New(RA.Label, LABEL_Justification, LJ_LEFT, LABEL_Text, (ULONG)vals, TAG_DONE);
	return deps_two_cols(nl, vl, 0);
}

static void deps_close(struct MainWin *mw)
{
	if (mw->DepsWin)
	{
		RA_DoMethod(mw->DepsWin, WM_CLOSE, 0);
		DisposeObject(mw->DepsWin);
		mw->DepsWin = 0;
	}
}

static void deps_show(struct MainWin *mw, struct MLGui *gui, const struct MLGuiDeps *rep)
{
	Object *top, *col, *virt, *close, *root;
	ULONG i, nfail = 0;

	deps_close(mw);
	if (rep->Size < sizeof(DepsCopy))
		return;
	DepsCopy = *rep;
	DepsUsed = 0;
	for (i = 0; i < DepsCopy.Count; i++)
		if (DepsCopy.Item[i].State == MLGD_Fail)
			nfail++;
	if (nfail)
		top = deps_fail_frame(MLLoc_Str(MSG_UI_DEPS_FAIL));
	else
		top = RA_New(RA.Layout, LAYOUT_Orientation, LAYOUT_ORIENT_VERT, LAYOUT_BevelStyle, BVS_GROUP, LAYOUT_SpaceOuter, TRUE, LAYOUT_AddImage,
		             (ULONG)RA_New(RA.Label, LABEL_Justification, LJ_CENTRE, LABEL_Text, (ULONG)MLLoc_Str(MSG_UI_DEPS_NONE), TAG_DONE), TAG_DONE);
	col = deps_all_frame(); /* 0.1.302: todo en un solo marco (antes uno por categoria) */
	virt = col ? RA_New(RA.Virtual, VIRTUALA_Contents, (ULONG)col, TAG_DONE) : 0;
	close = make_button(ID_DEPS_OK, MLLoc_Str(MSG_UI_B_CLOSE));
	if (!top || !virt || !close)
		return;
	root = RA_New(RA.Layout, LAYOUT_Orientation, LAYOUT_ORIENT_VERT, LAYOUT_SpaceOuter, TRUE, LAYOUT_AddChild, (ULONG)top, CHILD_WeightedHeight, 0,
	              LAYOUT_AddChild, (ULONG)virt, CHILD_MinWidth, 360, CHILD_MinHeight, 180, LAYOUT_AddChild, (ULONG)close, CHILD_WeightedHeight, 0, TAG_DONE);
	if (!root)
		return;
	mw->DepsWin = make_window(mw, gui, (CONST_STRPTR)MLLoc_Str(MSG_UI_DEPS_TITLE), root, TRUE, FALSE);
	if (mw->DepsWin && !RA_DoMethod(mw->DepsWin, WM_OPEN, 0))
	{
		DisposeObject(mw->DepsWin);
		mw->DepsWin = 0;
	}
}

/* Cierra y suelta la ventana del aviso, si hay una. */
static void notice_close(struct MainWin *mw)
{
	if (mw->NoticeWin)
	{
		RA_DoMethod(mw->NoticeWin, WM_CLOSE, 0);
		DisposeObject(mw->NoticeWin);
		mw->NoticeWin = 0;
		mw->NoticeLineBtn = 0;
	}
	mw->NoticeInfo = FALSE;
}

/* La ventana del PIN (MLGA_Notice): un texto la crea y la abre con ese texto, "" la cierra y la suelta.
 * @button != NULL (1.29): aviso INFORMATIVO: titulo de aviso, un solo boton con esa etiqueta y sin el contador. */
static void notice_show(struct MainWin *mw, struct MLGui *gui, const char *text, const char *button)
{
	Object *root, *win, *cancel;
	ULONG i;

	notice_close(mw);
	if (text[0] == 0)
		return;
	for (i = 0; i + 1 < sizeof(mw->NoticeBuf) && text[i]; i++)
		mw->NoticeBuf[i] = text[i];
	mw->NoticeBuf[i] = 0;
	mw->NoticeLineBuf[0] = ' ';
	mw->NoticeLineBuf[1] = 0;
	if (button != NULL)
	{
		for (i = 0; *button && i + 1 < sizeof(mw->NoticeBtnBuf); button++)
			if (*button != '_')                      /* la etiqueta trae el '_' de la tecla rapida: aqui no se usa */
				mw->NoticeBtnBuf[i++] = *button;
		mw->NoticeBtnBuf[i] = 0;
		mw->NoticeLineBtn = 0;
		cancel = make_button(ID_NOTICE_CANCEL, mw->NoticeBtnBuf);
		root = cancel
		           ? RA_New(RA.Layout, LAYOUT_Orientation, LAYOUT_ORIENT_VERT, LAYOUT_SpaceOuter, TRUE, LAYOUT_AddChild,
		                    (ULONG)RA_New(RA.Layout, LAYOUT_Orientation, LAYOUT_ORIENT_VERT, LAYOUT_BevelStyle, BVS_GROUP, LAYOUT_SpaceOuter, TRUE, LAYOUT_AddImage,
		                                  (ULONG)RA_New(RA.Label, LABEL_Justification, LJ_CENTRE, LABEL_Text, (ULONG)mw->NoticeBuf, TAG_DONE), TAG_DONE),
		                    LAYOUT_AddChild, (ULONG)cancel, CHILD_WeightedHeight, 0, TAG_DONE)
		           : 0;
		if (!root)
			return;
		win = make_window(mw, gui, (CONST_STRPTR)MLLoc_Str(MSG_UI_NOTICE_TITLE), root, FALSE, FALSE);
		if (!win)
			return;
		mw->NoticeWin = win;
		mw->NoticeInfo = TRUE;
		if (!RA_DoMethod(win, WM_OPEN, 0))
		{
			DisposeObject(win);
			mw->NoticeWin = 0;
			mw->NoticeInfo = FALSE;
		}
		return;
	}
	mw->NoticeLineBtn = RA_New(RA.Button, GA_ReadOnly, TRUE, GA_Text, (ULONG)mw->NoticeLineBuf, BUTTON_BevelStyle, BVS_FIELD, BUTTON_Justification, BCJ_CENTER,
	                           BUTTON_DomainString, (ULONG) "Esperando: 120 s de 120 s", TAG_DONE);
	cancel = make_button(ID_NOTICE_CANCEL, MLLoc_Str(MSG_UI_B_CANCEL));
	root = (mw->NoticeLineBtn && cancel)
	           ? RA_New(RA.Layout, LAYOUT_Orientation, LAYOUT_ORIENT_VERT, LAYOUT_SpaceOuter, TRUE, LAYOUT_AddChild,
	                    (ULONG)RA_New(RA.Layout, LAYOUT_Orientation, LAYOUT_ORIENT_VERT, LAYOUT_BevelStyle, BVS_GROUP, /* 0.1.299: el PIN enmarcado */
	                                  LAYOUT_SpaceOuter, TRUE, LAYOUT_AddImage,
	                                  (ULONG)RA_New(RA.Label, LABEL_Justification, LJ_CENTRE, LABEL_Text, (ULONG)mw->NoticeBuf, TAG_DONE), TAG_DONE),
	                    LAYOUT_AddChild,
	                    (ULONG)mw->NoticeLineBtn, CHILD_WeightedHeight, 0, LAYOUT_AddChild, (ULONG)cancel, CHILD_WeightedHeight, 0, TAG_DONE)
	           : 0;
	if (!root)
	{
		mw->NoticeLineBtn = 0;
		return;
	}
	win = make_window(mw, gui, (CONST_STRPTR)MLLoc_Str(MSG_UI_PIN_TITLE), root, FALSE, FALSE);
	if (!win)
	{
		mw->NoticeLineBtn = 0;
		return;
	}
	mw->NoticeWin = win;
	if (!RA_DoMethod(win, WM_OPEN, 0))
	{
		DisposeObject(win);
		mw->NoticeWin = 0;
		mw->NoticeLineBtn = 0;
	}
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

LONG ra_main_status(struct MLGui *gui, CONST_STRPTR text, const struct TagItem *tags)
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
	UBYTE *sname = (UBYTE *)ml_tag_data(tags, MLGA_ScreenName, 0); /* 1.33: pantalla de la ventana principal */
	LONG rc = ML_OK;

	if (!mw || !mw->Win)
		return MLERR_BADPARAM;
	if (sname) /* la pantalla de la ventana principal (struct Window.WScreen); NULL si esta cerrada */
	{
		struct Window *w = main_window(mw);

		screen_name(w ? w->WScreen : 0, sname);
	}
	if (sname && !text && busy == 2 && session == 2 && !notice && !nline && !nbutton && !deps && !rmain)
		return ML_OK; /* 1.33: solo se pedia la pantalla: no se atiende a la ventana, para no tragarse un clic que el programa tiene que recibir */
	if (text)
		show_status(mw, text);
	if (notice)
		notice_show(mw, gui, notice, nbutton);
	if (deps)
		deps_show(mw, gui, deps);
	if (nline && mw->NoticeLineBtn && mw->NoticeWin)
	{
		copy_text((UBYTE *)mw->NoticeLineBuf, sizeof(mw->NoticeLineBuf), nline);
		RA_SetG(mw->NoticeLineBtn, (struct Window *)RA_Get(mw->NoticeWin, WINDOW_Window), GA_Text, (ULONG)mw->NoticeLineBuf);
	}
	if (rmain && rmain->Size >= offsetof(struct MLGuiMain, ServerState))
	{
		BOOL ws = mw->Session;

		normalize(rmain);
		(void)refresh_window(mw, rmain); /* deja Session en FALSE */
		mw->Hash = main_hash(rmain);
		mw->HashOk = TRUE;
		denormalize(rmain);
		if (ws)
		{
			mw->Session = TRUE; /* seguia la sesion: se vuelve a dejar como en modo sesion */
			RA_SetG(mw->StopBtn, main_window(mw), GA_Disabled, FALSE);
			apply_enabled(mw, FALSE);
		}
	}
	if (busy != 2)
	{
		mw->Busy = busy ? TRUE : FALSE;
		apply_enabled(mw, FALSE);
	}
	if (session != 2)
	{
		mw->Session = session ? TRUE : FALSE;
		RA_SetG(mw->StopBtn, main_window(mw), GA_Disabled, !mw->Session);
		apply_enabled(mw, FALSE);
	}
	if (mw->Session)
	{
		/* modo sesion: se atiende todo lo pendiente y se devuelve MLGX_Stop si se pulso Desconectar */
		LONG id;

		while ((id = next_event(mw)) != 0)
		{
			if (id == ID_ABOUT)
				about_open(mw, TRUE);
			else if (id == ID_ABOUT_OK)
				about_open(mw, FALSE);
			else if (id == ID_DEPS_OK)
				deps_close(mw);
			else if (id == ID_NOTICE_CANCEL && mw->NoticeInfo)
				notice_close(mw);                          /* 1.29: el aviso se cierra solo, sin tocar la sesion */
			else if ((id == ID_STOP || id == ID_EXIT) && rc == ML_OK)
			{
				/* Desconectar corta la sesion; Salir del menu la corta y ademas el programa termina (MLGX_StopExit) */
				rc = id == ID_EXIT ? MLGX_StopExit : MLGX_Stop;
				RA_SetG(mw->StopBtn, main_window(mw), GA_Disabled, TRUE);
				show_status(mw, (CONST_STRPTR) MLLoc_Str(MSG_UI_DISCONNECTING));
			}
		}
	}
	else
	{
		/* Una pasada: repintar y mover la ventana. Lo que el usuario pulse mientras tanto se descarta, salvo Cancelar en la ventana del PIN (0.1.298). */
		LONG id;

		while ((id = next_event(mw)) != 0)
			if (id == ID_NOTICE_CANCEL)
			{
				if (mw->NoticeInfo)
					notice_close(mw);                      /* 1.29: aviso informativo: solo se cierra */
				else
					rc = MLGX_Cancel;
			}
			else if (id == ID_DEPS_OK)
				deps_close(mw);
			else if (!mw->Busy && !mw->Pending)
			{
				mw->Pending = id; /* 0.3.25: ya no se descarta: lo atiende MainRun al volver */
				if (rc == ML_OK)
					rc = MLGX_Pending; /* 0.3.26: el programa sabe que hay un clic esperando (cancela el sondeo en curso) */
			}
	}
	if (maskp)
		*maskp = window_signals(mw);
	return rc;
}
