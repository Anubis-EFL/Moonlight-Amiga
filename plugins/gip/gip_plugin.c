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
 * gip_plugin.c - gip.mlplug: mandos Xbox One / Series y compatibles (protocolo GIP por USB) como plugin de la clase
 * MLMK_Pad (0.1.109; hasta la 0.1.108 MLMK_Input; include/moonlight/input_plugin.h, API 1.13). Que hace y por que: docs/MANDOS_GIP.md.
 *
 * Resumen:
 *   - Busca interfaces USB 255/71/208 con neptune.library, las reclama (psdClaimAppBinding), abre sus pipes de
 *     interrupcion IN y OUT, le manda "Set Device State: Start" nada mas abrir (0.1.104; no espera al Hello) y de nuevo a cada Hello.
 *   - NO crea tareas ni toca hardware (reglas 7 y 12). UNICA EXCEPCION, aceptada por el usuario el 18.11.2026:
 *     Neptune obliga a dar un struct Hook (ABA_ReleaseHook) que su propia tarea llama al desenchufar; el hook solo
 *     pone Gone = 1 (gip_release_hook). Todo lo demas (abortar, liberar, avisar de la baja) lo hace Poll desde la
 *     tarea principal.
 *   - Las lecturas se dejan en marcha con psdSendPipe y se recogen con psdCheckPipe: ninguna llamada bloquea en el
 *     camino caliente. Solo Open (espera al Hello, hasta ~1,5 s) y Close (aborta y espera, con tope de 500 ms por pipe; 0.1.108) bloquean.
 *   - No avisa por senal: pide ser consultado cada 8 ms (MLIA_PollMs). El puerto de mensajes de cada pipe se crea con
 *     PA_IGNORE (sin senal) y pasa a PA_SIGNAL solo en dev_close (0.1.108, docs/MANDOS_GIP.md 10.5).
 *   - La traduccion esta en gip_map.h, probada en el PC.
 *   - 0.3.10: vibracion de los gatillos (posicion 19, API 1.31) y orden de vibracion SIEMPRE con la mascara 0F y los cuatro niveles (docs/MANDOS_GIP.md 13).
 *   - 0.3.9: LED del boton Xbox, SOLO si existe la variable de entorno MLGIPLED (off | 1 a 47): tras el Start se apaga o se fija la
 *     intensidad, y al cerrar el mando se deja encendido (patron 1, intensidad GIPM_LED_RESTORE_LEVEL). Sin la variable no se manda ninguna
 *     orden de LED. docs/MANDOS_GIP.md 12.
 *
 * SIN COMPILAR CON VBCC NI PROBAR EN EL AMIGA (ver CHANGELOG.md). Neptune: el comportamiento de psdCheckPipe (devuelve
 * el pipe si NO esta pendiente) esta leido en neptune.library.c; lo demas se confirma con el mando (MLPad PLUGIN=gip).
 */
#include <exec/types.h>
#include <exec/memory.h>
#include <exec/ports.h>
#include <utility/hooks.h>
#include <proto/exec.h>

#include <moonlight/version.h>
#include <moonlight/plugdef.h>
#include <moonlight/types.h>
#include <moonlight/input_plugin.h>

#include "gip_map.h"
#include "gip_calls.h"

extern struct ExecBase *SysBase;
#include "pltrace.h"   /* 0.1.154: traza de diagnostico (PROGDIR:MLPlugGip.log) */

static struct PltState plt;
static ULONG poll_n;
struct Library *NeptuneBase;
static ULONG open_count;
static int led_pattern = -1; /* 0.3.9: -1 = no tocar el LED; si no, patron y nivel de MLGIPLED (leida en cada Open) */
static int led_level;

const char ml_libname[] = "gip.mlplug";
const char ml_libid[] = ML_VERSTAG("gip.mlplug");

static LONG plug_init(void)
{
	return ML_OK;
}

const struct MLPlugDef ml_plugdef = {plug_init, 0};

/* Los valores de gip_map.h son los de MLIP_*; si alguno no coincide, el array tiene tamano negativo y no compila. */
#define GIP_CHECK(name, cond) typedef char gip_chk_##name[(cond) ? 1 : -1]
GIP_CHECK(a, GIPM_A == MLIP_A);
GIP_CHECK(b, GIPM_B == MLIP_B);
GIP_CHECK(x, GIPM_X == MLIP_X);
GIP_CHECK(y, GIPM_Y == MLIP_Y);
GIP_CHECK(up, GIPM_UP == MLIP_Up);
GIP_CHECK(down, GIPM_DOWN == MLIP_Down);
GIP_CHECK(left, GIPM_LEFT == MLIP_Left);
GIP_CHECK(right, GIPM_RIGHT == MLIP_Right);
GIP_CHECK(start, GIPM_START == MLIP_Start);
GIP_CHECK(back, GIPM_BACK == MLIP_Back);
GIP_CHECK(lsh, GIPM_LSHOULDER == MLIP_LeftShoulder);
GIP_CHECK(rsh, GIPM_RSHOULDER == MLIP_RightShoulder);
GIP_CHECK(lst, GIPM_LSTICK == MLIP_LeftStick);
GIP_CHECK(rst, GIPM_RSTICK == MLIP_RightStick);
GIP_CHECK(gde, GIPM_GUIDE == MLIP_Guide);

#define POLL_MS 8
#define MAXPADS 4          /* mandos a la vez */
#define OPEN_WAIT_MS 1500  /* cuanto espera Open al Hello (el mando lo manda cada 500 ms) */
#define OPEN_STEP_MS 10
#define OPEN_START_EVERY_MS 500 /* Open repite Start si el mando sigue mudo */
#define OPEN_START_MAX 3
#define PEND_MAX (MAXPADS * 3) /* por mando, una llegada, una baja y un estado */
#define RESCAN_MS 1000     /* 0.1.115: cada cuanto busca mandos nuevos Poll (docs/MANDOS.md 3.8) */
#define RESCAN_POLLS (RESCAN_MS / POLL_MS)
#define RUMBLE_REFRESH_MS 2000 /* reenvio de la vibracion antes de que caduque (la orden dura 2,55 s) */
#define RUMBLE_REFRESH_POLLS (RUMBLE_REFRESH_MS / POLL_MS)
/* 0.3.15: el mando 045e:02d1 ya arrancado solo vibra de verdad con un flujo denso de ordenes (Moonlight: una cada ~24 ms; MLPadReplay DENSE 4 vibra y
 * la secuencia dispersa o una orden cada 2 s no). Mientras hay nivel se reenvia la orden cada 8 pasadas de Poll (~24 ms a ~3 ms por pasada, como
 * en Moonlight). Cambiable con SetEnv MLGIPKEEP <pasadas>; 0 la apaga. */
#define RUMBLE_KEEP_MS 20 /* 0.3.16: ahora en ms de reloj (DateStamp, ticks de 20 ms), no en pasadas de Poll: una pasada dura ~3 ms en Moonlight y ~8 ms en las herramientas */
#define START_POLLS (OPEN_START_EVERY_MS / POLL_MS) /* Start de un mando nuevo que sigue mudo, contado en pasadas de Poll */
#define ERR_LIMIT 50       /* errores seguidos de lectura antes de dar el mando por perdido */

/* Diagnostico de un mando abierto (0.1.105, apartado 10.3 de docs/MANDOS_GIP.md): lo que Neptune dice de su interfaz, sus
 * endpoints y su estado al abrir, mas contadores por pipe. Solo se escribe desde Open y Poll. */
struct GipPadDiag
{
	ULONG IfNum, IfAlt;                  /* interfaz y ajuste alterno elegidos */
	ULONG InNum, InMax, InIval;          /* endpoint IN: numero (sin el bit de direccion), wMaxPacketSize, intervalo */
	ULONG OutNum, OutMax, OutIval;
	ULONG Lo, Hi, Ss, Susp, LowP;        /* velocidad y energia del dispositivo, al abrir */
	ULONG Addr, Port, Split;             /* direccion que dice Neptune, puerto del hub, necesita TT */
	ULONG InOk, InErr, OutOk, OutErr;    /* transferencias terminadas por cada pipe */
	LONG InLast, OutLast;                /* ultimo error de cada pipe */
};

