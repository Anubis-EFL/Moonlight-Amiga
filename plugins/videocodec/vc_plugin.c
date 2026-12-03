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
 * vc_plugin.c - videocodec.mlplug: el plugin de video que decodifica con
 * videocodec.library (la biblioteca del VideoCore de la Raspberry Pi) y
 * escribe la imagen en una pantalla Picasso96 sin copia del 68k.
 *
 * Plugin de la clase MLMK_Video (include/moonlight/video_plugin.h,
 * sfd/mlvideo.sfd, docs/API_PLUGINS.md). Aqui estan la ficha, abrir/cerrar,
 * los atributos, la consulta de codecs y la tabla de funciones. La pantalla
 * es vc_screen.c y el envio de fotogramas vc_stream.c.
 *
 * Reglas de esta version:
 *   - H.264, y desde la 0.3.41 tambien H.265 (probado en el Amiga): el plugin lo ofrece en MLV_QueryCodec()
 *     solo cuando videocodec.library lista una fila de decodificador de H.265 (la pone rpivid.codec al instalarse).
 *   - Solo pantalla propia: MLVA_Windowed da MLERR_UNSUPPORTED.
 *   - Abrir, enviar y cerrar se hacen desde la MISMA tarea: la senal de
 *     videocodec.library se reserva en la tarea que abre.
 *
 * Probado en el Amiga (PiStorm32 + CM4) con MLPlay desde la 0.1.9: 720p y 1080p a 30 y 60 fps.
 */
#include <exec/types.h>
#include <exec/memory.h>
#include <graphics/displayinfo.h>
#include <proto/exec.h>

#include <moonlight/version.h>
#include <moonlight/plugdef.h>

#include "vc_internal.h"

extern struct ExecBase *SysBase;
struct Library *IntuitionBase;
struct Library *GfxLib;
struct Library *VideoCodecBase;
struct Library *P96Base;
static ULONG open_count; /* cuantos MLV_OpenTagList() siguen vivos */

const char ml_libname[] = "videocodec.mlplug";
const char ml_libid[] = ML_VERSTAG("videocodec.mlplug");

static LONG plug_init(void)
{
	return ML_OK;
}

const struct MLPlugDef ml_plugdef = {plug_init, 0};

/* ---- Ayudas ---------------------------------------------------------------------------- */

static ULONG tag_data(const struct TagItem *tags, ULONG id, ULONG def)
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

BOOL vc_debug_on;

/* Compone "videocodec.mlplug: <msg> (<num>)\n" en @line (160 bytes); devuelve su largo. */
static ULONG format_line(char *line, const char *msg, LONG num)
{
	ULONG n = 0, i;
	char digits[12];
	ULONG nd = 0;
	ULONG u = num < 0 ? (ULONG)(-num) : (ULONG)num;
	static const char prefix[] = "videocodec.mlplug: ";

	for (i = 0; prefix[i] && n < 100; i++)
		line[n++] = prefix[i];
	for (i = 0; msg[i] && n < 130; i++)
		line[n++] = msg[i];
	line[n++] = ' ';
	line[n++] = '(';
	if (num < 0)
		line[n++] = '-';
	do
	{
		digits[nd++] = (char)('0' + u % 10);
		u /= 10;
	} while (u && nd < 11);
	while (nd)
		line[n++] = digits[--nd];
	line[n++] = ')';
	line[n++] = '\n';
	return n;
}

/*
 * Añade una linea al registro (LOG_FILE, o LOG_FALLBACK si en vc_log_start() no se pudo escribir en PROGDIR:). Se abre, se escribe al final y se cierra en cada linea: asi el fichero esta al dia
 * aunque el Amiga se cuelgue justo despues. Si T: no existe, no se escribe nada (el diagnostico no debe romper nada).
 */
static const char *log_path; /* 0.1.79: la ruta que vc_log_start() dejo elegida; NULL = LOG_FILE (sin inicializar: va a BSS) */

