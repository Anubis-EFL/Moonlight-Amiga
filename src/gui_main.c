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
 * gui_main.c - ver gui_main.h.
 *
 * El bucle es siempre el mismo: MLG_MainRunTagList() espera a que el usuario pulse un boton; este modulo hace lo que el
 * boton pide (con la ventana "ocupada" mientras tanto) y vuelve a llamar. Lo que el usuario cambia en la lista de
 * servidores se guarda en cuanto vuelve el plugin. El plugin no sabe nada de la red ni del disco.
 *
 * Mientras una accion de red esta bloqueada, la ventana no se repinta: solo se atiende cada vez que la accion dice algo por
 * Say(), que aqui llega a la linea de estado (MLG_MainStatusTagList). Es una limitacion conocida.
 *
 * Desde la 0.1.121: la accion Buscar (MLGX_Find) busca servidores por mDNS y los anade a la lista;
 * despues comprueba el estado de cada uno (en linea, emparejado, juego en marcha) y, si el elegido esta emparejado, pide sus
 * aplicaciones. Lo mismo se hace al abrir la ventana (con la ventana ya a la vista: etiqueta MLGA_StartAction) si la
 * preferencia net.discover esta activada, y al elegir otro servidor (MLGX_Select). Todo lo hace el programa; el plugin solo
 * dibuja el texto de estado de la lista.
 *
 * SIN COMPILAR con vbcc ni probar en el Amiga (0.1.70; lo de la 0.1.121 igual).
 */
#include <stdio.h>
#include <string.h>

#include <exec/types.h>
#include <exec/libraries.h>
#include <exec/execbase.h>
#include <exec/memory.h>
#include <exec/ports.h>
#include <exec/io.h>
#include <devices/timer.h>
#include <dos/dos.h>
#include <dos/dostags.h>
#include <proto/exec.h>
#include <proto/dos.h>

#include <moonlight/version.h>
#include <moonlight/gui_plugin.h>
#include <moonlight/plugin_calls.h>

#include "mlprefs.h"
#include "plugin.h"
#include "servers.h"
#include "servers_text.h"
#include "pair/mlserverkey.h"
#include "net/discover.h"
#include "art/artpath.h"
#include "art/art_file.h"
#include "stream/actions.h"
#include "gui_main.h"
#include "gui_deps.h"
#include "rexx.h"
#include "stream/session.h"
#include "stream/mlloc.h"   /* 0.1.244: los textos de la ventana en el idioma del usuario (locale.library) */

/* La ventana principal existe desde la API 1.5: ApiMinor >= 5 y una tabla que llegue a la posicion 21 (MLG_MainClose). */
#define MIN_API_MINOR 5
#define MIN_POSITIONS 21
#define FIND_API_MINOR 15 /* Buscar, el estado de los servidores y MLGA_StartAction existen desde la API 1.15 */
#define ART_API_MINOR 16  /* la miniatura de la aplicacion (MLGuiMain.ThumbPath, MLGX_AppSel, MLGX_Art) existe desde la API 1.16 */
#define SESSION_API_MINOR 18 /* la ventana abierta durante la sesion (MLGA_Session, MLGX_Stop) existe desde la API 1.18 */
#define QUICK_API_MINOR 21 /* la zona de preferencias rapidas (MLGuiMain.Quick*, MLGX_QuickUse y MLGX_QuickSave) existe desde la API 1.19; con el selector de modo (MLGQ_Mode) y seis selectores, desde la 1.21 */
#define ASK_API_MINOR 21  /* MLGM_Ask (pregunta Si/No de MLG_MessageTagList) existe desde la API 1.21 */
#define NOTICE_API_MINOR 26 /* MLGA_Notice (la ventana del PIN al emparejar) existe desde la API 1.26 */
#define DEPS_API_MINOR 28 /* MLGX_Deps y MLGA_Deps (Buscar dependencias del menu Proyecto) existen desde la API 1.28 */
#define INFO_API_MINOR 29 /* el aviso informativo (MLGA_NoticeButton) existe desde la API 1.29 */
#define CANCEL_API_MINOR 27 /* la linea del contador (MLGA_NoticeLine) y el boton Cancelar (MLGX_Cancel) existen desde la API 1.27 */
#define REXX_API_MINOR 25 /* MLGA_ExtraSigMask y MLGX_Signal (el puerto ARexx con la ventana principal abierta) existen desde la API 1.25 */
#define CARDS_API_MINOR 17 /* las fichas (MLGuiMain.AppThumb, AppId) existen desde la API 1.17 */
#define GUI_TITLE "Moonlight " ML_VERSION_STRING
#define DEFAULT_HTTP_PORT 47989
#define STATUS_SIZE 160

static struct MLGuiMain Main;  /* lo que se comparte con la ventana */
static struct MLGuiMain Saved; /* los servidores tal como estan en el disco: se guarda solo si cambian */
static ML_App AppBuf[MLG_MAX_APPS]; /* las aplicaciones tal como las dio el servidor (UTF-8); Main.Apps lleva los titulos en Latin-1 */
static char Status[STATUS_SIZE];    /* el texto de estado que se pasa a la ventana al volver a abrirla */
static char LastSay[96];            /* la ultima linea que dijo una accion: es el motivo cuando falla (se ensena junto al codigo) */

static ML_Mdns Mdns;                 /* lo que encuentra la busqueda (unos 6 KB: estatico, no en la pila) */
static struct ML_ServerProbe Probes[MLG_MAX_SERVERS]; /* resultado de la comprobacion de servidores */
static char Found[80];               /* "Encontrados: N" de la ultima busqueda, para juntarlo al texto final */

static BOOL ArtOn;           /* hay miniaturas: el plugin es de la API 1.16 o mayor y misc.artdir tiene un cajon */
static BOOL QuitReq;          /* Salir del menu durante la sesion: terminar el programa al acabar (MLGX_StopExit) */
static BOOL quickOn;         /* el plugin es de la API 1.19: se le da la zona de preferencias rapidas */
static BOOL cardsOn;         /* el plugin es de la API 1.17: se le dan las rutas y los ids de todas las aplicaciones (fichas) */

static struct MLPlugin Plug; /* el plugin de interfaz */
static APTR Gui;             /* el sabor abierto */

/* ---- Ayudas ------------------------------------------------------------------------------------------ */

static void copy_text(char *dst, ULONG size, const char *src)
{
	ULONG n = 0;

	if (src)
		for (; src[n] && n < size - 1; n++)
			dst[n] = src[n];
	dst[n] = 0;
}

static char lower(char c)
{
	return (c >= 'A' && c <= 'Z') ? (char)(c + ('a' - 'A')) : c;
}

static BOOL same_text(const char *a, const char *b)
{
	while (*a && *b)
	{
		if (lower(*a) != lower(*b))
			return FALSE;
		a++;
		b++;
	}
	return *a == *b;
}

/* Titulo de una aplicacion de UTF-8 a Latin-1 (lo que ensenan las pantallas del Amiga); lo que no cabe en 8 bits sale como '?'. */
static void utf8_to_latin1(UBYTE *dst, ULONG size, const char *src)
{
	const UBYTE *p = (const UBYTE *)src;
	ULONG n = 0;

	while (*p && n < size - 1)
	{
		if (*p < 0x80)
			dst[n++] = *p++;
		else if ((*p & 0xE0) == 0xC0 && (p[1] & 0xC0) == 0x80)
		{
			ULONG cp = ((ULONG)(*p & 0x1F) << 6) | (ULONG)(p[1] & 0x3F);

			dst[n++] = cp < 256 ? (UBYTE)cp : (UBYTE)'?';
			p += 2;
		}
		else
		{
			dst[n++] = (UBYTE)'?';
			p++;
			while ((*p & 0xC0) == 0x80)
				p++;
		}
	}
	dst[n] = 0;
}

/* TRUE si existe @dir/@name. */
static BOOL file_in_dir(CONST_STRPTR dir, CONST_STRPTR name)
{
	char path[160];
	BPTR lock;

	copy_text(path, sizeof(path), (const char *)dir);
	if (!AddPart((STRPTR)path, (STRPTR)name, sizeof(path)))
		return FALSE;
	lock = Lock((STRPTR)path, ACCESS_READ);
	if (!lock)
		return FALSE;
	UnLock(lock);
	return TRUE;
}

/*
 * Hay claves de emparejamiento para el servidor elegido: client.pem y el certificado de ESE servidor
 * (server-<clave>.pem, o el antiguo server.pem) en misc.keydir. Ojo: no dice que el servidor las acepte.
 */
static LONG keys_state(const struct MLPrefs *prefs)
{
	CONST_STRPTR dir = MLP_GetString(prefs, MLPID_KeyDir);
	char name[40];
	const struct MLGuiServer *s = &Main.Servers[Main.ServerSel];

	if (!dir || !*dir || Main.ServerCount == 0 || Main.ServerSel >= Main.ServerCount || !file_in_dir(dir, (CONST_STRPTR) "client.pem"))
		return MLGP_No;
	if (ML_ServerKeyFile((const char *)s->Address, s->Port, name, (int)sizeof(name)) > 0 && file_in_dir(dir, (CONST_STRPTR)name))
		return MLGP_Yes;
	return file_in_dir(dir, (CONST_STRPTR) "server.pem") ? MLGP_Yes : MLGP_No;
}

/* ---- Hablar con la ventana ------------------------------------------------------------------------------- */

/* Texto de estado (NULL = no cambia) y, si @busy es 0 o 1, habilitar o deshabilitar los controles; 2 = sin cambio. */
static void put_status(CONST_STRPTR text, ULONG busy)
{
	struct TagItem tags[2];

	tags[0].ti_Tag = MLGA_Busy;
	tags[0].ti_Data = busy;
	tags[1].ti_Tag = TAG_DONE;
	tags[1].ti_Data = 0;
	MLGui_MainStatusTagList(Plug.Base, Gui, text, tags);
}

/* Lo que dicen las acciones (stream/actions.h): a la linea de estado. */
static void post_status(const char *line); /* mas abajo: del hilo de red va por el buzon, de la ventana directo */

static void say_status(const char *line, void *user)
{
	(void)user;
	copy_text(LastSay, sizeof(LastSay), line);
	post_status(line);
}

/*
 * 0.3.19: la ventana no se queda "fantasma" mientras una accion espera a la red. mlsockio.c llama a este gancho cada ~100 ms mientras espera datos
 * (lecturas HTTP/HTTPS) y discover.c en cada espera de la busqueda mDNS: una pasada de la ventana (repintar, mover, cambiar de tamano; los clics
 * se descartan, los controles estan deshabilitados por el Busy de la accion). Nunca corta la espera. No vale durante una sesion (alli manda session_poll).
 */
/* de net/mlsockio.c; no se incluye mlsockio.h porque arrastra PlatformSockets.h (core/amiga), que esta fuera de las rutas de gui_main.o */
void ML_SockIoSetWaitHook(int (*hook)(void *user), void *user);

static int gui_pump(void *user)
{
	(void)user;
	put_status(NULL, 2);
	return 0;
}

static void net_hook(BOOL on)
{
	ML_SockIoSetWaitHook(on ? gui_pump : NULL, NULL);
}

