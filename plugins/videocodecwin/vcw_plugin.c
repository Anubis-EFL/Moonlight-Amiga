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
 * vcw_plugin.c - videocodecwin.mlplug: el plugin de video que decodifica con videocodec.library y muestra la imagen en una VENTANA de la
 * pantalla publica (Workbench), en vez de abrir una pantalla propia como hace videocodec.mlplug.
 *
 * Camino de cada fotograma: decodificador de la VPU -> el ISP convierte y escala a BGRA32 del tamano de la
 * ventana -> fotograma PROPIO de la sesion (memoria de la biblioteca, no VRAM) -> p96WritePixelArray a la ventana -> VC_ReleaseFrame.
 * La copia la hace el 68k/Picasso96; es lo que cuesta frente a la pantalla propia (medido con MLWPlay: 720p60 y 1080p30 caben, 1080p60 no).
 *
 * Plugin de la clase MLMK_Video (include/moonlight/video_plugin.h). Siempre en ventana: MLVA_Windowed se acepta y MLVA_DisplayID, MLVA_Depth
 * se ignoran (la profundidad la manda el Workbench). MLVA_Pacing (0.1.179): la imagen decodificada espera al MLV_Pulse siguiente para copiarse (sin tearing); sin ella se copia al salir. No toca videocodec.mlplug.
 *
 * Reglas: H.264 y, desde la 0.3.41, H.265 (probado en el Amiga; solo si videocodec.library lista su decodificador); abrir, enviar y cerrar desde la MISMA tarea (la senal de videocodec.library se reserva en la que abre).
 * La ventana se abre SIN puerto IDCMP: de ahi leen teclado y raton intuition.mlplug (MLVA_Window).
 *
 * SIN PROBAR en el Amiga (0.1.178; ver CHANGELOG.md). Comparte vc_sps.c con videocodec.mlplug.
 */
#include <exec/types.h>
#include <exec/memory.h>
#include <dos/dos.h> /* SIGBREAKF_CTRL_C */
#include <graphics/displayinfo.h>
#include <proto/exec.h>

#include <moonlight/version.h>
#include <moonlight/plugdef.h>
#include <moonlight/types.h>
#include <moonlight/video_plugin.h>

#include "vc_calls.h"
#include "vc_sps.h"
#include "vc_status.h"
#include "mlloc.h" /* 0.3.35: el texto de ayuda del titulo en el idioma del usuario (src/stream/mlloc.c enlazado en este plugin) */

#define MAX_PACKETS 16   /* paquetes de entrada que se guardan libres */
#define MAX_STALL_MS 3000 /* sin paquetes durante tanto: error, no esperar para siempre */
#define IDLE_WAIT_MS 250
#define SPS_BUF 160

extern struct ExecBase *SysBase;
struct Library *IntuitionBase;
struct Library *GfxLib;
struct Library *VideoCodecBase;
struct Library *P96Base;
static ULONG open_count;

const char ml_libname[] = "videocodecwin.mlplug";
const char ml_libid[] = ML_VERSTAG("videocodecwin.mlplug");

static LONG plug_init(void)
{
	return ML_OK;
}

const struct MLPlugDef ml_plugdef = {plug_init, 0};

#define SUB_RING 32 /* horas de entrada pendientes de salir del decodificador (0.1.296) */

/* Un flujo abierto. */
struct MLVideo
{
	ULONG Codec;            /* 0.3.41: MLCODEC_H264 o MLCODEC_H265 */
	ULONG StreamWidth, StreamHeight, Fps;
	BOOL LowLatency;
	ULONG Depth;            /* MLVA_Depth pedida (solo para el titulo: la ventana usa la del Workbench) */
	BOOL Pacing;            /* MLVA_Pacing: la imagen espera al pulso de refresco para copiarse (contra el tearing) */
	BOOL Scaled;            /* la imagen pedida al ISP no es del tamano del flujo */
	BOOL Framed;            /* ya se centro la primera imagen y se pintaron los margenes */
	struct MLOverlay Ov;       /* 0.1.227 (API 1.23, MLVA_OverlayText): el overlay de estadisticas, pintado tras copiar cada imagen */
	struct MLOverlay Wn;       /* 0.3.1 (API 1.29, MLVA_WarnText): el aviso de mala conexion, una linea roja abajo a la izquierda, pintada tras copiar cada imagen */
	struct MLStatusBox Status; /* 0.1.226 (API 1.22, MLVA_StatusText): cuadro de estado en el centro de la ventana hasta la primera imagen */
	char OvLast[OV_TEXT];      /* 0.4.8 (API 1.34): el ultimo MLVA_OverlayText, para volver a ponerlo si la ventana pasa a otra pantalla */
	char WnLast[OV_TEXT];      /* 0.4.8: lo mismo con MLVA_WarnText */
	ULONG DestX, DestY;     /* donde va la imagen dentro de la ventana (centrada) */
	struct VCFrame *Ready;  /* la imagen que espera ese pulso */

	struct Window *Window;
	char Title[112];        /* titulo de la ventana: tiene que seguir vivo mientras la ventana (0.1.186) */
	ULONG InnerW, InnerH; /* interior de la ventana, en pixeles */
	ULONG OutW, OutH;     /* tamano que pide al ISP: ancho multiplo de 32, alto par, sin pasar del interior */

	struct VCSession *Session;
	BYTE SigBit;
	struct VCPacket *FreePackets[MAX_PACKETS];
	ULONG NumFree;
	BOOL SpsSeen;

	struct timerequest *TimerReq; /* reloj E (ReadEClock) */
	struct Device *Timer;
	ULONG Freq;
	struct MsgPort *TPort; /* espera acotada */
	struct timerequest *TReq;
	LONG Error;
	struct MLVideoStats Stats;
	ULONG SubTick[SUB_RING]; /* 0.1.296: horas de entrada de los fotogramas que estan dentro del decodificador (como en videocodec) */
	ULONG SubHead, SubTail;
};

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

