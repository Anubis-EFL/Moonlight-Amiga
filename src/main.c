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
 * main.c - el programa Moonlight.
 *
 * Sabe de preferencias: las lee de ENV:Moonlight/Moonlight.prefs, aplica
 * encima lo que se de en la linea de ordenes, las comprueba, las muestra y,
 * si se pide, las guarda. Desde la 0.1.62 tambien sabe hacer ACTION STREAM:
 * conecta con el servidor y muestra el video con el plugin (paso J4); la sesion en si esta en src/stream/session.c y
 * es la misma que usa MLStream.
 *
 * Plantilla de la linea de ordenes (ReadArgs):
 *
 *   ACTION,HOST,APP/K,PIN/K,WIDTH/N,HEIGHT/N,FPS/N,BITRATE/N,CODEC/K,
 *   AUDIO/K,INPUT/K,PAD/K,GUI/K,WINDOW/S,VERBOSE/S,SET/M,USE/S,SAVE/S,SECONDS/N,QUIET/S
 *
 *   ACTION   que hacer: SHOW, STREAM, PAIR, UNPAIR, LIST, QUIT, ART, PREFS o MAIN.
 *            Es el primer argumento sin nombre: "Moonlight STREAM HOST=192.168.0.5".
 *            Sin ningun argumento (y desde Workbench) se abre la ventana principal (MAIN, 0.1.70);
 *            con algun argumento y sin ACTION se hace SHOW.
 *   HOST     direccion del servidor           (host.address); con nombre: HOST=...
 *   APP      aplicacion que se pide           (host.app)
 *   PIN      cuatro cifras para PAIR (sin PIN se inventa uno); SECONDS = segundos de espera del PIN
 *   WIDTH, HEIGHT, FPS, BITRATE, CODEC        (video.*)
 *   AUDIO    plugin de audio: ahi o paula     (module.audio)
 *   INPUT    plugin de entrada: intuition; off = solo ver y oir (module.input)
 *   PAD      plugin de mandos: auto (todos; por omision desde la 0.1.115), lowlevel, gip...; off = sin mandos (module.pad; docs/MANDOS.md)
 *   GUI      sabor de la interfaz             (module.gui)
 *   WINDOW   en una ventana                   (video.windowed)
 *   VERBOSE  mensajes informativos            (misc.verbose)
 *   SET      cualquier preferencia por su nombre: SET video.fps=60 audio.volume=50
 *   USE      escribe ENV:Moonlight/Moonlight.prefs con lo que se ha formado
 *   SAVE     lo mismo y ademas ENVARC:Moonlight/Moonlight.prefs
 *   SECONDS  solo para pruebas: ACTION STREAM se cierra a los N segundos; sin esto dura hasta Ctrl-C
 *   QUIET    ACTION STREAM sin las lineas por segundo (por omision ya salen solo con misc.verbose o misc.showstats)
 *   FORCE    ACTION ART (0.1.122): descarga las caratulas aunque ya esten en la cache (misc.artdir)
 *
 * Orden de prioridad, de menor a mayor: valores por omision, fichero de
 * ENV:, linea de ordenes.
 *
 * Codigos de retorno: 0 correcto, 5 aviso (el fichero tenia valores que se
 * han ignorado, se pidio h265 y se uso H.264, o la sesion no pudo hacerse o
 * no llego video), 10 parametros que no valen, falta emparejar, aplicacion
 * que no existe o accion sin hacer, 20 fallo.
 *
 * Arrancado desde Workbench (sin linea de ordenes) abre la ventana principal (0.1.70).
 *
 * SIN PROBAR en el Amiga (ver CHANGELOG.md, "Pendiente de probar").
 */
#include <stdio.h>
#include <string.h>

#include <exec/types.h>
#include <proto/exec.h>

#include <dos/dos.h>
#include <dos/rdargs.h>
#include <proto/dos.h>

#include "rexx.h"
#include <workbench/startup.h>
#include <workbench/workbench.h>
#include <proto/icon.h>

#include <moonlight/version.h>
#include <moonlight/gui_plugin.h>

#include "mlprefs.h"
#include "gui_prefs.h"
#include "stream/session.h"
#include "plat/plat_internal.h" /* ML_ThreadSetPriorities (0.1.296) */
#include "stream/actions.h"
#include "stream/mlloc.h"
#include "gui_main.h"

/* El apreton TLS gasta mucha pila (ver MLPair): la misma reserva de 128 KB que MLStream. */
long __stack = 131072;

/* proto/icon.h la declara extern; solo se abre mientras se leen los tipos de herramienta (0.1.278). */
struct Library *IconBase = NULL;

/* Cadena $VER que lee el comando Version. No es static: asi el compilador no la descarta por no usarse. */
const char ml_verstag[] = ML_VERSTAG("Moonlight");