/*
 * 0.3.21: las acciones de red (estado de los servidores, lista de aplicaciones, Cerrar app, caratulas y la busqueda mDNS) corren en un PROCESO aparte
 * (CreateNewProc, como load.c y vsync.c) y la tarea de la ventana espera con Wait() sobre las senales de la ventana y la del proceso, como session.c
 * durante la sesion. Asi la ventana se repinta aunque el tiempo se vaya en la CPU (TLS, XML, PNG) y no solo cuando el socket espera datos.
 * Cada accion abre y cierra su propia red (initializePlatform / cleanupPlatform), asi que no comparte nada con la ventana salvo los datos que se le pasan.
 * El proceso NO toca MUI ni ReAction: lo que dice (Say, aviso de la busqueda) va a un buzon (JobLine) y lo pone la tarea de la ventana. Solo una a la vez.
 * Sin proceso (no se pudo crear o no hay senal libre) se hace igual que en la 0.3.19: en la propia tarea con el gancho de espera.
 */
#define JOB_STACK 262144UL /* lo mismo que los hilos de plat_thread.c (ML_THREAD_STACK): AmiSSL y el XML necesitan pila */

/* 0.3.22: traza de diagnostico por la consola (SetEnv MLGUITRACE 1): quien hace cada accion y cuanto tarda (reloj de 20 ms, DateStamp). */
static LONG GTrace = -1;       /* -1 = sin leer */
static LONG GTraceN;           /* numero de accion de red */
static ULONG gt_now(void)
{
	struct DateStamp ds;

	DateStamp(&ds);
	return (ULONG)ds.ds_Minute * 3000UL + (ULONG)ds.ds_Tick; /* 20 ms; vuelve a 0 cada dia: las diferencias solo valen dentro de una accion */
}

static BOOL gt_on(void)
{
	if (GTrace < 0)
	{
		char tv[8];

		GTrace = GetVar((CONST_STRPTR) "MLGUITRACE", (STRPTR)tv, sizeof(tv), 0) >= 0 && tv[0] != '0' ? 1 : 0;
	}
	return GTrace != 0;
}

static struct Task *GuiTask;
static volatile LONG JobActive;       /* 1 mientras corre un proceso de red */
static volatile LONG JobDone;
static volatile LONG JobRc;
static ULONG JobMask;                 /* la senal con que el proceso avisa a la ventana */
static long (*JobFn)(void *);
static void *JobArg;
static char JobLine[STATUS_SIZE];     /* buzon: el ultimo texto de estado del proceso */
static volatile LONG JobLineNew;
static volatile LONG PollCancel; /* 0.3.26: un clic espera: el sondeo en curso se corta (el gancho de espera de la red lo lee desde el proceso) */
static int poll_cancel_hook(void *user)
{
	(void)user;
	return PollCancel != 0;
}
static BOOL JobQuiet; /* 0.3.23: el sondeo automatico no cambia el texto de estado */

/* Texto de estado desde cualquier tarea: la de la ventana lo pone ya; el proceso de red lo deja en el buzon y la avisa. */
static void post_status(const char *line)
{
	if (JobQuiet)
		return;
	if (JobActive && FindTask(NULL) != GuiTask)
	{
		Forbid();
		copy_text(JobLine, sizeof(JobLine), line);
		JobLineNew = 1;
		Signal(GuiTask, JobMask);
		Permit();
	}
	else
		put_status((CONST_STRPTR)line, 2);
}

static void JobMain(void)
{
	long rc = JobFn(JobArg);

	JobRc = rc;
	Forbid();               /* lo ultimo: sin esto la ventana podria ver JobDone y soltar la senal antes del Signal */
	JobDone = 1;
	Signal(GuiTask, JobMask);
	Permit();
}

/* Ejecuta @fn(@arg) en un proceso y atiende la ventana mientras tanto. Devuelve lo que devuelve @fn. */
static long run_job(long (*fn)(void *), void *arg)
{
	struct TagItem np[8];
	BYTE sig;
	LONG n = 0;
	BPTR out;
	long rc;

	ULONG t0 = gt_now(), tPrev = t0, gapMax = 0, passes = 0, tNow;
	LONG num = ++GTraceN;

	GuiTask = FindTask(NULL);
	sig = AllocSignal(-1);
	if (sig < 0)
	{
		if (gt_on())
			printf("MLGUI %ld: sin senal libre: se hace en la tarea de la ventana\n", (long)num);
		goto sync;
	}
	JobMask = 1UL << sig;
	SetSignal(0, JobMask);
	JobFn = fn;
	JobArg = arg;
	JobDone = 0;
	JobRc = 0;
	JobLineNew = 0;
	np[n].ti_Tag = NP_Entry;     np[n++].ti_Data = (ULONG)JobMain;
	np[n].ti_Tag = NP_Name;      np[n++].ti_Data = (ULONG)"Moonlight net";
	np[n].ti_Tag = NP_StackSize; np[n++].ti_Data = JOB_STACK;
	np[n].ti_Tag = NP_Cli;       np[n++].ti_Data = 0;
	out = Output();
	if (out)
	{
		np[n].ti_Tag = NP_Output;      np[n++].ti_Data = (ULONG)out; /* los mensajes de consola de la red siguen saliendo por la consola */
		np[n].ti_Tag = NP_CloseOutput; np[n++].ti_Data = FALSE;
	}
	np[n].ti_Tag = TAG_DONE;     np[n++].ti_Data = 0;
	JobActive = 1;
	if (CreateNewProc(np) == NULL)
	{
		JobActive = 0;
		FreeSignal(sig);
		if (gt_on())
			printf("MLGUI %ld: CreateNewProc fallo: se hace en la tarea de la ventana\n", (long)num);
		goto sync;
	}
	if (gt_on())
		printf("MLGUI %ld: proceso creado\n", (long)num);
	while (!JobDone)
	{
		struct TagItem tags[2];
		ULONG m = 0;
		char line[STATUS_SIZE];
		BOOL have = FALSE;

		Forbid();
		if (JobLineNew)
		{
			copy_text(line, sizeof(line), JobLine);
			JobLineNew = 0;
			have = TRUE;
		}
		Permit();
		tags[0].ti_Tag = MLGA_SigMaskPtr;
		tags[0].ti_Data = (ULONG)&m;
		tags[1].ti_Tag = TAG_DONE;
		tags[1].ti_Data = 0;
		tNow = gt_now();
		if (MLGui_MainStatusTagList(Plug.Base, Gui, have ? (CONST_STRPTR)line : NULL, tags) == MLGX_Pending && JobQuiet)
			PollCancel = 1; /* hay un clic esperando y esto es un sondeo: se corta ya (conexion y lecturas) */
		tPrev = gt_now();
		if (tPrev >= tNow && tPrev - tNow > gapMax)
			gapMax = tPrev - tNow;        /* lo que tarda UNA pasada de la ventana: si es larga, la ventana va a tirones aunque se atienda */
		passes++;
		if (JobDone)
			break;
		if (m != 0)
			Wait(m | JobMask);
		else
			Delay(2); /* el plugin no dio mascara: se mira cada 40 ms */
	}
	JobActive = 0;
	if (gt_on())
	{
		ULONG tEnd = gt_now();

		printf("MLGUI %ld: terminada en %lu ms; la ventana se atendio %lu veces; la pasada mas larga duro %lu ms\n", (long)num,
		       (unsigned long)((tEnd >= t0 ? tEnd - t0 : 0) * 20UL), (unsigned long)passes, (unsigned long)(gapMax * 20UL));
	}
	Delay(1);        /* el proceso acaba de salir de JobMain: se le da un tick para terminar antes de seguir */
	SetSignal(0, JobMask);
	FreeSignal(sig);
	rc = JobRc;
	{
		/* lo ultimo que dijo el proceso, por si llego justo al final */
		char line[STATUS_SIZE];
		BOOL have = FALSE;

		Forbid();
		if (JobLineNew)
		{
			copy_text(line, sizeof(line), JobLine);
			JobLineNew = 0;
			have = TRUE;
		}
		Permit();
		if (have)
			put_status((CONST_STRPTR)line, 2);
	}
	return rc;
sync:
	/* sin proceso: en esta tarea, con el gancho de la 0.3.19 */
	net_hook(TRUE);
	rc = fn(arg);
	net_hook(FALSE);
	if (gt_on())
	{
		ULONG tEnd = gt_now();

		printf("MLGUI %ld: (sin proceso) terminada en %lu ms\n", (long)num, (unsigned long)((tEnd >= t0 ? tEnd - t0 : 0) * 20UL));
	}
	return rc;
}

struct JobProbe { struct ML_ActionParams *ap; struct ML_ServerProbe *pr; int count; };
struct JobArt { struct ML_ActionParams *ap; struct ML_ArtOptions *ao; };
struct JobFind { ML_DiscoverInfo *di; int n; };

static long job_probe(void *a)
{
	struct JobProbe *j = (struct JobProbe *)a;

	return ML_ActionProbe(j->ap, j->pr, j->count);
}

static long job_list(void *a)
{
	return ML_ActionList((struct ML_ActionParams *)a);
}

static long job_quit(void *a)
{
	return ML_ActionQuit((struct ML_ActionParams *)a);
}

static long job_art(void *a)
{
	struct JobArt *j = (struct JobArt *)a;

	return ML_ActionArt(j->ap, j->ao);
}

/* 0.1.297: el PIN del emparejamiento en una ventana aparte que no bloquea (MLGA_Notice); "" la cierra. Se llama desde ML_ActionPair. */
static void notice_window(const char *text, void *user)
{
	struct TagItem tags[2];

	(void)user;
	tags[0].ti_Tag = MLGA_Notice;
	tags[0].ti_Data = (ULONG)text;
	tags[1].ti_Tag = TAG_DONE;
	tags[1].ti_Data = 0;
	MLGui_MainStatusTagList(Plug.Base, Gui, NULL, tags);
}

/* 0.3.1: un aviso INFORMATIVO en la misma ventana que el PIN pero con un solo boton (Cerrar), sin contador y que se cierra por si sola
 * (MLGA_NoticeButton). @text vacio la cierra. Sirve para el aviso de mala conexion durante la sesion y para el motivo del fin al volver; no hace nada con un plugin
 * anterior a la 1.29 (la ventana del PIN llevaria Cancelar y un contador vacio). */
static LONG PendingStop;   /* 0.3.1: un Desconectar que llego mientras se cambiaba el aviso; session_poll lo devuelve en su siguiente llamada */

static LONG info_notice(const char *text)
{
	struct TagItem tags[3];

	if (Plug.Info.ApiMinor < INFO_API_MINOR)
		return ML_OK;
	tags[0].ti_Tag = MLGA_Notice;
	tags[0].ti_Data = (ULONG)text;
	tags[1].ti_Tag = text[0] ? MLGA_NoticeButton : TAG_IGNORE;
	tags[1].ti_Data = (ULONG)MLLoc_Str(MSG_UI_B_CLOSE);
	tags[2].ti_Tag = TAG_DONE;
	tags[2].ti_Data = 0;
	return MLGui_MainStatusTagList(Plug.Base, Gui, NULL, tags);
}

#define SCREENNAME_API_MINOR 33 /* MLGA_ScreenName existe desde la API 1.33 */

/* 0.4.7: ver gui_main.h. Pregunta a la ventana principal abierta en que pantalla esta (cada vez: puede haber cambiado de pantalla desde la ultima). */
int GUIM_ScreenName(char *buf, unsigned long size)
{
	struct TagItem tags[2];

	if (size == 0)
		return 0;
	buf[0] = 0;
	if (!Gui || size < MLG_SCREENNAME || Plug.Info.ApiMinor < SCREENNAME_API_MINOR)
		return 0;
	tags[0].ti_Tag = MLGA_ScreenName;
	tags[0].ti_Data = (ULONG)buf;
	tags[1].ti_Tag = TAG_DONE;
	tags[1].ti_Data = 0;
	MLGui_MainStatusTagList(Plug.Base, Gui, NULL, tags);
	return buf[0] != 0;
}