static ULONG ticks(const struct MLVideo *v)
{
	struct EClockVal ev;

	if (!v->Timer)
		return 0;
	ML_ReadEClock(v->Timer, &ev);
	return ev.ev_lo;
}

/* Ticks a microsegundos sin desbordar los 32 bits. */
static ULONG to_us(const struct MLVideo *v, ULONG t)
{
	ULONG per_ms = v->Freq / 1000UL;

	if (!per_ms)
		return 0;
	return (t / per_ms) * 1000UL + ((t % per_ms) * 1000UL) / per_ms;
}

/* 0.1.296: anota la hora de entrada de un fotograma con datos (si el anillo se llena se pierde el mas antiguo). */
static void sub_push(struct MLVideo *v, ULONG t)
{
	if (!v->Timer)
		return;
	if (v->SubHead - v->SubTail >= SUB_RING)
		v->SubTail++;
	v->SubTick[v->SubHead % SUB_RING] = t;
	v->SubHead++;
}

/* Sale una imagen del decodificador: se saca la hora de entrada mas antigua y se anota el tiempo (DecodeCount, DecodeSumUs, DecodeMaxUs, Inflight*). */
static void sub_pop(struct MLVideo *v)
{
	ULONG fly, us;

	if (!v->Timer || v->SubHead == v->SubTail)
		return;
	fly = v->SubHead - v->SubTail;
	v->Stats.InflightSum += fly;
	if (fly > v->Stats.InflightMax)
		v->Stats.InflightMax = fly;
	us = to_us(v, ticks(v) - v->SubTick[v->SubTail % SUB_RING]);
	v->SubTail++;
	v->Stats.DecodeCount++;
	v->Stats.DecodeSumUs += us;
	if (us > v->Stats.DecodeMaxUs)
		v->Stats.DecodeMaxUs = us;
}

static LONG vc_error_to_ml(LONG e)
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

/* Un aviso en la salida del programa: "videocodecwin.mlplug: <msg> (<num>)". */
static void say(const char *msg, LONG num)
{
	struct Library *dos = OpenLibrary((CONST_STRPTR) "dos.library", 36);
	char line[140];
	ULONG n = 0, i, nd = 0;
	char digits[12];
	ULONG u = num < 0 ? (ULONG)(-num) : (ULONG)num;
	static const char prefix[] = "videocodecwin.mlplug: ";

	if (!dos)
		return;
	for (i = 0; prefix[i]; i++)
		line[n++] = prefix[i];
	for (i = 0; msg[i] && n < 110; i++)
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
	ML_DosWrite(dos, ML_DosOutput(dos), line, (LONG)n);
	CloseLibrary(dos);
}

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

/* ---- Reloj y espera acotada ------------------------------------------------------------- */

static void clock_open(struct MLVideo *v)
{
	struct EClockVal ev;

	v->TimerReq = (struct timerequest *)AllocVec(sizeof(struct timerequest), MEMF_PUBLIC | MEMF_CLEAR);
	if (!v->TimerReq)
		return;
	if (OpenDevice((CONST_STRPTR) "timer.device", 0, (struct IORequest *)v->TimerReq, 0))
	{
		FreeVec(v->TimerReq);
		v->TimerReq = 0;
		return;
	}
	v->Timer = v->TimerReq->tr_node.io_Device;
	v->Freq = ML_ReadEClock(v->Timer, &ev);
	v->TPort = CreateMsgPort();
	if (v->TPort)
	{
		v->TReq = (struct timerequest *)AllocVec(sizeof(struct timerequest), MEMF_PUBLIC | MEMF_CLEAR);
		if (v->TReq)
		{
			*v->TReq = *v->TimerReq;
			v->TReq->tr_node.io_Message.mn_ReplyPort = v->TPort;
		}
	}
}

static void clock_close(struct MLVideo *v)
{
	if (v->TReq)
		FreeVec(v->TReq);
	if (v->TPort)
		DeleteMsgPort(v->TPort);
	if (v->TimerReq)
	{
		if (v->Timer)
			CloseDevice((struct IORequest *)v->TimerReq);
		FreeVec(v->TimerReq);
	}
	v->TReq = 0;
	v->TPort = 0;
	v->TimerReq = 0;
	v->Timer = 0;
}

/* Espera una senal de la sesion o Ctrl-C, con tope IDLE_WAIT_MS. Devuelve las senales que llegaron (0 = el temporizador). */
static ULONG wait_event(struct MLVideo *v)
{
	ULONG mask = (1UL << v->SigBit) | SIGBREAKF_CTRL_C, tbit, got;

	if (!v->TReq || !v->TPort)
		return Wait(mask);
	tbit = 1UL << v->TPort->mp_SigBit;
	v->TReq->tr_node.io_Command = TR_ADDREQUEST;
	v->TReq->tr_time.tv_secs = IDLE_WAIT_MS / 1000;
	v->TReq->tr_time.tv_micro = (IDLE_WAIT_MS % 1000) * 1000;
	SendIO((struct IORequest *)v->TReq);
	got = Wait(mask | tbit);
	if (!(got & tbit))
		AbortIO((struct IORequest *)v->TReq);
	WaitIO((struct IORequest *)v->TReq);
	SetSignal(0, tbit);
	return got & mask;
}

/* Titulo: "Moonlight 1920x1080 32 bits 60 fps (clic: capturar el raton; Ctrl+Alt+Mayus+R: soltarlo)" (0.1.186). depth 0 = no se sabe. */
static ULONG title_add(char *dst, ULONG n, const char *s)
{
	while (*s && n < 110)
		dst[n++] = *s++;
	return n;
}