#define TEMPLATE                                                                                       \
	"ACTION,HOST,APP/K,PIN/K,WIDTH/N,HEIGHT/N,FPS/N,BITRATE/N,CODEC/K,AUDIO/K,INPUT/K,PAD/K,GUI/K,WINDOW/S,VERBOSE/S,SET/M,USE/S,SAVE/S,SECONDS/N,QUIET/S,FORCE/S,PORT/K"

/* Posicion de cada argumento en el vector que rellena ReadArgs(). */
enum
{
	A_ACTION,
	A_HOST,
	A_APP,
	A_PIN,
	A_WIDTH,
	A_HEIGHT,
	A_FPS,
	A_BITRATE,
	A_CODEC,
	A_AUDIO,
	A_INPUT,
	A_PAD,
	A_GUI,
	A_WINDOW,
	A_VERBOSE,
	A_SET,
	A_USE,
	A_SAVE,
	A_SECONDS,
	A_QUIET,
	A_FORCE,
	A_PORT,
	A_COUNT
};

/* Que hacer despues de formar las preferencias. */
enum
{
	ACT_SHOW,
	ACT_STREAM,
	ACT_PAIR,
	ACT_UNPAIR,
	ACT_LIST,
	ACT_QUIT,
	ACT_PREFS,
	ACT_MAIN,
	ACT_ART,
	ACT_UNKNOWN
};

/* ---- Ayudas ---------------------------------------------------------------------------------- */

static BOOL same_text(CONST_STRPTR a, CONST_STRPTR b)
{
	while (*a && *b)
	{
		char x = *a, y = *b;

		if (x >= 'A' && x <= 'Z')
			x = (char)(x + ('a' - 'A'));
		if (y >= 'A' && y <= 'Z')
			y = (char)(y + ('a' - 'A'));
		if (x != y)
			return FALSE;
		a++;
		b++;
	}
	return *a == 0 && *b == 0;
}

static LONG find_action(CONST_STRPTR text)
{
	static const CONST_STRPTR names[] = {"show", "stream", "pair", "unpair", "list", "quit", "prefs", "main", "art", 0};
	LONG i;

	if (!text)
		return ACT_SHOW;
	for (i = 0; names[i]; i++)
		if (same_text(text, names[i]))
			return i;
	return ACT_UNKNOWN;
}

/* Cambia una preferencia de texto de la linea de ordenes; si falla lo dice. TRUE si todo bien. */
static BOOL apply_text(struct MLPrefs *prefs, CONST_STRPTR name, CONST_STRPTR text)
{
	if (MLP_SetFromText(prefs, name, text) == ML_OK)
		return TRUE;
	printf(MLLoc_Str(MSG_CON_BADVALUE_S), name, text);
	return FALSE;
}

/* Lo mismo con un numero que ReadArgs() entrega como puntero a LONG. */
static BOOL apply_number(struct MLPrefs *prefs, ULONG id, CONST_STRPTR name, const LONG *value)
{
	if (!value)
		return TRUE;
	if (MLP_SetNumber(prefs, id, *value) == ML_OK)
		return TRUE;
	printf(MLLoc_Str(MSG_CON_BADVALUE_N), name, (long)*value);
	return FALSE;
}

/* Aplica lo que vino en la linea de ordenes sobre las preferencias. TRUE si todo valia. */
static BOOL apply_arguments(struct MLPrefs *prefs, const LONG *args)
{
	BOOL ok = TRUE;
	CONST_STRPTR *set = (CONST_STRPTR *)args[A_SET];

	if (args[A_HOST])
		ok &= apply_text(prefs, "host.address", (CONST_STRPTR)args[A_HOST]);
	if (args[A_APP])
		ok &= apply_text(prefs, "host.app", (CONST_STRPTR)args[A_APP]);
	ok &= apply_number(prefs, MLPID_VideoWidth, "video.width", (const LONG *)args[A_WIDTH]);
	ok &= apply_number(prefs, MLPID_VideoHeight, "video.height", (const LONG *)args[A_HEIGHT]);
	ok &= apply_number(prefs, MLPID_VideoFps, "video.fps", (const LONG *)args[A_FPS]);
	ok &= apply_number(prefs, MLPID_VideoBitrate, "video.bitrate", (const LONG *)args[A_BITRATE]);
	if (args[A_CODEC])
		ok &= apply_text(prefs, "video.codec", (CONST_STRPTR)args[A_CODEC]);
	if (args[A_AUDIO])
		ok &= apply_text(prefs, "module.audio", (CONST_STRPTR)args[A_AUDIO]);
	if (args[A_INPUT])
		ok &= apply_text(prefs, "module.input", (CONST_STRPTR)args[A_INPUT]);
	if (args[A_PAD])
		ok &= apply_text(prefs, "module.pad", (CONST_STRPTR)args[A_PAD]);
	if (args[A_GUI])
		ok &= apply_text(prefs, "module.gui", (CONST_STRPTR)args[A_GUI]);
	if (args[A_PORT])
		MLRexx_SetName((const char *)args[A_PORT]); /* 0.1.278: el nombre del puerto ARexx, sin numero */
	if (args[A_WINDOW])
		ok &= apply_text(prefs, "video.windowed", "yes");
	if (args[A_VERBOSE] && MLP_GetNumber(prefs, MLPID_Verbose) < 1)
		ok &= apply_text(prefs, "misc.verbose", "1");

	/* SET nombre=valor, tantos como se den. */
	for (; set && *set; set++)
	{
		char name[64];
		CONST_STRPTR text = *set;
		ULONG n = 0;

		while (text[n] && text[n] != '=' && n < sizeof(name) - 1)
		{
			name[n] = text[n];
			n++;
		}
		name[n] = 0;
		if (text[n] != '=')
		{
			printf("Moonlight: SET quiere nombre=valor, y se dio \"%s\"\n", text);
			ok = FALSE;
			continue;
		}
		ok &= apply_text(prefs, name, text + n + 1);
	}
	return ok;
}