static void log_line(struct Library *dos, const char *line, ULONG n)
{
	LONG fh = ML_DosOpen(dos, log_path ? log_path : LOG_FILE, ML_MODE_READWRITE);

	if (!fh)
		return;
	ML_DosSeek(dos, fh, 0, ML_OFFSET_END);
	ML_DosWrite(dos, fh, line, (LONG)n);
	ML_DosClose(dos, fh);
}

/* Fallo, en la salida de quien nos llamo (y en el fichero con MLPLUGDEBUG). Abre dos.library solo el instante de escribir. */
void vc_say(const char *msg, LONG num)
{
	struct Library *dos = OpenLibrary((CONST_STRPTR) "dos.library", 36);
	char line[160];
	ULONG n;

	if (!dos)
		return;
	n = format_line(line, msg, num);
	ML_DosWrite(dos, ML_DosOutput(dos), line, (LONG)n);
	if (vc_debug_on)
		log_line(dos, line, n);
	CloseLibrary(dos);
}

/* Vacia el fichero de registro y escribe la cabecera; solo se llama con vc_debug_on. */
void vc_log_start(void)
{
	struct Library *dos = OpenLibrary((CONST_STRPTR) "dos.library", 36);
	char line[160];
	LONG fh;

	if (!dos)
		return;
	log_path = LOG_FILE;
	fh = ML_DosOpen(dos, log_path, ML_MODE_NEWFILE);
	if (!fh)
	{
		log_path = LOG_FALLBACK; /* PROGDIR: protegido o sin sitio */
		fh = ML_DosOpen(dos, log_path, ML_MODE_NEWFILE);
	}
	if (fh)
		ML_DosClose(dos, fh);
	line[0] = 0;
	log_line(dos, line, format_line(line, "registro nuevo; version 0.1.x del plugin, x", ML_VERSION_PATCH));
	CloseLibrary(dos);
}

/* Un error de videocodec.library al error equivalente de Moonlight. */
LONG vc_error_to_ml(LONG e)
{
	switch (e)
	{
	case VCERR_NOMEM:
	case VCERR_DEVMEM:
		return MLERR_NOMEM;
	case VCERR_NOBACKEND:
		return MLERR_NODEVICE;
	case VCERR_BADPARAM:
		return MLERR_BADPARAM;
	case VCERR_BADSTATE:
		return MLERR_BADSTATE;
	case VCERR_UNSUPPORTED:
		return MLERR_UNSUPPORTED;
	case VCERR_STREAM:
		return MLERR_STREAM;
	case VCERR_TIMEOUT:
	case VCERR_TRANSPORT:
		return MLERR_TRANSPORT;
	default:
		return e < 0 ? MLERR_TRANSPORT : ML_OK;
	}
}

/* Como vc_say(), pero solo con MLPLUGDEBUG puesta y solo al registro (PROGDIR:MLPlug.log), no a la pantalla. */
void vc_debug(const char *msg, LONG num)
{
	struct Library *dos;
	char line[160];

	if (!vc_debug_on)
		return;
	dos = OpenLibrary((CONST_STRPTR) "dos.library", 36);
	if (!dos)
		return;
	log_line(dos, line, format_line(line, msg, num));
	CloseLibrary(dos);
}

/* 0.1.78: una linea de texto al registro: "videocodec.mlplug: <msg> [<text>]" (solo con MLPLUGDEBUG; el texto se corta a 60 bytes). */
void vc_debug_text(const char *msg, const char *text)
{
	struct Library *dos;
	char line[160];
	ULONG n = 0, i;
	static const char prefix[] = "videocodec.mlplug: ";

	if (!vc_debug_on)
		return;
	dos = OpenLibrary((CONST_STRPTR) "dos.library", 36);
	if (!dos)
		return;
	for (i = 0; prefix[i]; i++)
		line[n++] = prefix[i];
	for (i = 0; msg[i] && n < 80; i++)
		line[n++] = msg[i];
	line[n++] = ' ';
	line[n++] = '[';
	for (i = 0; text[i] && i < 60; i++)
		line[n++] = text[i];
	line[n++] = ']';
	line[n++] = '\n';
	log_line(dos, line, n);
	CloseLibrary(dos);
}