/* Es el gancho ML_StreamParams.Notice: la sesion lo llama desde esta misma tarea, con la ventana en modo sesion (declarado en gui_main.h).
 * En modo sesion esa llamada al plugin atiende tambien la ventana: si el usuario pulso Desconectar justo entonces, no se pierde. */
void GUIM_SessionNotice(const char *text, void *user)
{
	LONG rc = info_notice(text);

	(void)user;
	if (rc == MLGX_Stop || rc == MLGX_StopExit)
		PendingStop = rc;
}

/* 0.1.298: el contador de la espera del PIN y el boton Cancelar. Se llama unas 5 veces por segundo desde ML_ActionPair; la linea solo se manda al
 * plugin cuando cambia (una vez por segundo) y cada llamada deja a la ventana atender lo pendiente. Devuelve 1 si hay que cancelar. */
static char PairLine[96];

static int pair_poll(const char *line, void *user)
{
	struct TagItem tags[2];
	LONG rc;

	(void)user;
	tags[0].ti_Tag = TAG_IGNORE;
	tags[0].ti_Data = 0;
	if (strcmp(line, PairLine) != 0)
	{
		copy_text(PairLine, sizeof(PairLine), line);
		tags[0].ti_Tag = MLGA_NoticeLine;
		tags[0].ti_Data = (ULONG)PairLine;
	}
	tags[1].ti_Tag = TAG_DONE;
	tags[1].ti_Data = 0;
	rc = MLGui_MainStatusTagList(Plug.Base, Gui, NULL, tags);
	if (rc == MLGX_Cancel)
		return 1;
	return (SetSignal(0, SIGBREAKF_CTRL_C) & SIGBREAKF_CTRL_C) ? 1 : 0; /* Ctrl-C en la consola desde la que se arranco */
}

/* ---- Preferencias rapidas (0.1.165) ---------------------------------------------------------
 * La zona no tiene valores propios: se rellena desde las preferencias normales (video.width/height, video.depth, video.fps, module.pad,
 * module.audio) y lo que el usuario elige vuelve a ellas. */

static char QNames[2][MLG_QUICK_MAX][PLG_LIST_NAME]; /* nombre de plugin de cada etiqueta del mando (0) y del audio (1), contando desde la 2 */

static void qname(ULONG f, const char *text)
{
	copy_text((char *)Main.QuickName[f], MLG_QUICK_NAME, text);
}

static void qlabel(ULONG f, ULONG i, const char *text)
{
	copy_text((char *)Main.QuickLabel[f][i], MLG_QUICK_LABEL, text);
}

/* Un selector de plugin: Automatico, Ninguno, los que hay en disco y, si el valor guardado no es ninguno de ellos, ese. */
static void quick_list(const struct MLPrefs *prefs, ULONG f, ULONG kind, ULONG id)
{
	char names[MLP_PLUG_MAX][PLG_LIST_NAME];
	CONST_STRPTR cur = MLP_GetString(prefs, id);
	ULONG which = f - MLGQ_Pad, n, i, count = 2, sel = 0;
	BOOL found = FALSE;

	qlabel(f, 0, MLLoc_Str(MSG_Q_AUTO));
	qlabel(f, 1, MLLoc_Str(MSG_Q_NONE));
	n = PLG_List(kind, names, MLP_PLUG_MAX);
	for (i = 0; i < n && count < MLG_QUICK_MAX; i++)
	{
		copy_text(QNames[which][count - 2], PLG_LIST_NAME, names[i]);
		qlabel(f, count, names[i]);
		count++;
	}
	if (cur && strcmp((const char *)cur, "auto") == 0)
		sel = 0, found = TRUE;
	else if (cur && strcmp((const char *)cur, "off") == 0)
		sel = 1, found = TRUE;
	else if (cur)
		for (i = 2; i < count; i++)
			if (strcmp(QNames[which][i - 2], (const char *)cur) == 0)
			{
				sel = i;
				found = TRUE;
			}
	if (!found && cur && *cur && count < MLG_QUICK_MAX)
	{
		copy_text(QNames[which][count - 2], PLG_LIST_NAME, (const char *)cur); /* uno que no esta en disco: se conserva */
		qlabel(f, count, (const char *)cur);
		sel = count++;
	}
	Main.QuickCount[f] = count;
	Main.QuickSel[f] = sel;
}

static void quick_fill(const struct MLPrefs *prefs)
{
	LONG w = MLP_GetNumber(prefs, MLPID_VideoWidth), h = MLP_GetNumber(prefs, MLPID_VideoHeight);
	LONG fps = MLP_GetNumber(prefs, MLPID_VideoFps);

	Main.QuickOn = MLP_GetNumber(prefs, MLPID_QuickPrefs) ? 1 : 0;
	Main.QuickUsed = 6; /* los selectores que define este programa: Res, Bits, FPS, Mando, Audio, Modo (hasta MLG_QUICK_FIELDS) */
	qname(MLGQ_Res, MLLoc_Str(MSG_Q_RES));
	qname(MLGQ_Depth, MLLoc_Str(MSG_Q_BITS));
	qname(MLGQ_Fps, MLLoc_Str(MSG_Q_FPS));
	qname(MLGQ_Pad, MLLoc_Str(MSG_Q_PAD));
	qname(MLGQ_Audio, MLLoc_Str(MSG_Q_AUDIO));
	qname(MLGQ_Mode, MLLoc_Str(MSG_Q_MODE));
	qlabel(MLGQ_Res, 0, "720p");
	qlabel(MLGQ_Res, 1, "1080p");
	qlabel(MLGQ_Res, 2, MLLoc_Str(MSG_Q_RES_OTHER));
	Main.QuickCount[MLGQ_Res] = 3;
	Main.QuickSel[MLGQ_Res] = (w == 1280 && h == 720) ? 0 : (w == 1920 && h == 1080) ? 1 : 2;
	qlabel(MLGQ_Depth, 0, MLLoc_Str(MSG_Q_DEPTH16));
	qlabel(MLGQ_Depth, 1, MLLoc_Str(MSG_Q_DEPTH32));
	Main.QuickCount[MLGQ_Depth] = 2;
	Main.QuickSel[MLGQ_Depth] = MLP_GetNumber(prefs, MLPID_VideoDepth) == 32 ? 1 : 0;
	qlabel(MLGQ_Fps, 0, "30");
	qlabel(MLGQ_Fps, 1, "60");
	qlabel(MLGQ_Fps, 2, MLLoc_Str(MSG_Q_FPS_OTHER));
	Main.QuickCount[MLGQ_Fps] = 3;
	Main.QuickSel[MLGQ_Fps] = fps == 30 ? 0 : fps == 60 ? 1 : 2;
	quick_list(prefs, MLGQ_Pad, MLMK_Pad, MLPID_ModulePad);
	quick_list(prefs, MLGQ_Audio, MLMK_Audio, MLPID_ModuleAudio);
	qlabel(MLGQ_Mode, 0, MLLoc_Str(MSG_Q_MODE_FULL)); /* pantalla propia (video.windowed 0, el valor de omision del primer arranque) */
	qlabel(MLGQ_Mode, 1, MLLoc_Str(MSG_Q_MODE_WIN));  /* ventana de la pantalla publica (video.windowed 1) */
	Main.QuickCount[MLGQ_Mode] = 2;
	Main.QuickSel[MLGQ_Mode] = MLP_GetNumber(prefs, MLPID_VideoWindowed) ? 1 : 0;
}

/* Lo elegido en la zona pasa a las preferencias (en memoria; Usar y Grabar las escriben). "Otra" y "Otros" no cambian nada. */
static void quick_apply(struct MLPrefs *prefs)
{
	ULONG s;

	if (!Main.QuickOn)
		return;
	s = Main.QuickSel[MLGQ_Res];
	if (s == 0 || s == 1)
	{
		MLP_SetNumber(prefs, MLPID_VideoWidth, s ? 1920 : 1280);
		MLP_SetNumber(prefs, MLPID_VideoHeight, s ? 1080 : 720);
	}
	if (Main.QuickSel[MLGQ_Depth] < 2)
		MLP_SetNumber(prefs, MLPID_VideoDepth, Main.QuickSel[MLGQ_Depth] ? 32 : 16);
	s = Main.QuickSel[MLGQ_Fps];
	if (s == 0 || s == 1)
		MLP_SetNumber(prefs, MLPID_VideoFps, s ? 60 : 30);
	if (Main.QuickSel[MLGQ_Mode] < 2)
		MLP_SetNumber(prefs, MLPID_VideoWindowed, Main.QuickSel[MLGQ_Mode] ? 1 : 0);
	s = Main.QuickSel[MLGQ_Pad];
	if (s < Main.QuickCount[MLGQ_Pad])
		MLP_SetString(prefs, MLPID_ModulePad, s == 0 ? (CONST_STRPTR) "auto" : s == 1 ? (CONST_STRPTR) "off" : (CONST_STRPTR)QNames[0][s - 2]);
	s = Main.QuickSel[MLGQ_Audio];
	if (s < Main.QuickCount[MLGQ_Audio])
		MLP_SetString(prefs, MLPID_ModuleAudio, s == 0 ? (CONST_STRPTR) "auto" : s == 1 ? (CONST_STRPTR) "off" : (CONST_STRPTR)QNames[1][s - 2]);
}

/* Usar (ENV:) o Grabar (ENV: y ENVARC:): lo mismo que Usar y Guardar del editor de preferencias. */
static LONG do_quick_write(const struct MLPrefs *prefs, const struct GUIM_Ops *ops, BOOL archive)
{
	LONG r = ops->SavePrefs(prefs, archive ? 1 : 0);

	if (r == 0)
		copy_text(Status, sizeof(Status), archive ? MLLoc_Str(MSG_GUI_PREFS_SAVED) : MLLoc_Str(MSG_GUI_PREFS_USED));
	else
		copy_text(Status, sizeof(Status), MLLoc_Str(MSG_GUI_PREFS_WRITE_FAIL));
	return r;
}

/* ---- La lista de servidores ---------------------------------------------------------------------------------- */

static void init_servers(const struct MLPrefs *prefs)
{
	CONST_STRPTR host = MLP_GetString(prefs, MLPID_HostAddress);

	memset(&Main, 0, sizeof(Main));
	Main.Size = sizeof(Main);
	SRV_Load(&Main);
	if (Main.ServerCount == 0 && host && *host)
	{
		/* Sin lista pero con servidor en las preferencias: se parte de ese */
		copy_text((char *)Main.Servers[0].Name, sizeof(Main.Servers[0].Name), MLLoc_Str(MSG_GUI_DEFAULT_SERVER));
		copy_text((char *)Main.Servers[0].Address, sizeof(Main.Servers[0].Address), (const char *)host);
		Main.Servers[0].Port = (ULONG)MLP_GetNumber(prefs, MLPID_HostPort);
		Main.ServerCount = 1;
		Main.ServerSel = 0;
	}
	Saved = Main;
}