/* Un mando reclamado. */
struct GipDev
{
	struct GipPadDiag Dg;
	struct Hook Hook;          /* ABA_ReleaseHook: lo llama la tarea de Neptune; solo pone Gone */
	volatile LONG Gone;        /* se desenchufo (o se perdio): la unica escritura desde otra tarea */
	BOOL Used;                 /* hay mando en esta ranura */
	BOOL Lost;                 /* demasiados errores de lectura: se da de baja (la ligadura sigue y la suelta dev_close) */
	BOOL Dead;                 /* ya se cerro (pipes liberados, baja dada) */
	BOOL Announced;            /* se entrego MLIT_PadArrival(TRUE) */
	APTR Pd, Pab;
	APTR PipeIn, PipeOut;
	struct MsgPort *Port;
	BOOL InPending, OutPending, StartWanted;
	ULONG StartTries; /* Start enviados sin respuesta (maximo OPEN_START_MAX) */
	BOOL LedWanted;   /* 0.3.9: hay que mandar la orden de LED (tras cada Start, solo si hay MLGIPLED) */
	BOOL LedSent;     /* se mando alguna: al cerrar hay que dejar la luz encendida */
	UBYTE RumL, RumR;          /* vibracion pedida, 0 a 100 % (K3c-2); solo la toca la tarea que llama a Poll y Rumble */
	UBYTE RumLT, RumRT;        /* 0.3.10: vibracion de impulso de los gatillos izquierdo y derecho, 0 a 100 % (misma regla) */
	BOOL RumWanted;            /* hay que mandar la orden de vibracion */
	ULONG RumAge;              /* 0.3.16: ticks de 20 ms (ticks_now) de la ultima orden con vibracion activa */
	ULONG RumAlt;              /* alterna 0/1 en los reenvios (MLGIPJIT) */
	ULONG StartAge;   /* pasadas de Poll desde el ultimo Start (0.1.115, mandos que llegan despues de Open) */
	UBYTE Seq;                 /* secuencia de salida */
	ULONG Errors;              /* lecturas fallidas seguidas */
	UBYTE *InBuf, *OutBuf;     /* GIPM_MAX_PACKET bytes cada uno */
	struct GipSlot Slot;
};

/* Contadores de diagnostico (MLIA_Diag, docs/MANDOS_GIP.md apartado 10). Solo se escriben desde Open y Poll. */
struct GipDiag
{
	ULONG Dev, Ff, Gip, Bind, DeadSkip, NoEp, Claim, PipeFail, Open;
	ULONG InOk, InErr, Msg, Cmd, Hello, Start, OutErr, Led;
	LONG LastErr;
};

/* Lo que Neptune cuenta de cada dispositivo visto (solo diagnostico, apartado 10.2 de docs/MANDOS_GIP.md). */
#define DIAG_DEVS 6
struct GipDevInfo
{
	ULONG Vid, Pid, Class, Cfg, NumCfg;   /* Cfg: puntero a la configuracion activa (0 = sin configurar) */
	ULONG NIf, IfClass, IfSub, IfProto;   /* NIf: interfaces de la configuracion activa; If*: las de la primera */
};

struct MLInput
{
	struct GipDiag Diag;
	struct GipDevInfo Info[DIAG_DEVS];
	char HcdName[32], HcdProd[40];  /* controlador USB del primer mando (0.1.105, solo diagnostico) */
	ULONG HcdUnit, HcdVer, HcdCtx;
	char DiagText[1100];       /* texto de MLIA_Diag, armado al pedirlo */
	struct GipDev Dev[MAXPADS];
	ULONG Count;               /* mandos reclamados al abrir (MLIA_PadCount) */
	struct MLInputEvent Pend[PEND_MAX];
	ULONG PendN, PendI;
	BOOL Scanned;
	ULONG RescanAge;           /* pasadas de Poll desde la ultima busqueda de mandos nuevos (0.1.115) */
};

/* ---- Ayudas ------------------------------------------------------------------------------------------ */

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

/* dos.library solo para leer MLGIPLED (mismo metodo que in_calls.h del plugin de teclado: GetVar, LVO -906, y un OpenLibrary de un instante). */
LONG ML_DosGetVar(__reg("a6") struct Library *b, __reg("d1") const char *name, __reg("d2") char *buf, __reg("d3") LONG size,
                  __reg("d4") LONG flags) = "\tjsr\t-906(a6)";

/* Lee MLGIPLED. Valor ausente o que no vale (gip_led_parse) = no se toca el LED. */
static ULONG rum_logn;
static ULONG rum_every = RUMBLE_KEEP_MS; /* 0.3.16: ms entre reenvios mientras hay vibracion; MLGIPKEEP (0 = solo cada 2 s como antes) */
static ULONG rum_jit = 1;                /* 0.3.18: en cada reenvio igual el nivel baja 1 % de forma alterna (MLGIPJIT 0 lo apaga) */
static struct Library *kdos;             /* dos.library abierta mientras el plugin esta abierto, solo para DateStamp */
struct PlDateStamp { LONG Days, Minute, Tick; };
APTR ML_DosDateStamp(__reg("a6") struct Library *b, __reg("d1") struct PlDateStamp *ds) = "\tjsr\t-192(a6)";

/* Reloj en ticks de 20 ms (vuelve a 0 cada dia; las diferencias se toman con ticks_since). */
#define TICKS_DAY (1440UL * 3000UL)
static ULONG ticks_now(void)
{
	struct PlDateStamp ds;

	if (!kdos)
		return 0;
	ML_DosDateStamp(kdos, &ds);
	return ((ULONG)ds.Minute * 3000UL + (ULONG)ds.Tick) % TICKS_DAY;
}

static ULONG ticks_since(ULONG then)
{
	ULONG now = ticks_now();

	return now >= then ? now - then : now + TICKS_DAY - then;
}
static int io_trace; /* 0.3.11: SetEnv MLGIPTRACE 1 -> PROGDIR:MLPlugGip.log lleva lo enviado y recibido (menos los informes de entrada) */

/* Anota en la traza del plugin una linea con los 12 primeros bytes de un paquete (poll_n cuenta unas 8 ms) y la fuerza aunque plt_on este a 0.
 * 0.3.14: las lineas se guardan en memoria (plt_ram, pltrace.h) y se escriben al llenarse el buffer o al cerrar el ultimo flujo (antes cada
 * linea abria y cerraba el fichero: ~60 ms, y el juego iba muy lento). Solo se usa con MLGIPTRACE. */
static void io_log(const char *what, const UBYTE *b, ULONG n)
{
	ULONG w[3], i;
	int old = plt_on;

	if (!io_trace || !b)
		return;
	w[0] = w[1] = w[2] = 0;
	for (i = 0; i < 12 && i < n; i++)
		w[i / 4] |= (ULONG)b[i] << (24 - 8 * (i % 4));
	plt_on = 1;
	plt_io = 1;
	PLT4(what, poll_n, w[0], w[1], w[2]);
	plt_io = 0;
	plt_on = old;
}

static void led_read(void)
{
	struct Library *dos = OpenLibrary((CONST_STRPTR) "dos.library", 36);
	char v[16];
	int p = 0, l = 0;

	led_pattern = -1;
	io_trace = 0;
	if (!dos)
		return;
	v[0] = 0;
	if (ML_DosGetVar(dos, "MLGIPTRACE", v, sizeof(v), 0) >= 0 && v[0] && v[0] != '0')
		io_trace = 1;
	v[0] = 0;
	rum_every = RUMBLE_KEEP_MS;
	rum_jit = 1; /* 0.3.18: por defecto SI (con la 0.3.16 y MLGIPJIT 1, MLPadRumble vibro 3 de 3); SetEnv MLGIPJIT 0 lo apaga */
	v[0] = 0;
	if (ML_DosGetVar(dos, "MLGIPJIT", v, sizeof(v), 0) >= 0 && v[0] == '0')
		rum_jit = 0;
	v[0] = 0;
	if (ML_DosGetVar(dos, "MLGIPKEEP", v, sizeof(v), 0) >= 0 && v[0] >= '0' && v[0] <= '9')
	{
		ULONG k = 0;
		int i;

		for (i = 0; v[i] >= '0' && v[i] <= '9' && k < 100000; i++)
			k = k * 10 + (ULONG)(v[i] - '0');
		rum_every = k;
	}
	v[0] = 0;
	if (ML_DosGetVar(dos, "MLGIPLED", v, sizeof(v), 0) >= 0 && gip_led_parse(v, &p, &l))
	{
		led_pattern = p;
		led_level = l;
	}
	CloseLibrary(dos);
}