/*
 * 0.1.331 (TEMPORAL, SOLO DIAGNOSTICO): que se anota cuando VC_SendPacket() falla (llamada solo desde esa rama de error, y solo con MLPLUGDEBUG):
 *   - cuantas senales de tarea le quedan a ESTA tarea (se reservan todas y se devuelven al momento);
 *   - por cada backend de videocodec.library (VC_GetBackendInfo): sesiones abiertas, interfaz, memoria de codec (MiB), y sus contadores.
 * Motivo: con Miami el primer envio falla con VCERR_TRANSPORT (-9), un codigo comodin que vale para timeout, enlace caido, sin peticion libre y
 * respuesta sin sentido; con Roadshow y los mismos parametros va. No hay serie para leer los Kprintf de la biblioteca (24.11.2026).
 * No cambia ningun camino que no sea el del fallo: con un envio correcto (Roadshow) no se ejecuta.
 * Revertir: quitar esta funcion, su prototipo en vc_internal.h, ML_VC_GetBackendInfo en vc_calls.h y la llamada en vc_stream.c (rama rc < 0).
 */
static struct VCInfo diag_info;           /* en BSS: no se gasta pila de la tarea principal */
static struct VCCounter diag_counters[16];

void vc_diag_fail(void)
{
	BYTE bits[32];
	LONG n = 0, i, k;
	ULONG index;
	char text[48];

	if (!vc_debug_on)
		return;
	while (n < 32)
	{
		BYTE b = AllocSignal(-1);

		if (b < 0)
			break;
		bits[n++] = b;
	}
	for (i = 0; i < n; i++)
		FreeSignal(bits[i]);
	vc_debug("DIAG 0.1.331: senales libres de la tarea (de 16 reservables)", n);
	if (!VideoCodecBase || VideoCodecBase->lib_NegSize < 102) /* la tabla de saltos debe llegar a -102: una biblioteca mas vieja no tiene VC_GetBackendInfo */
		return;
	for (index = 0; index < 4; index++)
	{
		diag_info.Size = sizeof(diag_info);
		diag_info.Counters = diag_counters;
		diag_info.MaxCounters = 16;
		diag_info.NumCounters = 0;
		diag_info.MemTotal = 0;
		diag_info.MemFree = 0;
		if (VC_GetBackendInfo(index, &diag_info) != 0)
			break;
		vc_debug_text("DIAG backend", (const char *)diag_info.Backend);
		vc_debug_text("DIAG   interfaz del hardware", (const char *)diag_info.Interface);
		vc_debug("DIAG   sesiones abiertas", (LONG)diag_info.Sessions);
		vc_debug("DIAG   memoria de codec libre (MiB)", (LONG)(diag_info.MemFree >> 20));
		vc_debug("DIAG   memoria de codec total (MiB)", (LONG)(diag_info.MemTotal >> 20));
		vc_debug("DIAG   contadores que tiene el backend", (LONG)diag_info.NumCounters);
		for (k = 0; k < (LONG)diag_info.NumCounters && k < 16; k++)
		{
			ULONG j = 0;
			static const char pre[] = "DIAG   contador ";

			for (; pre[j]; j++)
				text[j] = pre[j];
			for (i = 0; diag_counters[k].Name[i] && j < sizeof(text) - 1; i++)
				text[j++] = (char)diag_counters[k].Name[i];
			text[j] = 0;
			vc_debug(text, (LONG)diag_counters[k].Value);
		}
	}
}

/* TRUE si existe la variable de entorno MLPLUGDEBUG. */
static BOOL debug_variable(void)
{
	struct Library *dos = OpenLibrary((CONST_STRPTR) "dos.library", 36);
	char c[2];
	BOOL on;

	if (!dos)
		return FALSE;
	on = ML_DosGetVar(dos, "MLPLUGDEBUG", c, sizeof(c), 0) >= 0;
	CloseLibrary(dos);
	return on;
}

/* ---- MLPLUGOPT (0.1.85) ---------------------------------------------------------------- */