/* Guarda la lista si cambio desde la ultima vez. */
static void save_servers(void)
{
	BOOL changed = Saved.ServerCount != Main.ServerCount || Saved.ServerSel != Main.ServerSel ||
	               memcmp(Saved.Servers, Main.Servers, sizeof(struct MLGuiServer) * Main.ServerCount) != 0;

	if (!changed)
		return;
	if (SRV_Save(&Main) == ML_OK)
		Saved = Main;
	else
	{
		copy_text(Status, sizeof(Status), MLLoc_Str(MSG_GUI_SERVERS_SAVE_FAIL));
		printf("Moonlight: no se pudo guardar la lista de servidores (%s, error de DOS %ld)\n", SRV_FailStep, (long)SRV_FailIoErr);
	}
}

/* El servidor elegido pasa a host.address y host.port. FALSE (y un aviso en Status) si no se puede usar. */
static BOOL apply_server(struct MLPrefs *prefs)
{
	const struct MLGuiServer *s = &Main.Servers[Main.ServerSel];

	if (Main.ServerCount == 0 || Main.ServerSel >= Main.ServerCount || s->Address[0] == 0)
	{
		copy_text(Status, sizeof(Status), MLLoc_Str(MSG_GUI_SERVER_NOADDR));
		return FALSE;
	}
	if (MLP_SetFromText(prefs, "host.address", (CONST_STRPTR)s->Address) != ML_OK ||
	    MLP_SetNumber(prefs, MLPID_HostPort, s->Port ? (LONG)s->Port : 47989) != ML_OK)
	{
		copy_text(Status, sizeof(Status), MLLoc_Str(MSG_GUI_SERVER_BADADDR));
		return FALSE;
	}
	return TRUE;
}

/* ---- Las acciones ---------------------------------------------------------------------------------------------- */

static void fill_params(struct ML_ActionParams *ap, const struct MLPrefs *prefs)
{
	memset(ap, 0, sizeof(*ap));
	ap->Name = "Moonlight";
	ap->Host = (const char *)MLP_GetString(prefs, MLPID_HostAddress);
	ap->Port = (unsigned short)MLP_GetNumber(prefs, MLPID_HostPort);
	ap->KeyDir = (const char *)MLP_GetString(prefs, MLPID_KeyDir);
	ap->Say = say_status;
	ap->SayUser = NULL;
}

/* ---- Miniaturas de las aplicaciones ------------------------------------------------ */

/* Ruta del PNG de la aplicacion @i del servidor elegido en @path (de @size bytes). TRUE si se pudo formar. */
static BOOL thumb_path(const struct MLPrefs *prefs, ULONG i, char *path, int size)
{
	const struct MLGuiServer *s = &Main.Servers[Main.ServerSel];
	CONST_STRPTR artdir = MLP_GetString(prefs, MLPID_ArtDir);
	char key[ML_SERVERKEY_MAX + 1];

	if (!artdir || !*artdir || i >= Main.AppCount || !AppBuf[i].idOk)
		return FALSE;
	if (ML_ServerKey((const char *)s->Address, s->Port ? s->Port : DEFAULT_HTTP_PORT, key, (int)sizeof(key)) < 0)
		return FALSE;
	return ML_ArtPath((const char *)artdir, key, AppBuf[i].id, path, size) >= 0;
}

/*
 * Ruta de la imagen que se ensena para la aplicacion @i: su PNG de la cache o, si no lo tiene, <artdir>/default.png (la pone el
 * usuario). FALSE si no hay ninguna de las dos (o no hay miniaturas).
 */
static BOOL app_thumb(const struct MLPrefs *prefs, ULONG i, char *path, int size)
{
	if (!ArtOn || Main.ServerCount == 0 || Main.ServerSel >= Main.ServerCount || i >= Main.AppCount)
		return FALSE;
	if (thumb_path(prefs, i, path, size) && ML_ArtPngOk(path))
		return TRUE;
	/* sin caratula propia: la imagen por defecto del usuario, si la dejo en el cajon de caratulas */
	return ML_ArtDefaultPath((const char *)MLP_GetString(prefs, MLPID_ArtDir), path, size) >= 0 && ML_ArtPngOk(path);
}

/*
 * Deja en Main.ThumbPath la ruta de la imagen de la aplicacion elegida (API 1.16) y, con un plugin 1.17, en Main.AppThumb y
 * Main.AppId la de todas y su id (las fichas). Se llama antes de cada MLG_MainRunTagList(); la ventana las carga ella.
 */
static void load_thumb(const struct MLPrefs *prefs)
{
	char path[MLG_THUMB_PATH_SIZE];
	ULONG i;

	Main.ThumbPath[0] = 0;
	if (Main.AppCount > 0 && Main.AppSel < Main.AppCount && app_thumb(prefs, Main.AppSel, path, (int)sizeof(path)))
		copy_text((char *)Main.ThumbPath, sizeof(Main.ThumbPath), path);
	if (!cardsOn)
		return;
	for (i = 0; i < MLG_MAX_APPS; i++)
	{
		Main.AppThumb[i][0] = 0;
		Main.AppId[i] = 0;
		if (i >= Main.AppCount)
			continue;
		if (AppBuf[i].idOk)
			Main.AppId[i] = (ULONG)AppBuf[i].id;
		if (app_thumb(prefs, i, path, (int)sizeof(path)))
			copy_text((char *)Main.AppThumb[i], sizeof(Main.AppThumb[i]), path);
	}
}

/* Cuantas aplicaciones de la lista no tienen todavia un PNG en la cache (las que no tienen id no cuentan). */
static ULONG count_missing_thumbs(const struct MLPrefs *prefs)
{
	char path[MLG_THUMB_PATH_SIZE];
	ULONG i, missing = 0;

	for (i = 0; i < Main.AppCount; i++)
		if (thumb_path(prefs, i, path, (int)sizeof(path)) && !ML_ArtPngOk(path))
			missing++;
	return missing;
}

/*
 * Pide las miniaturas: las que faltan, o todas con @force. No hace nada sin miniaturas o si no falta ninguna (asi elegir un
 * servidor ya descargado no cuesta una peticion HTTPS mas). Devuelve en *made cuantas se hicieron y en *failed cuantas fallaron.
 */
static void fetch_art(const struct MLPrefs *prefs, BOOL force, int *made, int *failed)
{
	struct ML_ActionParams ap;
	struct ML_ArtOptions ao;

	*made = *failed = 0;
	if (!ArtOn || Main.AppCount == 0)
		return;
	if (!force && count_missing_thumbs(prefs) == 0)
		return;
	memset(&ao, 0, sizeof(ao));
	ao.ArtDir = (const char *)MLP_GetString(prefs, MLPID_ArtDir);
	ao.Force = force ? 1 : 0;
	fill_params(&ap, prefs);
	{
		struct JobArt ja;

		ja.ap = &ap;
		ja.ao = &ao;
		(void)run_job(job_art, &ja);
	}
	*made = ao.Made;
	*failed = ao.Failed;
}

/* Renovar caratulas: vuelve a bajar todas las del servidor elegido. */
static LONG do_art(const struct MLPrefs *prefs)
{
	int made, failed;

	if (Main.AppCount == 0)
	{
		copy_text(Status, sizeof(Status), MLLoc_Str(MSG_GUI_ART_NEEDLIST));
		return RETURN_WARN;
	}
	LastSay[0] = 0;
	fetch_art(prefs, TRUE, &made, &failed);
	sprintf(Status, MLLoc_Str(MSG_GUI_ART_RENEWED), (long)made, (long)failed);
	return failed > 0 && made == 0 ? RETURN_WARN : 0;
}

/* Actualizar: pide la lista de aplicaciones. Devuelve el codigo de la accion. */
static LONG do_refresh(const struct MLPrefs *prefs)
{
	struct ML_ActionParams ap;
	char old[96];
	LONG rc;
	int i;

	/* La aplicacion que habia elegida (o la de las preferencias), para volver a elegirla si sigue en la lista */
	old[0] = 0;
	if (Main.AppCount > 0 && Main.AppSel < Main.AppCount)
		copy_text(old, sizeof(old), AppBuf[Main.AppSel].title);
	else
		copy_text(old, sizeof(old), (const char *)MLP_GetString(prefs, MLPID_App));

	LastSay[0] = 0;
	fill_params(&ap, prefs);
	ap.Apps = AppBuf;
	ap.MaxApps = MLG_MAX_APPS;
	ap.Show = 0;
	rc = (LONG)run_job(job_list, &ap);
	if (rc != 0)
	{
		Main.AppCount = 0; /* AppBuf puede haber quedado a medias */
		Main.AppSel = 0;
		if (rc == 10)
			copy_text(Status, sizeof(Status), MLLoc_Str(MSG_GUI_PAIR_FIRST));
		else
			sprintf(Status, MLLoc_Str(MSG_GUI_LIST_FAIL), (long)rc, LastSay);
		return rc;
	}
	Main.AppCount = (ULONG)(ap.AppCount > MLG_MAX_APPS ? MLG_MAX_APPS : ap.AppCount);
	Main.AppSel = 0;
	for (i = 0; i < (int)Main.AppCount; i++)
	{
		utf8_to_latin1(Main.Apps[i], sizeof(Main.Apps[i]), AppBuf[i].title);
		if (same_text(old, AppBuf[i].title))
			Main.AppSel = (ULONG)i;
	}
	sprintf(Status, MLLoc_Str(MSG_GUI_APPS_COUNT), (long)Main.AppCount);
	{
		/* Las caratulas que falten; el texto de estado queda con el resultado */
		int made, failed;

		fetch_art(prefs, FALSE, &made, &failed);
		if (made > 0 || failed > 0)
			sprintf(Status, MLLoc_Str(MSG_GUI_APPS_COUNT_ART), (long)Main.AppCount, (long)made, (long)failed);
	}
	return 0;
}

/* Emparejar y, si sale bien, pedir la lista de aplicaciones. */
static LONG do_pair(const struct MLPrefs *prefs)
{
	struct ML_ActionParams ap;
	LONG rc;

	LastSay[0] = 0;
	fill_params(&ap, prefs);
	PairLine[0] = 0;
	if (Plug.Info.ApiMinor >= NOTICE_API_MINOR)
		ap.Notice = notice_window;
	if (Plug.Info.ApiMinor >= CANCEL_API_MINOR)
		ap.Poll = pair_poll;
	rc = (LONG)ML_ActionPair(&ap);
	if (rc != 0)
	{
		sprintf(Status, MLLoc_Str(MSG_GUI_PAIR_FAIL), (long)rc, LastSay);
		return rc;
	}
	put_status((CONST_STRPTR)MLLoc_Str(MSG_GUI_PAIRED_LISTING), 2);
	rc = do_refresh(prefs);
	if (rc == 0)
		copy_text(Status, sizeof(Status), MLLoc_Str(MSG_GUI_PAIRED));
	return rc;
}

static LONG do_close_app(const struct MLPrefs *prefs)
{
	struct ML_ActionParams ap;
	LONG rc;

	LastSay[0] = 0;
	fill_params(&ap, prefs);
	rc = (LONG)run_job(job_quit, &ap);
	if (rc == 0)
		copy_text(Status, sizeof(Status), MLLoc_Str(MSG_GUI_APP_CLOSED));
	else
		sprintf(Status, MLLoc_Str(MSG_GUI_CLOSE_FAIL), (long)rc, LastSay);
	return rc;
}

/* ---- Puerto ARexx (0.1.257, docs/AREXX.md) ---------------------------------------------------------------------- */

static BOOL RexxOn;                 /* el puerto esta abierto */
static LONG RexxTest;               /* 0.1.283, prueba A/B: variable MLNOREXX; 1 = sin puerto, 2 = con puerto pero sin atenderlo durante la sesion */
static struct MLPrefs *RexxPrefs;   /* las preferencias en uso, para session_poll() */