static BOOL libs_open(void)
{
	if (open_count == 0)
	{
		NeptuneBase = OpenLibrary((CONST_STRPTR) "neptune.library", 0);
		if (!NeptuneBase)
			return FALSE;
		kdos = OpenLibrary((CONST_STRPTR) "dos.library", 36); /* sin ella solo falla el reenvio rapido */
	}
	open_count++;
	return TRUE;
}

static void libs_close(void)
{
	if (open_count > 0 && --open_count == 0)
	{
		CloseLibrary(NeptuneBase);
		NeptuneBase = 0;
		if (kdos)
			CloseLibrary(kdos);
		kdos = 0;
	}
}

/* Lo llama la tarea de Neptune al desenchufar: SOLO pone Gone (excepcion a la regla 12, docs/MANDOS_GIP.md 2). Registros
 * de un Hook de AmigaOS: a0 = hook, a2 = objeto, a1 = mensaje. */
static ULONG gip_release_hook(__reg("a0") struct Hook *h, __reg("a2") APTR obj, __reg("a1") APTR msg)
{
	((struct GipDev *)h->h_Data)->Gone = 1;
	return 0;
}

/* ---- Cola de sucesos ------------------------------------------------------------------------------- */

static void push_arrival(struct MLInput *in, ULONG idx, BOOL present)
{
	struct MLInputEvent *ev = &in->Pend[in->PendN++];

	ev->Type = MLIT_PadArrival;
	ev->u.Arrival.Index = (UWORD)idx;
	ev->u.Arrival.Present = present ? TRUE : FALSE;
}

static void push_state(struct MLInput *in, ULONG idx, const struct GipPad *p)
{
	struct MLInputEvent *ev = &in->Pend[in->PendN++];

	ev->Type = MLIT_Pad;
	ev->u.Pad.Index = (UWORD)idx;
	ev->u.Pad.Reserved = 0;
	ev->u.Pad.Buttons = p->Buttons;
	ev->u.Pad.LeftTrigger = p->LT;
	ev->u.Pad.RightTrigger = p->RT;
	ev->u.Pad.LeftX = p->LX;
	ev->u.Pad.LeftY = p->LY;
	ev->u.Pad.RightX = p->RX;
	ev->u.Pad.RightY = p->RY;
}

/* ---- Un mando ------------------------------------------------------------------------------------------- */

#define CLOSE_STEP_MS 10   /* dev_close consulta el pipe abortado cada tanto... */
#define CLOSE_TRIES 50     /* ...como mucho esto (500 ms por pipe): no se espera para siempre (docs/MANDOS_GIP.md 10.5) */

/* Aborta un pipe pendiente y espera a que termine, con tope. TRUE si terminado (y recogido); FALSE si no termino a tiempo:
 * entonces NO se debe liberar ni el pipe ni su bufer (el controlador aun puede escribir en el). */
static BOOL pipe_reap(APTR pipe)
{
	ULONG n;

	psdAbortPipe(pipe);
	for (n = 0; n < CLOSE_TRIES; n++)
	{
		if (psdCheckPipe(pipe))
		{
			(void)psdWaitPipe(pipe); /* ya terminado: no bloquea */
			return TRUE;
		}
		psdDelayMS(CLOSE_STEP_MS);
	}
	return FALSE;
}

#define LED_WAIT_TRIES 20 /* 0.3.9: la orden de LED de cierre se espera hasta 200 ms (la transferencia dura unos ms) */

/* 0.3.9: al cerrar, deja la luz encendida (el estado del LED sigue al soltar el mando: comprobado con MLGipRaw). Solo si este plugin
 * la toco (LedSent) y el mando sigue ahi. Una orden; si no termina en 200 ms se sigue con el cierre normal (que la aborta). */
static void led_restore(struct GipDev *d)
{
	ULONG n, t;

	if (!d->LedSent || d->Gone || d->Lost || !d->PipeOut || !d->OutBuf)
		return;
	if (d->OutPending)
	{
		if (!pipe_reap(d->PipeOut))
			return;
		d->OutPending = FALSE;
	}
	n = gip_build_led(d->OutBuf, d->Seq, GIPM_LED_ON, GIPM_LED_RESTORE_LEVEL);
	d->Seq = gip_next_seq(d->Seq);
	d->LedSent = FALSE;
	psdSendPipe(d->PipeOut, d->OutBuf, n);
	d->OutPending = TRUE;
	for (t = 0; t < LED_WAIT_TRIES; t++)
	{
		if (psdCheckPipe(d->PipeOut))
		{
			(void)psdWaitPipe(d->PipeOut);
			d->OutPending = FALSE;
			return;
		}
		psdDelayMS(CLOSE_STEP_MS);
	}
}

/* Cierra un mando: aborta lo pendiente (con tope, ver pipe_reap), libera pipes y puerto, y suelta la ligadura
 * si sigue (si se desenchufo, Neptune ya la libero). 0.1.108: el puerto pasa a PA_SIGNAL SOLO aqui; con PA_IGNORE,
 * psdAbortPipe/psdWaitPipe esperaban una senal que ReplyMsg no da y el cierre (Ctrl-C) se colgaba. */
static void dev_close(struct GipDev *d)
{
	BOOL leak = FALSE;

	if (!d->Used || d->Dead)
		return;
	if (d->Port)
		d->Port->mp_Flags = PA_SIGNAL;
	led_restore(d);
	if (d->InPending && d->PipeIn)
	{
		if (!pipe_reap(d->PipeIn))
			leak = TRUE;
		d->InPending = FALSE;
	}
	if (d->OutPending && d->PipeOut)
	{
		if (!pipe_reap(d->PipeOut))
			leak = TRUE;
		d->OutPending = FALSE;
	}
	if (!leak)
	{
		if (d->PipeIn)
			psdFreePipe(d->PipeIn);
		if (d->PipeOut)
			psdFreePipe(d->PipeOut);
	}
	d->PipeIn = d->PipeOut = 0;
	if (d->Pab && !d->Gone)
		psdReleaseAppBinding(d->Pab); /* llama a nuestro hook: pone Gone */
	d->Pab = 0;
	if (!leak)
	{
		/* con una transferencia sin terminar, el puerto y los bufferes se dejan (fuga pequena a proposito) */
		if (d->Port)
			DeleteMsgPort(d->Port);
		d->Port = 0;
		if (d->InBuf)
			FreeVec(d->InBuf);
		if (d->OutBuf)
			FreeVec(d->OutBuf);
		d->InBuf = d->OutBuf = 0;
	}
	d->Dead = TRUE;
}

static void copy_cstr(char *dst, ULONG max, ULONG src)
{
	const char *s = (const char *)src;
	ULONG n = 0;

	if (s)
		while (*s && n + 1 < max)
			dst[n++] = *s++;
	dst[n] = 0;
}

/* Pide a Neptune un endpoint: numero, tamano maximo e intervalo. Solo diagnostico. */
static void ep_diag(APTR ep, ULONG *num, ULONG *max, ULONG *ival)
{
	struct TagItem t[4];

	t[0].ti_Tag = GN_EA_EndpointNum; t[0].ti_Data = (ULONG)num;
	t[1].ti_Tag = GN_EA_MaxPktSize;  t[1].ti_Data = (ULONG)max;
	t[2].ti_Tag = GN_EA_Interval;    t[2].ti_Data = (ULONG)ival;
	t[3].ti_Tag = TAG_DONE;
	(void)psdGetAttrsA(GN_PGA_ENDPOINT, ep, t);
}

/* Rellena el diagnostico de un mando antes de reclamarlo (se llama con la base de Neptune bloqueada para lectura). El controlador
 * USB solo se pregunta para el primer mando. Ninguna de estas lecturas toca el camino caliente. */