#define OPT_MAX 96 /* bytes de la variable que se leen */

static char up(char c)
{
	return (c >= 'a' && c <= 'z') ? (char)(c - 'a' + 'A') : c;
}

/* TRUE si la palabra @w (acabada en 0, ya en mayusculas) es @name; si @name acaba en '=' deja en *num lo que sigue. */
static BOOL opt_is(const char *w, const char *name, ULONG *num)
{
	ULONG i = 0;

	while (name[i] && name[i] != '=')
	{
		if (w[i] != name[i])
			return FALSE;
		i++;
	}
	if (name[i] == '=')
	{
		ULONG n = 0;

		if (w[i] != '=' || w[i + 1] < '0' || w[i + 1] > '9')
			return FALSE;
		for (i++; w[i] >= '0' && w[i] <= '9' && n < 100000; i++)
			n = n * 10 + (ULONG)(w[i] - '0');
		if (w[i])
			return FALSE;
		*num = n;
		return TRUE;
	}
	return w[i] == 0;
}

static ULONG opt_clamp(ULONG n, ULONG lo, ULONG hi)
{
	return n < lo ? lo : n > hi ? hi : n;
}

/* Lee MLPLUGOPT en v->Opt. Palabras separadas por espacios o comas. Cada opcion activa se avisa en la salida del programa. */
void vc_options_read(struct MLVideo *v)
{
	struct Library *dos = OpenLibrary((CONST_STRPTR) "dos.library", 36);
	char buf[OPT_MAX], w[40], msg[80];
	LONG len;
	ULONG i = 0, k, n, j;
	static const char unk[] = "MLPLUGOPT: palabra desconocida, se ignora: ";

	if (!dos)
		return;
	len = ML_DosGetVar(dos, "MLPLUGOPT", buf, OPT_MAX - 1, 0);
	CloseLibrary(dos);
	if (len <= 0)
		return;
	buf[len < OPT_MAX - 1 ? len : OPT_MAX - 1] = 0;
	while (buf[i])
	{
		k = 0;
		while (buf[i] == ' ' || buf[i] == ',' || buf[i] == '\t' || buf[i] == '\n')
			i++;
		while (buf[i] && buf[i] != ' ' && buf[i] != ',' && buf[i] != '\t' && buf[i] != '\n')
		{
			if (k < sizeof(w) - 1)
				w[k++] = up(buf[i]);
			i++;
		}
		w[k] = 0;
		if (!k)
			continue;
		n = 0;
		if (opt_is(w, "FRAMED", &n))
		{
			v->Opt.Framed = TRUE;
			vc_say("opcion de prueba MLPLUGOPT: FRAMED", 1);
		}
		else if (opt_is(w, "SPSFIX", &n))
		{
			v->Opt.SpsFix = TRUE;
			vc_say("opcion de prueba MLPLUGOPT: SPSFIX", 1);
		}
		else if (opt_is(w, "INCOUNT=", &n))
		{
			v->Opt.InCount = opt_clamp(n, 2, MAX_PACKETS);
			vc_say("opcion de prueba MLPLUGOPT: INCOUNT", (LONG)v->Opt.InCount);
		}
		else if (opt_is(w, "INSIZE=", &n))
		{
			v->Opt.InSizeKiB = opt_clamp(n, 4, 256);
			vc_say("opcion de prueba MLPLUGOPT: INSIZE (KiB)", (LONG)v->Opt.InSizeKiB);
		}
		else if (opt_is(w, "GRID", &n))
		{
			v->Opt.Grid = TRUE;
			vc_say("opcion de prueba MLPLUGOPT: GRID (4 partes en cuadricula 2x2)", 1);
		}
		else if (opt_is(w, "PARTS=", &n))
		{
			v->Opt.Parts = opt_clamp(n, 2, MAX_PARTS);
			vc_say("opcion de prueba MLPLUGOPT: PARTS", (LONG)v->Opt.Parts);
		}
		else
		{
			for (j = 0; unk[j]; j++)
				msg[j] = unk[j];
			for (k = 0; w[k] && j < sizeof(msg) - 1; k++)
				msg[j++] = w[k];
			msg[j] = 0;
			vc_say(msg, 0);
		}
	}
}