/* Abre el puerto y dice en la consola su nombre y el numero de senal que le toco (0.1.284: diagnostico). */
static BOOL rexx_open(void)
{
	BOOL ok = MLRexx_Open();

	if (ok)
	{
		ULONG mask = MLRexx_SigMask(), bit = 0;

		while (bit < 31 && !(mask & (1UL << bit)))
			bit++;
		printf("Moonlight: puerto ARexx %s (senal %lu)\n", MLRexx_PortName(), (unsigned long)bit);
	}
	return ok;
}

static const char *rx_server(ULONG i)
{
	return i < MLG_MAX_SERVERS ? (const char *)Main.Servers[i].Name : "";
}

static const char *rx_app(ULONG i)
{
	return i < MLG_MAX_APPS ? (const char *)Main.Apps[i] : "";
}

static int rx_stats(struct MLRexxStats *out)
{
	struct ML_StreamSnap sn;

	if (!ML_StreamSnapshot(&sn))
		return 0;
	out->Width = sn.Width;
	out->Height = sn.Height;
	out->Fps = sn.Fps;
	out->Recv10 = sn.Recv10;
	out->Decoded10 = sn.Decoded10;
	out->Shown10 = sn.Shown10;
	out->Kbps = sn.Kbps;
	out->Loss10 = sn.Loss10;
	out->Host10 = sn.Host10;
	out->RttMs = sn.RttMs;
	out->CpuFree = sn.CpuFree;
	return 1;
}

/* Atiende las ordenes del puerto; @streaming TRUE dentro de la sesion. */
static void rexx_service(BOOL streaming, struct MLRexxReq *req)
{
	struct MLRexxInfo info;

	info.Streaming = streaming ? 1 : 0;
	info.Windowed = RexxPrefs && MLP_GetNumber(RexxPrefs, MLPID_VideoWindowed) ? 1 : 0;
	info.ServerCount = Main.ServerCount;
	info.ServerSel = Main.ServerSel;
	info.AppCount = Main.AppCount;
	info.AppSel = Main.AppSel;
	info.ServerName = rx_server;
	info.AppName = rx_app;
	info.Stats = rx_stats;
	MLRexx_Service(&info, req);
}

/* START: el servidor, la aplicacion y las opciones de video pedidos valen desde ya (como lo de la zona rapida). */
static void rexx_apply(struct MLPrefs *prefs, const struct MLRexxReq *rq)
{
	if (rq->Server >= 0 && (ULONG)rq->Server < Main.ServerCount)
		Main.ServerSel = (ULONG)rq->Server;
	if (rq->App >= 0 && (ULONG)rq->App < Main.AppCount)
		Main.AppSel = (ULONG)rq->App;
	if (rq->Width > 0)
		MLP_SetNumber(prefs, MLPID_VideoWidth, rq->Width);
	if (rq->Height > 0)
		MLP_SetNumber(prefs, MLPID_VideoHeight, rq->Height);
	if (rq->Fps > 0)
		MLP_SetNumber(prefs, MLPID_VideoFps, rq->Fps);
	if (rq->Depth > 0)
		MLP_SetNumber(prefs, MLPID_VideoDepth, rq->Depth);
	if (rq->Windowed >= 0)
		MLP_SetNumber(prefs, MLPID_VideoWindowed, rq->Windowed ? 1 : 0);
}

/* Durante la sesion (ML_StreamParams.Poll): una pasada de la ventana; distinto de 0 si se pulso Desconectar. La primera llamada
 * (got = 0) pone la ventana en modo sesion. */
static int session_poll(unsigned long got, unsigned long *mask, void *user)
{
	struct TagItem tags[4];
	ULONG m = 0;
	LONG rc;

	(void)user;
	if (got == 0 && Main.ServerSel < Main.ServerCount && Main.AppSel < Main.AppCount && Main.AppId[Main.AppSel] != 0)
		Main.ServerGame[Main.ServerSel] = Main.AppId[Main.AppSel]; /* 0.3.27: la aplicacion que se lanza ya esta en marcha en el servidor: la ficha lo dice sin esperar al final de la sesion */
	tags[0].ti_Tag = MLGA_SigMaskPtr;
	tags[0].ti_Data = (ULONG)&m;
	tags[1].ti_Tag = got == 0 ? MLGA_Session : TAG_IGNORE;
	tags[1].ti_Data = 1;
	tags[2].ti_Tag = got == 0 ? MLGA_Refresh : TAG_IGNORE;
	tags[2].ti_Data = (ULONG)&Main;
	tags[3].ti_Tag = TAG_DONE;
	tags[3].ti_Data = 0;
	rc = MLGui_MainStatusTagList(Plug.Base, Gui, NULL, tags);
	if (rc == MLGX_ScreenChanged)
	{
		/* 0.4.8 (API 1.34): la ventana principal se (re)abrio; si ahora esta en otra pantalla, la ventana de video la sigue (iconizar y volver a abrir en la misma no cambia nada) */
		char screen[MLG_SCREENNAME];

		if (GUIM_ScreenName(screen, sizeof(screen)))
			ML_StreamFollowScreen(screen);
		rc = ML_OK;
	}
	if (PendingStop != 0)
	{
		rc = PendingStop;                            /* 0.3.1: el Desconectar que se leyo dentro de GUIM_SessionNotice */
		PendingStop = 0;
	}
	if (RexxOn && RexxTest != 2)
	{
		struct MLRexxReq rq;

		m |= MLRexx_SigMask();
		rexx_service(TRUE, &rq);
		if (rq.Kind == MLREXX_QUIT)
		{
			QuitReq = TRUE;
			rc = MLGX_Stop;
		}
		else if (rq.Kind == MLREXX_STOP)
			rc = MLGX_Stop;
	}
	*mask = m;
	if (rc == MLGX_StopExit)
		QuitReq = TRUE;
	return rc == MLGX_Stop || rc == MLGX_StopExit;
}

/* Sale del modo sesion: Desconectar vuelve a estar deshabilitado y la ventana sigue abierta. */
static void session_end(void)
{
	struct TagItem tags[2];

	tags[0].ti_Tag = MLGA_Session;
	tags[0].ti_Data = 0;
	tags[1].ti_Tag = TAG_DONE;
	tags[1].ti_Data = 0;
	MLGui_MainStatusTagList(Plug.Base, Gui, NULL, tags);
}

/*
 * 0.4.11: la pregunta de cerrar la aplicacion en ejecucion, la misma para Iniciar con otra en marcha (confirm_replace_running) y para el boton
 * Cerrar aplicacion, como Moonlight-Qt (AppView.qml: doQuitGame() y el lanzamiento de otra aplicacion abren el mismo quitAppDialog). Texto
 * MSG_GUI_CONFIRM_CLOSE con Si y No (MLGM_Ask, API 1.21). TRUE = Si; FALSE = No (deja el aviso de cancelado en Status).
 */
static BOOL ask_close_running(void)
{
	struct TagItem tags[3];

	tags[0].ti_Tag = MLGA_MessageKind;
	tags[0].ti_Data = MLGM_Ask;
	tags[1].ti_Tag = MLGA_Title;
	tags[1].ti_Data = (ULONG)GUI_TITLE;
	tags[2].ti_Tag = TAG_DONE;
	tags[2].ti_Data = 0;
	if (MLGui_MessageTagList(Plug.Base, Gui, (CONST_STRPTR)MLLoc_Str(MSG_GUI_CONFIRM_CLOSE), tags) != 1)
	{
		copy_text(Status, sizeof(Status), MLLoc_Str(MSG_GUI_CANCELLED));
		return FALSE;
	}
	return TRUE;
}

/*
 * Antes de Iniciar (0.1.220): si en el servidor esta en marcha OTRA aplicacion distinta de la elegida, el servidor reanudaria la
 * que corre (/resume), asi que se pregunta como Moonlight-Qt (AppView.qml, quitAppDialog): "Estas seguro de cerrar la aplicacion en ejecucion?
 * Todo dato sin salvar se perdera." (el texto del usuario) con Si y No, que muestra el plugin (MLGM_Ask). Si: se cierra la que corre (ML_ActionQuit) y
 * sigue el inicio de la elegida; si falla el cierre, no se inicia. No: no pasa nada. TRUE = seguir con el inicio; FALSE = no
 * (en *@rc, el codigo de la accion).
 */
static BOOL confirm_replace_running(const struct MLPrefs *prefs, LONG *rc)
{
	ULONG sel = Main.ServerSel, game;

	*rc = 0;
	if (Plug.Info.ApiMinor < ASK_API_MINOR || Main.ServerCount == 0 || sel >= Main.ServerCount || Main.AppCount == 0 ||
	    Main.AppSel >= Main.AppCount || !AppBuf[Main.AppSel].idOk)
		return TRUE;
	game = Main.ServerGame[sel];
	if (game == 0 || game == (ULONG)AppBuf[Main.AppSel].id)
		return TRUE; /* nada en marcha, o la elegida es la que corre: se reanuda sin preguntar */
	if (!ask_close_running())
		return FALSE;
	put_status((CONST_STRPTR)MLLoc_Str(MSG_GUI_CLOSING_APP), 2);
	*rc = do_close_app(prefs);
	if (*rc != 0)
		return FALSE; /* do_close_app dejo el motivo en Status */
	Main.ServerGame[sel] = 0;
	return TRUE;
}

/* Conectar: hace la sesion (con la ventana abierta si el plugin es 1.18) y deja en Status como acabo. */
static LONG do_connect(struct MLPrefs *prefs, const struct GUIM_Ops *ops)
{
	char summary[100];
	LONG rc;

	if (Main.AppCount > 0 && Main.AppSel < Main.AppCount &&
	    MLP_SetFromText(prefs, "host.app", (CONST_STRPTR)AppBuf[Main.AppSel].title) != ML_OK)
	{
		copy_text(Status, sizeof(Status), MLLoc_Str(MSG_GUI_APP_BADNAME));
		return RETURN_ERROR;
	}
	summary[0] = 0;
	PendingStop = 0;
	info_notice("");                                 /* 0.3.1: un aviso de una sesion anterior se cierra al empezar otra */
	if (Plug.Info.ApiMinor >= SESSION_API_MINOR)
	{
		/* 0.1.162: la ventana sigue abierta durante la sesion, con Desconectar */
		put_status((CONST_STRPTR)MLLoc_Str(MSG_GUI_SESSION_RUNNING), 1);
		rc = ops->Stream(prefs, summary, sizeof(summary), session_poll, NULL);
		session_end();
	}
	else
	{
		MLGui_MainClose(Plug.Base, Gui); /* un plugin anterior: la ventana se cierra y se vuelve a abrir al acabar */
		rc = ops->Stream(prefs, summary, sizeof(summary), NULL, NULL);
	}
	/* 0.3.1: si el fin no fue normal, una ventana con el motivo, que se queda hasta que el usuario la cierre */
	{
		char endText[200];

		if (ML_StreamEndNotice(endText, sizeof(endText)))
			info_notice(endText);
	}
	/* 0.1.253: @summary ya trae solo la palabra del veredicto (main.c, window_stream), traducida; la explicacion queda en la consola y el registro */
	sprintf(Status, MLLoc_Str(MSG_GUI_SESSION_ENDED), (long)rc, summary[0] ? ": " : "", summary);
	return rc;
}