/* Escribe un fichero de preferencias y lo dice. TRUE si se escribio. */
static BOOL write_file(const struct MLPrefs *prefs, CONST_STRPTR path)
{
	LONG result = MLP_SaveFile(prefs, path);

	if (result == ML_OK)
	{
		printf(MLLoc_Str(MSG_CON_WRITTEN), path);
		return TRUE;
	}
	{
		LONG dos_error;
		const char *step = MLP_SaveWhy(&dos_error);

		printf(MLLoc_Str(MSG_CON_WRITE_FAIL), path, (long)result, step[0] ? step : "?", (long)dos_error);
	}
	return FALSE;
}

/*
 * ACTION PREFS: abre el plugin de interfaz y deja editar las preferencias.
 * Si el usuario elige Usar o Guardar, se escribe en ENV: (y en ENVARC: con
 * Guardar), igual que con las palabras USE y SAVE de la linea de ordenes.
 * Devuelve el codigo de retorno del programa.
 */
static LONG run_prefs_editor(struct MLPrefs *prefs, CONST_STRPTR gui_name, LONG rc)
{
	LONG action, result;

	result = GUIP_EditPrefs(prefs, gui_name, &action);
	if (result == MLERR_NODEVICE)
	{
		if (gui_name && *gui_name)   /* 0.1.252: los mismos textos que la ventana (gui_main.c) */
			printf(MLLoc_Str(MSG_GUI_NOPLUGIN), (const char *)gui_name, ML_PLUG_DRAWER);
		else
			printf(MLLoc_Str(MSG_GUI_NOPLUGIN_ANY), ML_PLUG_DRAWER);
		return RETURN_ERROR;
	}
	if (result == MLERR_API)
	{
		printf("%s", MLLoc_Str(MSG_GUI_PLUGIN_OTHERAPI));
		return RETURN_ERROR;
	}
	if (result != ML_OK)
	{
		printf(MLLoc_Str(MSG_GUI_PLUGIN_FAILED), (long)result);
		return RETURN_FAIL;
	}
	if (action == MLGR_Cancel)
	{
		printf(MLLoc_Str(MSG_CON_NOCHANGE));
		return rc;
	}
	if (!write_file(prefs, MLP_FILE_ENV))
		return RETURN_FAIL;
	if (action == MLGR_Save && !write_file(prefs, MLP_FILE_ENVARC))
		return RETURN_FAIL;
	return rc;
}

/* ---- ACTION STREAM ------------------------------------------------------------------------------------ */

/* La ultima linea que dijo la sesion: la ventana principal la ensena al volver (desde Workbench no hay consola). */
static char last_line[100];

/* La salida de la sesion: una linea por llamada, por la misma salida que el resto del programa y sin dejarla en el bufer. */
static void say_line(const char *line, void *user)
{
	ULONG n;

	(void)user;
	for (n = 0; line[n] && n < sizeof(last_line) - 1; n++)
		last_line[n] = line[n];
	last_line[n] = 0;
	printf("%s\n", line);
	fflush(stdout);
}


/* Igualdad sin distinguir mayusculas (solo ASCII); evita depender de utility.library para una palabra suelta. */
static int same_word(const char *a, const char *b)
{
	for (; *a != '\0' && *b != '\0'; a++, b++) {
		char x = *a, y = *b;

		if (x >= 'A' && x <= 'Z') x = (char)(x + 32);
		if (y >= 'A' && y <= 'Z') y = (char)(y + 32);
		if (x != y)
			return 0;
	}
	return *a == *b;
}