/* Abre las bibliotecas la primera vez; las cierra la ultima. TRUE si estan todas. */
static BOOL libs_open(void)
{
	if (open_count == 0)
	{
		IntuitionBase = OpenLibrary((CONST_STRPTR) "intuition.library", 36);
		GfxLib = OpenLibrary((CONST_STRPTR) "graphics.library", 39);
		VideoCodecBase = OpenLibrary((CONST_STRPTR)VIDEOCODEC_NAME, 0);
		P96Base = OpenLibrary((CONST_STRPTR) "Picasso96API.library", 2);
		if (!IntuitionBase || !GfxLib || !VideoCodecBase || !P96Base)
		{
			if (P96Base)
				CloseLibrary(P96Base);
			if (VideoCodecBase)
				CloseLibrary(VideoCodecBase);
			if (GfxLib)
				CloseLibrary(GfxLib);
			if (IntuitionBase)
				CloseLibrary(IntuitionBase);
			P96Base = VideoCodecBase = GfxLib = IntuitionBase = 0;
			return FALSE;
		}
	}
	open_count++;
	return TRUE;
}

static void libs_close(void)
{
	if (open_count > 0 && --open_count == 0)
	{
		CloseLibrary(P96Base);
		CloseLibrary(VideoCodecBase);
		CloseLibrary(GfxLib);
		CloseLibrary(IntuitionBase);
		P96Base = VideoCodecBase = GfxLib = IntuitionBase = 0;
	}
}

/* ---- Funciones comunes (posiciones 1 a 5) ------------------------------------------------------ */

/* 1. GetInfo: la ficha. No abre nada. */
static LONG VID_GetInfo(ML_REG(a0) struct MLPlugInfo *info)
{
	static const char name[] = "videocodec";
	static const char desc[] = "Video por hardware (VideoCore; H.265 con rpivid.codec) a pantalla Picasso96";
	ULONG i;

	if (!info || info->Size < sizeof(struct MLPlugInfo))
		return MLERR_BADPARAM;
	info->Magic = ML_PLUG_MAGIC;
	info->ApiMajor = ML_API_MAJOR;
	info->ApiMinor = ML_API_MINOR;
	info->Kind = MLMK_Video;
	for (i = 0; i < sizeof(info->Name); i++)
		info->Name[i] = i < sizeof(name) ? (UBYTE)name[i] : 0;
	for (i = 0; i < sizeof(info->Description); i++)
		info->Description[i] = i < sizeof(desc) ? (UBYTE)desc[i] : 0;
	info->Priority = ML_PRIORITY_HARDWARE;
	return ML_OK;
}

/* 2. OpenTagList: pantalla, sesion y todo lo necesario para recibir fotogramas. */
static struct MLVideo *VID_OpenTagList(ML_REG(a0) struct TagItem *tags)
{
	LONG *err_ptr = (LONG *)tag_data(tags, MLPA_ErrorPtr, 0);
	struct MLVideo *v;
	LONG err;

	if (tag_data(tags, MLVA_Windowed, FALSE))
		err = MLERR_UNSUPPORTED; /* la ventana en pantalla publica llegara mas adelante */
	else if (tag_data(tags, MLVA_Codec, MLCODEC_NONE) != MLCODEC_H264 && tag_data(tags, MLVA_Codec, MLCODEC_NONE) != MLCODEC_H265)
		err = MLERR_UNSUPPORTED;
	else if (!tag_data(tags, MLVA_Width, 0) || !tag_data(tags, MLVA_Height, 0))
		err = MLERR_BADPARAM;
	else if (tag_data(tags, MLVA_Depth, 16) != 16 && tag_data(tags, MLVA_Depth, 16) != 32)
		err = MLERR_BADPARAM;
	else
		err = ML_OK;
	if (err != ML_OK)
	{
		if (err_ptr)
			*err_ptr = err;
		return 0;
	}