static ULONG title_num(char *dst, ULONG n, ULONG u)
{
	char d[11];
	ULONG k = 0;

	do
	{
		d[k++] = (char)('0' + u % 10);
		u /= 10;
	} while (u && k < 10);
	while (k && n < 110)
		dst[n++] = d[--k];
	return n;
}

static void title_build(struct MLVideo *v, ULONG depth)
{
	ULONG n = 0;

	n = title_add(v->Title, n, "Moonlight ");
	n = title_num(v->Title, n, v->StreamWidth);
	n = title_add(v->Title, n, "x");
	n = title_num(v->Title, n, v->StreamHeight);
	if (depth)
	{
		n = title_add(v->Title, n, " ");
		n = title_num(v->Title, n, depth);
		n = title_add(v->Title, n, " bits");
	}
	n = title_add(v->Title, n, " ");
	n = title_num(v->Title, n, v->Fps);
	MLLoc_Open(); /* el texto solo hace falta para copiarlo aqui: se abre y se cierra */
	n = title_add(v->Title, n, MLLoc_Str(MSG_VCW_HINT));
	MLLoc_Close();
	v->Title[n < sizeof(v->Title) ? n : sizeof(v->Title) - 1] = 0;
}

/* ---- La ventana ---------------------------------------------------------------------------- */

static LONG window_open(struct MLVideo *v, const char *pubscreen)
{
	struct Screen *scr;
	CONST_STRPTR name = (pubscreen && pubscreen[0]) ? (CONST_STRPTR)pubscreen : (CONST_STRPTR)0;
	struct TagItem win[] = {{WA_InnerWidth, 0},
	                        {WA_InnerHeight, 0},
	                        {WA_Title, 0},
	                        {WA_DragBar, TRUE},
	                        {WA_DepthGadget, TRUE},
	                        {WA_Activate, TRUE},
	                        {WA_RMBTrap, TRUE},
	                        {WA_SmartRefresh, TRUE},
	                        {WA_AutoAdjust, TRUE},
	                        {WA_PubScreenFallBack, TRUE},
	                        {WA_Left, 0},
	                        {WA_Top, 0},
	                        {TAG_IGNORE, 0}, /* WA_PubScreen, si se pudo bloquear */
	                        {TAG_DONE, 0}};

	win[0].ti_Data = v->StreamWidth;
	win[1].ti_Data = v->StreamHeight;
	/*
	 * 0.1.182: una ventana abierta en y=0 queda DEBAJO de la barra de titulo de la pantalla: no se ven su barra ni sus gadgets (profundidad).
	 * Se abre justo debajo de esa barra (RKM: BarHeight + 1).
	 */
	scr = LockPubScreen(name);
	title_build(v, v->Depth);
	win[2].ti_Data = (ULONG)v->Title;
	if (scr)
	{
		win[11].ti_Data = (ULONG)scr->BarHeight + 1;
		win[12].ti_Tag = WA_PubScreen;
		win[12].ti_Data = (ULONG)scr;
	}
	v->Window = OpenWindowTagList(0, win);
	if (scr)
		UnlockPubScreen(name, scr);
	if (!v->Window)
		return MLERR_NODEVICE;
	/* WA_AutoAdjust la deja mas pequena si no cabe en la pantalla: el interior real manda. */
	v->InnerW = (ULONG)(v->Window->Width - v->Window->BorderLeft - v->Window->BorderRight);
	v->InnerH = (ULONG)(v->Window->Height - v->Window->BorderTop - v->Window->BorderBottom);
	/*
	 * 0.1.181: el tamano de la imagen lo calculo yo, con la proporcion del flujo, en vez de dejar que el ISP la ajuste (con 1080p en
	 * un Workbench de 1080 la ventana no cabe y el ISP dejaba basura en el borde derecho; con 720p, que no se reescala, no pasaba).
	 * Ancho multiplo de 32 y alto par, sin pasar del interior; sobra algo de ventana y se pinta de negro (first_frame).
	 */
	v->OutW = v->InnerW & ~31UL;
	v->OutH = v->OutW * v->StreamHeight / v->StreamWidth;
	if (v->OutH > v->InnerH)
	{
		v->OutH = v->InnerH & ~1UL;
		v->OutW = (v->OutH * v->StreamWidth / v->StreamHeight) & ~31UL;
		v->OutH = v->OutW * v->StreamHeight / v->StreamWidth;
	}
	v->OutH &= ~1UL;
	v->Scaled = (v->OutW != v->StreamWidth || v->OutH != v->StreamHeight);
	if (!v->OutW || !v->OutH)
		return MLERR_BADPARAM;
	return ML_OK;
}

static void window_close(struct MLVideo *v)
{
	if (v->Window)
	{
		CloseWindow(v->Window);
		v->Window = 0;
	}
}

/* 0.4.8: copia un texto del overlay (NULL = vacio), recortado a OV_TEXT. */
static void text_keep(char *dst, const char *src)
{
	ULONG i = 0;

	if (src)
		for (; i + 1 < OV_TEXT && src[i]; i++)
			dst[i] = src[i];
	dst[i] = 0;
}