/* ---- Buscar servidores, estado y aplicaciones automaticas (0.1.121) ------------------------------ */

/* Una vez por segundo durante la busqueda: los segundos que faltan, en la linea de estado. */
static void discover_tick(int secondsLeft, void *user)
{
	char line[64];

	(void)user;
	sprintf(line, MLLoc_Str(MSG_GUI_FINDING), (long)secondsLeft);
	post_status(line);
}

static long job_find(void *a)
{
	struct JobFind *j = (struct JobFind *)a;

	j->n = ML_Discover(&Mdns, j->di, discover_tick, NULL);
	return 0;
}

/* Buscar por mDNS y anadir a la lista lo que no estaba. Deja en Found el resumen. Devuelve 0, o un codigo de aviso si no se pudo buscar. */
static LONG do_find(void)
{
	ML_DiscoverInfo di;
	int n, i, added = 0, full = 0;

	Found[0] = 0;
	ML_MdnsInit(&Mdns);
	{
		struct JobFind jf;

		jf.di = &di;
		jf.n = 0;
		(void)run_job(job_find, &jf);
		n = jf.n;
	}
	if (n == ML_DISCOVER_E_NET)
	{
		copy_text(Found, sizeof(Found), MLLoc_Str(MSG_GUI_FIND_NONET));
		return RETURN_WARN;
	}
	if (n == ML_DISCOVER_E_SOCK)
	{
		sprintf(Found, MLLoc_Str(MSG_GUI_FIND_NOSOCK), (long)di.error);
		return RETURN_WARN;
	}
	if (n == ML_DISCOVER_E_SEND)
	{
		sprintf(Found, MLLoc_Str(MSG_GUI_FIND_NOSEND), (long)di.error);
		return RETURN_WARN;
	}
	for (i = 0; i < n; i++)
	{
		ML_MdnsServer sv;
		char addr[20];

		if (ML_MdnsGet(&Mdns, i, &sv) != 0)
			continue;
		sprintf(addr, "%lu.%lu.%lu.%lu", (sv.addr >> 24) & 255, (sv.addr >> 16) & 255, (sv.addr >> 8) & 255, sv.addr & 255);
		switch (SRV_Merge(&Main, sv.name, addr, (ULONG)sv.port))
		{
		case SRV_MERGE_ADDED:
			added++;
			break;
		case SRV_MERGE_FULL:
			full++;
			break;
		default:
			break;
		}
	}
	sprintf(Found, MLLoc_Str(MSG_GUI_FOUND), (long)n, (long)added);
	if (full)
		strcat(Found, MLLoc_Str(MSG_GUI_FOUND_FULL));
	if (!di.port5353)
		strcat(Found, MLLoc_Str(MSG_GUI_FOUND_PORT));
	return 0;
}

/* Comprueba el estado de los servidores de la lista de @first a @last (sin incluir). */
static LONG do_probe(const struct MLPrefs *prefs, ULONG first, ULONG last)
{
	struct ML_ActionParams ap;
	ULONG i, count = last - first;
	LONG rc;

	if (count == 0 || count > MLG_MAX_SERVERS)
		return 0;
	for (i = 0; i < count; i++)
	{
		const struct MLGuiServer *s = &Main.Servers[first + i];

		Probes[i].Host = (const char *)s->Address;
		Probes[i].Port = (unsigned short)s->Port;
	}
	LastSay[0] = 0;
	fill_params(&ap, prefs);
	{
		struct JobProbe jp;

		jp.ap = &ap;
		jp.pr = Probes;
		jp.count = (int)count;
		rc = (LONG)run_job(job_probe, &jp);
	}
	if (rc != 0)
	{
		copy_text(Status, sizeof(Status), MLLoc_Str(MSG_GUI_PROBE_FAIL));
		return rc;
	}
	for (i = 0; i < count; i++)
	{
		ULONG k = first + i;

		if (Main.Servers[k].Address[0] == 0)
		{
			Main.ServerState[k] = MLGS_Unknown; /* una entrada en blanco no es un servidor */
			Main.ServerPaired[k] = MLGP_Unknown;
			Main.ServerGame[k] = 0;
			continue;
		}
		Main.ServerState[k] = Probes[i].Online ? MLGS_Online : MLGS_Offline;
		Main.ServerPaired[k] = (ULONG)Probes[i].Paired; /* ML_PROBE_* y MLGP_* tienen los mismos valores */
		Main.ServerGame[k] = (ULONG)(Probes[i].Game > 0 ? Probes[i].Game : 0);
	}
	return 0;
}

/*
 * Tras una sesion o tras Cerrar app: vuelve a preguntar el estado del servidor elegido, para que la lista, la cabecera, la marca
 * EN MARCHA y Iniciar/Reanudar digan lo que hay ahora (antes el juego en marcha se quedaba como estaba al abrir la ventana).
 * El texto de estado de la accion se conserva; si la comprobacion falla se queda el aviso de do_probe.
 */
static void reprobe_selected(const struct MLPrefs *prefs)
{
	char keep[STATUS_SIZE];

	if (Main.ServerCount == 0 || Main.ServerSel >= Main.ServerCount)
		return;
	copy_text(keep, sizeof(keep), Status);
	if (do_probe(prefs, Main.ServerSel, Main.ServerSel + 1) == 0)
		copy_text(Status, sizeof(Status), keep);
}

/*
 * Aplicaciones del servidor elegido, solo si esta en linea y emparejado. Si @keep es FALSE la lista
 * anterior se descarta antes (era de otro servidor). Deja el motivo en Status cuando no se piden.
 */
static LONG auto_apps(struct MLPrefs *prefs, BOOL keep)
{
	ULONG sel = Main.ServerSel;

	if (!keep)
	{
		Main.AppCount = 0;
		Main.AppSel = 0;
	}
	if (Main.ServerCount == 0 || sel >= Main.ServerCount || Main.Servers[sel].Address[0] == 0)
		return 0;
	if (Main.ServerState[sel] == MLGS_Offline)
	{
		Main.AppCount = 0;
		copy_text(Status, sizeof(Status), MLLoc_Str(MSG_GUI_SERVER_OFFLINE));
		return 0;
	}
	if (Main.ServerState[sel] != MLGS_Online)
		return 0;
	if (Main.ServerPaired[sel] != MLGP_Yes)
	{
		Main.AppCount = 0;
		copy_text(Status, sizeof(Status), MLLoc_Str(MSG_GUI_SERVER_NEEDPAIR));
		return 0;
	}
	if (!apply_server(prefs))
		return RETURN_ERROR;
	return do_refresh(prefs);
}

/*
 * Al arrancar (0.1.219), tras buscar y comprobar: elige el servidor que esta en linea. Si el elegido (el de la ultima vez) esta en
 * linea, se queda; si no, el primero en linea de los GUARDADOS (por orden de la lista: los que ya estaban en el disco, Saved) y, si
 * ninguno guardado lo esta, el primero en linea de los encontrados ahora. Si no hay ninguno en linea no cambia nada. TRUE si cambio.
 */
static BOOL pick_online_server(void)
{
	ULONG i, saved = Saved.ServerCount < Main.ServerCount ? Saved.ServerCount : Main.ServerCount;

	if (Main.ServerCount == 0 || (Main.ServerSel < Main.ServerCount && Main.ServerState[Main.ServerSel] == MLGS_Online))
		return FALSE;
	for (i = 0; i < Main.ServerCount; i++)
		if (Main.ServerState[i] == MLGS_Online && i < saved)
		{
			Main.ServerSel = i;
			return TRUE;
		}
	for (i = saved; i < Main.ServerCount; i++)
		if (Main.ServerState[i] == MLGS_Online)
		{
			Main.ServerSel = i;
			return TRUE;
		}
	return FALSE;
}

static BOOL StartupFind; /* la proxima Buscar es la del arranque: tambien elige el servidor en linea */

/* Buscar: servidores nuevos, estado de todos y aplicaciones del elegido. */
static LONG do_find_all(struct MLPrefs *prefs)
{
	LONG r, worst;
	char tail[STATUS_SIZE];
	BOOL picked = FALSE;

	r = do_find();
	worst = r;
	Status[0] = 0;
	{
		/* Se comprueban tambien los de la lista escrita a mano aunque la busqueda no haya podido salir */
		LONG p = do_probe(prefs, 0, Main.ServerCount);

		if (p != 0)
			worst = p;
		else if (Main.ServerCount > 0)
		{
			LONG a;

			if (StartupFind)
				picked = pick_online_server();
			StartupFind = FALSE;
			a = auto_apps(prefs, TRUE);

			if (a != 0)
				worst = a;
		}
	}
	StartupFind = FALSE;
	if (picked)
	{
		char nm[40];

		sprintf(nm, MLLoc_Str(MSG_GUI_FOUND_PICKED), (const char *)Main.Servers[Main.ServerSel].Name);
		strcat(Found, nm);
	}
	/* El resumen de la busqueda va delante del motivo o del numero de aplicaciones */
	copy_text(tail, sizeof(tail), Status);
	if (tail[0])
		sprintf(Status, "%.70s. %.80s", Found, tail);
	else
		copy_text(Status, sizeof(Status), Found);
	return worst;
}


/*
 * 0.3.23: sondeo automatico del servidor elegido, como Moonlight-Qt (computermanager.cpp: un hilo por servidor, cada 3 s). Un temporizador
 * (timer.device) avisa por MLGA_ExtraSigMask, junto a la senal del puerto ARexx; el plugin devuelve MLGX_Signal y aqui se hace la comprobacion
 * con run_job (en un proceso aparte, sin deshabilitar los controles). Si el estado, el emparejado o la aplicacion en marcha cambian, la
 * ventana se pone al dia sola (y si el servidor se acaba de poner en linea o de caer, tambien su lista de aplicaciones); si no cambia nada el
 * plugin no toca la ventana (no parpadea). Un servidor apagado solo se mira cada POLL_OFFLINE_EVERY avisos (la conexion TCP espera 2 s).
 * Los clics que lleguen mientras dura la comprobacion se descartan (unos 0,2 s si esta en linea).
 */
#define POLL_SECS 3
#define POLL_OFFLINE_EVERY 5
static struct MsgPort *PollPort;
static struct timerequest *PollReq;
static BOOL PollOpen, PollOut;
static ULONG PollTick;

static void poll_close(void)
{
	if (PollOut)
	{
		AbortIO((struct IORequest *)PollReq);
		WaitIO((struct IORequest *)PollReq);
		PollOut = FALSE;
	}
	if (PollOpen)
		CloseDevice((struct IORequest *)PollReq);
	PollOpen = FALSE;
	if (PollReq)
		DeleteIORequest((struct IORequest *)PollReq);
	PollReq = 0;
	if (PollPort)
		DeleteMsgPort(PollPort);
	PollPort = 0;
}

static void poll_arm(void)
{
	if (!PollOpen || PollOut)
		return;
	PollReq->tr_node.io_Command = TR_ADDREQUEST;
	PollReq->tr_time.tv_secs = POLL_SECS;
	PollReq->tr_time.tv_micro = 0;
	SendIO((struct IORequest *)PollReq);
	PollOut = TRUE;
}

static void poll_open(void)
{
	PollPort = CreateMsgPort();
	if (!PollPort)
		return;
	PollReq = (struct timerequest *)CreateIORequest(PollPort, sizeof(struct timerequest));
	if (!PollReq || OpenDevice((CONST_STRPTR)TIMERNAME, UNIT_VBLANK, (struct IORequest *)PollReq, 0) != 0)
	{
		poll_close();
		return;
	}
	PollOpen = TRUE;
	poll_arm();
}