	if (!libs_open())
	{
		if (err_ptr)
			*err_ptr = MLERR_NODEVICE;
		return 0;
	}
	v = (struct MLVideo *)AllocVec(sizeof(struct MLVideo), MEMF_PUBLIC | MEMF_CLEAR);
	if (!v)
	{
		libs_close();
		if (err_ptr)
			*err_ptr = MLERR_NOMEM;
		return 0;
	}
	v->SigBit = -1;
	v->Codec = tag_data(tags, MLVA_Codec, MLCODEC_H264);   /* 0.3.41: H.264 o H.265 (ya comprobado arriba) */
	v->StreamWidth = tag_data(tags, MLVA_Width, 0);
	v->StreamHeight = tag_data(tags, MLVA_Height, 0);
	v->Fps = tag_data(tags, MLVA_Fps, 60);
	v->Depth = tag_data(tags, MLVA_Depth, 16);

	vc_debug_on = debug_variable();
	if (vc_debug_on)
		vc_log_start();
	vc_options_read(v); /* 0.1.85: opciones de prueba; antes de abrir la pantalla (PARTS) y la sesion */
	/*
	 * 0.1.89 (API 1.9): el programa garantiza un flujo sin B-frames. Equivale a FRAMED SPSFIX de MLPLUGOPT,
	 * que solo suma (no hay forma de quitarlo desde el entorno: eso es la preferencia video.lowlatency del programa). Se avisa aqui, al
	 * abrir, no con los fotogramas.
	 */
	if (tag_data(tags, MLVA_LowLatency, FALSE))
	{
		v->Opt.Framed = TRUE;
		v->Opt.SpsFix = TRUE;
		vc_say("baja latencia pedida por el programa (MLVA_LowLatency): FRAMED SPSFIX", 1);
	}
	err = vc_screen_open(v, tag_data(tags, MLVA_DisplayID, INVALID_ID));
	if (err == ML_OK)
		err = vc_stream_open(v);
	/*
	 * 0.1.94 (API 1.10): la cola de presentacion necesita 4 partes (visible, pendiente de verse, en espera y la del
	 * decodificador). Con menos no se activa; el programa lo sabe con MLV_GetAttr(MLVA_Pacing) y lo dice.
	 */
	if (err == ML_OK && tag_data(tags, MLVA_Pacing, FALSE))
	{
		if (v->NumParts >= MAX_PARTS)
		{
			vc_stream_pacing_on(v);
			vc_say("cola de presentacion por refresco pedida por el programa (MLVA_Pacing): activa", 1);
		}
		else
			vc_say("MLVA_Pacing pedida, pero la pantalla tiene menos de 4 partes: no se activa", (LONG)v->NumParts);
	}
	if (err != ML_OK)
	{
		vc_say("no se pudo abrir (MLERR)", err);
		vc_stream_close(v);
		vc_screen_close(v);
		FreeVec(v);
		libs_close();
		if (err_ptr)
			*err_ptr = err;
		return 0;
	}
	return v;
}

/* 3. Close: primero la sesion (tiene fotogramas en la pantalla), despues la pantalla. */
static void VID_Close(ML_REG(a0) struct MLVideo *v)
{
	if (!v)
		return;
	vc_screen_check_moved(v, "al cerrar, antes de cerrar la sesion");
	vc_stream_close(v);
	vc_status_free(&v->Status);                    /* 0.1.226: el tipo de letra del cuadro, antes que la ventana */
	vc_overlay_free(&v->Ov);                       /* 0.1.227: plumas y tipo de letra del overlay, antes que la pantalla */
	vc_overlay_free(&v->Wn);                       /* 0.3.1: y los del aviso */
	vc_screen_close(v);
	FreeVec(v);
	libs_close();
}