/*
 * 0.4.8 (API 1.34, MLVA_PubScreen en MLV_SetAttrsTagList): pasa la ventana a otra pantalla publica SIN tocar la sesion del decodificador: la sesion produce
 * fotogramas en su memoria y present() solo los copia a v->Window. Intuition no tiene ninguna llamada para mover una ventana a otra pantalla
 * (intuition.doc): se abre una ventana nueva en la pantalla pedida y despues se cierra la vieja. El nucleo cierra ANTES el plugin de entrada (input_plugin.h:
 * MLIA_Window) y lo vuelve a abrir despues con MLVA_Window. La imagen que el ISP produce es la de la sesion (OutW x OutH, fijada al abrirla): si la ventana
 * nueva da otro tamano (pantalla mas pequena: WA_AutoAdjust la encoge) NO se mueve, la ventana vieja sigue como estaba y se devuelve un error. Lo mismo si la
 * pantalla no existe o esta en modo privado (LockPubScreen falla): window_open la sustituiria por la de omision y eso no es lo que se pidio. Las plumas
 * del overlay se sueltan en el ColorMap de la pantalla vieja ANTES de cerrar su ventana y se vuelven a pedir en la nueva. Desde la tarea que abrio el flujo.
 */
static LONG window_move(struct MLVideo *v, const char *pubscreen)
{
	struct Window *oldw = v->Window;
	struct Screen *scr;
	ULONG inW = v->InnerW, inH = v->InnerH, outW = v->OutW, outH = v->OutH;
	BOOL scaled = v->Scaled, same;
	LONG err;

	if (!oldw || !pubscreen || !pubscreen[0])
		return MLERR_BADPARAM;
	scr = LockPubScreen((CONST_STRPTR)pubscreen);
	if (!scr)
		return MLERR_NODEVICE;
	same = (scr == oldw->WScreen) ? TRUE : FALSE;
	UnlockPubScreen((CONST_STRPTR)pubscreen, scr);
	if (same)
		return ML_OK;                                /* ya esta en esa pantalla */
	v->Window = 0;
	err = window_open(v, pubscreen);
	if (err == ML_OK && (v->OutW != outW || v->OutH != outH))
		err = MLERR_BADPARAM;
	if (err != ML_OK)
	{
		window_close(v);                             /* la nueva, si llego a abrirse */
		v->Window = oldw;
		v->InnerW = inW;
		v->InnerH = inH;
		v->OutW = outW;
		v->OutH = outH;
		v->Scaled = scaled;
		return err;
	}
	vc_overlay_free(&v->Ov);                         /* plumas y tipo de letra, con la pantalla vieja todavia abierta */
	vc_overlay_free(&v->Wn);
	CloseWindow(oldw);
	v->Framed = FALSE;                               /* la siguiente imagen vuelve a centrarse y a pintar los margenes (first_frame) */
	{
		struct RastPort *rp = v->Window->RPort;
		struct ColorMap *cm = v->Window->WScreen->ViewPort.ColorMap;

		if (v->OvLast[0])
			vc_overlay_set(&v->Ov, rp, cm, (LONG)v->InnerW, v->OvLast);
		if (v->WnLast[0])
		{
			v->Wn.Warn = TRUE;
			vc_overlay_set(&v->Wn, rp, cm, (LONG)v->InnerW, v->WnLast);
		}
	}
	return ML_OK;
}

/* ---- Presentar ----------------------------------------------------------------------------- */

/* Pinta de negro un rectangulo de la ventana (con una copia desde un bufer a cero: solo se usa p96WritePixelArray). */
static void fill_black(struct MLVideo *v, ULONG x, ULONG y, ULONG w, ULONG h)
{
	struct RenderInfo ri;
	UBYTE *buf;

	if (!w || !h || w * h > 600000UL)
		return;
	buf = (UBYTE *)AllocVec(w * h * 4, MEMF_PUBLIC | MEMF_CLEAR);
	if (!buf)
		return;
	ri.Memory = buf;
	ri.BytesPerRow = (WORD)(w * 4);
	ri.pad = 0;
	ri.RGBFormat = RGBFB_B8G8R8A8;
	p96WritePixelArray(&ri, 0, 0, v->Window->RPort, (UWORD)(v->Window->BorderLeft + x), (UWORD)(v->Window->BorderTop + y), w, h);
	FreeVec(buf);
}

/*
 * La primera imagen: se centra en el interior de la ventana y se pintan de negro los margenes. La imagen puede ser mas pequena que el interior
 * (ancho multiplo de 32 y alto par que se pidieron al ISP, o la proporcion conservada): sin esto los margenes quedan con basura.
 */
static void first_frame(struct MLVideo *v, const struct VCFrame *f)
{
	ULONG cw = (ULONG)f->Crop.Width < v->InnerW ? (ULONG)f->Crop.Width : v->InnerW;
	ULONG ch = (ULONG)f->Crop.Height < v->InnerH ? (ULONG)f->Crop.Height : v->InnerH;

	v->Framed = TRUE;
	v->Ov.Painted = FALSE;                           /* 0.1.228: se vuelve a pintar el cuadro tras (re)colocar la imagen */
	v->Ov.BgDone = FALSE;                            /* 0.1.236: y su fondo entero */
	v->DestX = (v->InnerW - cw) / 2;
	v->DestY = (v->InnerH - ch) / 2;
	/* 0.1.185: aqui habia cuatro say() con los tamanos; escribir a la consola costo casi un segundo con el primer fotograma (log del usuario) */
	fill_black(v, 0, 0, v->DestX, v->InnerH);                       /* izquierda */
	fill_black(v, v->DestX + cw, 0, v->InnerW - v->DestX - cw, v->InnerH); /* derecha */
	fill_black(v, v->DestX, 0, cw, v->DestY);                      /* arriba */
	fill_black(v, v->DestX, v->DestY + ch, cw, v->InnerH - v->DestY - ch); /* abajo */
}