static void pad_diag(struct MLInput *in, struct GipPadDiag *g, APTR pd, APTR pif, APTR epin, APTR epout)
{
	struct TagItem ti[3], td[9], th[6];
	ULONG hw = 0, ctx = 0, unit = 0, ver = 0, nm = 0, pr = 0;

	ti[0].ti_Tag = GN_IFA_InterfaceNum; ti[0].ti_Data = (ULONG)&g->IfNum;
	ti[1].ti_Tag = GN_IFA_AlternateNum; ti[1].ti_Data = (ULONG)&g->IfAlt;
	ti[2].ti_Tag = TAG_DONE;
	(void)psdGetAttrsA(GN_PGA_INTERFACE, pif, ti);
	ep_diag(epin, &g->InNum, &g->InMax, &g->InIval);
	ep_diag(epout, &g->OutNum, &g->OutMax, &g->OutIval);
	td[0].ti_Tag = GN_DA_IsLowspeed;      td[0].ti_Data = (ULONG)&g->Lo;
	td[1].ti_Tag = GN_DA_IsHighspeed;     td[1].ti_Data = (ULONG)&g->Hi;
	td[2].ti_Tag = GN_DA_IsSuperspeed;    td[2].ti_Data = (ULONG)&g->Ss;
	td[3].ti_Tag = GN_DA_IsSuspended;     td[3].ti_Data = (ULONG)&g->Susp;
	td[4].ti_Tag = GN_DA_LowPower;        td[4].ti_Data = (ULONG)&g->LowP;
	td[5].ti_Tag = GN_DA_Address;         td[5].ti_Data = (ULONG)&g->Addr;
	td[6].ti_Tag = GN_DA_AtHubPortNumber; td[6].ti_Data = (ULONG)&g->Port;
	td[7].ti_Tag = GN_DA_NeedsSplitTrans; td[7].ti_Data = (ULONG)&g->Split;
	td[8].ti_Tag = TAG_DONE;
	(void)psdGetAttrsA(GN_PGA_DEVICE, pd, td);
	if (in->Diag.Open == 0)
	{
		struct TagItem tw[2];

		tw[0].ti_Tag = GN_DA_Hardware; tw[0].ti_Data = (ULONG)&hw;
		tw[1].ti_Tag = TAG_DONE;
		(void)psdGetAttrsA(GN_PGA_DEVICE, pd, tw);
		if (hw)
		{
			th[0].ti_Tag = GN_HA_DeviceName;     th[0].ti_Data = (ULONG)&nm;
			th[1].ti_Tag = GN_HA_DeviceUnit;     th[1].ti_Data = (ULONG)&unit;
			th[2].ti_Tag = GN_HA_ProductName;    th[2].ti_Data = (ULONG)&pr;
			th[3].ti_Tag = GN_HA_DriverVersion;  th[3].ti_Data = (ULONG)&ver;
			th[4].ti_Tag = GN_HA_ContextBackend; th[4].ti_Data = (ULONG)&ctx;
			th[5].ti_Tag = TAG_DONE;
			(void)psdGetAttrsA(GN_PGA_HARDWARE, (APTR)hw, th);
			copy_cstr(in->HcdName, sizeof(in->HcdName), nm);
			copy_cstr(in->HcdProd, sizeof(in->HcdProd), pr);
			in->HcdUnit = unit;
			in->HcdVer = ver;
			in->HcdCtx = ctx;
		}
	}
}

static BOOL dev_open(struct MLInput *in, struct GipDev *d, APTR pd, APTR pif)
{
	struct GipDiag *g = &in->Diag;
	struct TagItem tin[3], tout[3], tc[5];
	APTR epin, epout;

	tin[0].ti_Tag = GN_EA_IsIn;         tin[0].ti_Data = TRUE;
	tin[1].ti_Tag = GN_EA_TransferType; tin[1].ti_Data = GN_EP_INTERRUPT;
	tin[2].ti_Tag = TAG_DONE;
	tout[0].ti_Tag = GN_EA_IsIn;         tout[0].ti_Data = FALSE;
	tout[1].ti_Tag = GN_EA_TransferType; tout[1].ti_Data = GN_EP_INTERRUPT;
	tout[2].ti_Tag = TAG_DONE;
	epin = psdFindEndpointA(pif, 0, tin);
	epout = psdFindEndpointA(pif, 0, tout);
	if (!epin || !epout)
	{
		g->NoEp++;
		return FALSE;
	}
	pad_diag(in, &d->Dg, pd, pif, epin, epout);

	d->Hook.h_Entry = (HOOKFUNC)gip_release_hook;
	d->Hook.h_SubEntry = 0;
	d->Hook.h_Data = d;
	d->Gone = 0;
	d->Lost = FALSE;
	tc[0].ti_Tag = GN_ABA_ReleaseHook;  tc[0].ti_Data = (ULONG)&d->Hook;
	tc[1].ti_Tag = GN_ABA_Device;       tc[1].ti_Data = (ULONG)pd;
	tc[2].ti_Tag = GN_ABA_UserData;     tc[2].ti_Data = (ULONG)d;
	tc[3].ti_Tag = GN_ABA_ForceRelease; tc[3].ti_Data = TRUE; /* si otra clase lo tiene (SIN COMPROBAR que haga falta) */
	tc[4].ti_Tag = TAG_DONE;
	d->Pab = psdClaimAppBindingA(tc);
	if (!d->Pab)
	{
		g->Claim++;
		return FALSE;
	}
	d->Pd = pd;
	d->Used = TRUE;

	PLT2("dev_open: antes de CreateMsgPort; pd, pab", pd, d->Pab);
	d->Port = CreateMsgPort();
	d->InBuf = (UBYTE *)AllocVec(GIPM_MAX_PACKET, MEMF_PUBLIC | MEMF_CLEAR);
	d->OutBuf = (UBYTE *)AllocVec(GIPM_MAX_PACKET, MEMF_PUBLIC | MEMF_CLEAR);
	PLT4("dev_open: puerto, InBuf, OutBuf, senal del puerto", d->Port, d->InBuf, d->OutBuf, d->Port ? d->Port->mp_SigBit : 0xFF);
	if (d->Port && d->InBuf && d->OutBuf)
	{
		d->Port->mp_Flags = PA_IGNORE; /* sin senal: los pipes se recogen con psdCheckPipe */
		d->PipeIn = psdAllocPipe(pd, d->Port, epin);
		d->PipeOut = psdAllocPipe(pd, d->Port, epout);
		PLT2("dev_open: pipes entrada, salida", d->PipeIn, d->PipeOut);
		if (d->PipeIn && d->PipeOut)
		{
			/* 0.1.106: GIP manda paquetes cortos (5-18 bytes) y se lee con un bufer de 64; sin esta marca Neptune los da como
			 * UHIOERR_RUNTPACKET (9) y se tiraban (docs/MANDOS_GIP.md, apartado 5). */
			struct TagItem runt[2];

			runt[0].ti_Tag = GN_PPA_AllowRuntPackets;
			runt[0].ti_Data = TRUE;
			runt[1].ti_Tag = TAG_DONE;
			runt[1].ti_Data = 0;
			(void)psdSetAttrsA(GN_PGA_PIPE, d->PipeIn, runt);
			(void)psdSetAttrsA(GN_PGA_PIPE, d->PipeOut, runt);
		}
	}
	if (!d->PipeIn || !d->PipeOut)
	{
		g->PipeFail++;
		dev_close(d);
		d->Used = FALSE;
		d->Dead = FALSE;
		return FALSE;
	}
	gip_slot_init(&d->Slot);
	d->Seq = 1;
	PLT3("dev_open: antes de la primera psdSendPipe(entrada)", d->PipeIn, d->InBuf, GIPM_MAX_PACKET);
	psdSendPipe(d->PipeIn, d->InBuf, GIPM_MAX_PACKET); /* la primera lectura, ya */
	PLT("dev_open: primera psdSendPipe(entrada) hecha");
	d->InPending = TRUE;
	d->StartWanted = TRUE; /* 0.1.104: Start ya; el Hello pudo pasar antes de reclamar (docs/MANDOS_GIP.md 3.2) */
	d->StartTries = 1;
	g->Open++;
	return TRUE;
}

/* Procesa lo recibido en una transferencia. */
static void dev_parse(struct MLInput *in, ULONG idx, struct GipDev *d, ULONG len)
{
	ULONG n = 0;
	struct GipMsg m;

	PLT4("dev_parse: entra; idx, len, PendN, primeros 4 bytes", idx, len, in->PendN,
	     len >= 4 ? (((ULONG)d->InBuf[0] << 24) | ((ULONG)d->InBuf[1] << 16) | ((ULONG)d->InBuf[2] << 8) | d->InBuf[3]) : 0);
	while (n < len && gip_next_msg(d->InBuf + n, len - n, &m))
	{
		ULONG act = gip_slot_msg(&d->Slot, &m);

		PLT4("dev_parse: mensaje; Cmd, Used, accion, PendN", m.Cmd, m.Used, act, in->PendN);

		in->Diag.Msg++;
		in->Diag.Cmd = m.Cmd;
		if (m.Cmd != GIPM_CMD_INPUT)
			io_log("RX msg no-entrada (poll, bytes 0-3, 4-7, 8-11)", d->InBuf + n, m.Used);
		if (m.Cmd == GIPM_CMD_HELLO)
			in->Diag.Hello++;

		n += m.Used;
		if (act & GIPM_ACT_START)
			d->StartWanted = TRUE;
		if (act & GIPM_ACT_ARRIVED)
		{
			d->Announced = TRUE;
			push_arrival(in, idx, TRUE);
		}
		if ((act & GIPM_ACT_STATE) && d->Announced && in->PendN < PEND_MAX)
			push_state(in, idx, &d->Slot.Cur);
	}
	PLT2("dev_parse: sale; consumidos, PendN", n, in->PendN);
}