/* 4. GetAttr: la ventana y la pantalla, para que el plugin de entrada lea de ellas. */
static LONG VID_GetAttr(ML_REG(a0) struct MLVideo *v, ML_REG(d0) ULONG attr, ML_REG(a1) ULONG *storage)
{
	if (!v || !storage)
		return MLERR_BADPARAM;
	switch (attr)
	{
	case MLPA_SigUsed:
		*storage = vc_stream_sigcount(v); /* 0.3.5 (C1) */
		return ML_OK;
	case MLPA_Threading:
		*storage = MLPT_OPENER; /* 0.3.5 (C2): la senal de videocodec.library es de la tarea que abrio; abrir, enviar y cerrar desde la misma */
		return ML_OK;
	case MLVA_Window:
		*storage = (ULONG)v->Window;
		return ML_OK;
	case MLVA_Screen:
		*storage = (ULONG)v->Screen;
		return ML_OK;
	case MLVA_SigMask:
		*storage = vc_stream_sigmask(v);
		return ML_OK;
	case MLVA_Pacing:
		*storage = v->Pacing ? 1 : 0;
		return ML_OK;
	default:
		return MLERR_UNSUPPORTED;
	}
}

/* 5. SetAttrsTagList: MLVA_Pacing = FALSE (1.10) y MLVA_StatusText (1.22) hacen algo; el resto de etiquetas se ignoran. */
static LONG VID_SetAttrsTagList(ML_REG(a0) struct MLVideo *v, ML_REG(a1) struct TagItem *tags)
{
	if (!v)
		return MLERR_BADPARAM;
	/* 0.1.94 (API 1.10): MLVA_Pacing = FALSE apaga la cola de presentacion en marcha; lo demas se ignora */
	if (v->Pacing && tag_data(tags, MLVA_Pacing, TRUE) == FALSE)
		vc_stream_pacing_off(v);
	{
		/* 0.1.243 (API 1.24): los textos mas largos del cuadro de estado, para fijar su tamano; antes del primer MLVA_StatusText */
		const char *rt = (const char *)tag_data(tags, MLVA_StatusRefText, 0);

		if (rt && rt[0])
			vc_status_setref(&v->Status, rt);
	}
	{
		/* 0.1.226 (API 1.22): el texto del cuadro de estado; el plugin lo dibuja si aun no se mostro ninguna imagen */
		const char *st = (const char *)tag_data(tags, MLVA_StatusText, 0);

		if (st && st[0])
			vc_screen_status(v, st);
	}
	{
		/* 0.1.227 (API 1.23): MLVA_OverlayText; presente y vacio (o NULL) lo apaga; ausente no cambia nada */
		ULONG ot = tag_data(tags, MLVA_OverlayText, 0xFFFFFFFFUL);

		if (ot != 0xFFFFFFFFUL)
			vc_screen_overlay_set(v, (const char *)ot);
	}
	{
		/* 0.3.1 (API 1.29): MLVA_WarnText; presente y vacio (o NULL) lo quita; ausente no cambia nada */
		ULONG wt = tag_data(tags, MLVA_WarnText, 0xFFFFFFFFUL);

		if (wt != 0xFFFFFFFFUL)
			vc_screen_warn_set(v, (const char *)wt);
	}
	return ML_OK;
}

/* ---- Funciones de la clase (posicion 17 en adelante) ----------------------------------------------- */

/*
 * 17. QueryCodec: los codecs que este plugin decodifica, uno por indice, tal
 * como los lista videocodec.library (filas de decodificador, de sesiones).
 * Abre la biblioteca un momento: puede iniciar el hardware.
 */