/* Copia un fotograma BGRA32 (memoria de la biblioteca) a la ventana y lo devuelve al decodificador. */
static void present(struct MLVideo *v, struct VCFrame *f)
{
	struct RenderInfo ri;
	ULONG cw = (ULONG)f->Crop.Width < v->InnerW ? (ULONG)f->Crop.Width : v->InnerW;
	ULONG ch = (ULONG)f->Crop.Height < v->InnerH ? (ULONG)f->Crop.Height : v->InnerH;
	ULONG t0 = ticks(v), dt;

	if (!v->Framed)
		first_frame(v, f);
	ri.Memory = (UBYTE *)f->Data + f->Offset[0];
	ri.BytesPerRow = (WORD)f->Pitch[0];
	ri.pad = 0;
	ri.RGBFormat = RGBFB_B8G8R8A8; /* VCF_BGRA32 */
	{
		/*
		 * 0.1.228: el overlay en la ventana. Antes cada imagen se copiaba entera y el overlay se pintaba ENCIMA despues: durante un instante se
		 * veia la imagen sin cuadro y el cuadro "parpadeaba" (la ventana esta en el Workbench, sin doble buffer). Ahora la imagen se copia SIN
		 * la zona del cuadro (arriba a la izquierda), asi el video nunca lo tapa, y el cuadro solo se pinta cuando llega texto nuevo (una vez
		 * por segundo; vc_overlay_set lo marca como no pintado). Cuesta casi nada por imagen y no parpadea.
		 */
		LONG ox = (LONG)(v->Window->BorderLeft + v->DestX + 8), oy = (LONG)(v->Window->BorderTop + v->DestY + 8);
		LONG rx0, ry0, rx1, ry1;
		UWORD wx = (UWORD)(v->Window->BorderLeft + v->DestX), wy = (UWORD)(v->Window->BorderTop + v->DestY);
		BOOL skip = FALSE;

		if (v->Ov.On && !v->Ov.Painted)
		{
			ULONG to = ticks(v), ous;

			vc_overlay_draw(&v->Ov, v->Window->RPort, ox, oy);   /* texto nuevo: pintarlo (una vez) */
			ous = to_us(v, ticks(v) - to);
			v->Stats.OverlayCount++;
			v->Stats.OverlaySumUs += ous;
			if (ous > v->Stats.OverlayMaxUs)
				v->Stats.OverlayMaxUs = ous;
		}
		if (v->Ov.On && v->Ov.Painted && vc_overlay_rect(&v->Ov, ox, oy, &rx0, &ry0, &rx1, &ry1))
		{
			/* el rectangulo del cuadro en coordenadas de la imagen (origen = esquina de la imagen en la ventana) */
			LONG px1 = rx1 - (LONG)wx, py1 = ry1 - (LONG)wy;

			if (px1 >= (LONG)cw)
				px1 = (LONG)cw - 1;
			if (py1 >= (LONG)ch)
				py1 = (LONG)ch - 1;
			if (px1 >= 0 && py1 >= 0)
			{
				skip = TRUE;
				if (px1 + 1 < (LONG)cw)                 /* a la derecha del cuadro, a su altura */
					p96WritePixelArray(&ri, (UWORD)(f->Crop.X + px1 + 1), f->Crop.Y, v->Window->RPort, (UWORD)(wx + px1 + 1), wy,
					                   cw - (ULONG)(px1 + 1), (ULONG)(py1 + 1));
				if (py1 + 1 < (LONG)ch)                 /* debajo del cuadro, a todo el ancho */
					p96WritePixelArray(&ri, f->Crop.X, (UWORD)(f->Crop.Y + py1 + 1), v->Window->RPort, wx, (UWORD)(wy + py1 + 1), cw,
					                   ch - (ULONG)(py1 + 1));
			}
		}
		if (!skip)
			p96WritePixelArray(&ri, (UWORD)f->Crop.X, (UWORD)f->Crop.Y, v->Window->RPort, wx, wy, cw, ch);
		if (v->Wn.On && v->Wn.LineH > 0)
		{
			/* 0.3.1 (API 1.29): el aviso de mala conexion, tras copiar la imagen (solo existe mientras la conexion va mal: un parpadeo de una linea se acepta).
			 * Se pinta con el fondo entero cada vez, porque la imagen acaba de tapar lo de antes. */
			LONG wox = (LONG)(v->Window->BorderLeft + v->DestX + 8);
			LONG woy = (LONG)(v->Window->BorderTop + v->DestY) + (LONG)ch - 8 - (LONG)v->Wn.PanelLines * v->Wn.LineH;

			if (woy < (LONG)(v->Window->BorderTop + v->DestY) + 8)
				woy = (LONG)(v->Window->BorderTop + v->DestY) + 8;
			v->Wn.BgDone = FALSE;
			vc_overlay_draw(&v->Wn, v->Window->RPort, wox, woy);
		}
	}
	dt = to_us(v, ticks(v) - t0);
	v->Stats.PresentSumUs += dt;
	if (dt > v->Stats.PresentMaxUs)
		v->Stats.PresentMaxUs = dt;
	v->Stats.FramesShown++;
	VC_ReleaseFrame(v->Session, f);
}

/*
 * Atiende la sesion: devuelve paquetes, anota eventos y recoge imagenes. Si salen varias de golpe solo se presenta la ultima (las anteriores
 * se devuelven sin copiar: es lo que quita retraso cuando la copia no da abasto).
 */