/* Una vuelta a un mando: recoge lo terminado, procesa, vuelve a poner la lectura y envia lo que haga falta. */
static void dev_scan(struct MLInput *in, ULONG idx)
{
	struct GipDev *d = &in->Dev[idx];
	APTR chk;

	PLT4("dev_scan: entra; idx, Used, Dead, Gone", idx, d->Used, d->Dead, d->Gone);
	PLT4("dev_scan: Lost, Announced, InPending, OutPending", d->Lost, d->Announced, d->InPending, d->OutPending);
	PLT4("dev_scan: Pd, Pab, PipeIn, PipeOut", d->Pd, d->Pab, d->PipeIn, d->PipeOut);
	PLT4("dev_scan: Port, InBuf, OutBuf, NeptuneBase", d->Port, d->InBuf, d->OutBuf, NeptuneBase);
	if (!d->Used || d->Dead)
		return;
	if (d->Gone || d->Lost)
	{
		PLT("dev_scan: Gone o Lost: dev_close");
		dev_close(d);
		if (d->Announced)
			push_arrival(in, idx, FALSE);
		d->Announced = FALSE;
		return;
	}
	chk = 0;
	if (d->OutPending)
	{
		PLT1("dev_scan: antes de psdCheckPipe(salida)", d->PipeOut);
		chk = psdCheckPipe(d->PipeOut);
		PLT1("dev_scan: psdCheckPipe(salida) devuelve", chk);
	}
	if (d->OutPending && chk)
	{
		LONG oerr;

		PLT1("dev_scan: antes de psdWaitPipe(salida)", d->PipeOut);
		oerr = psdWaitPipe(d->PipeOut);
		PLT1("dev_scan: psdWaitPipe(salida) devuelve", oerr);

		if (oerr != 0)
		{
			in->Diag.OutErr++;
			d->Dg.OutErr++;
			d->Dg.OutLast = oerr;
		}
		else
			d->Dg.OutOk++;
		d->OutPending = FALSE;
	}
	chk = 0;
	if (d->InPending)
	{
		PLT1("dev_scan: antes de psdCheckPipe(entrada)", d->PipeIn);
		chk = psdCheckPipe(d->PipeIn);
		PLT1("dev_scan: psdCheckPipe(entrada) devuelve", chk);
	}
	if (d->InPending && chk)
	{
		LONG err;
		ULONG got;

		PLT1("dev_scan: antes de psdWaitPipe(entrada)", d->PipeIn);
		err = psdWaitPipe(d->PipeIn);
		PLT1("dev_scan: psdWaitPipe(entrada) devuelve", err);
		PLT1("dev_scan: antes de psdGetPipeActual", d->PipeIn);
		got = psdGetPipeActual(d->PipeIn);
		PLT1("dev_scan: psdGetPipeActual devuelve", got);
		d->InPending = FALSE;
		if (err == 0 && got > 0)
		{
			d->Errors = 0;
			in->Diag.InOk++;
			d->Dg.InOk++;
			if (got > GIPM_MAX_PACKET)
				got = GIPM_MAX_PACKET;
			PLT2("dev_scan: antes de dev_parse; idx, bytes", idx, got);
			dev_parse(in, idx, d, got);
			PLT2("dev_scan: dev_parse hecho; PendN, Announced", in->PendN, d->Announced);
		}
		else if (err != 0)
		{
			d->Errors++;
			in->Diag.InErr++;
			in->Diag.LastErr = err;
			d->Dg.InErr++;
			d->Dg.InLast = err;
		}
		if (d->Errors >= ERR_LIMIT)
			d->Lost = TRUE; /* perdido: se da de baja en la proxima vuelta */
		else if (!d->Gone)
		{
			PLT3("dev_scan: antes de psdSendPipe(entrada)", d->PipeIn, d->InBuf, GIPM_MAX_PACKET);
			psdSendPipe(d->PipeIn, d->InBuf, GIPM_MAX_PACKET);
			PLT("dev_scan: psdSendPipe(entrada) hecho");
			d->InPending = TRUE;
		}
	}
	if (d->StartWanted && !d->OutPending && !d->Gone && !d->Lost)
	{
		ULONG n = gip_build_start(d->OutBuf, d->Seq);

		d->Seq = gip_next_seq(d->Seq);
		d->StartWanted = FALSE;
		d->LedWanted = (led_pattern >= 0); /* 0.3.9: el PDF manda el LED despues de cada Start */
		in->Diag.Start++;
		io_log("TX Start (poll, bytes 0-3, 4-7, 8-11)", d->OutBuf, n);
		PLT3("dev_scan: antes de psdSendPipe(salida, Start)", d->PipeOut, d->OutBuf, n);
		psdSendPipe(d->PipeOut, d->OutBuf, n);
		PLT("dev_scan: psdSendPipe(salida, Start) hecho");
		d->OutPending = TRUE;
	}
	else if (d->LedWanted && !d->OutPending && !d->Gone && !d->Lost)
	{
		/* 0.3.9: LED del boton Xbox (solo con MLGIPLED). Una orden por Start; no espera al primer informe. */
		ULONG n = gip_build_led(d->OutBuf, d->Seq, (unsigned)led_pattern, (unsigned)led_level);

		d->Seq = gip_next_seq(d->Seq);
		d->LedWanted = FALSE;
		d->LedSent = TRUE;
		in->Diag.Led++;
		io_log("TX LED (poll, bytes 0-3, 4-7, 8-11)", d->OutBuf, n);
		PLT3("dev_scan: antes de psdSendPipe(salida, LED)", d->PipeOut, d->OutBuf, n);
		psdSendPipe(d->PipeOut, d->OutBuf, n);
		PLT("dev_scan: psdSendPipe(salida, LED) hecho");
		d->OutPending = TRUE;
	}
	else if (!d->OutPending && d->Announced && !d->Gone && !d->Lost)
	{
		/* Vibracion: la orden dura 2,55 s, asi que mientras haya nivel se reenvia antes de que caduque. */
		BOOL wasChange = d->RumWanted; /* pedida por la API (cambio de nivel), no por el reenvio */
		BOOL active = (d->RumL || d->RumR || d->RumLT || d->RumRT);

		if (active && !d->RumWanted)
		{
			ULONG keep_ticks = rum_every ? (rum_every + 19) / 20 : 0;

			if (!kdos || !rum_every)
			{
				if (++d->RumAge >= RUMBLE_REFRESH_POLLS) /* sin reloj o con MLGIPKEEP 0: cada 2 s, contados en pasadas como antes */
					d->RumWanted = TRUE;
			}
			else if (ticks_since(d->RumAge) >= keep_ticks)
				d->RumWanted = TRUE;
		}
		if (d->RumWanted)
		{
			UBYTE rl = d->RumL, rr = d->RumR;
			ULONG n;

			if (rum_jit && !wasChange)
			{
				d->RumAlt ^= 1;
				if (d->RumAlt)
				{
					if (rl > 1)
						rl--;
					if (rr > 1)
						rr--;
				}
			}
			n = gip_build_rumble4(d->OutBuf, d->Seq, rl, rr, d->RumLT, d->RumRT); /* 0.3.10: mascara 0F siempre */

			d->Seq = gip_next_seq(d->Seq);
			d->RumWanted = FALSE;
			d->RumAge = (kdos && rum_every) ? ticks_now() : 0;
			if (wasChange || (++rum_logn & 63) == 0) /* 0.3.15: los reenvios iguales solo se anotan 1 de cada 64 */
				io_log("TX Rumble (poll, bytes 0-3, 4-7, 8-11)", d->OutBuf, n);
			PLT3("dev_scan: antes de psdSendPipe(salida, vibracion)", d->PipeOut, d->OutBuf, n);
			psdSendPipe(d->PipeOut, d->OutBuf, n);
			PLT("dev_scan: psdSendPipe(salida, vibracion) hecho");
			d->OutPending = TRUE;
		}
	}
	PLT("dev_scan: sale");
}