/*
 * ACTION STREAM: pasa las preferencias a los parametros de la sesion y la hace. Se queda hasta
 * Ctrl-C, hasta que el servidor cierre la conexion o hasta SECONDS. Devuelve el codigo de retorno del programa; @rc es el
 * que llevaba (aviso por el fichero de preferencias), y se conserva si la sesion no da otro peor.
 */
static LONG run_stream(const struct MLPrefs *prefs, const LONG *args, LONG rc, int (*poll)(unsigned long, unsigned long *, void *),
                       void *pollUser)
{
	struct ML_StreamParams sp;
	CONST_STRPTR host = MLP_GetString(prefs, MLPID_HostAddress);
	LONG codec = MLP_GetNumber(prefs, MLPID_VideoCodec);
	LONG remote = MLP_GetNumber(prefs, MLPID_NetRemote);
	LONG result;
	char screen[MLG_SCREENNAME]; /* 0.4.7: la pantalla de la ventana principal, para el video en ventana */

	if (!host || !*host)
	{
		printf(MLLoc_Str(MSG_CON_NOHOST));
		return RETURN_ERROR;
	}
	memset(&sp, 0, sizeof(sp));
	sp.Name = "Moonlight";
	sp.Host = (const char *)host;
	sp.Port = (unsigned short)MLP_GetNumber(prefs, MLPID_HostPort);
	sp.AppName = (const char *)MLP_GetString(prefs, MLPID_App);
	sp.AppId = 0;
	sp.KeyDir = (const char *)MLP_GetString(prefs, MLPID_KeyDir);
	sp.Width = (int)MLP_GetNumber(prefs, MLPID_VideoWidth);
	sp.Height = (int)MLP_GetNumber(prefs, MLPID_VideoHeight);
	sp.Fps = (int)MLP_GetNumber(prefs, MLPID_VideoFps);
	sp.Bitrate = (int)MLP_GetNumber(prefs, MLPID_VideoBitrate); /* 0 = automatico: lo calcula la sesion */
	sp.PacketSize = (int)MLP_GetNumber(prefs, MLPID_NetPacketSize);
	sp.Remote = remote == MLPV_RemoteYes ? ML_REMOTE_REMOTE : remote == MLPV_RemoteNo ? ML_REMOTE_LOCAL : ML_REMOTE_AUTO;
	sp.Encrypt = 0;
	sp.Plugin = (const char *)MLP_GetString(prefs, MLPID_ModuleVideo);
	sp.NoVideo = 0;
	sp.Windowed = MLP_GetNumber(prefs, MLPID_VideoWindowed) ? 1 : 0;
	/* 0.4.7: con la ventana principal abierta (poll), el video en ventana sale en la pantalla en que esta ahora, no en la de omision */
	sp.PubScreen = (sp.Windowed && poll != NULL && GUIM_ScreenName(screen, sizeof(screen))) ? screen : NULL;
	/* 0.1.179: en ventana el plugin es videocodecwin (videocodec.mlplug solo abre pantalla propia); con module.video explicito se respeta */
	if (sp.Windowed && (sp.Plugin == NULL || sp.Plugin[0] == 0 || same_word(sp.Plugin, "auto")))
		sp.Plugin = "videocodecwin";
	sp.Depth = (int)MLP_GetNumber(prefs, MLPID_VideoDepth); /* 16 o 32 (video.depth); SET video.depth=32 */
	sp.Pacing = MLP_GetNumber(prefs, MLPID_VideoPacing) ? 1 : 0;       /* 0.1.94: video.pacing, apagada por omision */
	sp.LowLatency = MLP_GetNumber(prefs, MLPID_VideoLowLatency) ? 1 : 0; /* 0.1.89: video.lowlatency, activada por omision */
	/* Las lineas por segundo solo con misc.verbose o misc.showstats; escribir en la consola frena la entrega de fotogramas. */
	/* Audio (0.1.64, K1): module.audio = auto (el de mayor prioridad), off/none (sin audio: solo se cuentan los paquetes) o un nombre. */
	{
		const char *ap = (const char *)MLP_GetString(prefs, MLPID_ModuleAudio);

		if (ap != NULL && (same_word(ap, "off") || same_word(ap, "none")))
			ap = NULL;
		else if (ap == NULL)
			ap = "";
		sp.AudioPlugin = ap; /* "auto" y "" los entiende PLG_Open: el de mayor prioridad */
	}
	sp.Volume = (int)MLP_GetNumber(prefs, MLPID_AudioVolume);
	sp.AhiUnit = (int)MLP_GetNumber(prefs, MLPID_AudioAHIMode);
	sp.AhiSwap = MLP_GetNumber(prefs, MLPID_AudioAHISwap) ? 1 : 0;
	sp.OutputRate = (int)MLP_GetNumber(prefs, MLPID_AudioOutputRate);
	sp.HighQuality = MLP_GetNumber(prefs, MLPID_AudioHighQuality) ? 1 : 0;
	sp.PlayOnHost = MLP_GetNumber(prefs, MLPID_AudioPlayOnHost) ? 1 : 0;
	/* Entrada (0.1.66, K2): module.input = auto (el de mayor prioridad de teclado y raton), "off" o "none", o input.viewonly = sin entrada (solo se ve y se oye). */
	{
		const char *ip = (const char *)MLP_GetString(prefs, MLPID_ModuleInput);

		if (MLP_GetNumber(prefs, MLPID_InputViewOnly) || (ip != NULL && (same_word(ip, "off") || same_word(ip, "none"))))
			ip = NULL;
		else if (ip == NULL)
			ip = "";
		sp.InputPlugin = ip;
	}
	sp.GrabMouse = MLP_GetNumber(prefs, MLPID_InputGrabMouse) ? 1 : 0;
	/* Mandos (0.1.97, K3a): module.pad = auto (por omision desde la 0.1.115; vacio se lee como el valor por omision) = TODOS los plugins de la clase MLMK_Pad
	 * (docs/MANDOS.md 3.8), off = SIN mandos, o un nombre; input.viewonly tambien los apaga. Aparte del teclado y el raton. */
	{
		const char *pp = (const char *)MLP_GetString(prefs, MLPID_ModulePad);

		if (MLP_GetNumber(prefs, MLPID_InputViewOnly) || pp == NULL || pp[0] == 0 || same_word(pp, "off") || same_word(pp, "none"))
			pp = NULL;
		sp.PadPlugin = pp;
		sp.PadStick = (int)MLP_GetNumber(prefs, MLPID_InputPadStick);
		sp.PadDead = (int)MLP_GetNumber(prefs, MLPID_InputPadDead);
	}
	sp.Overlay = MLP_GetNumber(prefs, MLPID_StatsOverlay) ? 1 : 0;   /* 0.1.227 */
	sp.Codec = (int)codec;                                           /* 0.3.41: video.codec; H.265 solo si se elige (la sesion decide con el servidor y el plugin) */
	sp.LogLevel = (int)MLP_GetNumber(prefs, MLPID_LogLevel);         /* 0.3.41: misc.log, apagado por omision */
	sp.Quiet = (args[A_QUIET] || (MLP_GetNumber(prefs, MLPID_Verbose) < 1 && !MLP_GetNumber(prefs, MLPID_ShowStats))) ? 1 : 0;
	sp.Seconds = args[A_SECONDS] ? (unsigned long)*(const LONG *)args[A_SECONDS] : 0UL;
	sp.CancelAtEnd = MLP_GetNumber(prefs, MLPID_QuitAppAfter) ? 1 : 0;
	sp.Say = say_line;
	sp.SayUser = NULL;
	sp.Poll = poll;
	sp.PollUser = pollUser;
	sp.ConnWarn = MLP_GetNumber(prefs, MLPID_ConnWarn) ? 1 : 0;   /* 0.3.1: stream.connwarn */
	sp.Notice = poll != NULL ? GUIM_SessionNotice : NULL;          /* 0.3.1: con la ventana principal abierta, el aviso (con el video en ventana) sale en ella */
	sp.NoticeUser = NULL;

	/* 0.1.296: prioridades de la sesion (stream.pri.*). Los hilos de audio y video nacen con las suyas (plat_thread.c) y la tarea
	 * principal (que entrega los fotogramas a videocodec desde DrainQueue y atiende la ventana) pasa a la suya mientras dura la sesion y vuelve a la que tenia (exec.doc: SetTaskPri). */
	{
		struct Task *me = FindTask(NULL);
		BYTE mainPri = (BYTE)MLP_GetNumber(prefs, MLPID_PriMain), oldPri;

		ML_ThreadSetPriorities(MLP_GetNumber(prefs, MLPID_PriAudio), MLP_GetNumber(prefs, MLPID_PriVideo));
		oldPri = SetTaskPri(me, mainPri);
		result = (LONG)ML_StreamRun(&sp);
		SetTaskPri(me, oldPri);
		ML_ThreadSetPriorities(-128, -128);
	}
	return result > rc ? result : rc;
}