static void pump(struct MLVideo *v)
{
	struct VCItem it;
	struct VCFrame *last = 0;

	while (VC_Poll(v->Session, &it))
	{
		switch (it.Type)
		{
		case VCIT_PacketReturned:
			if (v->NumFree < MAX_PACKETS)
				v->FreePackets[v->NumFree++] = it.u.Packet;
			break;
		case VCIT_Frame:
			sub_pop(v);
			if (last)
			{
				VC_ReleaseFrame(v->Session, last);
				v->Stats.FramesDropped++;
			}
			last = it.u.Frame;
			break;
		case VCIT_Event:
			if (it.u.Event.Event == VCEV_StreamInfo)
			{
				v->Stats.Width = (ULONG)it.u.Event.Stream.Crop.Width;
				v->Stats.Height = (ULONG)it.u.Event.Stream.Crop.Height;
			}
			else if (it.u.Event.Event == VCEV_Error && !v->Error)
			{
				say("VCEV_Error de la sesion, estado", (LONG)it.u.Event.Status);
				v->Error = vc_error_to_ml(it.u.Event.Status);
			}
			break;
		default:
			break;
		}
	}
	if (!last)
		return;
	if (!v->Pacing)
	{
		present(v, last);
		return;
	}
	/* Con cola de presentacion: solo cuenta la imagen mas nueva; la que esperaba se tira. */
	if (v->Ready)
	{
		VC_ReleaseFrame(v->Session, v->Ready);
		v->Stats.PacedDropped++;
		v->Stats.FramesDropped++;
	}
	v->Ready = last;
}

/* ---- Enviar -------------------------------------------------------------------------------- */

static struct VCPacket *take_packet(struct MLVideo *v)
{
	ULONG t_start = ticks(v);

	while (!v->NumFree)
	{
		ULONG got;

		pump(v);
		if (v->NumFree || v->Error)
			break;
		got = wait_event(v);
		if (got & SIGBREAKF_CTRL_C)
		{
			Signal(FindTask(0), SIGBREAKF_CTRL_C);
			v->Error = MLERR_BADSTATE;
			break;
		}
		if (v->Freq && (LONG)(ticks(v) - t_start) > (LONG)(v->Freq / 1000 * MAX_STALL_MS))
		{
			say("sin paquetes libres durante MAX_STALL_MS; imagenes mostradas", (LONG)v->Stats.FramesShown);
			v->Error = MLERR_TRANSPORT;
			break;
		}
	}
	if (v->Error || !v->NumFree)
		return 0;
	return v->FreePackets[--v->NumFree];
}

static BOOL send_bytes(struct MLVideo *v, const UBYTE *data, ULONG length, BOOL key_start, BOOL unit_start, BOOL unit_end)
{
	while (length)
	{
		struct VCPacket *pk = take_packet(v);
		ULONG n;
		LONG rc;

		if (!pk)
			return FALSE;
		n = length < pk->Capacity ? length : pk->Capacity;
		CopyMem((APTR)data, pk->Data, n);
		pk->Length = n;
		pk->Pts = VC_TIME_UNKNOWN;
		pk->Flags = key_start ? VCPF_KeyFrame : 0;
		if (v->LowLatency)
		{
			if (unit_start)
				pk->Flags |= VCPF_FrameStart;
			if (unit_end && n == length)
				pk->Flags |= VCPF_FrameEnd;
		}
		rc = VC_SendPacket(v->Session, pk);
		if (rc < 0)
		{
			v->FreePackets[v->NumFree++] = pk;
			v->Error = vc_error_to_ml(rc);
			return FALSE;
		}
		data += n;
		length -= n;
		key_start = FALSE;
		unit_start = FALSE;
	}
	return TRUE;
}

static void send_end_of_stream(struct MLVideo *v)
{
	struct VCPacket *pk = take_packet(v);

	if (!pk)
		return;
	pk->Length = 0;
	pk->Pts = VC_TIME_UNKNOWN;
	pk->Flags = VCPF_EndOfStream;
	if (VC_SendPacket(v->Session, pk) < 0)
		v->FreePackets[v->NumFree++] = pk;
}

/* ---- Funciones comunes ----------------------------------------------------------------------- */

static LONG VID_GetInfo(ML_REG(a0) struct MLPlugInfo *info)
{
	static const char name[] = "videocodecwin";
	static const char desc[] = "Video por hardware (VideoCore; H.265 con rpivid.codec) en una ventana";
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
	info->Priority = ML_PRIORITY_HARDWARE - 10; /* por debajo de videocodec: "auto" sigue eligiendo pantalla propia */
	return ML_OK;
}

static struct MLVideo *VID_OpenTagList(ML_REG(a0) struct TagItem *tags)
{
	LONG *err_ptr = (LONG *)tag_data(tags, MLPA_ErrorPtr, 0);
	struct MLVideo *v;
	LONG err = ML_OK, vcerr = 0;
	struct TagItem st[16] = {{VCA_Codec, VCC_H264},
	                         {VCA_Kind, VCK_Decoder},
	                         {VCA_OutputFormat, VCF_BGRA32},
	                         {VCA_OutputWidth, 0},
	                         {VCA_OutputHeight, 0},
	                         {VCA_KeepAspect, TRUE},
	                         {VCA_SigMask, 0},
	                         {VCA_ErrorPtr, 0}};
	ULONG nt = 8;

	if (tag_data(tags, MLVA_Codec, MLCODEC_NONE) != MLCODEC_H264 && tag_data(tags, MLVA_Codec, MLCODEC_NONE) != MLCODEC_H265)
		err = MLERR_UNSUPPORTED;
	else if (!tag_data(tags, MLVA_Width, 0) || !tag_data(tags, MLVA_Height, 0))
		err = MLERR_BADPARAM;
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
	v->Codec = tag_data(tags, MLVA_Codec, MLCODEC_H264);   /* 0.3.41 */
	v->StreamWidth = tag_data(tags, MLVA_Width, 0);
	v->StreamHeight = tag_data(tags, MLVA_Height, 0);
	v->Fps = tag_data(tags, MLVA_Fps, 60);
	v->LowLatency = tag_data(tags, MLVA_LowLatency, FALSE) ? TRUE : FALSE;
	v->Pacing = tag_data(tags, MLVA_Pacing, FALSE) ? TRUE : FALSE;
	v->Depth = tag_data(tags, MLVA_Depth, 16);
	clock_open(v);