static ULONG poll_mask(void)
{
	return PollOpen ? 1UL << PollPort->mp_SigBit : 0;
}

/* TRUE si el plazo ha vencido (y recoge el aviso); hay que volver a armarlo con poll_arm(). */
static BOOL poll_due(void)
{
	if (!PollOut || !GetMsg(PollPort))
		return FALSE;
	PollOut = FALSE;
	return TRUE;
}

static void auto_poll(struct MLPrefs *prefs)
{
	ULONG sel = Main.ServerSel, st, pa, ga;
	LONG rcp;
	char keep[STATUS_SIZE];
	BOOL changed;

	if (Main.ServerCount == 0 || sel >= Main.ServerCount || Main.Servers[sel].Address[0] == 0)
		return;
	if (Main.ServerState[sel] == MLGS_Offline && (++PollTick % POLL_OFFLINE_EVERY) != 0)
		return;
	st = Main.ServerState[sel];
	pa = Main.ServerPaired[sel];
	copy_text(keep, sizeof(keep), Status);
	ga = Main.ServerGame[sel];
	JobQuiet = TRUE;
	PollCancel = 0;
	ML_SockIoSetWaitHook(poll_cancel_hook, NULL);
	rcp = do_probe(prefs, sel, sel + 1);
	ML_SockIoSetWaitHook(NULL, NULL);
	JobQuiet = FALSE;
	if (PollCancel || rcp != 0)
	{
		if (PollCancel)
		{
			/* cortado por un clic: lo que dijo el sondeo a medias no vale */
			Main.ServerState[sel] = st;
			Main.ServerPaired[sel] = pa;
			Main.ServerGame[sel] = ga;
			PollCancel = 0;
		}
		copy_text(Status, sizeof(Status), keep);
		return;
	}
	copy_text(Status, sizeof(Status), keep); /* el sondeo no cambia el texto de estado */
	changed = Main.ServerState[sel] != st || Main.ServerPaired[sel] != pa;
	if (changed)
		(void)auto_apps(prefs, FALSE); /* ahora en linea (su lista) o caido (sin lista y el motivo) */
}

/* Se eligio otro servidor: su estado y, si esta emparejado, sus aplicaciones. */
static LONG do_select(struct MLPrefs *prefs, BOOL autoWork)
{
	LONG r = 0;

	if (!autoWork)
	{
		Main.AppCount = 0; /* la lista era del servidor anterior */
		Main.AppSel = 0;
		return 0;
	}
	if (Main.ServerCount > 0 && Main.ServerSel < Main.ServerCount)
		r = do_probe(prefs, Main.ServerSel, Main.ServerSel + 1);
	if (r == 0)
		r = auto_apps(prefs, FALSE);
	return r;
}

/* ---- Interfaz: abrir un sabor y cambiar de plugin al vuelo (0.1.213) ----------------------------------------------- */

/* Una linea con la memoria libre en este momento, para localizar fugas (0.1.214): "Moonlight: memoria libre <que>: N bytes". */
static void memline(const char *what)
{
	printf("Moonlight: memoria libre %s: %lu bytes\n", what, (unsigned long)AvailMem(MEMF_ANY));
}

static BOOL FirstRun; /* la proxima MLG_MainRunTagList() abre la ventana: se mide lo que cuesta (0.1.214) */

/* Crea el sabor del plugin @plug (MLG_OpenTagList). NULL si no se pudo; el motivo, en *@err. */
/* El titulo de la ventana (0.1.278): "Moonlight 0.1.278 [MOONLIGHT.1]" si el puerto ARexx esta abierto y @plug lo atiende; si no, sin el
 * puerto. Dos buffers que se alternan: el plugin guarda el puntero y, al cambiar de interfaz al vuelo, la ventana vieja sigue viva. */
static const char *window_title(const struct MLPlugin *plug)
{
	static char buf[2][96];
	static ULONG which;
	char *b = buf[which++ & 1];

	if (RexxOn && plug->Info.ApiMinor >= REXX_API_MINOR && MLRexx_PortName()[0])
		sprintf(b, "%s [%s]", GUI_TITLE, MLRexx_PortName());
	else
		sprintf(b, "%s", GUI_TITLE);
	return b;
}

static APTR open_gui(const struct MLPlugin *plug, LONG *err)
{
	struct TagItem tags[3];

	tags[0].ti_Tag = MLGA_Title;
	tags[0].ti_Data = (ULONG)window_title(plug);
	tags[1].ti_Tag = MLPA_ErrorPtr;
	tags[1].ti_Data = (ULONG)err;
	tags[2].ti_Tag = TAG_DONE;
	tags[2].ti_Data = 0;
	return MLPlug_OpenTagList(plug->Base, tags);
}

/* Lo que depende de la version de la API del plugin cargado y de las preferencias. */
static void set_caps(const struct MLPrefs *prefs, BOOL *canFind, BOOL *autoWork)
{
	ArtOn = Plug.Info.ApiMinor >= ART_API_MINOR && MLP_GetString(prefs, MLPID_ArtDir) && *MLP_GetString(prefs, MLPID_ArtDir);
	cardsOn = Plug.Info.ApiMinor >= CARDS_API_MINOR;
	quickOn = Plug.Info.ApiMinor >= QUICK_API_MINOR;
	/* Buscar y comprobar al abrir (net.discover) solo si el plugin sabe pintarlo y devolver la accion con la ventana abierta */
	*canFind = Plug.Info.ApiMinor >= FIND_API_MINOR;
	*autoWork = *canFind && MLP_GetNumber(prefs, MLPID_NetDiscover) != 0;
}

/* TRUE si el plugin @p sirve para la ventana principal (version de la API y tabla de funciones hasta MLG_MainClose). */
static BOOL gui_usable(const struct MLPlugin *p)
{
	return p->Info.ApiMinor >= MIN_API_MINOR && (ULONG)p->Base->lib_NegSize >= (4 + MIN_POSITIONS) * 6;
}

/*
 * Cambia la interfaz por la que pide module.gui si es otro plugin que el cargado (0.1.213). TRUE si cambio.
 * El orden evita quedarse sin ventana y sin fugas:
 *   1. se abre el plugin pedido y se crea su sabor (OpenTagList). Si algo falla (no existe, API vieja, falta MUI o ReAction)
 *      no se ha tocado nada: se sigue con el actual y Status lo dice;
 *   2. se guarda la lista de servidores y se cierran la ventana principal y el sabor viejo (sueltan sus objetos y bibliotecas);
 *   3. se descarga el plugin viejo con el idioma de exec.doc: RemLibrary() con el plugin todavia abierto lo marca para
 *      descargar (plugcore.c: ml_LibExpunge pone LIBF_DELEXP porque hay una apertura) y el CloseLibrary() siguiente lo expulsa
 *      de memoria (ml_LibClose llama a ml_LibExpunge, que devuelve la lista de segmentos y exec la descarga). Asi no hay un
 *      puntero a una biblioteca ya cerrada ni una carrera con el sistema cuando falta memoria;
 *   4. el nuevo pasa a ser el actual. La ventana nueva se abre con los datos de Main: nada se pierde, salvo la posicion de la ventana.
 * La consola dice la memoria libre antes y despues y si el plugin viejo se descargo, para vigilar fugas al cambiar varias veces.
 */
static BOOL switch_gui(const struct MLPrefs *prefs)
{
	struct MLPlugin next, old;
	APTR next_gui;
	LONG rc, err = ML_OK;
	ULONG before, after;
	char old_name[64], old_file[64];
	struct Node *still;
	ULONG i;
	BOOL openedRexx = FALSE;

	rc = PLG_Open(MLMK_Gui, MLP_GetString(prefs, MLPID_ModuleGui), &next);
	if (rc != ML_OK)
	{
		copy_text(Status, sizeof(Status), MLLoc_Str(MSG_GUI_GUI_NOTFOUND));
		return FALSE;
	}
	if (same_text((const char *)next.Info.Name, (const char *)Plug.Info.Name))
	{
		PLG_Close(&next); /* es la que ya esta: solo se deshace la apertura de la comprobacion */
		return FALSE;
	}
	if (!gui_usable(&next))
	{
		sprintf(Status, MLLoc_Str(MSG_GUI_GUI_BADAPI), (const char *)next.Info.Name,
		        (unsigned long)next.Info.ApiMinor);
		PLG_Close(&next);
		return FALSE;
	}
	if (!RexxOn && next.Info.ApiMinor >= REXX_API_MINOR) /* 0.1.278: se arranco con un plugin sin puerto (API vieja) y el nuevo si lo atiende */
	{
		RexxOn = rexx_open();
		openedRexx = RexxOn;
	}
	next_gui = open_gui(&next, &err);
	if (!next_gui)
	{
		if (openedRexx)
		{
			MLRexx_Close();
			RexxOn = FALSE;
		}
		sprintf(Status, MLLoc_Str(MSG_GUI_GUI_OPENFAIL), (const char *)next.Info.Name,
		        (long)(err != ML_OK ? err : MLERR_NODEVICE));
		PLG_Close(&next);
		return FALSE;
	}

	before = AvailMem(MEMF_ANY);
	save_servers();
	memline("con la ventana vieja abierta");
	MLGui_MainClose(Plug.Base, Gui);
	memline("sin la ventana vieja");
	MLPlug_Close(Plug.Base, Gui);
	memline("sin el sabor viejo");
	old = Plug;
	/* el nombre con el que esta en la lista de bibliotecas, copiado ahora: tras descargarla su memoria ya no existe */
	for (i = 0; old.Base->lib_Node.ln_Name && old.Base->lib_Node.ln_Name[i] && i < sizeof(old_file) - 1; i++)
		old_file[i] = old.Base->lib_Node.ln_Name[i];
	old_file[i] = 0;
	copy_text(old_name, sizeof(old_name), (const char *)old.Info.Name);
	Plug = next;
	Gui = next_gui;
	Forbid(); /* como el ejemplo FlushLibrary de exec.doc; con el plugin abierto, ml_LibExpunge solo pone LIBF_DELEXP */
	RemLibrary(old.Base);
	Permit();
	PLG_Close(&old); /* el ultimo CloseLibrary: descarga */

	Forbid();
	still = old_file[0] ? FindName(&SysBase->LibList, (CONST_STRPTR)old_file) : 0;
	Permit();
	after = AvailMem(MEMF_ANY);
	FirstRun = TRUE;
	printf("Moonlight: interfaz cambiada de %s a %s (memoria libre %lu -> %lu bytes; la anterior %s)\n", old_name, (const char *)Plug.Info.Name,
	       (unsigned long)before, (unsigned long)after, still ? "sigue en memoria" : "descargada");
	sprintf(Status, MLLoc_Str(MSG_GUI_GUI_CHANGED), (const char *)Plug.Info.Name);
	return TRUE;
}

/* ---- Programa -------------------------------------------------------------------------------------------------- */