/* Pregunta a Neptune por un dispositivo y su primera interfaz (solo para el diagnostico). */
static void diag_devinfo(struct GipDevInfo *di, APTR pd)
{
	struct TagItem t[7], e[1];
	struct TagItem ti[5];
	APTR pif;
	ULONG n = 0;

	t[0].ti_Tag = GN_DA_VendorID;   t[0].ti_Data = (ULONG)&di->Vid;
	t[1].ti_Tag = GN_DA_ProductID;  t[1].ti_Data = (ULONG)&di->Pid;
	t[2].ti_Tag = GN_DA_Class;      t[2].ti_Data = (ULONG)&di->Class;
	t[3].ti_Tag = GN_DA_Config;     t[3].ti_Data = (ULONG)&di->Cfg;
	t[4].ti_Tag = GN_DA_NumConfigs; t[4].ti_Data = (ULONG)&di->NumCfg;
	t[5].ti_Tag = TAG_DONE;
	(void)psdGetAttrsA(GN_PGA_DEVICE, pd, t);
	e[0].ti_Tag = TAG_DONE;
	pif = psdFindInterfaceA(pd, 0, e);
	if (pif)
	{
		ti[0].ti_Tag = GN_IFA_Class;    ti[0].ti_Data = (ULONG)&di->IfClass;
		ti[1].ti_Tag = GN_IFA_SubClass; ti[1].ti_Data = (ULONG)&di->IfSub;
		ti[2].ti_Tag = GN_IFA_Protocol; ti[2].ti_Data = (ULONG)&di->IfProto;
		ti[3].ti_Tag = TAG_DONE;
		(void)psdGetAttrsA(GN_PGA_INTERFACE, pif, ti);
	}
	while (pif && n < 16)
	{
		n++;
		pif = psdFindInterfaceA(pd, pif, e);
	}
	di->NIf = n;
}

/* ---- Funciones comunes (posiciones 1 a 5) ------------------------------------------------------------------- */

static LONG GIP_GetInfo(ML_REG(a0) struct MLPlugInfo *info)
{
	static const char name[] = "gip";
	static const char desc[] = "Mandos Xbox One/Series y compatibles (GIP por USB, via Neptune)";
	ULONG i;

	if (!info || info->Size < sizeof(struct MLPlugInfo))
		return MLERR_BADPARAM;
	info->Magic = ML_PLUG_MAGIC;
	info->ApiMajor = ML_API_MAJOR;
	info->ApiMinor = ML_API_MINOR;
	info->Kind = MLMK_Pad; /* 0.1.109: clase propia, no compite con intuition (docs/MANDOS.md 3.7) */
	for (i = 0; i < sizeof(info->Name); i++)
		info->Name[i] = 0;
	for (i = 0; i + 1 < sizeof(info->Name) && name[i]; i++)
		info->Name[i] = (UBYTE)name[i];
	for (i = 0; i < sizeof(info->Description); i++)
		info->Description[i] = 0;
	for (i = 0; i + 1 < sizeof(info->Description) && desc[i]; i++)
		info->Description[i] = (UBYTE)desc[i];
	info->Priority = ML_PRIORITY_SOFTWARE;
	return ML_OK;
}

/* Una ranura libre para un mando nuevo: sin usar, o ya cerrada del todo (sin pipes ni bufferes que aun pudieran estar en uso). -1 si no hay. */
static LONG free_slot(const struct MLInput *in)
{
	ULONG i;

	for (i = 0; i < MAXPADS; i++)
	{
		const struct GipDev *d = &in->Dev[i];

		if (!d->Used)
			return (LONG)i;
		if (d->Dead && !d->Port && !d->InBuf && !d->OutBuf && !d->PipeIn && !d->PipeOut)
			return (LONG)i;
	}
	return -1;
}

static void slot_clear(struct GipDev *d)
{
	UBYTE *b = (UBYTE *)d;
	ULONG n;

	for (n = 0; n < sizeof(*d); n++)
		b[n] = 0;
}

/*
 * Busca interfaces GIP sin dueno y reclama cada una en una ranura libre. Devuelve cuantas ha reclamado. SIN esperas: el mando se anuncia
 * (MLIT_PadArrival) cuando conteste, por dev_scan. La llaman Open (first = TRUE; ademas apunta el diagnostico por dispositivo) y, desde
 * la 0.1.115, Poll cada RESCAN_MS (first = FALSE) para los mandos que se enchufan despues (docs/MANDOS.md 3.8). No hay E/S USB nueva aqui.
 */
static ULONG attach_new(struct MLInput *in, BOOL first)
{
	APTR pd = 0;
	ULONG added = 0;

	psdLockReadPBase();
	while ((pd = psdGetNextDevice(pd)) != 0)
	{
		struct TagItem tif[4];
		struct TagItem tda[3];
		APTR pif;
		ULONG has_app = 0, dead = 0;
		LONG slot = free_slot(in);

		if (slot < 0)
			break;
		tif[0].ti_Tag = GN_IFA_Class;    tif[0].ti_Data = 0xFF;
		tif[1].ti_Tag = GN_IFA_SubClass; tif[1].ti_Data = 0x47; /* GIP */
		tif[2].ti_Tag = GN_IFA_Protocol; tif[2].ti_Data = 0xD0;
		tif[3].ti_Tag = TAG_DONE;
		if (first)
		{
			if (in->Diag.Dev < DIAG_DEVS)
				diag_devinfo(&in->Info[in->Diag.Dev], pd);
			in->Diag.Dev++;
			{
				struct TagItem tff[2];

				tff[0].ti_Tag = GN_IFA_Class; tff[0].ti_Data = 0xFF;
				tff[1].ti_Tag = TAG_DONE;
				if (psdFindInterfaceA(pd, 0, tff))
					in->Diag.Ff++;
			}
		}
		pif = psdFindInterfaceA(pd, 0, tif);
		if (!pif)
			continue;
		if (first)
			in->Diag.Gip++;
		tda[0].ti_Tag = GN_DA_HasAppBinding; tda[0].ti_Data = (ULONG)&has_app;
		tda[1].ti_Tag = GN_DA_IsDead;        tda[1].ti_Data = (ULONG)&dead;
		tda[2].ti_Tag = TAG_DONE;
		(void)psdGetAttrsA(GN_PGA_DEVICE, pd, tda);
		if (has_app || dead)
		{
			if (first)
			{
				if (has_app)
					in->Diag.Bind++;
				else
					in->Diag.DeadSkip++;
			}
			continue;
		}
		slot_clear(&in->Dev[slot]);
		if (dev_open(in, &in->Dev[slot], pd, pif))
			added++;
	}
	psdUnlockPBase();
	return added;
}

/*
 * OpenTagList: abre neptune.library, busca y reclama interfaces GIP y espera (hasta OPEN_WAIT_MS) a que cada mando
 * conteste con informes. MLIA_PadCount = mandos reclamados. Etiquetas: solo MLPA_ErrorPtr (MLIA_SigTask/SigMask se
 * aceptan y se ignoran).
 */
static struct MLInput *GIP_OpenTagList(ML_REG(a0) struct TagItem *tags)
{
	LONG *err_ptr = (LONG *)tag_data(tags, MLPA_ErrorPtr, 0);
	struct MLInput *in;
	ULONG i, waited;
	BOOL all;

	if (open_count == 0)
	{
		led_read();            /* 0.3.13: MLGIPTRACE se lee ANTES de abrir la traza (sin -DML_PLTRACE la traza solo se abre si se pide) */
		plt_force = io_trace;
		plt_start(&plt, "gip", "PROGDIR:MLPlugGip.log", "T:MLPlugGip.log");
	}
	plt_on = 1;
	plt_task(&plt, "OpenTagList");
	PLT4("OpenTagList: tamanos MLInput, MLInputEvent, GipDev; abiertas", sizeof(struct MLInput), sizeof(struct MLInputEvent), sizeof(struct GipDev), open_count);
	plt_on = 0;   /* 0.1.155: Open calla (cada linea cuesta ~60 ms); solo se cuenta el final */
	if (!libs_open())
	{
		if (err_ptr)
			*err_ptr = MLERR_NODEVICE;
		return 0;
	}
	PLT4("OpenTagList: neptune.library base, version, revision, nodo tipo", NeptuneBase, NeptuneBase->lib_Version, NeptuneBase->lib_Revision, NeptuneBase->lib_Node.ln_Type);
	in = (struct MLInput *)AllocVec(sizeof(struct MLInput), MEMF_PUBLIC | MEMF_CLEAR);
	PLT1("OpenTagList: AllocVec del flujo da", in);
	if (!in)
	{
		libs_close();
		if (err_ptr)
			*err_ptr = MLERR_NOMEM;
		return 0;
	}