	err = window_open(v, (const char *)tag_data(tags, MLVA_PubScreen, 0));
	if (err == ML_OK)
	{
		v->SigBit = AllocSignal(-1);
		if (v->SigBit < 0)
			err = MLERR_NOMEM;
	}
	if (err == ML_OK)
	{
		st[0].ti_Data = v->Codec == MLCODEC_H265 ? VCC_H265 : VCC_H264;   /* 0.3.41 */
		st[3].ti_Data = v->OutW;
		st[4].ti_Data = v->OutH;
		st[5].ti_Data = v->Scaled ? FALSE : TRUE; /* el tamano ya lleva la proporcion del flujo: el ISP no tiene que ajustarla */
		st[6].ti_Data = 1UL << v->SigBit;
		st[7].ti_Data = (ULONG)&vcerr;
		if (v->LowLatency)
		{
			st[nt].ti_Tag = VCA_Framed;
			st[nt++].ti_Data = TRUE;
			st[nt].ti_Tag = VCA_FrameRateNum;
			st[nt++].ti_Data = v->Fps ? v->Fps : 60;
			st[nt].ti_Tag = VCA_FrameRateDen;
			st[nt++].ti_Data = 1;
		}
		st[nt].ti_Tag = TAG_DONE;
		st[nt].ti_Data = 0;
		v->Session = VC_OpenSessionTagList(st);
		if (!v->Session)
		{
			say("videocodec.library rechaza la sesion (VCERR)", vcerr);
			err = vc_error_to_ml(vcerr ? vcerr : VCERR_NOBACKEND);
		}
	}
	if (err != ML_OK)
	{
		say("no se pudo abrir (MLERR)", err);
		if (v->SigBit >= 0)
			FreeSignal(v->SigBit);
		window_close(v);
		clock_close(v);
		FreeVec(v);
		libs_close();
		if (err_ptr)
			*err_ptr = err;
		return 0;
	}
	say("ventana: imagen pedida al ISP, ancho", (LONG)v->OutW);
	say("ventana: imagen pedida al ISP, alto", (LONG)v->OutH);
	return v;
}

static void VID_Close(ML_REG(a0) struct MLVideo *v)
{
	if (!v)
		return;
	if (v->Ready && v->Session)
		VC_ReleaseFrame(v->Session, v->Ready);
	v->Ready = 0;
	if (v->Session)
		VC_CloseSession(v->Session); /* antes que la ventana: la sesion tiene fotogramas en vuelo */
	vc_status_free(&v->Status);
	vc_overlay_free(&v->Ov);                       /* 0.1.227 */
	vc_overlay_free(&v->Wn);                       /* 0.3.1 */
	if (v->SigBit >= 0)
		FreeSignal(v->SigBit);
	window_close(v);
	clock_close(v);
	FreeVec(v);
	libs_close();
}

static LONG VID_GetAttr(ML_REG(a0) struct MLVideo *v, ML_REG(d0) ULONG attr, ML_REG(a1) ULONG *storage)
{
	if (!v || !storage)
		return MLERR_BADPARAM;
	switch (attr)
	{
	case MLPA_SigUsed:
		*storage = (ULONG)((v->SigBit >= 0 ? 1 : 0) + (v->TPort ? 1 : 0)); /* 0.3.5 (C1): solo lo del plugin; lo que gaste videocodec.library no se cuenta */
		return ML_OK;
	case MLPA_Threading:
		*storage = MLPT_OPENER; /* 0.3.5 (C2) */
		return ML_OK;
	case MLVA_Window:
		*storage = (ULONG)v->Window;
		return ML_OK;
	case MLVA_Screen:
		*storage = (ULONG)v->Window->WScreen;
		return ML_OK;
	case MLVA_SigMask:
		*storage = v->SigBit >= 0 ? 1UL << v->SigBit : 0;
		return ML_OK;
	case MLVA_Pacing:
		*storage = v->Pacing ? 1 : 0;
		return ML_OK;
	default:
		return MLERR_UNSUPPORTED;
	}
}

static LONG VID_SetAttrsTagList(ML_REG(a0) struct MLVideo *v, ML_REG(a1) struct TagItem *tags)
{
	LONG rc = ML_OK;

	if (!v)
		return MLERR_BADPARAM;
	{
		/* 0.4.8 (API 1.34): MLVA_PubScreen tambien aqui: pasa la ventana a esa pantalla publica (window_move); si no se puede, la ventana no se mueve y se devuelve el error */
		const char *ps = (const char *)tag_data(tags, MLVA_PubScreen, 0);

		if (ps && ps[0])
			rc = window_move(v, ps);
	}
	/* 0.1.226 (API 1.22): MLVA_StatusText, el cuadro de estado. Hasta la primera imagen (v->Framed) el interior de la ventana no lo escribe nadie mas */
	{
		/* 0.1.243 (API 1.24): los textos mas largos del cuadro de estado, para fijar su tamano; antes del primer MLVA_StatusText */
		const char *rt = (const char *)tag_data(tags, MLVA_StatusRefText, 0);

		if (rt && rt[0])
			vc_status_setref(&v->Status, rt);
	}
	{
		const char *st = (const char *)tag_data(tags, MLVA_StatusText, 0);

		if (st && st[0] && !v->Framed && v->Window)
			vc_status_draw(&v->Status, v->Window->RPort, v->Window->WScreen->ViewPort.ColorMap, (LONG)v->Window->BorderLeft,
			               (LONG)v->Window->BorderTop, (LONG)v->InnerW, (LONG)v->InnerH, st);
	}
	{
		/* 0.1.227 (API 1.23): MLVA_OverlayText; presente y vacio (o NULL) lo apaga; ausente no cambia nada */
		ULONG ot = tag_data(tags, MLVA_OverlayText, 0xFFFFFFFFUL);

		if (ot != 0xFFFFFFFFUL && v->Window)
		{
			vc_overlay_set(&v->Ov, v->Window->RPort, v->Window->WScreen->ViewPort.ColorMap, (LONG)v->InnerW, (const char *)ot);
			text_keep(v->OvLast, (const char *)ot);   /* 0.4.8 */
		}
	}
	{
		/* 0.3.1 (API 1.29): MLVA_WarnText; presente y vacio (o NULL) lo quita; ausente no cambia nada */
		ULONG wt = tag_data(tags, MLVA_WarnText, 0xFFFFFFFFUL);

		if (wt != 0xFFFFFFFFUL && v->Window)
		{
			v->Wn.Warn = TRUE;                       /* antes del primer vc_overlay_set: elige la pluma */
			vc_overlay_set(&v->Wn, v->Window->RPort, v->Window->WScreen->ViewPort.ColorMap, (LONG)v->InnerW, (const char *)wt);
			text_keep(v->WnLast, (const char *)wt);   /* 0.4.8 */
		}
	}
	/* MLVA_Pacing = FALSE apaga la cola en marcha (si el pulso no llega): lo que esperaba se copia ya */
	if (v->Pacing && tag_data(tags, MLVA_Pacing, TRUE) == FALSE)
	{
		v->Pacing = FALSE;
		if (v->Ready)
		{
			struct VCFrame *f = v->Ready;

			v->Ready = 0;
			present(v, f);
		}
	}
	return rc;
}