static LONG VID_QueryCodec(ML_REG(d0) ULONG index, ML_REG(a0) struct MLVideoCodecCaps *caps)
{
	struct VCCodecInfo info;
	ULONG row, found = 0;
	LONG rc = MLERR_NODEVICE;

	if (!caps || caps->Size < sizeof(struct MLVideoCodecCaps))
		return MLERR_BADPARAM;
	if (!libs_open())
		return MLERR_NODEVICE;
	for (row = 0;; row++)
	{
		info.Size = sizeof(info);
		if (VC_QueryCodec(row, &info) < 0)
			break;
		if (info.Kind != VCK_Decoder || (info.Codec != VCC_H264 && info.Codec != VCC_H265) || !(info.Flags & VCCF_Session))
			continue;
		if (found++ != index)
			continue;
		/* 0.3.41: las filas de H.264 y de H.265 salen una tras otra; el H.265 pasa por el conversor que la biblioteca pone detras (ISP, por DMA) */
		caps->Codec = info.Codec == VCC_H265 ? MLCODEC_H265 : MLCODEC_H264;
		caps->Flags = MLVCF_DirectToScreen | (info.Priority >= 50 ? MLVCF_Hardware : 0);
		caps->MaxWidth = info.MaxWidth;
		caps->MaxHeight = info.MaxHeight;
		caps->MaxFps = info.Codec == VCC_H265 ? 0 : 60; /* H.264 medido con MLPlay, sin red, en un CM4: 720p30 138, 1080p30 88, 1080p60 83 fps; H.265 sin medir */
		rc = ML_OK;
		break;
	}
	libs_close();
	return rc;
}

/* 18. Submit: un fotograma comprimido (o ninguno: solo atender a lo que esta en marcha). */
static LONG VID_Submit(ML_REG(a0) struct MLVideo *v, ML_REG(a1) struct MLVideoUnit *unit)
{
	if (!v || !unit)
		return MLERR_BADPARAM;
	return vc_stream_submit(v, unit);
}

/*
 * 20. Service (desde la API 1.4): atiende al plugin sin datos nuevos. Recoge lo que el decodificador haya terminado y lo
 * muestra al momento (sin colchon ni reloj propio: FLUJO.md 7.11); en *nextMs deja cuantos milisegundos faltan para soltar
 * la primera parte retenida (0 = ninguna). El programa la llama al saltar la senal MLVA_SigMask o vencer ese plazo.
 * Desde la tarea que abrio el flujo, como MLV_Submit.
 */
static LONG VID_Service(ML_REG(a0) struct MLVideo *v, ML_REG(a1) ULONG *next_ms)
{
	if (!v || !next_ms)
		return MLERR_BADPARAM;
	return vc_stream_service(v, next_ms);
}

/*
 * 21. Pulse (desde la API 1.10): un refresco de pantalla. Sin MLVA_Pacing no hace nada. Desde la tarea que abrio el flujo.
 */
static VOID VID_Pulse(ML_REG(a0) struct MLVideo *v)
{
	if (v)
		vc_stream_pulse(v);
}

/* 19. GetStats: los contadores, hasta el tamano que pida quien llama. */
static LONG VID_GetStats(ML_REG(a0) struct MLVideo *v, ML_REG(a1) struct MLVideoStats *stats)
{
	ULONG n, i, size;

	if (!v || !stats || stats->Size < sizeof(ULONG))
		return MLERR_BADPARAM;
	size = stats->Size < sizeof(v->Stats) ? stats->Size : sizeof(v->Stats);
	v->Stats.Size = sizeof(v->Stats);
	for (i = 0, n = size; i < n; i++)
		((UBYTE *)stats)[i] = ((UBYTE *)&v->Stats)[i];
	stats->Size = size;
	return ML_OK;
}

/* ---- La tabla (orden = sfd/mlvideo.sfd; no se cambia nunca) ------------------------------------------ */

const APTR ml_functable[] = {
    ML_CORE_FUNCS,
    (APTR)VID_GetInfo,         /* 1  -30  */
    (APTR)VID_OpenTagList,     /* 2  -36  */
    (APTR)VID_Close,           /* 3  -42  */
    (APTR)VID_GetAttr,         /* 4  -48  */
    (APTR)VID_SetAttrsTagList, /* 5  -54  */
    ML_RESERVED_6_TO_16,       /* 6..16   */
    (APTR)VID_QueryCodec,      /* 17 -126 */
    (APTR)VID_Submit,          /* 18 -132 */
    (APTR)VID_GetStats,        /* 19 -138 */
    (APTR)VID_Service,         /* 20 -144 (API 1.4) */
    (APTR)VID_Pulse,           /* 21 -150 (API 1.10) */
    ML_FUNCS_END,
};