/*
 * ACTION PAIR / UNPAIR / LIST / QUIT (0.1.67, M1): preferencias -> parametros de stream/actions.c, que hace el trabajo.
 */
static LONG run_action(LONG action, const struct MLPrefs *prefs, const LONG *args)
{
	struct ML_ActionParams ap;
	CONST_STRPTR host = MLP_GetString(prefs, MLPID_HostAddress);
	CONST_STRPTR pin = (CONST_STRPTR)args[A_PIN];

	if (!host || !*host)
	{
		printf(MLLoc_Str(MSG_CON_NOHOST));
		return RETURN_ERROR;
	}
	memset(&ap, 0, sizeof(ap));
	ap.Name = "Moonlight";
	ap.Host = (const char *)host;
	ap.Port = (unsigned short)MLP_GetNumber(prefs, MLPID_HostPort);
	ap.KeyDir = (const char *)MLP_GetString(prefs, MLPID_KeyDir);
	ap.Pin = (const char *)pin;
	ap.WaitSec = args[A_SECONDS] ? (int)*(const LONG *)args[A_SECONDS] : 0;
	ap.Show = 1;
	ap.Say = say_line;
	ap.SayUser = NULL;
	switch (action)
	{
	case ACT_PAIR:   return (LONG)ML_ActionPair(&ap);
	case ACT_UNPAIR: return (LONG)ML_ActionUnpair(&ap);
	case ACT_LIST:   return (LONG)ML_ActionList(&ap);
	case ACT_ART:
		{
			struct ML_ArtOptions ao;

			memset(&ao, 0, sizeof(ao));
			ao.ArtDir = (const char *)MLP_GetString(prefs, MLPID_ArtDir);
			ao.Force = args[A_FORCE] ? 1 : 0;
			return (LONG)ML_ActionArt(&ap, &ao);
		}
	default:         return (LONG)ML_ActionQuit(&ap);
	}
}