/* ---- Funciones de la clase --------------------------------------------------------------------- */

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
		caps->Codec = info.Codec == VCC_H265 ? MLCODEC_H265 : MLCODEC_H264;   /* 0.3.41 */
		caps->Flags = (info.Priority >= 50 ? MLVCF_Hardware : 0); /* sin DirectToScreen: hay una copia */
		caps->MaxWidth = info.MaxWidth;
		caps->MaxHeight = info.MaxHeight;
		caps->MaxFps = info.Codec == VCC_H265 ? 0 : 60; /* H.264: 720p60 y 1080p30 medidos con MLWPlay; 1080p60 no llega; H.265 sin medir */
		rc = ML_OK;
		break;
	}
	libs_close();
	return rc;
}

static LONG VID_Submit(ML_REG(a0) struct MLVideo *v, ML_REG(a1) struct MLVideoUnit *unit)
{
	const struct MLVideoBuffer *b;
	BOOL key;

	if (!v || !unit)
		return MLERR_BADPARAM;
	if (!v->Session)
		return MLERR_BADSTATE;
	pump(v);
	if (v->Error)
		return v->Error;
	if (unit->FrameType == MLVFT_Flush)
	{
		send_end_of_stream(v);
		pump(v);
		return v->Error ? v->Error : ML_OK;
	}
	key = unit->FrameType == MLVFT_Key;
	if (unit->Buffers)
		sub_push(v, ticks(v)); /* 0.1.296: hora de entrada, antes de enviar los trozos */
	for (b = unit->Buffers; b; b = b->Next)
	{
		const UBYTE *data = b->Data;
		ULONG length = b->Length;
		UBYTE fixed[SPS_BUF];

		if (b->Type == MLVBT_SPS && v->LowLatency && v->Codec == MLCODEC_H264)   /* 0.3.41: el reescritor es de H.264 */
		{
			/* sin B-frames: el SPS se reescribe con max_num_reorder_frames 0 para que el decodificador no retenga imagenes */
			ULONG n = vc_sps_patch(data, length, fixed, SPS_BUF, 0);

			if (n)
			{
				data = fixed;
				length = n;
			}
		}
		if (!send_bytes(v, data, length, key, b == unit->Buffers, b->Next == NULL))
			return v->Error ? v->Error : MLERR_TRANSPORT;
		key = FALSE;
	}
	if (unit->Buffers)
		v->Stats.UnitsSubmitted++;
	pump(v);
	return v->Error ? v->Error : ML_OK;
}

static LONG VID_GetStats(ML_REG(a0) struct MLVideo *v, ML_REG(a1) struct MLVideoStats *stats)
{
	ULONG i, size;

	if (!v || !stats || stats->Size < sizeof(ULONG))
		return MLERR_BADPARAM;
	size = stats->Size < sizeof(v->Stats) ? stats->Size : sizeof(v->Stats);
	v->Stats.Size = sizeof(v->Stats);
	for (i = 0; i < size; i++)
		((UBYTE *)stats)[i] = ((UBYTE *)&v->Stats)[i];
	stats->Size = size;
	return ML_OK;
}

/* Service: recoge lo que el decodificador haya terminado y lo muestra al momento. Sin plazos propios: *next_ms = 0. */
static LONG VID_Service(ML_REG(a0) struct MLVideo *v, ML_REG(a1) ULONG *next_ms)
{
	if (!v || !next_ms)
		return MLERR_BADPARAM;
	if (!v->Session)
		return MLERR_BADSTATE;
	pump(v);
	*next_ms = 0;
	return v->Error ? v->Error : ML_OK;
}

static VOID VID_Pulse(ML_REG(a0) struct MLVideo *v)
{
	/* un refresco de pantalla: la imagen que esperaba se copia ahora, recien pasado el refresco, antes de que el barrido llegue a ella */
	if (v && v->Pacing && v->Ready && v->Session)
	{
		struct VCFrame *f = v->Ready;

		v->Ready = 0;
		present(v, f);
	}
}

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
    (APTR)VID_Service,         /* 20 -144 */
    (APTR)VID_Pulse,           /* 21 -150 */
    ML_FUNCS_END,
};