	led_read();
	PLT1("OpenTagList: MLGIPLED, patron (-1 = no tocar)", (ULONG)led_pattern);
	PLT("OpenTagList: antes de attach_new");
	in->Count = attach_new(in, TRUE);
	PLT1("OpenTagList: attach_new hecho; mandos", in->Count);

	/* Espera a que cada mando responda al Hello (un mando que ya estuviera activo manda informes enseguida). */
	for (waited = 0; waited < OPEN_WAIT_MS; waited += OPEN_STEP_MS)
	{
		all = TRUE;
		for (i = 0; i < in->Count; i++)
		{
			dev_scan(in, i);
			if (!in->Dev[i].Announced && !in->Dev[i].Dead)
			{
				all = FALSE;
				if (waited > 0 && (waited % OPEN_START_EVERY_MS) == 0 && in->Dev[i].StartTries < OPEN_START_MAX)
				{
					in->Dev[i].StartTries++;
					in->Dev[i].StartWanted = TRUE;
				}
			}
		}
		if (all)
			break;
		psdDelayMS(OPEN_STEP_MS);
	}
	/* 0.1.154: el estado de cada ranura al terminar Open, para compararlo con el de Poll. */
	plt_on = 1;
	for (i = 0; i < MAXPADS; i++)
	{
		const struct GipDev *d = &in->Dev[i];

		if (d->Used)
		{
			PLT4("OpenTagList: fin; ranura, Dead|Announced, InPending|OutPending, Gone|Lost", i, (d->Dead << 8) | d->Announced, (d->InPending << 8) | d->OutPending, (d->Gone << 8) | d->Lost);
			PLT4("OpenTagList: fin; Pd, Port, PipeIn, PipeOut", d->Pd, d->Port, d->PipeIn, d->PipeOut);
		}
	}
	PLT2("OpenTagList: fin; flujo, mandos", in, in->Count);
	plt_on = 0;
	return in;
}

static void GIP_Close(ML_REG(a0) struct MLInput *in)
{
	ULONG i;

	if (!in)
		return;
	for (i = 0; i < MAXPADS; i++)
		dev_close(&in->Dev[i]);
	if (open_count == 1)
		plt_flush(&plt); /* 0.3.14: la traza de paquetes (MLGIPTRACE) esta en memoria; se escribe al cerrar el ultimo flujo */
	FreeVec(in);
	libs_close();
}

/* Anade texto / un numero (con signo) al buffer de diagnostico. Sin libc: solo lo que hace falta. */
static ULONG dg_str(char *b, ULONG n, ULONG max, const char *s)
{
	while (*s && n + 1 < max)
		b[n++] = *s++;
	b[n] = 0;
	return n;
}

static ULONG dg_num(char *b, ULONG n, ULONG max, const char *key, LONG v)
{
	char t[12];
	ULONG u, k = 0;

	n = dg_str(b, n, max, key);
	if (v < 0)
	{
		n = dg_str(b, n, max, "-");
		u = (ULONG)(-v);
	}
	else
		u = (ULONG)v;
	do
	{
		t[k++] = (char)('0' + (u % 10));
		u /= 10;
	} while (u && k < sizeof(t));
	while (k && n + 1 < max)
		b[n++] = t[--k];
	b[n] = 0;
	return dg_str(b, n, max, " ");
}

static ULONG dg_hex(char *b, ULONG n, ULONG max, ULONG v, ULONG digits)
{
	while (digits && n + 1 < max)
	{
		ULONG nib = (v >> ((digits - 1) * 4)) & 0xF;

		b[n++] = (char)(nib < 10 ? '0' + nib : 'a' + nib - 10);
		digits--;
	}
	b[n] = 0;
	return n;
}

static void diag_build(struct MLInput *in)
{
	const struct GipDiag *g = &in->Diag;
	char *b = in->DiagText;
	ULONG n = 0, m = sizeof(in->DiagText);

	b[0] = 0;
	n = dg_num(b, n, m, "dev=", g->Dev);
	n = dg_num(b, n, m, "ff=", g->Ff);
	n = dg_num(b, n, m, "gip=", g->Gip);
	n = dg_num(b, n, m, "bind=", g->Bind);
	n = dg_num(b, n, m, "dead=", g->DeadSkip);
	n = dg_num(b, n, m, "ep=", g->NoEp);
	n = dg_num(b, n, m, "claim=", g->Claim);
	n = dg_num(b, n, m, "pipe=", g->PipeFail);
	n = dg_num(b, n, m, "open=", g->Open);
	n = dg_num(b, n, m, "in=", g->InOk);
	n = dg_num(b, n, m, "inerr=", g->InErr);
	n = dg_num(b, n, m, "err=", g->LastErr);
	n = dg_num(b, n, m, "msg=", g->Msg);
	n = dg_num(b, n, m, "cmd=", g->Cmd);
	n = dg_num(b, n, m, "hello=", g->Hello);
	n = dg_num(b, n, m, "start=", g->Start);
	n = dg_num(b, n, m, "outerr=", g->OutErr);
	n = dg_num(b, n, m, "led=", g->Led);
	{
		ULONG i, k = g->Dev < DIAG_DEVS ? g->Dev : DIAG_DEVS;

		for (i = 0; i < k; i++)
		{
			const struct GipDevInfo *d = &in->Info[i];

			n = dg_str(b, n, m, "| ");
			n = dg_hex(b, n, m, d->Vid, 4);
			n = dg_str(b, n, m, ":");
			n = dg_hex(b, n, m, d->Pid, 4);
			n = dg_str(b, n, m, " cl=");
			n = dg_hex(b, n, m, d->Class, 2);
			n = dg_num(b, n, m, " cfg=", d->Cfg ? 1 : 0);
			n = dg_num(b, n, m, "ncfg=", d->NumCfg);
			n = dg_num(b, n, m, "nif=", d->NIf);
			n = dg_str(b, n, m, "if0=");
			n = dg_hex(b, n, m, d->IfClass, 2);
			n = dg_str(b, n, m, "/");
			n = dg_hex(b, n, m, d->IfSub, 2);
			n = dg_str(b, n, m, "/");
			n = dg_hex(b, n, m, d->IfProto, 2);
			n = dg_str(b, n, m, " ");
		}
	}
	/* 0.1.105: controlador USB y, por cada mando abierto, interfaz, endpoints, velocidad y errores por pipe (apartado 10.3) */
	if (g->Open)
	{
		ULONG i;

		n = dg_str(b, n, m, "| hcd: ");
		n = dg_str(b, n, m, in->HcdName);
		n = dg_num(b, n, m, " unit=", in->HcdUnit);
		n = dg_num(b, n, m, "ver=", in->HcdVer);
		n = dg_num(b, n, m, "ctx=", in->HcdCtx);
		n = dg_str(b, n, m, "prod=");
		n = dg_str(b, n, m, in->HcdProd);
		n = dg_str(b, n, m, " ");
		for (i = 0; i < in->Count && i < MAXPADS; i++)
		{
			const struct GipPadDiag *p = &in->Dev[i].Dg;

			n = dg_num(b, n, m, "| pad", (LONG)i);
			n = dg_num(b, n, m, ": if=", p->IfNum);
			n = dg_num(b, n, m, "alt=", p->IfAlt);
			n = dg_num(b, n, m, "inep=", p->InNum);
			n = dg_num(b, n, m, "inmax=", p->InMax);
			n = dg_num(b, n, m, "iniv=", p->InIval);
			n = dg_num(b, n, m, "outep=", p->OutNum);
			n = dg_num(b, n, m, "outmax=", p->OutMax);
			n = dg_num(b, n, m, "outiv=", p->OutIval);
			n = dg_num(b, n, m, "spd=", p->Ss ? 4 : p->Hi ? 3 : p->Lo ? 1 : 2); /* 1 baja, 2 completa, 3 alta, 4 super */
			n = dg_num(b, n, m, "addr=", p->Addr);
			n = dg_num(b, n, m, "port=", p->Port);
			n = dg_num(b, n, m, "split=", p->Split);
			n = dg_num(b, n, m, "susp=", p->Susp);
			n = dg_num(b, n, m, "lp=", p->LowP);
			n = dg_num(b, n, m, "inok=", p->InOk);
			n = dg_num(b, n, m, "inerr=", p->InErr);
			n = dg_num(b, n, m, "inlast=", p->InLast);
			n = dg_num(b, n, m, "outok=", p->OutOk);
			n = dg_num(b, n, m, "outerr=", p->OutErr);
			n = dg_num(b, n, m, "outlast=", p->OutLast);
		}
	}
}