static LONG gui_run(struct MLPrefs *prefs, CONST_STRPTR gui_name, const struct GUIM_Ops *ops)
{
	LONG err = ML_OK, rc, worst = RETURN_OK;
	BOOL canFind, autoWork;
	ULONG startAction;

	rc = PLG_Open(MLMK_Gui, gui_name, &Plug);
	if (rc == MLERR_NODEVICE)
	{
		if (gui_name && *gui_name)
			printf(MLLoc_Str(MSG_GUI_NOPLUGIN), (const char *)gui_name, ML_PLUG_DRAWER);   /* 0.1.246: con el nombre pedido */
		else
			printf(MLLoc_Str(MSG_GUI_NOPLUGIN_ANY), ML_PLUG_DRAWER);
		return RETURN_ERROR;
	}
	if (rc == MLERR_API)
	{
		printf("%s", MLLoc_Str(MSG_GUI_PLUGIN_OTHERAPI));
		return RETURN_ERROR;
	}
	if (rc != ML_OK)
	{
		printf(MLLoc_Str(MSG_GUI_PLUGIN_FAILED), (long)rc);
		return RETURN_FAIL;
	}
	if (Plug.Info.ApiMinor < MIN_API_MINOR || (ULONG)Plug.Base->lib_NegSize < (4 + MIN_POSITIONS) * 6)
	{
		printf(MLLoc_Str(MSG_GUI_PLUGIN_TOOOLD),
		       (unsigned long)Plug.Info.ApiMinor, MIN_API_MINOR);
		PLG_Close(&Plug);
		return RETURN_ERROR;
	}

	{
		char tv[8];

		RexxTest = GetVar((CONST_STRPTR) "MLNOREXX", (STRPTR)tv, sizeof(tv), 0) >= 0 ? (tv[0] == '2' ? 2 : 1) : 0; /* 0.1.283: solo para diagnosticar */
		if (RexxTest)
			printf("Moonlight: MLNOREXX=%ld (prueba: %s)\n", (long)RexxTest, RexxTest == 1 ? "sin puerto ARexx" : "puerto abierto pero sin atenderlo durante la sesion");
	}
	if (Plug.Info.ApiMinor >= REXX_API_MINOR && RexxTest != 1) /* 0.1.275: el puerto antes que la ventana, para poner su nombre en el titulo */
		RexxOn = rexx_open();
	else if (RexxTest != 1)
		printf("Moonlight: el plugin %s es de la API 1.%lu (el puerto ARexx pide la 1.%lu): sin puerto ARexx.\n"
		       "          Si acabas de actualizar los plugins, ejecuta Avail FLUSH (o reinicia): puede seguir en memoria la copia anterior.\n",
		       (const char *)Plug.Info.Name, (unsigned long)Plug.Info.ApiMinor, (unsigned long)REXX_API_MINOR); /* 0.1.279 */
	Gui = open_gui(&Plug, &err);
	if (!Gui)
	{
		MLRexx_Close();
		RexxOn = FALSE;
		printf(MLLoc_Str(MSG_GUI_OPEN_FAILED), (long)(err != ML_OK ? err : MLERR_NODEVICE));
		PLG_Close(&Plug);
		return RETURN_FAIL;
	}

	init_servers(prefs);
	if (Plug.Info.ApiMinor >= REXX_API_MINOR)
		poll_open(); /* 0.3.23: sondeo automatico del servidor elegido */
	RexxPrefs = prefs;
	Status[0] = 0;
	set_caps(prefs, &canFind, &autoWork);
	FirstRun = TRUE;
	startAction = autoWork ? MLGX_Find : 0;
	StartupFind = startAction != 0;

	for (;;)
	{
		struct TagItem run_tags[4];
		LONG action, r = 0;
		ULONG actT0 = 0;

		Main.Paired = keys_state(prefs);
		if (quickOn)
			quick_fill(prefs);
		load_thumb(prefs);
		run_tags[0].ti_Tag = MLGA_Status;
		run_tags[0].ti_Data = (ULONG)Status;
		run_tags[1].ti_Tag = startAction ? MLGA_StartAction : TAG_IGNORE;
		run_tags[1].ti_Data = (ULONG)startAction;
		run_tags[2].ti_Tag = (RexxOn || PollOpen) && Plug.Info.ApiMinor >= REXX_API_MINOR ? MLGA_ExtraSigMask : TAG_IGNORE;
		run_tags[2].ti_Data = (RexxOn ? MLRexx_SigMask() : 0) | poll_mask();
		run_tags[3].ti_Tag = TAG_DONE;
		run_tags[3].ti_Data = 0;
		startAction = 0; /* solo la primera vez */
		if (FirstRun)
			memline("antes de abrir la ventana");
		action = MLGui_MainRunTagList(Plug.Base, Gui, &Main, run_tags);
		if (FirstRun)
		{
			memline("con la ventana abierta");
			FirstRun = FALSE;
		}
		if (action == MLGX_Signal)
		{
			/* una orden en el puerto ARexx: STATE, LIST... se contestan solas; START y QUIT se hacen como si se pulsara el boton.
			 * 0.3.23: o el aviso del temporizador del sondeo automatico */
			struct MLRexxReq rq;
			BOOL due = poll_due();

			if (due)
				poll_arm(); /* el siguiente aviso, pase lo que pase con esta orden */
			rexx_service(FALSE, &rq);
			if (rq.Kind == MLREXX_START)
			{
				rexx_apply(prefs, &rq);
				action = MLGX_Connect;
			}
			else if (rq.Kind == MLREXX_QUIT)
				break;
			else
			{
				if (due)
					auto_poll(prefs);
				continue;
			}
		}
		Status[0] = 0;
		if (action < 0)
		{
			printf(MLLoc_Str(MSG_GUI_WINDOW_FAILED), (long)action);
			worst = RETURN_FAIL;
			break;
		}
		save_servers();
		if (quickOn)
			quick_apply(prefs); /* lo elegido en la zona rapida vale desde ya, en cualquier accion */
		if (action == MLGX_Exit)
			break;

		/* 0.3.23: Actualizar, Buscar, caratulas y Seleccionar no deshabilitan los controles (la ventana no se ve "fantasma"); los clics que
		 * lleguen mientras trabajan se descartan. El resto de acciones si los deshabilita. */
		if (action != MLGX_Refresh && action != MLGX_Find && action != MLGX_Art && action != MLGX_Select)
			put_status(NULL, 1);
		actT0 = gt_now();
		switch (action)
		{
		case MLGX_Pair:
			if (apply_server(prefs))
			{
				copy_text(Status, sizeof(Status), MLLoc_Str(MSG_GUI_PAIRING));
				put_status((CONST_STRPTR)Status, 2);
				r = do_pair(prefs);
				if (r == 0)
					reprobe_selected(prefs); /* 0.1.298: el estado del servidor (emparejado) al dia, como tras Conectar o Cerrar app */
			}
			else
				r = RETURN_ERROR;
			break;
		case MLGX_Refresh:
			if (apply_server(prefs))
			{
				r = do_refresh(prefs);
				if (r == 0)
					reprobe_selected(prefs); /* 0.3.17: tambien el estado (EN MARCHA) del servidor, que solo se miraba al Buscar o tras una sesion */
			}
			else
				r = RETURN_ERROR;
			break;
		case MLGX_CloseApp:
			if (apply_server(prefs))
			{
				/* 0.4.11: se pregunta antes de cerrar, como Moonlight-Qt; con un plugin sin MLGM_Ask (API < 1.21) se cierra directo, como antes */
				if (Plug.Info.ApiMinor < ASK_API_MINOR || ask_close_running())
				{
					r = do_close_app(prefs);
					reprobe_selected(prefs);
				}
			}
			else
				r = RETURN_ERROR;
			break;
		case MLGX_Connect:
			if (apply_server(prefs))
			{
				if (confirm_replace_running(prefs, &r))
				{
					r = do_connect(prefs, ops);
					if (!QuitReq)
						reprobe_selected(prefs);
				}
				else if (!QuitReq)
					reprobe_selected(prefs); /* el estado de la lista (EN MARCHA) al dia tras cerrar o cancelar */
			}
			else
				r = RETURN_ERROR;
			break;
		case MLGX_Find:
			r = do_find_all(prefs);
			break;
		case MLGX_Select:
			r = do_select(prefs, autoWork);
			break;
		case MLGX_AppSel:
			break; /* un plugin 1.16: la miniatura de la nueva aplicacion se carga al volver a abrir la ventana; el 1.17 ya no lo devuelve */
		case MLGX_Art:
			if (apply_server(prefs))
				r = do_art(prefs);
			else
				r = RETURN_ERROR;
			break;
		case MLGX_Deps:
			if (Plug.Info.ApiMinor >= DEPS_API_MINOR)
			{
				static struct MLGuiDeps Deps; /* 0.1.300: estatico, es grande; el plugin copia lo que necesita */
				struct TagItem tags[2];

				GUID_Check(&Deps);
				tags[0].ti_Tag = MLGA_Deps;
				tags[0].ti_Data = (ULONG)&Deps;
				tags[1].ti_Tag = TAG_DONE;
				tags[1].ti_Data = 0;
				MLGui_MainStatusTagList(Plug.Base, Gui, NULL, tags);
			}
			break;
		case MLGX_QuickUse:
			r = do_quick_write(prefs, ops, FALSE);
			break;
		case MLGX_QuickSave:
			r = do_quick_write(prefs, ops, TRUE);
			break;
		case MLGX_Prefs:
			put_status((CONST_STRPTR)MLLoc_Str(MSG_GUI_PREFS_EDITING), 2);
			/* el editor se abre con el mismo sabor que la ventana (el cargado), no con el nombre del arranque */
			memline("antes del editor");
			r = ops->Prefs(prefs, (CONST_STRPTR)Plug.Info.Name);
			memline("despues del editor");
			copy_text(Status, sizeof(Status), r == 0 ? MLLoc_Str(MSG_GUI_PREFS_CLOSED) : MLLoc_Str(MSG_GUI_PREFS_EDITOR_ERR));
			if (r == 0 && switch_gui(prefs)) /* module.gui pide otra interfaz: se cambia al vuelo (0.1.213) */
				set_caps(prefs, &canFind, &autoWork);
			if (RexxOn && Plug.Info.ApiMinor < REXX_API_MINOR) /* la interfaz nueva no sabe atender el puerto con la ventana abierta: se cierra */
			{
				MLRexx_Close();
				RexxOn = FALSE;
			}
			break;
		default:
			break;
		}
		if (gt_on() && action != MLGX_Connect && action != MLGX_Prefs)
		{
			ULONG tEnd = gt_now();

			printf("MLGUI accion %ld: en total %lu ms (lo que no es red lo hace la tarea de la ventana sin repintar)\n", (long)action,
			       (unsigned long)((tEnd >= actT0 ? tEnd - actT0 : 0) * 20UL));
		}
		if (r != 0)
			worst = r > RETURN_WARN ? RETURN_WARN : r; /* la ventana sigue: al cerrarla el codigo es de aviso como mucho */
		if (QuitReq)
			break; /* Salir del menu durante la sesion */
	}

	save_servers(); /* por si se salio por un camino que no la guardo */
	poll_close();
	MLRexx_Close();
	RexxOn = FALSE;
	MLGui_MainClose(Plug.Base, Gui);
	MLPlug_Close(Plug.Base, Gui);
	PLG_Close(&Plug);
	return worst;
}

/* 0.1.244: el catalogo de idioma se abre en la tarea de la ventana y vale mientras dure (las etiquetas de la zona rapida y el texto de estado se copian
 * a buffers propios, pero los formatos se leen del catalogo en cada uso). */
LONG GUIM_Run(struct MLPrefs *prefs, CONST_STRPTR gui_name, const struct GUIM_Ops *ops)
{
	LONG r;

	MLLoc_Open();
	r = gui_run(prefs, gui_name, ops);
	MLLoc_Close();
	return r;
}