/* ---- La ventana principal (0.1.70, M2) ----------------------------------------------------------------- */

/* Lo que la ventana pide prestado de aqui: la sesion y el editor de preferencias. */
static LONG window_stream(const struct MLPrefs *prefs, char *summary, ULONG size, int (*poll)(unsigned long, unsigned long *, void *),
                          void *pollUser)
{
	LONG args[A_COUNT];
	LONG rc;
	ULONG n;
	int i;

	for (i = 0; i < A_COUNT; i++)
		args[i] = 0; /* sin SECONDS ni QUIET: la sesion dura hasta Ctrl-C o hasta que el servidor la cierre */
	last_line[0] = 0;
	rc = run_stream(prefs, args, RETURN_OK, poll, pollUser);
	{
		/* 0.1.253: si la sesion dio un veredicto, la linea de estado lleva solo su palabra, en el idioma del usuario; si no, la ultima linea */
		const char *text = last_line;
		int verdict = ML_StreamVerdict();

		if (verdict == ML_VERDICT_PASS)
			text = MLLoc_Str(MSG_SES_VERDICT_PASS_WORD);
		else if (verdict == ML_VERDICT_FAIL)
			text = MLLoc_Str(MSG_SES_VERDICT_FAIL_WORD);
		for (n = 0; text[n] && n < size - 1; n++)
			summary[n] = text[n];
		summary[n] = 0;
	}
	return rc;
}

static LONG window_prefs(struct MLPrefs *prefs, CONST_STRPTR gui_name)
{
	return run_prefs_editor(prefs, gui_name, RETURN_OK);
}

static LONG window_write(const struct MLPrefs *prefs, int archive)
{
	if (!write_file(prefs, MLP_FILE_ENV))
		return RETURN_FAIL;
	if (archive && !write_file(prefs, MLP_FILE_ENVARC))
		return RETURN_FAIL;
	return RETURN_OK;
}

/* Abre la ventana principal y atiende sus botones hasta Salir. */
static LONG run_window(struct MLPrefs *prefs, CONST_STRPTR gui_name, LONG rc)
{
	static const struct GUIM_Ops ops = {window_stream, window_prefs, window_write};
	LONG r = GUIM_Run(prefs, gui_name, &ops);

	return r > rc ? r : rc;
}

/* ---- Programa ------------------------------------------------------------------------------------- */

/*
 * El fichero de preferencias de ENV:, si existe, sobre @prefs. Devuelve el codigo de retorno: RETURN_OK, o RETURN_WARN si
 * no se pudo leer o traia valores que se han ignorado.
 */
static LONG load_env_file(struct MLPrefs *prefs)
{
	struct MLPDecodeStats stats;
	LONG rc = RETURN_OK;

	if (!MLP_FileExists(MLP_FILE_ENV))
		return rc;
	{
		LONG result = MLP_LoadFile(prefs, MLP_FILE_ENV, &stats);

		if (result != ML_OK)
		{
			printf(MLLoc_Str(MSG_CON_READ_FAIL), MLP_FILE_ENV,
			       (long)result);
			rc = RETURN_WARN;
		}
		else if (stats.Unknown || stats.Rejected)
		{
			printf(MLLoc_Str(MSG_CON_IGNORED), MLP_FILE_ENV,
			       (unsigned long)stats.Unknown, (unsigned long)stats.Rejected);
			if (stats.Rejected)
				rc = RETURN_WARN;
		}
	}
	return rc;
}