static LONG GIP_GetAttr(ML_REG(a0) struct MLInput *in, ML_REG(d0) ULONG attr, ML_REG(a1) ULONG *storage)
{
	if (!in || !storage)
		return MLERR_BADPARAM;
	if (attr == MLPA_SigUsed)
	{
		/* 0.3.5 (C1): UNA POR MANDO ABIERTO (CreateMsgPort en dev_open), no una por plugin; cambia si se conecta o desconecta uno. Solo lo del plugin: lo que gaste Neptune no se cuenta. */
		ULONG i, n = 0;

		for (i = 0; i < MAXPADS; i++)
			if (in->Dev[i].Port)
				n++;
		*storage = n;
		return ML_OK;
	}
	if (attr == MLPA_Threading)
	{
		*storage = MLPT_OPENER; /* 0.3.5 (C2): guarda algo ligado a la tarea que hizo Open; solo se llama desde ella */
		return ML_OK;
	}
	if (attr == MLIA_PadCount)
	{
		*storage = in->Count;
		return ML_OK;
	}
	if (attr == MLIA_PollMs)
	{
		*storage = POLL_MS;
		return ML_OK;
	}
	if (attr == MLIA_Diag)
	{
		diag_build(in);
		*storage = (ULONG)in->DiagText;
		return ML_OK;
	}
	return MLERR_UNSUPPORTED;
}

static LONG GIP_SetAttrsTagList(ML_REG(a0) struct MLInput *in, ML_REG(a1) struct TagItem *tags)
{
	if (!in)
		return MLERR_BADPARAM;
	return MLERR_UNSUPPORTED;
}

/* ---- Funciones de la clase ------------------------------------------------------------------------------------ */

/* 17. Poll: un suceso. Con la cola vacia lee todos los mandos una vez (igual que lowlevel.mlplug). */
static LONG GIP_Poll(ML_REG(a0) struct MLInput *in, ML_REG(a1) struct MLInputEvent *ev)
{
	poll_n++;
	plt_on = (poll_n <= 8 || (poll_n % 500) == 0);
	PLT4("Poll: entra; numero, flujo, suceso, PendI", poll_n, in, ev, in ? in->PendI : 0);
	if (poll_n <= 3)
		plt_task(&plt, "Poll");
	if (!in || !ev)
		return 0;
	PLT4("Poll: PendN, Scanned, RescanAge, Count", in->PendN, in->Scanned, in->RescanAge, in->Count);
	if (in->PendI >= in->PendN)
	{
		ULONG i;

		in->PendN = in->PendI = 0;
		if (in->Scanned)
		{
			in->Scanned = FALSE;
			PLT("Poll: cola vaciada y ya leida: devuelve 0");
			return 0;
		}
		for (i = 0; i < MAXPADS; i++)
		{
			struct GipDev *d = &in->Dev[i];

			/* Un mando que llego despues de Open y sigue mudo: Start cada OPEN_START_EVERY_MS, hasta OPEN_START_MAX (en pasadas de Poll). */
			if (d->Used && !d->Dead && !d->Announced && !d->StartWanted && !d->OutPending && d->StartTries < OPEN_START_MAX &&
			    ++d->StartAge >= START_POLLS)
			{
				d->StartAge = 0;
				d->StartTries++;
				d->StartWanted = TRUE;
			}
			PLT1("Poll: antes de dev_scan; idx", i);
			dev_scan(in, i);
			PLT1("Poll: dev_scan hecho; idx", i);
		}
		/* Mandos que se enchufan despues: una busqueda por segundo, solo si queda ranura libre (docs/MANDOS.md 3.8). */
		if (++in->RescanAge >= RESCAN_POLLS)
		{
			in->RescanAge = 0;
			PLT("Poll: busqueda de mandos nuevos: antes de free_slot");
			if (free_slot(in) >= 0)
			{
				PLT("Poll: antes de attach_new");
				(void)attach_new(in, FALSE);
				PLT("Poll: attach_new hecho");
			}
		}
		PLT1("Poll: pasada hecha; PendN", in->PendN);
		if (in->PendN == 0)
		{
			PLT("Poll: nada que entregar: devuelve 0");
			return 0;
		}
		in->Scanned = TRUE;
	}
	PLT2("Poll: entrega un suceso; PendI, tipo", in->PendI, in->Pend[in->PendI].Type);
	*ev = in->Pend[in->PendI++];
	PLT("Poll: suceso copiado: devuelve 1");
	return 1;
}

/*
 * 18. Rumble (K3c-2, docs/MANDOS_GIP.md apartado 7). Solo guarda el nivel pedido (0 a 65535 -> 0 a 100 %); la orden la manda dev_scan desde Poll,
 * en la misma tarea, sin esperar. Si el mando aun no ha dado informe o ya no esta, MLERR_NODEVICE (el nucleo puede pedir vibracion de mandos
 * que no estan).
 */
static LONG GIP_Rumble(ML_REG(a0) struct MLInput *in, ML_REG(d0) ULONG pad, ML_REG(d1) ULONG low, ML_REG(d2) ULONG high)
{
	struct GipDev *d;
	UBYTE l, r;

	if (!in || pad >= MAXPADS)
		return MLERR_BADPARAM;
	d = &in->Dev[pad];
	if (!d->Used || d->Dead || d->Gone || d->Lost || !d->Announced)
		return MLERR_NODEVICE;
	l = gip_rumble_pct(low);
	r = gip_rumble_pct(high);
	if (l == d->RumL && r == d->RumR)
		return ML_OK;
	if (io_trace)
	{
		int old = plt_on;

		plt_on = 1;
		plt_io = 1;
		PLT4("API Rumble cambia (poll, pad, grande %, pequeno %)", poll_n, pad, l, r);
		plt_io = 0;
		plt_on = old;
	}
	d->RumL = l;
	d->RumR = r;
	d->RumWanted = TRUE;
	return ML_OK;
}

/*
 * 19. RumbleTriggers (API 1.31, opcional; docs/MANDOS_GIP.md apartado 13). Guarda el nivel de los motores de impulso de los gatillos (0 a 65535 ->
 * 0 a 100 %) y avisa para que dev_scan mande la orden con los cuatro niveles. Mismas reglas que GIP_Rumble. Un mando sin motores de gatillo
 * simplemente ignora esos niveles: la orden lleva la mascara 0F, como la de xone.
 */
static LONG GIP_RumbleTriggers(ML_REG(a0) struct MLInput *in, ML_REG(d0) ULONG pad, ML_REG(d1) ULONG left, ML_REG(d2) ULONG right)
{
	struct GipDev *d;
	UBYTE l, r;

	if (!in || pad >= MAXPADS)
		return MLERR_BADPARAM;
	d = &in->Dev[pad];
	if (!d->Used || d->Dead || d->Gone || d->Lost || !d->Announced)
		return MLERR_NODEVICE;
	l = gip_rumble_pct(left);
	r = gip_rumble_pct(right);
	if (l == d->RumLT && r == d->RumRT)
		return ML_OK;
	d->RumLT = l;
	d->RumRT = r;
	d->RumWanted = TRUE;
	return ML_OK;
}

const APTR ml_functable[] = {
    ML_CORE_FUNCS,
    (APTR)GIP_GetInfo,         /* 1  -30  */
    (APTR)GIP_OpenTagList,     /* 2  -36  */
    (APTR)GIP_Close,           /* 3  -42  */
    (APTR)GIP_GetAttr,         /* 4  -48  */
    (APTR)GIP_SetAttrsTagList, /* 5  -54  */
    ML_RESERVED_6_TO_16,       /* 6..16   */
    (APTR)GIP_Poll,            /* 17 -126 */
    (APTR)GIP_Rumble,          /* 18 -132 */
    (APTR)GIP_RumbleTriggers,  /* 19 -138 (0.3.10, API 1.31, opcional) */
    ML_FUNCS_END,
};