/*
 * 0.1.278: tipos de herramienta del icono (NDK 3.2: icon.doc GetDiskObject / FindToolType / MatchToolValue; workbench/startup.h).
 * Desde Workbench, vbcc pasa argc == 0 y argv apunta al struct WBStartup. El primer WBArg es el propio programa:
 * (wa_Lock, wa_Name) es el nombre del icono sin ".info". Se aceptan las mismas palabras que en la linea de ordenes
 * (HOST, APP, WIDTH, HEIGHT, FPS, BITRATE, CODEC, AUDIO, INPUT, PAD, GUI, WINDOW, VERBOSE) y cualquier preferencia por su
 * nombre (video.fps=60). Un tipo entre parentesis esta desactivado: FindToolType no lo ve, y los de nombre con punto se
 * saltan si empiezan por "(".
 */
static const struct
{
	CONST_STRPTR tooltype;
	CONST_STRPTR pref;
} tt_alias[] = {
    {"HOST", "host.address"}, {"APP", "host.app"},       {"WIDTH", "video.width"}, {"HEIGHT", "video.height"},
    {"FPS", "video.fps"},     {"BITRATE", "video.bitrate"}, {"CODEC", "video.codec"}, {"AUDIO", "module.audio"},
    {"INPUT", "module.input"}, {"PAD", "module.pad"},     {"GUI", "module.gui"},    {0, 0}};

static void apply_tooltypes(struct MLPrefs *prefs, const struct WBStartup *wbs)
{
	struct DiskObject *dobj;
	BPTR old;
	STRPTR *tt;
	STRPTR v;
	ULONG i;

	if (!wbs || wbs->sm_NumArgs < 1 || !wbs->sm_ArgList)
		return;
	IconBase = OpenLibrary((CONST_STRPTR) "icon.library", 37);
	if (!IconBase)
		return;
	old = CurrentDir(wbs->sm_ArgList[0].wa_Lock);
	dobj = GetDiskObject((CONST_STRPTR)wbs->sm_ArgList[0].wa_Name);
	CurrentDir(old);
	if (dobj)
	{
		tt = (STRPTR *)dobj->do_ToolTypes;
		if (tt)
		{
			for (i = 0; tt_alias[i].tooltype; i++)
			{
				v = FindToolType((CONST_STRPTR *)tt, tt_alias[i].tooltype);
				if (v && *v)
					(void)MLP_SetFromText(prefs, tt_alias[i].pref, v);
			}
			v = FindToolType((CONST_STRPTR *)tt, (CONST_STRPTR) "WINDOW");   /* WINDOW solo, o WINDOW=YES / NO */
			if (v)
				(void)MLP_SetFromText(prefs, "video.windowed", (*v == 0 || MatchToolValue(v, (CONST_STRPTR) "YES")) ? "yes" : "no");
			v = FindToolType((CONST_STRPTR *)tt, (CONST_STRPTR) "PORT");
			if (v && *v)
				MLRexx_SetName((const char *)v);
			v = FindToolType((CONST_STRPTR *)tt, (CONST_STRPTR) "VERBOSE");
			if (v && (*v == 0 || MatchToolValue(v, (CONST_STRPTR) "YES")))
				(void)MLP_SetFromText(prefs, "misc.verbose", "1");
			for (i = 0; tt[i]; i++)   /* cualquier preferencia: nombre.con.punto=valor */
			{
				const char *e = (const char *)tt[i];
				char name[64];
				ULONG n = 0;
				BOOL dot = FALSE;

				if (e[0] == '(')
					continue;
				while (e[n] && e[n] != '=' && n < sizeof(name) - 1)
				{
					if (e[n] == '.')
						dot = TRUE;
					name[n] = e[n];
					n++;
				}
				name[n] = 0;
				if (dot && e[n] == '=')
					(void)MLP_SetFromText(prefs, name, e + n + 1);
			}
		}
		FreeDiskObject(dobj);
	}
	CloseLibrary(IconBase);
	IconBase = NULL;
}

/* Desde Workbench (sin linea de ordenes): preferencias de ENV:, los tipos de herramienta del icono y la ventana principal. */
static LONG run_from_workbench(const struct WBStartup *wbs)
{
	struct MLPrefs *prefs = MLP_Create();
	LONG rc;
	ULONG bad_id;
	CONST_STRPTR reason;

	if (!prefs)
		return RETURN_FAIL;
	rc = load_env_file(prefs);
	apply_tooltypes(prefs, wbs);
	if (MLP_Check(prefs, &bad_id, &reason) != ML_OK)
	{
		/* un tipo de herramienta que rompe una regla cruzada (ancho no multiplo de 32...): se descartan todos */
		MLP_Free(prefs);
		prefs = MLP_Create();
		if (!prefs)
			return RETURN_FAIL;
		rc = load_env_file(prefs);
	}
	rc = run_window(prefs, MLP_GetString(prefs, MLPID_ModuleGui), rc);
	MLP_Free(prefs);
	return rc;
}

/* 0.1.252: el catalogo de idioma esta abierto durante todo el programa (los mensajes de consola salen de el). */
static int run_main(int argc, char **argv);

int main(int argc, char **argv)
{
	int r;

	MLLoc_Open();
	r = run_main(argc, argv);
	MLLoc_Close();
	return r;
}

static int run_main(int argc, char **argv)
{
	LONG args[A_COUNT];
	struct RDArgs *rdargs;
	struct MLPrefs *prefs;
	LONG action, rc = RETURN_OK;
	BOOL no_args = TRUE;
	ULONG bad_id;
	CONST_STRPTR reason;
	LONG i;

	if (argc == 0 || !argv)
		return run_from_workbench((const struct WBStartup *)argv);

	for (i = 0; i < A_COUNT; i++)
		args[i] = 0;
	rdargs = ReadArgs((STRPTR)TEMPLATE, args, 0);
	if (!rdargs)
	{
		PrintFault(IoErr(), (STRPTR) "Moonlight");
		printf("Plantilla: %s\n", TEMPLATE);
		return RETURN_ERROR;
	}

	prefs = MLP_Create();
	if (!prefs)
	{
		FreeArgs(rdargs);
		printf(MLLoc_Str(MSG_CON_NOMEM));
		return RETURN_FAIL;
	}

	/* 1. el fichero de ENV:, si existe */
	rc = load_env_file(prefs);

	/* 2. la linea de ordenes, por encima. Sin ningun argumento: la ventana principal (antes era SHOW; SHOW sigue existiendo). */
	for (i = 0; i < A_COUNT; i++)
		if (args[i])
			no_args = FALSE;
	action = no_args ? ACT_MAIN : find_action((CONST_STRPTR)args[A_ACTION]);
	if (action == ACT_UNKNOWN)
	{
		printf(MLLoc_Str(MSG_CON_BADACTION),
		       (const char *)args[A_ACTION]);
		rc = RETURN_ERROR;
	}
	else if (!apply_arguments(prefs, args))
		rc = RETURN_ERROR;

	/* 3. las reglas que cruzan varias preferencias */
	if (rc != RETURN_ERROR && MLP_Check(prefs, &bad_id, &reason) != ML_OK)
	{
		MLLoc_Open();   /* 0.1.248: el motivo en el idioma del usuario */
		printf("Moonlight: %s\n", (const char *)GUIP_ReasonText(bad_id, reason));
		MLLoc_Close();
		rc = RETURN_ERROR;
	}

	/* 4. guardar si se pide, y la accion */
	if (rc != RETURN_ERROR)
	{
		if ((args[A_USE] || args[A_SAVE]) && !write_file(prefs, MLP_FILE_ENV))
			rc = RETURN_FAIL;
		if (args[A_SAVE] && !write_file(prefs, MLP_FILE_ENVARC))
			rc = RETURN_FAIL;

		switch (action)
		{
		case ACT_SHOW:
			printf(MLLoc_Str(MSG_CON_PREFS_INUSE), ML_VERSION_STRING);
			MLP_Print(prefs);
			break;
		case ACT_STREAM:
			rc = run_stream(prefs, args, rc, NULL, NULL);
			break;
		case ACT_MAIN:
			rc = run_window(prefs, MLP_GetString(prefs, MLPID_ModuleGui), rc);
			break;
		case ACT_PREFS:
			rc = run_prefs_editor(prefs, (CONST_STRPTR)args[A_GUI] ? (CONST_STRPTR)args[A_GUI] : MLP_GetString(prefs, MLPID_ModuleGui), rc);
			break;
		case ACT_PAIR:
		case ACT_UNPAIR:
		case ACT_LIST:
		case ACT_QUIT:
		case ACT_ART:
			{
				LONG r = run_action(action, prefs, args);

				rc = r > rc ? r : rc;
			}
			break;
		default:
			printf(MLLoc_Str(MSG_CON_NOTDONE));
			rc = RETURN_ERROR;
			break;
		}
	}

	MLP_Free(prefs);
	FreeArgs(rdargs);
	return rc;
}
