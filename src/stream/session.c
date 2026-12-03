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
 * session.c - una sesion de streaming completa (paso J4; el flujo es el de J2 y J3, sacado de MLStream).
 * Ver session.h, 5 y 8.
 *
 * Todo lo que escribe MLStream en su version 0.1.60 esta aqui, con el mismo orden y los mismos mensajes; lo unico
 * nuevo es que el nombre del programa y la salida de texto vienen en los parametros.
 */
#include <exec/types.h>
#include <exec/semaphores.h>
#include <exec/execbase.h>
#include <exec/lists.h>
#include <exec/nodes.h>
#include <dos/dos.h>
#include <proto/exec.h>
#include <proto/dos.h>

#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "Limelight.h"
#include "Platform.h"
#include "../net/mlhttp.h"
#include "../net/serverinfo.h"
#include "../net/launch.h"
#include "../net/launch_tls.h"
#include "../net/applist_tls.h"
#include "../pair/mlpki.h"

#include <moonlight/types.h>
#include <moonlight/prefs.h>   /* 0.3.41: MLPV_Codec* y MLPV_Log* */
#include <moonlight/version.h>
#include <moonlight/plugin_calls.h>
#include "../plugin.h"
#include "../plat/plat_internal.h"   /* ML_ThreadSetTrace (0.1.141) */
#include "logq.h"
#include "framequeue.h"
#include "audioqueue.h"
#include "inputmap.h"
#include "padmap.h"
#include "tick.h"
#include "load.h"
#include "vsync.h"
#include "cadence.h"
#include <moonlight/hist.h>
#include <moonlight/stat.h>
#include "session.h"
#include "mlloc.h"   /* 0.1.243: los textos del cuadro de estado en el idioma del usuario (locale.library) */

#define INFO_SIZE          16384
#define DEFAULT_HTTPS_PORT 47984
#define MAX_APPS           32  /* aplicaciones que se leen de /applist para buscar por nombre */
#define HOUSEKEEP_MS       100 /* cada cuanto se vuelcan los mensajes del nucleo y se cuenta el tiempo */

static char          InfoBuf[INFO_SIZE];
static ML_Identity   Id;
static ML_TlsSession Tls;
static char          ServerPem[ML_PEM_MAX];
static ML_App        Apps[MAX_APPS];

/* ---- salida de texto: solo la tarea que llama a ML_StreamRun ------------------------------------ */

static const struct ML_StreamParams *P;   /* los parametros de la sesion en marcha */

/* ---- registro en disco (0.1.138): sobrevive a un guru ------------------------------
 * Cada linea se escribe abriendo el fichero, yendo al final, escribiendo y cerrando (como el registro del plugin de
 * video, vc_plugin.c): si el Amiga se cuelga justo despues, el fichero esta al dia. Lo escriben la tarea principal
 * (Say) y los hilos del nucleo (RingPut). 0.1.148: desde la 0.1.148 la linea solo se copia a una cola (logq.c) y la
 * escribe un proceso aparte, para que el hilo que recibe el video no espere a la SD. Si PROGDIR: no admite escritura,
 * se usa T:. Cualquier fallo se ignora: el registro nunca debe romper la sesion.
 */
#define LOG_FILE     "PROGDIR:MLStream.log"
#define LOG_FALLBACK "T:MLStream.log"

static const char            *LogPath;   /* NULL = registro apagado */

static void LogLine(const char *text)
{
	if (LogPath == NULL)
		return;
	ML_LogqPut(LogPath, text);   /* 0.1.148: copia a una cola; escribe un proceso aparte (logq.c) */
}

/*
 * 0.1.332 (TEMPORAL, SOLO DIAGNOSTICO): cuantas senales de tarea le quedan a la tarea principal en cada paso de la sesion.
 * Motivo: con Miami desde el GUI, videocodec.library falla con -9 en el primer VC_SendPacket porque la tarea principal no tiene ninguna senal libre (0.1.331,
 * MLPlug.log: "senales libres de la tarea (0)"); sin el plugin de mandos funciona. Cada plugin y biblioteca gasta bits de ESA tarea (hay 16 para todos) y
 * hace falta saber cuanto gasta cada pieza para decidir una politica de senales (25.11.2026).
 * Solo si existe la variable de entorno MLPLUGDEBUG (la misma que activa MLPlug.log): reserva todas las senales libres y las devuelve al momento; no escribe en
 * pantalla, solo en el registro (MLStream.log). Sin la variable no hace nada: ningun camino cambia (tampoco con Roadshow).
 * Revertir: quitar SigProbeOn, SigProbeInit, SigProbe y las lineas SigProbe(...) / SigProbeInit() de StreamRun.
 */
static int SigProbeOn;

static void SigProbeInit(void)
{
	char v[8];

	SigProbeOn = GetVar((CONST_STRPTR)"MLPLUGDEBUG", (STRPTR)v, (LONG)sizeof(v), 0) >= 0 ? 1 : 0;
}

static void SigProbe(const char *where)
{
	BYTE bits[32];
	int n = 0, i;
	char line[160];
	long k;
	static const char pre[] = "  senales libres de la tarea principal ";
	static const char sep[] = ": ";

	ML_SockMark(where);                            /* 0.2.3 (TEMPORAL): la marca tambien en MLSplit.log (solo SplitMode), junto a las lineas del contador de la capa */
	if (!SigProbeOn)
		return;
	while (n < 32) {
		BYTE b = AllocSignal(-1);

		if (b < 0)
			break;
		bits[n++] = b;
	}
	for (i = 0; i < n; i++)
		FreeSignal(bits[i]);
	/* armado a mano: aqui no se usa snprintf (solo vsnprintf, como en el resto del programa) */
	k = 0;
	for (i = 0; pre[i] != 0 && k < 100; i++)
		line[k++] = pre[i];
	for (i = 0; where[i] != 0 && k < 140; i++)
		line[k++] = where[i];
	for (i = 0; sep[i] != 0; i++)
		line[k++] = sep[i];
	if (n >= 10)
		line[k++] = (char)('0' + n / 10);
	line[k++] = (char)('0' + n % 10);
	line[k] = 0;
	LogLine(line);
}

/* 0.1.141: cada hilo del nucleo, al empezar y al terminar, con la direccion de su tarea (ML_ThreadSetTrace). */
static void LogThread(const char *name, const struct Task *task, int started)
{
	char line[96];

	snprintf(line, sizeof(line), "hilo %08lX %s %s", (unsigned long)task, started ? "empieza" : "termina", name);
	LogLine(line);
}

/* Crea el fichero (vacio) y escribe la primera linea. */
static void LogStart(void)
{
	BPTR fh;
	char line[80];

	LogPath = LOG_FILE;
	fh = Open((CONST_STRPTR)LogPath, MODE_NEWFILE);
	if (fh == 0) {
		LogPath = LOG_FALLBACK;
		fh = Open((CONST_STRPTR)LogPath, MODE_NEWFILE);
	}
	if (fh == 0) {
		LogPath = NULL;
		return;
	}
	Close(fh);
	(void)ML_LogqStart(LogPath);   /* 0.1.148: si falla, ML_LogqPut escribe directamente como antes */
	snprintf(line, sizeof(line), "registro nuevo; Moonlight %s; memoria libre %lu", ML_VERSION_STRING,
	         (unsigned long)AvailMem(MEMF_ANY));
	LogLine(line);
}

/* 0.1.148: escribe lo que quede en la cola y para el proceso del registro; antes de cada salida de ML_StreamRun. */
static void LogStop(void)
{
	if (LogPath != NULL && ML_LogqDropped() > 0) {
		char line[80];

		snprintf(line, sizeof(line), "registro: %lu lineas perdidas por cola llena", (unsigned long)ML_LogqDropped());
		LogLine(line);
	}
	ML_LogqStop();
}

/* Una linea para el usuario; el salto final de la cadena de formato se quita (lo pone quien escribe). */
static void SayLog(int log, const char *format, ...)
{
	char line[512]; /* 0.1.85: 256 cortaba la linea L: (0.1.84) */
	va_list ap;
	int n;

	va_start(ap, format);
	vsnprintf(line, sizeof(line), format, ap);
	va_end(ap);
	n = (int)strlen(line);
	while (n > 0 && (line[n - 1] == '\n' || line[n - 1] == '\r'))
		line[--n] = 0;
	if (log)
		LogLine(line);
	P->Say(line, P->SayUser);
}

#define Say(...) SayLog(1, __VA_ARGS__)

/* ---- anillo de mensajes (el nucleo escribe, la tarea principal imprime) ---------------------- */

#define RING_LINES 64
#define LINE_LEN   160

static struct SignalSemaphore RingLock;
static char  Ring[RING_LINES][LINE_LEN];
static ULONG RingHead;          /* siguiente linea que se escribe (crece sin parar) */
static ULONG RingTail;          /* siguiente linea que se imprime */

static void RingPut(const char *text)
{
	if (LogPath != NULL) {
		char logged[LINE_LEN + 16];

		snprintf(logged, sizeof(logged), "nucleo: %s", text);   /* ya en disco, aunque el guru llegue antes de imprimirse */
		LogLine(logged);
	}
	ObtainSemaphore(&RingLock);
	strncpy(Ring[RingHead % RING_LINES], text, LINE_LEN - 1);
	Ring[RingHead % RING_LINES][LINE_LEN - 1] = 0;
	RingHead++;
	if (RingHead - RingTail > RING_LINES)
		RingTail = RingHead - RING_LINES;      /* se perdieron las mas viejas */
	ReleaseSemaphore(&RingLock);
}

static void RingVPut(const char *format, va_list ap)
{
	char line[LINE_LEN];
	int n;

	vsnprintf(line, sizeof(line), format, ap);
	n = (int)strlen(line);
	while (n > 0 && (line[n - 1] == '\n' || line[n - 1] == '\r'))
		line[--n] = 0;                        /* una linea por entrada, sin saltos */
	RingPut(line);
}

static void RingPrintf(const char *format, ...)
{
	va_list ap;

	va_start(ap, format);
	RingVPut(format, ap);
	va_end(ap);
}

/* La tarea principal imprime lo pendiente. */
static void RingFlush(void)
{
	char line[LINE_LEN];

	for (;;) {
		ObtainSemaphore(&RingLock);
		if (RingTail == RingHead) {
			ReleaseSemaphore(&RingLock);
			return;
		}
		strcpy(line, Ring[RingTail % RING_LINES]);
		RingTail++;
		ReleaseSemaphore(&RingLock);
		SayLog(0, "  nucleo: %s", line);          /* ya esta en el registro (RingPut) */
	}
}

/*
 * 0.1.228: el volcado de los mensajes del nucleo a la consola, en porciones. Escribir en la consola tarda ~20 ms por linea (53 lineas = 1081 ms
 * medido en la 0.1.227) y con la tarea principal ocupada en eso no arrancaba el bucle y la primera imagen esperaba (+660 ms). Ahora, tras
 * LiStartConnection, el volcado queda RETENIDO (FlushHold) hasta ver la primera imagen y luego se hace de a una linea por vuelta del bucle,
 * vaciando la cola de video tras cada linea (0.1.227). @max = 0: todo lo pendiente. Se miden las lineas y los ms (FlushLines, FlushMs).
 */
static void DrainQueue(void);
static int FlushHold;                     /* 1 = no volcar todavia (hasta la primera imagen) */
static ULONG FlushLines, FlushMs;

static void RingFlushN(ULONG max)
{
	char line[LINE_LEN];
	ULONG n = 0;

	for (;;) {
		ULONG t;

		if (max != 0 && n >= max)
			return;
		ObtainSemaphore(&RingLock);
		if (RingTail == RingHead) {
			ReleaseSemaphore(&RingLock);
			return;
		}
		strcpy(line, Ring[RingTail % RING_LINES]);
		RingTail++;
		ReleaseSemaphore(&RingLock);
		t = (ULONG)PltGetMillis();
		SayLog(0, "  nucleo: %s", line);          /* ya esta en el registro (RingPut) */
		FlushMs += (ULONG)PltGetMillis() - t;
		FlushLines++;
		n++;
		DrainQueue();
	}
}

/* ---- contadores (los escribe el nucleo, los lee la tarea principal; ULONG alineados) --------- */

static volatile ULONG Frames, IdrFrames, VideoBytes, AudioSamples, AudioBytes;
static volatile ULONG FirstFrameMs;       /* PltGetMillis() del primer fotograma, 0 = ninguno */
static volatile LONG  Terminated, TermCode;
/* 0.3.1: el aviso de conexion. Los callbacks del nucleo (otros hilos) SOLO escriben estas variables; lo muestra la tarea principal. */
static volatile LONG  ConnPoor;           /* connectionStatusUpdate: 1 = CONN_STATUS_POOR, 0 = CONN_STATUS_OKAY */
static volatile LONG  StageFailNo;        /* stageFailed: la etapa que fallo (0 = ninguna) y su codigo */
static volatile LONG  StageFailErr;
static volatile LONG  Stopping;           /* la tarea principal salio del bucle y va a parar el nucleo (ML_STOPBUDGET) */
static volatile ULONG StopSkipped;        /* lineas repetidas del nucleo que no se escribieron en el registro durante la parada */
static int            StopBudgetOn;       /* 0.3.1: ML_STOPBUDGET (SetEnv ML_STOPBUDGET 0 lo apaga: DrainQueue sin presupuesto y la parada escribe todo, como la 0.2.4) */
static ULONG          SessKbps;           /* el bitrate pedido (kbps), para elegir el texto del aviso */
static int            WarnShown;          /* el aviso reversible esta puesto */
static ULONG          WarnSentMs;         /* cuando se cambio por ultima vez (como mucho un cambio por segundo) */
static char           EndText[200];       /* el aviso de fin (lineas con '\n'); vacio = fin normal */

/* ---- audio: plugin y cola (paso K1) ---------------------------------- */

static ML_AudioQueue AQueue;              /* del hilo de audio del nucleo a la tarea principal */
static struct SignalSemaphore AQLock;     /* protege Push y Pop de la cola */
static OPUS_MULTISTREAM_CONFIGURATION AudioCfg; /* copia de lo que dio CbAudioInit (el nucleo reutiliza la suya) */
static volatile int AudioCfgOk;           /* 1 cuando AudioCfg es valida */
static volatile int AudioQueueOn;         /* 1 = el callback copia a la cola (solo con el plugin abierto) */
static struct MLPlugin APlug;             /* el plugin de audio abierto */
static struct MLAudio *Audio;             /* su flujo; NULL = sin audio */
static int             APlugOpen;
static ULONG           AudioPlays, AudioPlayErrs, AudioQDrops; /* solo la tarea principal */
static UBYTE           AudioBuf[ML_AQ_SLOT_BYTES];

/* ---- entrada: plugin (paso K2) ---------------------------------------- */

static struct MLPlugin IPlug;             /* el plugin de entrada abierto */
static struct MLInput *InStream;          /* su flujo de entrada; NULL = sin entrada (no llamarlo Input: choca con dos.library) */
static int             IPlugOpen;
static LONG            InSigBit = -1;     /* senal que Intuition da a la tarea principal al llegar un suceso */
static ULONG           InSigMask;         /* 1 << InSigBit con la entrada abierta; 0 si no */
/* Cuentas (solo la tarea principal): lo que se mando y lo que el nucleo rechazo (LiSend* distinto de 0). */
static ULONG InKeyDown, InKeyUp, InMoves, InButtons, InWheel, InPads, InRejected;
/* ---- mandos: plugin (paso K3a, docs/MANDOS.md) ---------------------------------------------------- */

/* 0.1.115 (docs/MANDOS.md 3.8): varias fuentes de mandos a la vez (lowlevel y gip). Cada una es un plugin abierto con su flujo. */
#define ML_PAD_SRC 4                      /* fuentes a la vez; el numero de fuente cabe en el byte alto del Index que ve padmap.c */
struct PadSrc
{
	struct MLPlugin Plug;                 /* el plugin de mandos abierto */
	struct MLInput *Stream;               /* su flujo; NULL = no abierto */
	int             Open;                 /* PLG_Open hecho (falta PLG_Close) */
};
static struct PadSrc   PadSrcs[ML_PAD_SRC];
static ULONG           PadSrcN;           /* fuentes usadas (0 = sin mandos) */
static LONG            PadSigBit = -1;    /* senal que el plugin puede dar a la tarea principal (un plugin que se consulta por tiempo no la usa) */
static ULONG           PadSigMask;        /* 1 << PadSigBit con los mandos abiertos; 0 si no */
static ULONG           PadPollMs;         /* cada cuantos ms hay que llamar a Poll (MLIA_PollMs); 0 = por senal */
static struct ML_PadMap PadMap;           /* numeros y mascara de mandos (padmap.c) */
static ULONG           PadRejected;       /* LiSend* de mando que el nucleo rechazo */
static ULONG           PadSeen, PadAtLaunch; /* sucesos que dio el plugin; mandos contados antes de /launch */

/* 0.1.81 (L1): vuelta de la tarea principal y latencia de la entrada. Solo la tarea principal los toca. */
static ML_Hist LoopHist;                  /* de que Wait() vuelve a antes de rearmar el temporizador, en ms */
static ULONG   WakeUs;                    /* PltGetMicroseconds() al volver Wait() */
/* 0.1.91 (F1): cuanto mas tarde de lo pedido salta el temporizador. Solo la tarea principal lo toca; se escribe al final. */
static ML_Hist TimerHist;                 /* retraso del aviso del temporizador, en ms */
static ULONG   TimerDeadlineUs;           /* hora limite del temporizador armado (PltGetMicroseconds) */
static int     TimerArmed;                /* 1 = TimerDeadlineUs vale */
static ULONG   TimerSumUs, TimerMaxUs;    /* suma y maximo del retraso, en us */
static ULONG   InLatN, InLatSumUs, InLatMaxUs; /* sucesos mandados, suma y maximo (us) desde WakeUs hasta volver LiSend* */
static LONG  InSumDx, InSumDy;

/* Los valores de Limelight.h que usa inputmap.h: si alguno cambiara, esto no compila (en vez de mandar teclas equivocadas). */
#define ML_STATIC_ASSERT(name, cond) typedef char name[(cond) ? 1 : -1]
ML_STATIC_ASSERT(ml_chk_kdown, ML_IM_KEY_DOWN == KEY_ACTION_DOWN);
ML_STATIC_ASSERT(ml_chk_kup, ML_IM_KEY_UP == KEY_ACTION_UP);
ML_STATIC_ASSERT(ml_chk_mshift, ML_IM_MOD_SHIFT == MODIFIER_SHIFT);
ML_STATIC_ASSERT(ml_chk_mctrl, ML_IM_MOD_CTRL == MODIFIER_CTRL);
ML_STATIC_ASSERT(ml_chk_malt, ML_IM_MOD_ALT == MODIFIER_ALT);
ML_STATIC_ASSERT(ml_chk_mmeta, ML_IM_MOD_META == MODIFIER_META);
ML_STATIC_ASSERT(ml_chk_bpress, ML_IM_BTN_PRESS == BUTTON_ACTION_PRESS);
ML_STATIC_ASSERT(ml_chk_brel, ML_IM_BTN_RELEASE == BUTTON_ACTION_RELEASE);
ML_STATIC_ASSERT(ml_chk_bleft, ML_IM_BTN_LEFT == BUTTON_LEFT);
ML_STATIC_ASSERT(ml_chk_bmid, ML_IM_BTN_MIDDLE == BUTTON_MIDDLE);
ML_STATIC_ASSERT(ml_chk_bright, ML_IM_BTN_RIGHT == BUTTON_RIGHT);
/* Lo mismo para los mandos (padmap.h). */
ML_STATIC_ASSERT(ml_chk_pa, ML_PM_A == A_FLAG);
ML_STATIC_ASSERT(ml_chk_pb, ML_PM_B == B_FLAG);
ML_STATIC_ASSERT(ml_chk_px, ML_PM_X == X_FLAG);
ML_STATIC_ASSERT(ml_chk_py, ML_PM_Y == Y_FLAG);
ML_STATIC_ASSERT(ml_chk_pup, ML_PM_UP == UP_FLAG);
ML_STATIC_ASSERT(ml_chk_pdown, ML_PM_DOWN == DOWN_FLAG);
ML_STATIC_ASSERT(ml_chk_pleft, ML_PM_LEFT == LEFT_FLAG);
ML_STATIC_ASSERT(ml_chk_pright, ML_PM_RIGHT == RIGHT_FLAG);
ML_STATIC_ASSERT(ml_chk_plb, ML_PM_LB == LB_FLAG);
ML_STATIC_ASSERT(ml_chk_prb, ML_PM_RB == RB_FLAG);
ML_STATIC_ASSERT(ml_chk_pplay, ML_PM_PLAY == PLAY_FLAG);
ML_STATIC_ASSERT(ml_chk_pback, ML_PM_BACK == BACK_FLAG);
ML_STATIC_ASSERT(ml_chk_pls, ML_PM_LS_CLK == LS_CLK_FLAG);
ML_STATIC_ASSERT(ml_chk_prs, ML_PM_RS_CLK == RS_CLK_FLAG);
ML_STATIC_ASSERT(ml_chk_pspecial, ML_PM_SPECIAL == SPECIAL_FLAG);
ML_STATIC_ASSERT(ml_chk_pxbox, ML_PM_CTYPE_XBOX == LI_CTYPE_XBOX);

/* ---- video: plugin y cola (paso J3) ------------------------------------------------------------ */

static struct MLPlugin Plug;              /* el plugin de video abierto */
static struct MLVideo *Video;             /* su flujo; NULL = sin video (NOVIDEO) */
static int             PlugOpen;
static ML_FrameQueue   Queue;             /* del hilo del nucleo a la tarea principal */
static struct SignalSemaphore QLock;      /* protege los indices de la cola (ver framequeue.h) */
static struct Task    *MainTask;
static LONG            QSigBit = -1;      /* senal con la que el callback avisa a la tarea principal */

/* Solo la tarea principal escribe estos. */
static ULONG SeenDropped, WaitKey, Submitted, NeedKeys, SkippedDelta;
static LONG  VideoErr;                    /* error del plugin que paro la entrega, 0 = ninguno */
static volatile ULONG QueueDrops;         /* fotogramas tirados por el callback (cola llena, sin memoria) */

/*
 * 0.1.86 (L1g): el arranque. Cada envio al plugin lo mide la tarea principal; los fotogramas
 * tirados por cola llena los anota el callback del nucleo (un solo hilo) en DropEv, indexado por QueueDrops.
 */
#define ARR_EVENTS  12                    /* sucesos que se guardan de cada clase */
#define ARR_SLOW_US 20000UL               /* un envio es lento desde 20 ms */
struct ArrEvent {
	ULONG ms;                             /* PltGetMillis() al empezar el suceso */
	ULONG number;                         /* numero de fotograma */
	ULONG depth;                          /* fotogramas en la cola en ese momento */
	ULONG durUs;                          /* envios lentos: lo que tardo, en us */
	ULONG key;                            /* 1 = fotograma clave */
};
static struct ArrEvent SlowEv[ARR_EVENTS];
static struct ArrEvent DropEv[ARR_EVENTS];
static ULONG SlowN;                       /* envios lentos guardados en SlowEv (hasta ARR_EVENTS) */
static ULONG SubCalls, SubSumUs, SubMaxUs, SubSlow, FirstSubUs;
static ULONG HaveFirstSub;
static ULONG LoopT0Ms;                    /* PltGetMillis() al empezar el bucle de la tarea principal */

/*
 * 0.1.89 (L1j): linea de tiempo del arranque. Todo en PltGetMillis() con el bit 0 puesto (TL_STAMP), asi que 0 = no
 * ocurrio. Se guarda en memoria y se escribe UNA vez al final (nada de escribir en el camino caliente). Los escribe el hilo que
 * llama a cada cosa (el nucleo o la tarea principal); son ULONG alineados.
 */
#define TL_STAMP(ms) ((ULONG)(ms) | 1UL)
static ULONG TlOpenMs;                    /* OpenVideo devolvio: la pantalla esta abierta (y gris) */
static ULONG TlLaunchStartMs, TlLaunchEndMs;
static ULONG TlConnMs;                    /* LiStartConnection devolvio */
static volatile ULONG TlStageStartMs[STAGE_MAX], TlStageDoneMs[STAGE_MAX];
static volatile ULONG TlFirstIdrMs;       /* el callback del nucleo */
static ULONG TlFirstSubMs;                /* el primer envio al plugin termino */
static ULONG TlShownMs;                   /* la tarea principal vio FramesShown > 0 */

/* 0.1.57: tiempos entre fotogramas. ArrHist la escribe solo el callback del nucleo; WaitHist solo la tarea principal. */
static ML_Hist ArrHist;                   /* intervalo entre llegadas de fotogramas, en ms */
static ML_Hist WaitHist;                  /* espera de cada fotograma en la cola (llegada hasta entrega al plugin), en ms */
static ULONG   LastArrivalMs;             /* hora de la llegada anterior; 0 = ninguna */

/* 0.1.84 (L1b). HostLat, RecvUs y NetDropped los escribe el callback del nucleo; RttStat, la tarea principal. */
static ML_Stat HostLat;                   /* latencia del servidor por fotograma, en decimas de ms (0 = sin dato, no se anota) */
static ML_Stat RecvUs;                    /* de llegar el primer paquete a estar completo el fotograma, en us */
static ULONG   NetDropped;                /* fotogramas que faltan entre numeros consecutivos (estimacion) */
static ULONG   LastFrameNo;
static int     HaveFrameNo;
static ML_Stat RttStat;                   /* RTT del nucleo (ENet), en ms, una muestra por segundo */
static ULONG   RttVar;                    /* ultima variacion */

/* ---- callbacks del nucleo --------------------------------------------------------------------- */

static void StatusStepSet(const char *fmt, ...);   /* 0.1.226, mas abajo */
static const char *StatusStageName(int stage);

static void CbStageStarting(int stage)
{
	if (stage > 0 && stage < STAGE_MAX)
		TlStageStartMs[stage] = TL_STAMP(PltGetMillis());      /* L1j */
	RingPrintf("etapa %d (%s): empieza", stage, LiGetStageName(stage));
	if (stage > 0 && stage < STAGE_MAX)
		StatusStepSet(MLLoc_Str(MSG_STATUS_STAGE_FMT), stage, STAGE_MAX - 1, StatusStageName(stage));   /* 0.1.226; 0.1.243: el formato sale del catalogo */
}
static void CbStageComplete(int stage)
{
	if (stage > 0 && stage < STAGE_MAX)
		TlStageDoneMs[stage] = TL_STAMP(PltGetMillis());       /* L1j */
	RingPrintf("etapa %d (%s): lista", stage, LiGetStageName(stage));
}
static void CbStageFailed(int stage, int err)
{
	StageFailNo = stage;                                       /* 0.3.1: solo se anota; lo dice la tarea principal al acabar */
	StageFailErr = err;
	RingPrintf("etapa %d (%s): FALLO, codigo %d", stage, LiGetStageName(stage), err);
}
/* 0.3.1: el nucleo avisa de que la conexion va mal o ha vuelto a ir bien (umbrales del propio nucleo: 30 % en 3 s, 15 % dos veces seguidas, vuelve a 5 %). Solo se anota. */
static void CbConnStatus(int status)
{
	ConnPoor = status == CONN_STATUS_POOR ? 1 : 0;
	RingPrintf("estado de la conexion: %s", status == CONN_STATUS_POOR ? "MALA" : "buena");
}
/*
 * 0.1.152: traza SINCRONA del camino de los mandos (diagnostico del error de software con gip y con lowlevel). Cada linea se escribe en el disco
 * en el momento (ML_LogqWriteNow: Open, Seek, Write, Close), sin la cola del registro, para que la ultima linea que quede diga hasta donde llego
 * el programa antes de romperse. Va a PROGDIR:MLPadTrace.log (T:MLPadTrace.log si no se puede escribir), tope PADTRACE_MAX lineas.
 * Se llama desde la tarea principal y, la de CbRumble, desde un hilo del nucleo: ML_LogqWriteNow las serializa.
 */
#define PADTRACE_FILE     "PROGDIR:MLPadTrace.log"
#define PADTRACE_FALLBACK "T:MLPadTrace.log"
#define PADTRACE_MAX      1500
#define PADTRACE_POLLS    40      /* las primeras llamadas a Poll se trazan antes y despues; luego una de cada PADTRACE_EVERY */
#define PADTRACE_EVERY    64

static const char    *PadTracePath;    /* NULL = traza apagada */
static volatile ULONG PadTraceN;       /* lineas escritas */
static ULONG          PadPollN;        /* llamadas a Poll (solo la tarea principal) */

static void PadTrace(const char *format, ...)
{
	char text[230], line[250];     /* 0.1.155: eran 150/170 y cortaban las lineas largas */
	va_list ap;

	if (PadTracePath == NULL || PadTraceN >= PADTRACE_MAX)
		return;
	PadTraceN++;
	va_start(ap, format);
	vsnprintf(text, sizeof(text), format, ap);
	va_end(ap);
	snprintf(line, sizeof(line), "%lu %s", (unsigned long)PltGetMillis(), text);
	ML_LogqWriteNow(PadTracePath, line);
}

/*
 * 0.1.153: foto de la tabla de saltos del plugin de mandos (posiciones 16 a 18: -120 OpenTagList... -126 Poll, -132 Rumble). Cada posicion
 * es un JMP absoluto (UWORD $4EF9 y la direccion). Se toma al abrir y otra vez antes de los primeros Poll; si cambia, algo la ha
 * sobrescrito entre medias. Solo lee la tabla y la cabecera de la biblioteca (que es valida), nunca el destino del salto.
 */
struct PadSlotShot
{
	ULONG Base, Stream;
	UWORD Op[3];
	ULONG Target[3];
	UWORD Version;
	UWORD OpenCnt;
	UBYTE Type;
	int   Valid;
};
static struct PadSlotShot PadSlotSaved[ML_PAD_SRC];

static void PadSlotSnap(ULONG si, int save)
{
	struct PadSrc *s = &PadSrcs[si];
	struct PadSlotShot now;
	struct Library *lib = s->Plug.Base;
	static const LONG off[3] = { 120, 126, 132 };
	int i, same = 1;

	if (PadTracePath == NULL || lib == NULL)
		return;
	now.Base = (ULONG)lib;
	now.Stream = (ULONG)s->Stream;
	for (i = 0; i < 3; i++) {
		now.Op[i] = *(UWORD *)((UBYTE *)lib - off[i]);
		now.Target[i] = *(ULONG *)((UBYTE *)lib - off[i] + 2);
	}
	now.Version = lib->lib_Version;
	now.OpenCnt = lib->lib_OpenCnt;
	now.Type = lib->lib_Node.ln_Type;
	now.Valid = 1;
	PadTrace("tabla %s fuente %lu: base $%08lx flujo $%08lx tipo %lu ver %lu abierta %lu; -120 $%04x->$%08lx -126 $%04x->$%08lx -132 $%04x->$%08lx",
	         save ? "al abrir" : "antes de Poll", (unsigned long)si, (unsigned long)now.Base, (unsigned long)now.Stream,
	         (unsigned long)now.Type, (unsigned long)now.Version, (unsigned long)now.OpenCnt,
	         (unsigned)now.Op[0], (unsigned long)now.Target[0], (unsigned)now.Op[1], (unsigned long)now.Target[1],
	         (unsigned)now.Op[2], (unsigned long)now.Target[2]);
	if (save) {
		PadSlotSaved[si] = now;
		return;
	}
	if (PadSlotSaved[si].Valid) {
		struct PadSlotShot *o = &PadSlotSaved[si];

		if (o->Base != now.Base || o->Stream != now.Stream || o->Type != now.Type || o->Version != now.Version)
			same = 0;
		for (i = 0; i < 3; i++)
			if (o->Op[i] != now.Op[i] || o->Target[i] != now.Target[i])
				same = 0;
		PadTrace("tabla fuente %lu: %s respecto a la de al abrir", (unsigned long)si, same ? "IGUAL" : "CAMBIADA");
	}
}

/*
 * 0.1.155: la tarea que llama a Poll y su pila, y las direcciones y valores de la fuente tal como los ve la llamada (por @s) y tal
 * como estan en la tabla (directos), en lineas cortas (PadTrace corta a 150 caracteres). Si @s y la tabla no coinciden, o el
 * contenido no es el de al abrir, se ve aqui.
 */
static void PadCallTrace(const char *what, ULONG si, const struct PadSrc *s, const struct MLInputEvent *ev)
{
	struct Task *t = FindTask(NULL);
	ULONG here = 0;

	PadTrace("%s: tarea '%s' $%08lx pila $%08lx-$%08lx, ahora $%08lx", what, t->tc_Node.ln_Name ? t->tc_Node.ln_Name : "?",
	         (unsigned long)t, (unsigned long)t->tc_SPLower, (unsigned long)t->tc_SPUpper, (unsigned long)&here);
	PadTrace("%s: s $%08lx tabla $%08lx suceso $%08lx; tamanos PadSrc %lu MLPlugin %lu MLInputEvent %lu; offset de Stream %lu", what,
	         (unsigned long)s, (unsigned long)&PadSrcs[si], (unsigned long)ev, (unsigned long)sizeof(struct PadSrc),
	         (unsigned long)sizeof(struct MLPlugin), (unsigned long)sizeof(struct MLInputEvent),
	         (unsigned long)((ULONG)&s->Stream - (ULONG)s));
	PadTrace("%s: por s base $%08lx flujo $%08lx; directo base $%08lx flujo $%08lx; al abrir base $%08lx flujo $%08lx", what,
	         (unsigned long)s->Plug.Base, (unsigned long)s->Stream, (unsigned long)PadSrcs[si].Plug.Base,
	         (unsigned long)PadSrcs[si].Stream, (unsigned long)PadSlotSaved[si].Base, (unsigned long)PadSlotSaved[si].Stream);
}

/*
 * 0.1.155: vigilante. Compara la base y el flujo de cada fuente con los de al abrir (PadSlotSaved) y, en cuanto cambian, escribe UNA
 * linea con el sitio (@where) y vuelca la ficha; luego los da por buenos para no repetir. Se llama entre las etapas del arranque y del
 * bucle principal, asi el ultimo sitio sin aviso y el primero con aviso acotan donde se estropea. No escribe nada mientras nada cambie.
 */
static ULONG PadGuardHits;

/*
 * 0.1.156: una fuente. Va en su PROPIA funcion y no dentro del bucle: vbcc (-O1) generaba mal el puntero a la ficha cuando se declaraba
 * dentro del `for` con `struct X *p = &Arr[i];` y el primer uso era un campo con desplazamiento distinto de 0 en una condicion con
 * `continue` (el puntero valia la direccion de ESE campo; visto en MLPadTrace.log de la 0.1.155). Fuera de un bucle sale bien.
 */
static void PadGuardSrc(ULONG si, const char *where)
{
	struct PadSrc *s = &PadSrcs[si];
	struct PadSlotShot *o = &PadSlotSaved[si];
	ULONG nowBase = (ULONG)s->Plug.Base, nowStream = (ULONG)s->Stream;

	if (!o->Valid || (nowBase == o->Base && nowStream == o->Stream))
		return;
	PadGuardHits++;
	PadTrace("GUARDA %s: fuente %lu CAMBIADA: base $%08lx era $%08lx; flujo $%08lx era $%08lx", where, (unsigned long)si,
	         (unsigned long)nowBase, (unsigned long)o->Base, (unsigned long)nowStream, (unsigned long)o->Stream);
	{
		const ULONG *w = (const ULONG *)s;
		ULONG so = ((ULONG)&s->Stream - (ULONG)s) / 4;

		PadTrace("GUARDA: ficha $%08lx; palabras 0-3 $%08lx $%08lx $%08lx $%08lx", (unsigned long)s, (unsigned long)w[0],
		         (unsigned long)w[1], (unsigned long)w[2], (unsigned long)w[3]);
		PadTrace("GUARDA: alrededor de Stream: -2 $%08lx -1 $%08lx 0 $%08lx +1 $%08lx +2 $%08lx", (unsigned long)w[so - 2],
		         (unsigned long)w[so - 1], (unsigned long)w[so], (unsigned long)w[so + 1], (unsigned long)w[so + 2]);
	}
	o->Base = nowBase;                  /* se da por vista: el siguiente aviso sera otro cambio */
	o->Stream = nowStream;
}

static void PadGuard(const char *where)
{
	ULONG si;

	if (PadTracePath == NULL || PadGuardHits >= 6)
		return;
	for (si = 0; si < PadSrcN; si++)
		PadGuardSrc(si, where);
}

static void PadTraceStart(void)
{
	BPTR fh;

#ifndef ML_PADTRACE
	/* 0.1.157: sin traza (PadTracePath NULL); cada linea costaba ~60 ms y dejaba sin servir la cola. Se activa con -DML_PADTRACE */
	PadTracePath = NULL;
	(void)fh;
	return;
#endif
	PadTracePath = PADTRACE_FILE;
	fh = Open((CONST_STRPTR)PadTracePath, MODE_NEWFILE);
	if (fh == 0) {
		PadTracePath = PADTRACE_FALLBACK;
		fh = Open((CONST_STRPTR)PadTracePath, MODE_NEWFILE);
	}
	if (fh == 0) {
		PadTracePath = NULL;
		return;
	}
	Close(fh);
	PadTraceN = 0;
	PadPollN = 0;
	PadTrace("traza de mandos nueva; Moonlight 0.1.%ld", (long)ML_VERSION_PATCH);
}

/*
 * Vibracion (K3c-2, docs/MANDOS_GIP.md 7). El nucleo llama a CbRumble desde SU hilo: aqui solo se guarda el nivel y se marca; la entrega al plugin
 * (que no es seguro llamar desde otro hilo) la hace DeliverRumble desde la tarea principal. Una marca por mando (bytes), asi dos escrituras no se pisan.
 */
static volatile unsigned short RumbleLow[ML_PM_MAX], RumbleHigh[ML_PM_MAX];
static volatile UBYTE          RumbleDirty[ML_PM_MAX];
static ULONG                   RumbleCalls, RumbleSent, RumbleFail;   /* solo la tarea principal (RumbleCalls: el hilo del nucleo; es solo una cuenta) */
/* 0.3.10: vibracion de los gatillos (ConnListenerRumbleTriggers). Misma regla: el hilo del nucleo guarda y marca, la tarea principal entrega. */
static volatile unsigned short RumbleTrigL[ML_PM_MAX], RumbleTrigR[ML_PM_MAX];
static volatile UBYTE          RumbleTrigDirty[ML_PM_MAX];
static ULONG                   RumbleTrigCalls, RumbleTrigSent, RumbleTrigSkipped;

static void CbRumble(unsigned short number, unsigned short low, unsigned short high)
{
	PadTrace("CbRumble (hilo del nucleo): mando %u, bajo %u, alto %u", (unsigned)number, (unsigned)low, (unsigned)high);
	if (number >= ML_PM_MAX)
		return;
	RumbleLow[number] = low;
	RumbleHigh[number] = high;
	RumbleDirty[number] = 1;
	RumbleCalls++;
}
/* 0.3.10: el servidor pide vibracion de los gatillos (solo si el cliente declaro LI_CCAP_TRIGGER_RUMBLE al llegar el mando). */
static void CbRumbleTriggers(uint16_t number, uint16_t left, uint16_t right)
{
	PadTrace("CbRumbleTriggers (hilo del nucleo): mando %u, gatillo izq. %u, der. %u", (unsigned)number, (unsigned)left, (unsigned)right);
	if (number >= ML_PM_MAX)
		return;
	RumbleTrigL[number] = left;
	RumbleTrigR[number] = right;
	RumbleTrigDirty[number] = 1;
	RumbleTrigCalls++;
}
static void CbStarted(void)             { RingPrintf("conexion establecida"); }
static void CbTerminated(int err)
{
	TermCode = err;
	Terminated = 1;
	RingPrintf("conexion terminada, codigo %d", err);
}
/* 0.3.1: las lineas que el nucleo repite sin parar mientras se para (esperando fotograma clave, fotogramas perdidos). */
static int StopNoise(const char *format)
{
	return strstr(format, "IDR") != NULL || strstr(format, "Unrecoverable") != NULL || strstr(format, "Network dropped") != NULL;
}

static void CbLog(const char *format, ...)
{
	va_list ap;

	if (Stopping && StopBudgetOn && StopNoise(format)) {   /* 0.3.1: durante la parada cada linea es una escritura a disco en el hilo del nucleo */
		StopSkipped++;
		return;
	}
	va_start(ap, format);
	RingVPut(format, ap);
	va_end(ap);
	if (ML_SockMarkOn()) {                         /* 0.1.323: solo SplitMode: la linea del nucleo tambien a MLSplit.log, directo a disco desde este hilo (sobrevive a un guru) */
		char b[160];
		va_list ap2;
		long n;

		va_start(ap2, format);
		vsnprintf(b, sizeof(b), format, ap2);
		va_end(ap2);
		for (n = 0; b[n] != 0; n++)
			if (b[n] == '\n' || b[n] == '\r')
				b[n] = ' ';
		ML_SockMark(b);
	}
}

/*
 * 0.3.41: el codec del flujo. El plugin de video se abre ANTES de negociar con el servidor (hace falta para no lanzar nada sin decodificador),
 * asi que el codec se decide antes, con lo que dice serverinfo y lo que anuncia el plugin (OpenVideo). ActiveCodec es el MLCODEC_* con que se
 * abrio (0 = aun ninguno); es el que se ensena en las estadisticas. NegotiatedCodec es el que el nucleo dice al terminar de negociar.
 */
static ULONG ActiveCodec;
static ULONG NegotiatedCodec;
static int   CodecMismatch;      /* 1 = el servidor eligio un codec distinto del que se abrio */

static const char *CodecName(ULONG codec)
{
	return codec == MLCODEC_H265 ? "H.265" : "H.264";
}

static int CbVideoSetup(int videoFormat, int width, int height, int redrawRate, void *context, int drFlags)
{
	ULONG got;

	(void)context; (void)drFlags;
	RingPrintf("video: formato 0x%x, %dx%d, %d fps", videoFormat, width, height, redrawRate);
	got = (videoFormat & VIDEO_FORMAT_MASK_H265) != 0 ? MLCODEC_H265 : MLCODEC_H264;
	NegotiatedCodec = got;
	/* El plugin ya esta abierto para ActiveCodec: si el servidor eligio otro no se puede seguir (el nucleo para la conexion al ver un error aqui). */
	if (ActiveCodec != 0 && got != ActiveCodec) {
		CodecMismatch = 1;
		RingPrintf("video: el servidor eligio %s y el decodificador esta abierto para %s", CodecName(got), CodecName(ActiveCodec));
		return -1;
	}
	return 0;
}

/* Tipo de trozo del nucleo -> tipo de trozo del plugin. */
static int PieceType(int bufferType)
{
	switch (bufferType) {
	case BUFFER_TYPE_SPS: return MLVBT_SPS;
	case BUFFER_TYPE_PPS: return MLVBT_PPS;
	case BUFFER_TYPE_VPS: return MLVBT_VPS;
	default:              return MLVBT_Picture;
	}
}

/*
 * Cuenta el fotograma y, si hay plugin, lo COPIA a la cola (decision V1: el callback no llama al plugin).
 * Si no cabe, lo tira y devuelve DR_NEED_IDR: el nucleo pide un fotograma clave y no entrega mas delta
 * hasta que llegue.
 */
static int CbVideoSubmit(PDECODE_UNIT du)
{
	ML_FqSlot *slot;
	PLENTRY e;
	ULONG arrivalMs;
	int ok = 1;

	arrivalMs = (ULONG)PltGetMillis();
	if (FirstFrameMs == 0)
		FirstFrameMs = arrivalMs | 1UL;                /* |1: que nunca sea 0 */
	if (LastArrivalMs != 0)
		ML_HistAdd(&ArrHist, arrivalMs - LastArrivalMs);
	LastArrivalMs = arrivalMs;
	Frames++;
	if (du->frameType == FRAME_TYPE_IDR) {
		IdrFrames++;
		if (TlFirstIdrMs == 0)
			TlFirstIdrMs = TL_STAMP(arrivalMs);            /* L1j */
	}
	/* L1b: lo que trae el nucleo de cada fotograma */
	if (du->frameHostProcessingLatency != 0)
		ML_StatAdd(&HostLat, (unsigned long)du->frameHostProcessingLatency);
	if (du->enqueueTimeUs >= du->receiveTimeUs)
		ML_StatAdd(&RecvUs, (unsigned long)(du->enqueueTimeUs - du->receiveTimeUs));
	if (HaveFrameNo && (unsigned long)du->frameNumber > LastFrameNo + 1UL)
		NetDropped += (unsigned long)du->frameNumber - LastFrameNo - 1UL;
	LastFrameNo = (unsigned long)du->frameNumber;
	HaveFrameNo = 1;
	VideoBytes += (ULONG)du->fullLength;

	if (Video == NULL)
		return DR_OK;                                  /* NOVIDEO: solo contar */

	ObtainSemaphore(&QLock);
	slot = ML_FqBegin(&Queue, (unsigned long)du->frameNumber, du->frameType == FRAME_TYPE_IDR);
	ReleaseSemaphore(&QLock);
	if (slot != NULL) {
		slot->stamp = arrivalMs;
		for (e = du->bufferList; e != NULL && ok; e = e->next)
			if (ML_FqAppend(slot, PieceType(e->bufferType), e->data, (unsigned long)e->length) != 0)
				ok = 0;
		if (ok) {
			ObtainSemaphore(&QLock);
			ML_FqCommit(&Queue);
			ReleaseSemaphore(&QLock);
			Signal(MainTask, 1UL << QSigBit);
			return DR_OK;
		}
	}
	/* cola llena, sin memoria o fotograma que no cabe: se tira y se pide IDR */
	ObtainSemaphore(&QLock);
	ML_FqNoteDrop(&Queue);
	if (QueueDrops < ARR_EVENTS) {                     /* L1g: anotar el suceso; el indice es QueueDrops antes de contarlo */
		DropEv[QueueDrops].ms = arrivalMs;
		DropEv[QueueDrops].number = (ULONG)du->frameNumber;
		DropEv[QueueDrops].depth = (ULONG)ML_FqCount(&Queue);
		DropEv[QueueDrops].durUs = 0;
		DropEv[QueueDrops].key = du->frameType == FRAME_TYPE_IDR ? 1UL : 0UL;
	}
	ReleaseSemaphore(&QLock);
	QueueDrops++;
	return DR_NEED_IDR;
}

static int CbAudioInit(int audioConfiguration, const POPUS_MULTISTREAM_CONFIGURATION cfg, void *context, int arFlags)
{
	(void)context; (void)arFlags;
	RingPrintf("audio: config 0x%x, %d Hz, %d canales, %d flujos (%d acoplados), %d muestras por paquete", audioConfiguration,
	           cfg->sampleRate, cfg->channelCount, cfg->streams, cfg->coupledStreams, cfg->samplesPerFrame);
	AudioCfg = *cfg;                               /* el nucleo reutiliza su estructura al volver */
	AudioCfgOk = 1;
	return 0;
}

/*
 * Cuenta el paquete y, con el plugin abierto, lo COPIA a la cola (decision V1: el callback no llama al plugin).
 * Cola llena: se tira el paquete mas viejo (latencia minima). Nunca espera al plugin.
 */
static void CbAudioSample(char *data, int length)
{
	AudioSamples++;
	AudioBytes += (ULONG)length;
	if (AudioQueueOn) {
		ObtainSemaphore(&AQLock);
		ML_AqPush(&AQueue, data, length);
		ReleaseSemaphore(&AQLock);
		Signal(MainTask, 1UL << QSigBit);
	}
}

/* ---- utilidades ------------------------------------------------------------------------------- */

static const char *ErrText(int rc)
{
	if (rc == -20) return "la respuesta no es el XML esperado";
	if (rc == -21) return "el servidor contesto con un status_code distinto de 200";
	if (rc == -22) return "el servidor rechazo la peticion (valor 0 o sin la etiqueta de exito)";
	return ML_TlsErrorText(rc);
}

static void PrintNetError(const char *what, int rc, const ML_LaunchResult *r)
{
	Say("%s: %s (codigo %ld)", what, ErrText(rc), (long)rc);
	if (rc == -21 && r != NULL)
		Say("  status_code %ld  %s", (long)r->statusCode, r->statusMessage);
	if (Tls.sslError != 0)
		Say("  AmiSSL: error %08lx", (unsigned long)Tls.sslError);
}

/* ---- plugin de video (solo la tarea principal) ------------------------------------------------ */

/* 0.4: aviso de que se pidio H.265 y se usa H.264: a la consola o al registro (Say) y, ya con el video abierto, unos segundos en la linea roja del plugin. */
#define CODEC_NOTE_MS 8000UL
static char  CodecNote[160];
static ULONG CodecNoteAt;                       /* PltGetMillis() | 1 de cuando se puso sobre el video; 0 = aun no */
static int   CodecNoteOn;                       /* la linea esta puesta sobre el video */

static void CodecNoteSet(const char *format, ...)
{
	va_list ap;
	int n;

	va_start(ap, format);
	vsnprintf(CodecNote, sizeof(CodecNote), format, ap);
	va_end(ap);
	n = (int)strlen(CodecNote);
	while (n > 0 && (CodecNote[n - 1] == '\n' || CodecNote[n - 1] == '\r'))
		CodecNote[--n] = 0;
	Say("%s", CodecNote);
}

/* 1 = decodifica @codec (MLCODEC_*) a ese tamano; 0 = no lo ofrece; -1 = lo ofrece pero mas pequeno. */
static int CheckCodec(ULONG codec, int w, int h)
{
	struct MLVideoCodecCaps caps;
	ULONG i;

	for (i = 0; i < 16; i++) {
		caps.Size = sizeof(caps);
		if (MLVideo_QueryCodec(Plug.Base, i, &caps) != ML_OK)
			return 0;
		if (caps.Codec == codec) {
			if ((caps.MaxWidth != 0 && (ULONG)w > caps.MaxWidth) ||
			    (caps.MaxHeight != 0 && (ULONG)h > caps.MaxHeight))
				return -1;
			return 1;
		}
	}
	return 0;
}

/* Elige y abre el plugin y el flujo de video. 0 si bien; si no, escribe el motivo y devuelve -1. */
static int OpenVideo(CONST_STRPTR wanted, int w, int h, int fps, int windowed, int depth, int lowLatency, int pacing, int wantCodec, long serverCodecs)
{
	LONG err = ML_OK;
	int caps;
	ULONG codec = MLCODEC_H264;
	struct TagItem tags[10];

	err = PLG_Open(MLMK_Video, wanted, &Plug);
	if (err != ML_OK) {
		Say(MLLoc_Str(MSG_SES_NOVIDEO), P->Name, (long)err);
		return -1;
	}
	PlugOpen = 1;
	/*
	 * 0.4: video.codec=auto elige de verdad: H.265 si el servidor lo ofrece (serverinfo) y el plugin lo anuncia a este tamano (QueryCodec: solo si esta
	 * instalado rpivid.codec); si no, H.264 sin quejarse (como Qt en automatico). video.codec=h265 pide lo mismo, pero si no se puede usa H.264 y avisa
	 * (consola, registro y unos segundos sobre el video). video.codec=h264 no comprueba nada.
	 */
	if (wantCodec == MLPV_CodecH265 || wantCodec == MLPV_CodecAuto) {
		int forced = wantCodec == MLPV_CodecH265;

		if ((serverCodecs & SCM_HEVC) == 0) {
			if (forced)
				CodecNoteSet(MLLoc_Str(MSG_SES_NOHEVC_SRV), P->Name);
		} else if (CheckCodec(MLCODEC_H265, w, h) != 1) {
			if (forced)
				CodecNoteSet(MLLoc_Str(MSG_SES_NOH265_PLUGIN), P->Name, Plug.Info.Name, (long)w, (long)h);
		} else
			codec = MLCODEC_H265;
	}
	caps = CheckCodec(codec, w, h);
	if (caps <= 0) {
		if (caps == 0)
			Say(MLLoc_Str(MSG_SES_NOH264), P->Name, Plug.Info.Name);
		else
			Say("%s: el plugin '%s' no llega a %ldx%ld", P->Name, Plug.Info.Name, (long)w, (long)h);
		return -1;
	}
	/* 0.1.89: un plugin 1.8 o anterior ignora MLVA_LowLatency: no es un error, solo mas lento. */
	if (lowLatency && Plug.Info.ApiMinor < 9)
		Say(MLLoc_Str(MSG_SES_NOLOWLAT), P->Name, Plug.Info.Name,
		    (unsigned long)Plug.Info.ApiMinor);
	/* 0.1.94: MLVA_Pacing y MLV_Pulse son de la 1.10; con un plugin anterior no se activa. */
	if (pacing && Plug.Info.ApiMinor < 10) {
		Say(MLLoc_Str(MSG_SES_NOPRESENTQ), P->Name, Plug.Info.Name,
		    (unsigned long)Plug.Info.ApiMinor);
		pacing = 0;
	}
	/* Un plugin 1.5 o anterior ignora MLVA_Depth y abriria 16 bits sin avisar: con 32 se exige API 1.6. */
	if (depth == 32 && Plug.Info.ApiMinor < 6) {
		Say(MLLoc_Str(MSG_SES_NO32BIT), P->Name, Plug.Info.Name,
		    (unsigned long)Plug.Info.ApiMinor);
		return -1;
	}
	tags[0].ti_Tag = MLVA_Codec;      tags[0].ti_Data = codec;
	tags[1].ti_Tag = MLVA_Width;      tags[1].ti_Data = (ULONG)w;
	tags[2].ti_Tag = MLVA_Height;     tags[2].ti_Data = (ULONG)h;
	tags[3].ti_Tag = MLVA_Fps;        tags[3].ti_Data = (ULONG)fps;
	tags[4].ti_Tag = MLVA_Windowed;   tags[4].ti_Data = windowed ? 1UL : 0UL;
	tags[5].ti_Tag = MLPA_ErrorPtr;   tags[5].ti_Data = (ULONG)&err;
	tags[6].ti_Tag = MLVA_Depth;      tags[6].ti_Data = (ULONG)depth;
	tags[7].ti_Tag = MLVA_LowLatency; tags[7].ti_Data = lowLatency ? 1UL : 0UL;   /* 0.1.89, API 1.9: un plugin anterior la ignora */
	tags[8].ti_Tag = MLVA_Pacing;     tags[8].ti_Data = pacing ? 1UL : 0UL;      /* 0.1.94, API 1.10: un plugin anterior la ignora (arriba ya se quito) */
	tags[9].ti_Tag = TAG_DONE;        tags[9].ti_Data = 0;
	Video = (struct MLVideo *)MLPlug_OpenTagList(Plug.Base, tags);
	if (Video == NULL) {
		Say(MLLoc_Str(MSG_SES_VIDEO_OPENFAIL), P->Name, Plug.Info.Name, (long)err);
		return -1;
	}
	ActiveCodec = codec;                           /* 0.3.41: el que se ensena en las estadisticas */
	Say("%s: video por el plugin '%s'%s, %s, %ld bits, baja latencia %s", P->Name, Plug.Info.Name, windowed ? " (ventana)" : " (pantalla propia)",
	    CodecName(codec), (long)depth, (lowLatency && Plug.Info.ApiMinor >= 9) ? "si" : "no");
	return 0;
}

/* 0.1.86 (L1g, MEDIDAS.md 11.2): cuenta un envio al plugin y guarda los lentos. startMs = PltGetMillis() al empezar la llamada. */
static void NoteSubmit(const ML_FqSlot *slot, ULONG depth, ULONG startMs, ULONG durUs)
{
	struct ArrEvent *e;

	SubCalls++;
	SubSumUs += durUs;
	if (durUs > SubMaxUs)
		SubMaxUs = durUs;
	if (!HaveFirstSub) {
		HaveFirstSub = 1;
		FirstSubUs = durUs;
		TlFirstSubMs = TL_STAMP(startMs + durUs / 1000UL);   /* L1j */
	}
	if (durUs >= ARR_SLOW_US) {
		SubSlow++;
		if (SlowN < ARR_EVENTS) {
			e = &SlowEv[SlowN++];
			e->ms = startMs;
			e->number = (ULONG)slot->number;
			e->depth = depth;
			e->durUs = durUs;
			e->key = slot->key ? 1UL : 0UL;
		}
	}
}

/* 0.1.89 (L1j, MEDIDAS.md 14.3): mira FramesShown en cada vuelta hasta ver la primera imagen en pantalla; luego la tarea principal deja de mirar. */
static void NoteFirstShown(void)
{
	struct MLVideoStats st;

	memset(&st, 0, sizeof(st));
	st.Size = sizeof(st);
	if (MLVideo_GetStats(Plug.Base, Video, &st) == ML_OK && st.FramesShown > 0)
		TlShownMs = TL_STAMP(PltGetMillis());
}

/*
 * 0.1.92 (F4): con CADENCE, tras cada llamada al plugin que puede mostrar una imagen (MLV_Submit, MLV_Service) se mira FramesShown
 * y se apunta la hora de cada imagen nueva. Solo la tarea principal escribe PresTimes; se analiza al final. Con CADENCE apagada no se llama.
 */
static ULONG PresTimes[ML_VSYNC_MAX];
static ULONG PresCount;                      /* apuntadas */
static ULONG PresSeen;                       /* FramesShown ya contadas */
static int   CadOn;                          /* 1 = CADENCE en marcha (la tarea de pulsos apunta horas) */
static int   PaceActive;                     /* 1 = el plugin tiene la cola de presentacion activa (MLV_GetAttr MLVA_Pacing) */
static int   VsyncOn;                        /* 1 = la tarea de pulsos esta en marcha (CADENCE y/o PACING) */

static unsigned long CadClock(void)
{
	return (unsigned long)PltGetMicroseconds();
}

static void NoteShown(void)
{
	struct MLVideoStats cs;
	ULONG n, t;

	if (!CadOn || Video == NULL)
		return;
	memset(&cs, 0, sizeof(cs));
	cs.Size = sizeof(cs);
	if (MLVideo_GetStats(Plug.Base, Video, &cs) != ML_OK)
		return;
	t = (ULONG)PltGetMicroseconds();
	for (n = cs.FramesShown - PresSeen; n > 0 && PresCount < ML_VSYNC_MAX; n--)
		PresTimes[PresCount++] = t;
	PresSeen = cs.FramesShown;
}

/* 0.1.92: escribe las lineas Cadencia: (una vez, al final). */
static void PrintCadence(void)
{
	struct ML_Cadence c;
	ULONG np = (ULONG)ML_VsyncCount(), i;
	char bins[160];
	int n = 0;

	ML_CadenceAnalyse(ML_VsyncTimes(), np, PresTimes, PresCount, &c);
	if (c.Pulses < 2 || c.Presents == 0) {
		Say("Cadencia: sin datos (pulsos %lu, presentaciones %lu)", (unsigned long)c.Pulses, (unsigned long)PresCount);
		return;
	}
	Say("Cadencia (supone que el cambio se ve en el pulso siguiente, CADENCIA.md): pulsos %lu, intervalo medio %lu us (min %lu, max %lu), tardios %lu",
	    (unsigned long)c.Pulses, (unsigned long)c.PulseMeanUs, (unsigned long)c.PulseMinUs, (unsigned long)c.PulseMaxUs,
	    (unsigned long)c.PulseLate);
	Say("  refrescos %lu: sin imagen nueva (repetidos) %lu, con una %lu, con dos o mas %lu (imagenes perdidas %lu); mayor racha de repetidos %lu",
	    (unsigned long)c.Slots, (unsigned long)c.Zero, (unsigned long)c.One, (unsigned long)c.TwoPlus, (unsigned long)c.Lost,
	    (unsigned long)c.MaxZeroRun);
	for (i = 0; i < ML_CAD_BINS && n >= 0 && n < (int)sizeof(bins); i++)
		n += snprintf(bins + n, sizeof(bins) - (size_t)n, "%s%lu", i ? " " : "", (unsigned long)c.WaitBin[i]);
	Say("  presentaciones %lu (fuera de rango %lu): espera al pulso siguiente media %lu us, maxima %lu us; por tramos de 2 ms (el ultimo, 18 o mas): %s",
	    (unsigned long)c.Presents, (unsigned long)c.Outside, (unsigned long)(c.WaitSumUs / c.Presents), (unsigned long)c.WaitMaxUs, bins);
}

/* 0.1.89 (MEDIDAS.md 13.7, 14.3): decimas por segundo de @count en @winMs ms; con una ventana menor de 100 ms, en @secs segundos. */
static LONG RateX10(ULONG count, ULONG winMs, ULONG secs)
{
	if (winMs >= 100UL)
		return (LONG)((count * 100UL) / (winMs / 100UL));
	return (LONG)((count * 10UL) / (secs != 0 ? secs : 1UL));
}

/* 0.3.5: senales libres de la tarea principal, SIEMPRE (no solo con MLPLUGDEBUG como SigProbe).
 * Cada tarea tiene 16 senales de usuario para todos (programa, MUI, plugins y bibliotecas). Con 0 libres, videocodec.library falla con -9 sin decir por que (0.1.331):
 * por eso se avisa ANTES con un texto claro, y tambien al fallar el video. No impide arrancar: con 1 libre todavia funciona. Reserva y devuelve las libres al momento. */
#define SIG_RESERVE 2

static LONG SigFree(void)
{
	BYTE bits[32];
	LONG n = 0, i;

	for (i = 0; i < 32; i++) {
		bits[i] = AllocSignal(-1);
		if (bits[i] < 0)
			break;
		n++;
	}
	for (i = 0; i < n; i++)
		FreeSignal(bits[i]);
	return n;
}

/* Justo antes del bucle principal: ya estan abiertos el video, los mandos, el audio y la entrada. */
static void SigWarnLow(void)
{
	LONG n = SigFree();

	if (n < SIG_RESERVE)
		Say(MLLoc_Str(MSG_SES_SIGLOW), P->Name, (long)n, (long)SIG_RESERVE);
}

/* El video no puede seguir (VideoErr): si quedan 0 o 1 senales, el -9 de videocodec.library suele ser eso. */
static void SigNoteFail(LONG err)
{
	LONG n = SigFree();

	if (n <= 1)
		Say(MLLoc_Str(MSG_SES_SIGERR), P->Name, (long)n, (long)err);
}

/* 0.3.5 (C1, C2): lo que declara un plugin tras abrirlo, solo con MLPLUGDEBUG (en MLStream.log, junto a las lineas SigProbe). Es un dato de cotejo: lo que decide es lo medido. */
static void NoteDeclared(const char *what, struct Library *base, APTR handle, ULONG apiMinor)
{
	ULONG sig = 0, thr = 0;
	char sb[16], tb[16], line[120];

	if (!SigProbeOn || base == NULL || handle == NULL || apiMinor < 30UL)
		return;
	if (MLPlug_GetAttr(base, handle, MLPA_SigUsed, &sig) == ML_OK)
		snprintf(sb, sizeof(sb), "%lu", (unsigned long)sig);
	else
		snprintf(sb, sizeof(sb), "sin dato");
	if (MLPlug_GetAttr(base, handle, MLPA_Threading, &thr) == ML_OK)
		snprintf(tb, sizeof(tb), "%lu", (unsigned long)thr);
	else
		snprintf(tb, sizeof(tb), "sin dato");
	snprintf(line, sizeof(line), "  contrato %s: senales declaradas %s, hilos (0 OPENER, 1 FIXED, 2 PER_TASK, 3 ANY) %s", what, sb, tb);
	LogLine(line);
}

/*
 * Vacia la cola entregando cada fotograma al plugin. Despues de perder un
 * fotograma o de un NEEDKEYFRAME se descartan los delta hasta el siguiente clave.
 */
#define DRAIN_BUDGET_MS 30   /* 0.3.1: tiempo maximo de una pasada de DrainQueue (tras entregar al menos un fotograma) */

static void DrainQueue(void)
{
	struct MLVideoBuffer buf[ML_FQ_MAX_PIECES];
	struct MLVideoUnit unit;
	ML_FqSlot *slot;
	ULONG lost, depth, startMs, startUs, passMs = (ULONG)PltGetMillis();
	LONG err;
	int i, passN = 0;

	while (Video != NULL && VideoErr == 0) {
		ObtainSemaphore(&QLock);
		slot = ML_FqPeek(&Queue);
		lost = (ULONG)ML_FqDropped(&Queue);
		depth = (ULONG)ML_FqCount(&Queue);         /* L1g: con este fotograma incluido */
		ReleaseSemaphore(&QLock);
		if (slot == NULL)
			return;
		if (StopBudgetOn && passN > 0 && (ULONG)PltGetMillis() - passMs >= DRAIN_BUDGET_MS) {
			Signal(MainTask, 1UL << QSigBit);      /* 0.3.1: queda cola: que la vuelta siguiente la recoja, pero antes la entrada, Ctrl-C y la ventana */
			return;
		}
		passN++;
		if (lost != SeenDropped) {
			SeenDropped = lost;
			WaitKey = 1;                           /* se perdio uno: lo siguiente puede estar roto */
		}
		if (WaitKey && !slot->key) {
			SkippedDelta++;
		} else {
			for (i = 0; i < slot->pieceCount; i++) {
				buf[i].Next = (i + 1 < slot->pieceCount) ? &buf[i + 1] : NULL;
				buf[i].Data = slot->data + slot->piece[i].offset;
				buf[i].Length = slot->piece[i].length;
				buf[i].Type = (ULONG)slot->piece[i].type;
			}
			ML_HistAdd(&WaitHist, (ULONG)PltGetMillis() - slot->stamp);
			unit.Size = sizeof(unit);
			unit.FrameNumber = slot->number;
			unit.FrameType = slot->key ? MLVFT_Key : MLVFT_Delta;
			unit.FullLength = slot->length;
			unit.Buffers = slot->pieceCount > 0 ? &buf[0] : NULL;
			startMs = (ULONG)PltGetMillis();
			startUs = (ULONG)PltGetMicroseconds();
			err = MLVideo_Submit(Plug.Base, Video, &unit);
			NoteSubmit(slot, depth, startMs, (ULONG)PltGetMicroseconds() - startUs);
			if (err == ML_OK) {
				Submitted++;
				if (slot->key)
					WaitKey = 0;
			} else if (err == MLERR_NEEDKEYFRAME) {
				NeedKeys++;
				WaitKey = 1;
				LiRequestIdrFrame();
			} else {
				VideoErr = err;                    /* el plugin no puede seguir */
				SigNoteFail(err);                  /* 0.3.5: explica el -9 si no quedan senales */
			}
		}
		ObtainSemaphore(&QLock);
		ML_FqRelease(&Queue);
		ReleaseSemaphore(&QLock);
	}
}

/*
 * 0.1.226 (API 1.22, MLVA_StatusText): mientras la pantalla del video esta gris (desde que se abre hasta que se
 * muestra la primera imagen) el programa le pasa al plugin un texto con el paso en que va y el tiempo, y el plugin lo dibuja en un cuadro
 * centrado: asi se ve que no se ha parado. Como en Qt (StreamSegue.qml, "Starting %1...") y en Android. Un plugin de API anterior a la 1.22
 * no lo conoce y no se manda nada. El texto solo se manda desde la tarea que abrio el video (las funciones graficas del plugin) y solo si
 * cambio; los avisos del nucleo llegan en esa misma tarea (LiStartConnection corre en ella).
 */
#define STATUS_API_MINOR 22
static struct Task *StatusTask;                   /* la tarea que abrio el video */
static int StatusOn;                              /* 1 hasta la primera imagen mostrada */
static ULONG StatusT0Ms;                          /* desde cuando se cuenta el tiempo */
static ULONG StatusStepMs;                        /* 0.1.230: cuando empezo el paso actual */
static ULONG StatusSentMs;                        /* cuando se mando el ultimo texto */
static char StatusLast[256];                      /* lo ultimo que se mando (para no repetirlo) */
static int  StatusRefSent;                        /* 0.1.243: ya se mandaron al plugin los textos de referencia (MLVA_StatusRefText) */
static char StatusStep[160];                       /* el paso en que va, sin el tiempo */

static const char *StatusStageName(int stage)
{
	/* 0.1.243: los nombres salen del catalogo (MSG_STAGE_1 .. MSG_STAGE_11 son ids consecutivos; el .cd los numera 11 a 21) */
	if (stage >= 1 && stage <= 11)
		return MLLoc_Str(MSG_STAGE_1 + (stage - 1));
	return MLLoc_Str(MSG_STATUS_TITLE);
}

#define REFTEXT_API_MINOR 24   /* MLVA_StatusRefText existe desde la API 1.24 */

/*
 * 0.1.243 (API 1.24): manda UNA vez los textos MAS LARGOS que saldran en el cuadro, en el idioma del usuario, para que el plugin fije su tamano con ellos:
 * las 11 etapas con la cifra mas ancha ("Etapa 11 de 11: ..."), los pasos fuera de las etapas y los tiempos con cifras de mas. Si un plugin no
 * la conoce (API anterior) usa los suyos, en español.
 */
static void StatusSendRef(void)
{
	char ref[1000];
	char tmp[128];
	int st, n = 0;
	struct TagItem tags[2];

	ref[0] = 0;
	for (st = 1; st <= 11; st++) {
		snprintf(tmp, sizeof(tmp), MLLoc_Str(MSG_STATUS_STAGE_FMT), 11, 11, StatusStageName(st));
		if (n + (int)strlen(tmp) + 2 < (int)sizeof(ref)) {
			n += snprintf(ref + n, sizeof(ref) - (size_t)n, "%s\n", tmp);
		}
	}
	{
		const char *extra[3];
		int i;

		extra[0] = MLLoc_Str(MSG_STATUS_RESUMING);
		extra[1] = MLLoc_Str(MSG_STATUS_LAUNCHING);
		extra[2] = MLLoc_Str(MSG_STATUS_WAIT_FRAME);
		for (i = 0; i < 3; i++)
			if (n + (int)strlen(extra[i]) + 2 < (int)sizeof(ref))
				n += snprintf(ref + n, sizeof(ref) - (size_t)n, "%s\n", extra[i]);
	}
	snprintf(tmp, sizeof(tmp), MLLoc_Str(MSG_STATUS_TIME_FRAMES), 9999UL, 9UL, 999999UL);
	if (n + (int)strlen(tmp) + 2 < (int)sizeof(ref))
		n += snprintf(ref + n, sizeof(ref) - (size_t)n, "%s\n", tmp);
	snprintf(tmp, sizeof(tmp), MLLoc_Str(MSG_STATUS_TIME_STEP), 9999UL, 9UL, 9999UL);
	if (n + (int)strlen(tmp) + 1 < (int)sizeof(ref))
		n += snprintf(ref + n, sizeof(ref) - (size_t)n, "%s", tmp);
	tags[0].ti_Tag = MLVA_StatusRefText;  tags[0].ti_Data = (ULONG)ref;
	tags[1].ti_Tag = TAG_DONE;            tags[1].ti_Data = 0;
	MLPlug_SetAttrsTagList(Plug.Base, Video, tags);
}

/* Manda el texto actual (paso + tiempo) al plugin si cambio. @force: aunque no hayan pasado 100 ms. */
static void StatusPush(int force)
{
	char text[256];
	ULONG now, secs10;
	struct TagItem tags[2];

	if (!StatusOn || Video == NULL || VideoErr != 0 || Plug.Info.ApiMinor < STATUS_API_MINOR || FindTask(NULL) != StatusTask)
		return;
	now = (ULONG)PltGetMillis();
	if (!force && now - StatusSentMs < 100UL)
		return;
	if (!StatusRefSent && Plug.Info.ApiMinor >= REFTEXT_API_MINOR)
		StatusSendRef();
	StatusRefSent = 1;
	secs10 = (now - StatusT0Ms) / 100UL;
	{
		ULONG stepSecs = (now - StatusStepMs) / 1000UL;     /* 0.1.230: cuanto lleva en este paso (se ve si algo tarda de mas) */

		if (Frames != 0)
		{
			char tm[96];

			snprintf(tm, sizeof(tm), MLLoc_Str(MSG_STATUS_TIME_FRAMES), (unsigned long)(secs10 / 10UL), (unsigned long)(secs10 % 10UL), (unsigned long)Frames);
			snprintf(text, sizeof(text), "%s\n%s", StatusStep, tm);
		}
		else if (stepSecs >= 3UL)
		{
			char tm[96];

			snprintf(tm, sizeof(tm), MLLoc_Str(MSG_STATUS_TIME_STEP), (unsigned long)(secs10 / 10UL), (unsigned long)(secs10 % 10UL), (unsigned long)stepSecs);
			snprintf(text, sizeof(text), "%s\n%s", StatusStep, tm);
		}
		else
		{
			char tm[96];

			snprintf(tm, sizeof(tm), MLLoc_Str(MSG_STATUS_TIME), (unsigned long)(secs10 / 10UL), (unsigned long)(secs10 % 10UL));
			snprintf(text, sizeof(text), "%s\n%s", StatusStep, tm);
		}
	}
	if (strcmp(text, StatusLast) == 0)
		return;
	strcpy(StatusLast, text);
	StatusSentMs = now;
	tags[0].ti_Tag = MLVA_StatusText;  tags[0].ti_Data = (ULONG)text;
	tags[1].ti_Tag = TAG_DONE;         tags[1].ti_Data = 0;
	MLPlug_SetAttrsTagList(Plug.Base, Video, tags);
}

/* Cambia el paso en que va ("Conectando\nEtapa 4 de 11: ...") y lo manda. */
static void StatusStepSet(const char *fmt, ...)
{
	va_list ap;
	char step[128];

	va_start(ap, fmt);
	vsnprintf(step, sizeof(step), fmt, ap);
	va_end(ap);
	snprintf(StatusStep, sizeof(StatusStep), "%s\n%s", MLLoc_Str(MSG_STATUS_TITLE), step);     /* 0.1.243: titulo y paso, del catalogo */
	StatusStepMs = (ULONG)PltGetMillis();           /* 0.1.230 */
	StatusPush(1);
}

/*
 * 0.1.227 (API 1.23, MLVA_OverlayText): el overlay de estadisticas sobre el video, como el de Qt
 * (showPerformanceOverlay; ffmpeg.cpp stringifyVideoStats). Una vez por segundo se monta el texto con lo ocurrido en ese segundo (diferencias
 * entre dos lecturas de los contadores) y se le pasa al plugin, que lo pinta en cada imagen. Se enciende con misc.overlay o con Ctrl+Alt+Mayus+S.
 * Lo de Qt: resolucion, FPS recibidos/decodificados/mostrados, bitrate, perdidos por la red, RTT, latencia del host, tiempo de decodificar.
 * Lo nuestro de mas: CPU libre, memoria libre, fotogramas dentro del decodificador, tirados por la cola y por el pacing, recepcion, entrada y
 * lo que cuesta el propio overlay.
 */
#define OVERLAY_API_MINOR 23
#define OV_TEXT_MAX 900
static ULONG OverlayFps;                          /* los FPS pedidos, para el texto */
static int OverlayOn;                             /* 1 = encendido */
static int OvHavePrev;                            /* ya hay una lectura anterior con la que restar */
static ULONG OvPrevMs;
static ULONG OvPrevFrames, OvPrevBytes, OvPrevQDrops, OvPrevNetDrop, OvPrevInN, OvPrevInSum;
static ULONG OvPrevHostSum, OvPrevHostN, OvPrevRecvSum, OvPrevRecvN;
static struct MLVideoStats OvPrevSt;

static void OverlaySend(const char *text)
{
	struct TagItem tags[2];

	if (Video == NULL || VideoErr != 0 || Plug.Info.ApiMinor < OVERLAY_API_MINOR || FindTask(NULL) != StatusTask)
		return;
	tags[0].ti_Tag = MLVA_OverlayText;  tags[0].ti_Data = (ULONG)text;
	tags[1].ti_Tag = TAG_DONE;          tags[1].ti_Data = 0;
	MLPlug_SetAttrsTagList(Plug.Base, Video, tags);
}

/* Cambia el estado (Ctrl+Alt+Mayus+S): al apagar quita el texto al momento; al encender pone un aviso hasta el segundo siguiente. */
static void OverlayToggle(void)
{
	OverlayOn = !OverlayOn;
	OvHavePrev = 0;
	OverlaySend(OverlayOn ? "Estadisticas: midiendo..." : "");
	Say("Moonlight: overlay de estadisticas %s", OverlayOn ? "encendido" : "apagado");
}

/*
 * 0.3.1: el aviso de "mala conexion". El nucleo lo dice por connectionStatusUpdate (CbConnStatus solo apunta ConnPoor); aqui, en la
 * tarea principal y una vez por vuelta, se compara con lo que ya se ensena y, si cambio, se actualiza: (a) la linea roja del plugin de video
 * (MLVA_WarnText, API 1.29, desde la tarea que abrio el video como OverlaySend), igual en pantalla completa que en ventana. 0.3.42: se quito la ventana de aviso
 * del GUI (P->Notice) que se abria ademas con el video en ventana: robaba el foco y duplicaba la linea roja. Como mucho un cambio por segundo; el mismo texto no se
 * manda dos veces porque solo se manda al cambiar de estado. Sin ventana (linea de ordenes) sale una linea en la consola. P->ConnWarn = 0 (stream.connwarn) lo apaga.
 */
#define WARN_API_MINOR 29
#define WARN_SLOW_KBPS 5000UL   /* como Qt: "baja el bitrate" solo si el bitrate pedido pasa de 5000 kbps */

static void WarnText(char *out, ULONG size, int oneLine)
{
	const char *src = MLLoc_Str(SessKbps > WARN_SLOW_KBPS ? MSG_CONN_SLOW : MSG_CONN_BAD);
	ULONG i;

	for (i = 0; i + 1 < size && src[i] != 0; i++)
		out[i] = (oneLine && src[i] == '\n') ? ' ' : src[i];
	out[i] = 0;
}

static void WarnPoll(void)
{
	int want = (P->ConnWarn && ConnPoor && !Terminated) ? 1 : 0;
	ULONG now;
	char line[160];
	struct TagItem tags[2];

	if (want == WarnShown)
		return;
	now = (ULONG)PltGetMillis();
	if (WarnSentMs != 0 && now - WarnSentMs < 1000UL)
		return;                                    /* como mucho un cambio por segundo; se reintenta en la vuelta siguiente */
	WarnSentMs = now | 1UL;                        /* 0 significa "nunca" */
	WarnShown = want;
	WarnText(line, sizeof(line), 1);
	RingPrintf("aviso de conexion: %s", want ? line : "quitado");
	if (Video != NULL && VideoErr == 0 && Plug.Info.ApiMinor >= WARN_API_MINOR && FindTask(NULL) == StatusTask) {
		tags[0].ti_Tag = MLVA_WarnText;  tags[0].ti_Data = (ULONG)(want ? line : "");
		tags[1].ti_Tag = TAG_DONE;       tags[1].ti_Data = 0;
		MLPlug_SetAttrsTagList(Plug.Base, Video, tags);
	}
	if (want && P->Poll == NULL)
		Say("%s", line);                           /* sin ventana principal: una linea en la consola, como Embedded */
}

/*
 * 0.4: el aviso de "se pidio H.265 y se usa H.264" sobre el video: ocho segundos desde que se ve la primera imagen, por la misma linea roja del aviso
 * de conexion (MLVA_WarnText). Si hay un aviso de conexion puesto, espera a que se quite (no se pisan).
 */
static void CodecNotePoll(void)
{
	ULONG now;
	struct TagItem tags[2];

	if (CodecNote[0] == 0 || TlShownMs == 0 || Video == NULL || VideoErr != 0 || Plug.Info.ApiMinor < WARN_API_MINOR || FindTask(NULL) != StatusTask)
		return;
	if (WarnShown)
		return;
	now = (ULONG)PltGetMillis();
	if (!CodecNoteOn && CodecNoteAt == 0) {
		CodecNoteAt = now | 1UL;
		CodecNoteOn = 1;
		tags[0].ti_Tag = MLVA_WarnText;  tags[0].ti_Data = (ULONG)CodecNote;
	} else if (CodecNoteOn && now - CodecNoteAt > CODEC_NOTE_MS) {
		CodecNoteOn = 0;
		tags[0].ti_Tag = MLVA_WarnText;  tags[0].ti_Data = (ULONG)"";
	} else
		return;
	tags[1].ti_Tag = TAG_DONE;       tags[1].ti_Data = 0;
	MLPlug_SetAttrsTagList(Plug.Base, Video, tags);
}

/* x10 de una division, redondeada: (a * 10) / b, 0 si b es 0. Los numeros son pequenos (por segundo), no desbordan. */
static unsigned long OvDiv10(unsigned long a, unsigned long b)
{
	return b != 0 ? (a * 10UL + b / 2UL) / b : 0UL;
}

/* El texto de este segundo. @cpu y @rtt: lo que midio la vuelta de cada segundo (-1 = sin dato). */
static void OverlayUpdate(long cpu, long rtt)
{
	struct MLVideoStats s;
	char text[OV_TEXT_MAX];
	ULONG now = (ULONG)PltGetMillis(), dMs, dF, dBytes, dQ, dNet, dDec, dShown, dPres, dInfl, dPaced;
	ULONG dHostN, dHostSum, kbps, hostAvg;
	ULONG decUs, presUs, fRate, dRate, sRate, lossP;
	ULONG hF, hS;
	int n;

	if (!OverlayOn || Video == NULL || VideoErr != 0)
		return;
	memset(&s, 0, sizeof(s));
	s.Size = sizeof(s);
	if (MLVideo_GetStats(Plug.Base, Video, &s) != ML_OK)
		return;
	hF = (ULONG)HostLat.count;
	hS = (ULONG)HostLat.sum;
	if (!OvHavePrev) {                              /* la primera lectura solo marca el punto de partida */
		OvHavePrev = 1;
		goto save;
	}
	dMs = now - OvPrevMs;
	if (dMs < 200UL)
		return;
	dF = Frames - OvPrevFrames;
	dBytes = VideoBytes - OvPrevBytes;
	dQ = QueueDrops - OvPrevQDrops;
	dNet = NetDropped - OvPrevNetDrop;
	dDec = s.DecodeCount - OvPrevSt.DecodeCount;
	dShown = s.FramesShown - OvPrevSt.FramesShown;
	dPres = s.PresentSumUs - OvPrevSt.PresentSumUs;
	dInfl = s.InflightSum - OvPrevSt.InflightSum;
	dPaced = s.PacedDropped - OvPrevSt.PacedDropped;
	dHostN = hF - OvPrevHostN;
	dHostSum = hS - OvPrevHostSum;
	fRate = OvDiv10(dF * 1000UL, dMs);              /* x10: por segundo */
	dRate = OvDiv10(dDec * 1000UL, dMs);
	sRate = OvDiv10(dShown * 1000UL, dMs);
	kbps = (dBytes * 8UL) / dMs;                    /* bits por ms = kbit/s */
	lossP = OvDiv10(dNet * 100UL, dF + dNet);       /* x10 de % */
	decUs = dDec != 0 ? (s.DecodeSumUs - OvPrevSt.DecodeSumUs) / dDec : 0;
	presUs = dShown != 0 ? dPres / dShown : 0;
	hostAvg = dHostN != 0 ? dHostSum / dHostN : 0;  /* decimas de ms */
	/* 0.1.229: cuadro pequeno (5 lineas cortas): lo que cuesta pintarlo depende de su area */
	n = snprintf(text, sizeof(text),
	             "%lux%lu  %lu FPS  %s  RTT %ld ms  Servidor %lu,%lu ms\n"
	             "Llegan %lu,%lu/s  Decod. %lu,%lu/s  Mostr. %lu,%lu/s\n"
	             "%lu,%lu Mbps  Perdidos %lu,%lu %%  CPU libre %ld %%\n",
	             (unsigned long)s.Width, (unsigned long)s.Height, (unsigned long)OverlayFps, CodecName(ActiveCodec), rtt >= 0 ? rtt : 0L,
	             hostAvg / 10UL, hostAvg % 10UL,
	             fRate / 10UL, fRate % 10UL, dRate / 10UL, dRate % 10UL, sRate / 10UL, sRate % 10UL,
	             (kbps / 100UL) / 10UL, (kbps / 100UL) % 10UL, lossP / 10UL, lossP % 10UL, cpu >= 0 ? cpu : 0L);
	if (n > 0 && n < (int)sizeof(text))
		n += snprintf(text + n, sizeof(text) - (size_t)n, "Decodif. %lu,%lu ms  Present. %lu us  En dec. %lu,%lu\n",
		              decUs / 1000UL, (decUs % 1000UL) / 100UL, presUs, OvDiv10(dInfl, dDec) / 10UL, OvDiv10(dInfl, dDec) % 10UL);
	if (n > 0 && n < (int)sizeof(text))
		n += snprintf(text + n, sizeof(text) - (size_t)n, "Tirados cola %lu pacing %lu  Mem %lu MB",
		              (unsigned long)dQ, (unsigned long)dPaced, (unsigned long)(AvailMem(MEMF_ANY) >> 20));
	OverlaySend(text);
save:
	OvPrevMs = now;
	OvPrevFrames = Frames;
	OvPrevBytes = VideoBytes;
	OvPrevQDrops = QueueDrops;
	OvPrevNetDrop = NetDropped;
	OvPrevInN = InLatN;
	OvPrevInSum = InLatSumUs;
	OvPrevHostN = hF;
	OvPrevHostSum = hS;
	OvPrevRecvN = (ULONG)RecvUs.count;
	OvPrevRecvSum = (ULONG)RecvUs.sum;
	OvPrevSt = s;
}

/* 0.1.278: las cifras de la sesion para el puerto ARexx (orden STATS). Solo se calculan cuando alguien las pide: no cuesta nada el resto del tiempo.
 * Son las medias desde la llamada anterior (o desde que abrio la pantalla, la primera vez); con menos de 200 ms se repite la ultima. SnapRtt y SnapCpu
 * los deja el latido de cada segundo (-1 = sin dato). La llama el Poll de la ventana, que corre en la misma tarea que el bucle. */
static long SnapRtt = -1, SnapCpu = -1;
static int SnHave;
static ULONG SnPrevMs, SnPrevFrames, SnPrevBytes, SnPrevNet, SnPrevHostN, SnPrevHostSum;
static struct MLVideoStats SnPrevSt;
static struct ML_StreamSnap SnLast;

int ML_StreamSnapshot(struct ML_StreamSnap *out)
{
	struct MLVideoStats s;
	ULONG now, dMs, dF, dBytes, dNet, dDec, dShown, hF, hS, dHostN, dHostSum;

	if (Video == NULL || VideoErr != 0 || out == NULL)
		return 0;
	memset(&s, 0, sizeof(s));
	s.Size = sizeof(s);
	if (MLVideo_GetStats(Plug.Base, Video, &s) != ML_OK)
		return 0;
	now = (ULONG)PltGetMillis();
	hF = (ULONG)HostLat.count;
	hS = (ULONG)HostLat.sum;
	if (!SnHave) {
		SnHave = 1;
		SnPrevMs = TlOpenMs & ~1UL;
		SnPrevFrames = SnPrevBytes = SnPrevNet = SnPrevHostN = SnPrevHostSum = 0;
		memset(&SnPrevSt, 0, sizeof(SnPrevSt));
	}
	dMs = now - SnPrevMs;
	if (dMs >= 200UL) {
		dF = Frames - SnPrevFrames;
		dBytes = VideoBytes - SnPrevBytes;
		dNet = NetDropped - SnPrevNet;
		dDec = s.DecodeCount - SnPrevSt.DecodeCount;
		dShown = s.FramesShown - SnPrevSt.FramesShown;
		dHostN = hF - SnPrevHostN;
		dHostSum = hS - SnPrevHostSum;
		SnLast.Recv10 = OvDiv10(dF * 1000UL, dMs);
		SnLast.Decoded10 = OvDiv10(dDec * 1000UL, dMs);
		SnLast.Shown10 = OvDiv10(dShown * 1000UL, dMs);
		SnLast.Kbps = (dBytes * 8UL) / dMs;
		SnLast.Loss10 = OvDiv10(dNet * 100UL, dF + dNet);
		SnLast.Host10 = dHostN != 0 ? dHostSum / dHostN : 0;
		SnPrevMs = now;
		SnPrevFrames = Frames;
		SnPrevBytes = VideoBytes;
		SnPrevNet = NetDropped;
		SnPrevHostN = hF;
		SnPrevHostSum = hS;
		SnPrevSt = s;
	}
	SnLast.Width = (ULONG)s.Width;
	SnLast.Height = (ULONG)s.Height;
	SnLast.Fps = OverlayFps;
	SnLast.RttMs = SnapRtt;
	SnLast.CpuFree = SnapCpu;
	*out = SnLast;
	return 1;
}

/* 0.1.89 (L1j): una marca como "+N" ms desde que se abrio la pantalla, o "-" si no llego a ocurrir. */
static void TlText(char *buf, size_t n, ULONG mark)
{
	if (mark == 0)
		snprintf(buf, n, "-");
	else
		snprintf(buf, n, "+%ld", (long)((mark & ~1UL) - (TlOpenMs & ~1UL)));
}

/* 0.1.89 (L1j, MEDIDAS.md 14.4): la linea de tiempo del arranque, escrita una vez al final. */
static void PrintTimeline(void)
{
	char a[16], b[16], c[16], d[16];
	char dur[24];
	int s;

	Say("Arranque (ms desde que se abrio la pantalla; antes de eso no se veia nada):");
	TlText(a, sizeof(a), TlLaunchStartMs);
	TlText(b, sizeof(b), TlLaunchEndMs);
	Say("  /launch:  empieza %s, termina %s", a, b);
	for (s = 1; s < STAGE_MAX; s++) {
		if (TlStageStartMs[s] == 0)
			continue;
		TlText(a, sizeof(a), TlStageStartMs[s]);
		TlText(b, sizeof(b), TlStageDoneMs[s]);
		dur[0] = 0;
		if (TlStageDoneMs[s] != 0)
			snprintf(dur, sizeof(dur), " (%ld ms)", (long)((TlStageDoneMs[s] & ~1UL) - (TlStageStartMs[s] & ~1UL)));
		Say("  etapa %d (%s): empieza %s, lista %s%s", s, LiGetStageName(s), a, b, dur);
	}
	TlText(a, sizeof(a), TlConnMs);
	Say("  LiStartConnection devuelve %s", a);
	TlText(a, sizeof(a), FirstFrameMs);
	TlText(b, sizeof(b), TlFirstIdrMs);
	TlText(c, sizeof(c), TlFirstSubMs);
	TlText(d, sizeof(d), TlShownMs);
	Say("  primer fotograma %s, primer IDR %s, primer envio al plugin %s, primera imagen mostrada %s", a, b, c, d);
}

/* 0.1.86 (L1g, MEDIDAS.md 11.3): el envio al plugin y los fotogramas tirados, con la hora relativa al inicio del bucle. */
static void PrintStartup(void)
{
	ULONG i, nDrops;
	long t;

	Say("Submit:  %lu llamadas, media %lu us, maximo %lu ms; lentas (>= %lu ms): %lu; el primero tardo %lu ms",
	    (unsigned long)SubCalls, (unsigned long)(SubSumUs / SubCalls), (unsigned long)(SubMaxUs / 1000UL),
	    (unsigned long)(ARR_SLOW_US / 1000UL), (unsigned long)SubSlow, (unsigned long)(FirstSubUs / 1000UL));
	for (i = 0; i < SlowN; i++) {
		t = (long)(SlowEv[i].ms - LoopT0Ms);
		Say("  lenta:      a los %ld ms, fotograma %lu (%s), cola %lu, tardo %lu ms", t, (unsigned long)SlowEv[i].number,
		    SlowEv[i].key ? "clave" : "delta", (unsigned long)SlowEv[i].depth, (unsigned long)(SlowEv[i].durUs / 1000UL));
	}
	if (SubSlow > SlowN)
		Say("  ... y %lu lentas mas", (unsigned long)(SubSlow - SlowN));
	nDrops = QueueDrops < ARR_EVENTS ? QueueDrops : ARR_EVENTS;
	for (i = 0; i < nDrops; i++) {
		t = (long)(DropEv[i].ms - LoopT0Ms);
		Say("  cola llena: a los %ld ms, fotograma %lu (%s), cola %lu", t, (unsigned long)DropEv[i].number,
		    DropEv[i].key ? "clave" : "delta", (unsigned long)DropEv[i].depth);
	}
	if (QueueDrops > nDrops)
		Say("  ... y %lu tiradas mas", (unsigned long)(QueueDrops - nDrops));
}

/* Escribe un histograma (0.1.57): una linea con cuenta, minimo y maximo y otra por cada tramo con datos. */
static void PrintHist(const char *title, const ML_Hist *h)
{
	int i;

	Say("%s: %lu intervalos, minimo %lu ms, maximo %lu ms", title, (unsigned long)h->count, (unsigned long)h->min,
	    (unsigned long)h->max);
	for (i = 0; i < ML_HIST_BINS; i++)
		if (h->bin[i] != 0)
			Say("    %3lu a %3lu ms: %lu", (unsigned long)ML_HistBinStart(i),
			    (i == ML_HIST_BINS - 1) ? 9999UL : (unsigned long)(ML_HistBinStart(i) + ML_HIST_STEP_MS - 1),
			    (unsigned long)h->bin[i]);
}

/* ---- la sesion -------------------------------------------------------------------------------- */

/* Pone a cero todo lo que una sesion deja en el modulo (los contadores, la cola, el anillo). */
/* ---- audio: abrir, entregar, cerrar (solo la tarea principal) -------------------------------- */

/*
 * Abre el plugin de audio con lo que dijo el nucleo (CbAudioInit). Un fallo aqui NO para la sesion: se avisa y el
 * video sigue sin sonido. Solo estereo (el plugin de AHI y el de Paula no dan mas).
 */
static void OpenAudio(void)
{
	LONG err = ML_OK;
	struct MLAudioCaps caps;
	struct TagItem tags[11];

	if (P->AudioPlugin == NULL) {
		Say(MLLoc_Str(MSG_SES_NOAUDIOPLUG), P->Name); /* 0.1.139: el registro no decia que no habia */
		return;
	}
	if (!AudioCfgOk) {
		Say(MLLoc_Str(MSG_SES_NOAUDIOCFG), P->Name);
		return;
	}
	if (AudioCfg.channelCount != 2) {
		Say(MLLoc_Str(MSG_SES_AUDIOCH), P->Name,
		    (long)AudioCfg.channelCount);
		return;
	}
	if (ML_AqInit(&AQueue) != 0) {
		Say(MLLoc_Str(MSG_SES_AUDIOQMEM), P->Name);
		return;
	}
	DrainQueue();                                  /* 0.1.225: abrir el plugin es lento y el video ya puede estar llegando */
	err = PLG_Open(MLMK_Audio, (CONST_STRPTR)P->AudioPlugin, &APlug);
	DrainQueue();
	if (err != ML_OK) {
		Say(MLLoc_Str(MSG_SES_AUDIOPLUG_NONE), P->Name, (long)err);
		ML_AqFree(&AQueue);
		return;
	}
	APlugOpen = 1;
	caps.Size = sizeof(caps);
	/* Solo se mira que haga estereo. MaxRate es la frecuencia de SALIDA que da el dispositivo (Paula, unos 28 kHz): el plugin
	 * recibe el Opus a 48 kHz y lo remuestrea, asi que compararla con la del flujo era un error (0.1.64). */
	if (MLAudio_GetCaps(APlug.Base, &caps) == ML_OK && caps.MaxChannels < 2) {
		Say(MLLoc_Str(MSG_SES_AUDIOPLUG_2CH), P->Name, APlug.Info.Name);
		return;
	}
	tags[0].ti_Tag = MLAA_SampleRate;      tags[0].ti_Data = (ULONG)AudioCfg.sampleRate;
	tags[1].ti_Tag = MLAA_Channels;        tags[1].ti_Data = (ULONG)AudioCfg.channelCount;
	tags[2].ti_Tag = MLAA_Streams;         tags[2].ti_Data = (ULONG)AudioCfg.streams;
	tags[3].ti_Tag = MLAA_CoupledStreams;  tags[3].ti_Data = (ULONG)AudioCfg.coupledStreams;
	tags[4].ti_Tag = MLAA_Mapping;         tags[4].ti_Data = (ULONG)AudioCfg.mapping;
	tags[5].ti_Tag = MLAA_SamplesPerFrame; tags[5].ti_Data = (ULONG)AudioCfg.samplesPerFrame;
	tags[6].ti_Tag = MLAA_AHIMode;         tags[6].ti_Data = (ULONG)P->AhiUnit;
	tags[7].ti_Tag = MLAA_OutputRate;      tags[7].ti_Data = (ULONG)P->OutputRate;
	tags[8].ti_Tag = MLAA_HighQuality;     tags[8].ti_Data = P->HighQuality ? 1UL : 0UL;
	tags[9].ti_Tag = MLPA_ErrorPtr;        tags[9].ti_Data = (ULONG)&err;
	tags[10].ti_Tag = TAG_DONE;            tags[10].ti_Data = 0;
	Audio = (struct MLAudio *)MLPlug_OpenTagList(APlug.Base, tags);
	DrainQueue();
	if (Audio == NULL) {
		Say(MLLoc_Str(MSG_SES_AUDIOPLUG_OPENFAIL), P->Name, APlug.Info.Name, (long)err);
		return;
	}
	if (P->Volume != 100) {
		struct TagItem v[2];

		v[0].ti_Tag = MLAA_Volume;  v[0].ti_Data = (ULONG)P->Volume;
		v[1].ti_Tag = TAG_DONE;     v[1].ti_Data = 0;
		MLPlug_SetAttrsTagList(APlug.Base, Audio, v);
	}
	Say("%s: audio por el plugin '%s' (%ld Hz, estereo)", P->Name, APlug.Info.Name, (long)AudioCfg.sampleRate);
	AudioQueueOn = 1;                              /* desde aqui el callback copia a la cola */
}

/* Entrega al plugin los paquetes que esperan. Cada uno se saca de la cola con el cerrojo y se toca el plugin sin el. */
static void DrainAudio(void)
{
	int len;

	if (Audio == NULL)
		return;
	for (;;) {
		ObtainSemaphore(&AQLock);
		len = ML_AqPop(&AQueue, AudioBuf);
		ReleaseSemaphore(&AQLock);
		if (len <= 0)
			return;
		if (MLAudio_Play(APlug.Base, Audio, AudioBuf, (LONG)len) == ML_OK)
			AudioPlays++;
		else
			AudioPlayErrs++;
	}
}

/* Cierra el audio y, si se pide, saca sus numeros. Se llama con el nucleo ya parado (nadie mas toca la cola). */
static void CloseAudio(struct MLAudioStats *st, int *haveSt)
{
	*haveSt = 0;
	AudioQueueOn = 0;
	if (Audio != NULL) {
		st->Size = sizeof(*st);
		if (MLAudio_GetStats(APlug.Base, Audio, st) == ML_OK)
			*haveSt = 1;
		MLPlug_Close(APlug.Base, Audio);
		Audio = NULL;
	}
	if (APlugOpen) {
		PLG_Close(&APlug);
		APlugOpen = 0;
	}
	AudioQDrops = AQueue.dropped;                  /* Free pone la cola a cero */
	ML_AqFree(&AQueue);
}

/*
 * Abre el plugin de entrada con la ventana del video (MLVA_Window), esta tarea y una senal propia. Un fallo aqui NO para la
 * sesion: se avisa y el video sigue sin teclado ni raton. Ojo con la pantalla propia: sin entrada no hay forma de salir
 * salvo SECONDS o un Break desde otro sitio, y el aviso lo dice.
 */
/*
 * 0.2.0: la entrada y los mandos NO reservan una senal de tarea cada uno: usan la de la cola (QSigBit), que ya despierta al bucle
 * principal. Cada tarea tiene solo 16 senales de usuario (exec.doc, AllocSignal) y esta las comparten el programa, MUI, los plugins y las bibliotecas
 * (videocodec reserva una propia para esperar). Los plugins solo hacen Signal() sobre la mascara que se les da, y el bucle recorre la cola, la entrada y los
 * mandos en TODAS las vueltas (DrainQueue, DrainInput, DrainPad), asi que da igual que bit lo despierte. SigShared() da el bit comun; SigRelease() lo suelta
 * solo si es propio (nunca el compartido: lo libera el final de StreamRun).
 */
static LONG SigShared(void)
{
	return QSigBit;
}

static void SigRelease(LONG *bit)
{
	if (*bit >= 0 && *bit != QSigBit)
		FreeSignal(*bit);
	*bit = -1;
}

static void OpenInput(void)
{
	LONG err = ML_OK;
	ULONG win = 0;
	struct TagItem tags[7];

	if (P->InputPlugin == NULL)
		return;
	if (Video == NULL) {
		Say(MLLoc_Str(MSG_SES_INPUT_NOVIDEO), P->Name);
		return;
	}
	if (MLPlug_GetAttr(Plug.Base, Video, MLVA_Window, &win) != ML_OK || win == 0) {
		Say(MLLoc_Str(MSG_SES_INPUT_NOWINDOW), P->Name);
		return;
	}
	InSigBit = SigShared();                        /* 0.2.0: la de la cola; ya no se reserva otra */
	if (InSigBit < 0) {
		Say(MLLoc_Str(MSG_SES_INPUT_NOSIGNAL), P->Name);
		return;
	}
	DrainQueue();
	err = PLG_Open(MLMK_Input, (CONST_STRPTR)P->InputPlugin, &IPlug);
	DrainQueue();
	if (err != ML_OK) {
		Say(MLLoc_Str(MSG_SES_INPUT_NOPLUG), P->Name, (long)err);
		SigRelease(&InSigBit);
		return;
	}
	IPlugOpen = 1;
	tags[0].ti_Tag = MLIA_Window;     tags[0].ti_Data = win;
	tags[1].ti_Tag = MLIA_SigTask;    tags[1].ti_Data = (ULONG)FindTask(NULL);
	tags[2].ti_Tag = MLIA_SigMask;    tags[2].ti_Data = 1UL << InSigBit;
	tags[3].ti_Tag = MLIA_GrabMouse;  tags[3].ti_Data = P->GrabMouse ? 1UL : 0UL;
	tags[4].ti_Tag = MLPA_ErrorPtr;   tags[4].ti_Data = (ULONG)&err;
	tags[5].ti_Tag = MLIA_ClickToGrab; tags[5].ti_Data = P->Windowed ? 1UL : 0UL;   /* 0.1.182, API 1.20: en ventana el raton se captura al pulsar dentro */
	tags[6].ti_Tag = TAG_DONE;        tags[6].ti_Data = 0;
	InStream = (struct MLInput *)MLPlug_OpenTagList(IPlug.Base, tags);
	DrainQueue();
	if (InStream == NULL) {
		Say(MLLoc_Str(MSG_SES_INPUT_OPENFAIL),
		    P->Name, IPlug.Info.Name, (long)err);
		PLG_Close(&IPlug);
		IPlugOpen = 0;
		SigRelease(&InSigBit);
		return;
	}
	InSigMask = 1UL << InSigBit;
	Say(MLLoc_Str(MSG_SES_INPUT_VIA), P->Name, IPlug.Info.Name);
}

/*
 * Recoge los sucesos que hay y manda cada uno al nucleo en el acto (K2a: sin cola ni colchon). LiSend* solo encola el paquete
 * en el hilo de entrada del nucleo, asi que no escribe en la red desde aqui. Devuelve 1 si el usuario pidio salir.
 */
static void NoteInputLatency(void)
{
	ULONG us = (ULONG)PltGetMicroseconds() - WakeUs;

	InLatN++;
	InLatSumUs += us;
	if (us > InLatMaxUs)
		InLatMaxUs = us;
}

static int DrainInput(void)
{
	struct MLInputEvent ev;
	struct ML_InputCmd c;
	int rc = 0;

	if (InStream == NULL)
		return 0;
	while (MLInput_Poll(IPlug.Base, InStream, &ev) == 1) {
		switch (ML_InputMap(&ev, &c)) {
		case ML_IC_KEY:
			/* 0.1.227: Ctrl+Alt+Mayus+S enciende y apaga el overlay de estadisticas (como Qt); no se manda al servidor. La S es el VK 0x53 */
			if (c.Code == (short)(ML_IM_KEY_PREFIX | 0x53) &&
			    (c.Modifiers & (ML_IM_MOD_SHIFT | ML_IM_MOD_CTRL | ML_IM_MOD_ALT)) == (ML_IM_MOD_SHIFT | ML_IM_MOD_CTRL | ML_IM_MOD_ALT)) {
				if (c.Action == ML_IM_KEY_DOWN)
					OverlayToggle();
				rc = 0;
				break;
			}
			rc = LiSendKeyboardEvent(c.Code, c.Action, c.Modifiers);
			NoteInputLatency();
			if (c.Action == ML_IM_KEY_DOWN) InKeyDown++; else InKeyUp++;
			break;
		case ML_IC_MOVE:
			rc = LiSendMouseMoveEvent(c.Dx, c.Dy);
			NoteInputLatency();
			InMoves++;
			InSumDx += c.Dx;
			InSumDy += c.Dy;
			break;
		case ML_IC_BUTTON:
			rc = LiSendMouseButtonEvent(c.Action, c.Button);
			NoteInputLatency();
			InButtons++;
			break;
		case ML_IC_SCROLL:
			rc = LiSendScrollEvent(c.Clicks);
			NoteInputLatency();
			InWheel++;
			break;
		case ML_IC_QUIT:
			return 1;
		case ML_IC_PAD:
			InPads++;
			rc = 0;
			break;
		default:
			rc = 0;
			break;
		}
		if (rc != 0)
			InRejected++;
	}
	return 0;
}

/* El plazo del temporizador de la tarea principal: el que pide el que llama, o el ritmo de consulta de los mandos si es menor (docs/MANDOS.md 3.4). */
static ULONG PollWait(ULONG ms)
{
	return (PadPollMs != 0 && PadPollMs < ms) ? PadPollMs : ms;
}

/* Cierra la entrada. Se llama con el nucleo ya parado y ANTES de cerrar el video: el plugin devuelve a la ventana su IDCMP. */
static void CloseInput(void)
{
	if (InStream != NULL) {
		MLPlug_Close(IPlug.Base, InStream);
		InStream = NULL;
	}
	InSigMask = 0;
	if (IPlugOpen) {
		PLG_Close(&IPlug);
		IPlugOpen = 0;
	}
	SigRelease(&InSigBit);                         /* 0.2.0: no libera el bit de la cola */
}

/* TRUE si a y b son la misma palabra sin mirar mayusculas (solo ASCII). */
static int SameWordNC(const char *a, const char *b)
{
	while (*a != 0 && *b != 0) {
		char x = *a++, y = *b++;

		if (x >= 'A' && x <= 'Z')
			x = (char)(x + 32);
		if (y >= 'A' && y <= 'Z')
			y = (char)(y + 32);
		if (x != y)
			return 0;
	}
	return *a == 0 && *b == 0;
}

/*
 * Abre UNA fuente de mandos (un plugin de la clase MLMK_Pad) y suma sus mandos a *count y su ritmo de consulta a *poll (el menor distinto de 0).
 * Un fallo NO para la sesion: se avisa y esa fuente se salta. Devuelve 1 si la fuente quedo abierta. docs/MANDOS.md 3.8.
 */
static int OpenPadSrc(const char *name, ULONG *count, ULONG *poll)
{
	struct PadSrc *s = &PadSrcs[PadSrcN];
	LONG err = ML_OK;
	ULONG c = 0, pm = 0;
	struct TagItem tags[4];

	PadTrace("OpenPadSrc '%s': antes de PLG_Open", name);
	err = PLG_Open(MLMK_Pad, (CONST_STRPTR)name, &s->Plug);
	PadTrace("OpenPadSrc: PLG_Open devuelve %ld, base $%08lx", (long)err, (unsigned long)s->Plug.Base);
	if (err != ML_OK) {
		Say(MLLoc_Str(MSG_SES_PAD_NOPLUG), P->Name, name, (long)err);
		return 0;
	}
	s->Open = 1;
	tags[0].ti_Tag = MLIA_SigTask;  tags[0].ti_Data = (ULONG)FindTask(NULL);
	tags[1].ti_Tag = MLIA_SigMask;  tags[1].ti_Data = 1UL << PadSigBit;
	tags[2].ti_Tag = MLPA_ErrorPtr; tags[2].ti_Data = (ULONG)&err;
	tags[3].ti_Tag = TAG_DONE;      tags[3].ti_Data = 0;
	PadTrace("OpenPadSrc: antes de MLPlug_OpenTagList");
	s->Stream = (struct MLInput *)MLPlug_OpenTagList(s->Plug.Base, tags);
	PadTrace("OpenPadSrc: MLPlug_OpenTagList devuelve $%08lx (error %ld)", (unsigned long)s->Stream, (long)err);
	if (s->Stream == NULL) {
		Say(MLLoc_Str(MSG_SES_PAD_OPENFAIL), P->Name, s->Plug.Info.Name, (long)err);
		PLG_Close(&s->Plug);
		s->Open = 0;
		return 0;
	}
	/* Un plugin que no sabe contar mandos o decir su ritmo (MLERR_UNSUPPORTED) se trata como "ninguno" (API 1.11). */
	if (MLPlug_GetAttr(s->Plug.Base, s->Stream, MLIA_PadCount, &c) != ML_OK)
		c = 0;
	if (MLPlug_GetAttr(s->Plug.Base, s->Stream, MLIA_PollMs, &pm) != ML_OK)
		pm = 0;
	PadTrace("OpenPadSrc: GetAttr dio PadCount %lu, PollMs %lu", (unsigned long)c, (unsigned long)pm);
	NoteDeclared("mandos", s->Plug.Base, s->Stream, s->Plug.Info.ApiMinor);     /* 0.3.5: gip declara una senal POR MANDO abierto */
	PadSlotSnap(PadSrcN, 1);
	Say("%s: mandos por el plugin '%s': %lu presentes%s", P->Name, s->Plug.Info.Name, (unsigned long)c,
	    pm ? "" : " (el plugin avisa por senal)");
	*count += c;
	if (pm != 0 && (*poll == 0 || pm < *poll))
		*poll = pm;
	PadSrcN++;
	return 1;
}

/*
 * Abre los plugins de mandos ANTES de /launch (docs/MANDOS.md 3.2 y 3.8): hace falta saber cuantos mandos hay para decirselo al servidor en
 * la peticion (mascara de /launch, como Moonlight Embedded). No usan ventana. "auto" abre TODOS los de la clase MLMK_Pad (hasta ML_PAD_SRC);
 * un nombre, solo ese. Un fallo aqui NO para la sesion: se avisa y sigue con lo que haya (o sin mandos). Aunque no haya ningun mando
 * enchufado, las fuentes quedan abiertas y se consultan: un mando que llegue despues se anuncia como llegada (cambio en caliente).
 * Devuelve la mascara para lp.gamepadMask (0 si no hay mandos o no hay plugin).
 */
static unsigned short OpenPad(void)
{
	ULONG count = 0, poll = 0;

	if (P->PadPlugin == NULL || P->PadPlugin[0] == 0)
		return 0;
	PadTraceStart();
	PadSigBit = SigShared();                       /* 0.2.0: la de la cola; ya no se reserva otra */
	if (PadSigBit < 0) {
		Say(MLLoc_Str(MSG_SES_PAD_NOSIGNAL), P->Name);
		return 0;
	}
	if (SameWordNC(P->PadPlugin, "auto")) {
		char names[ML_PAD_SRC][PLG_LIST_NAME];
		ULONG n = PLG_List(MLMK_Pad, names, ML_PAD_SRC), i;

		if (n == 0)
			Say(MLLoc_Str(MSG_SES_PAD_NOPLUGS), P->Name);
		for (i = 0; i < n && PadSrcN < ML_PAD_SRC; i++)
			(void)OpenPadSrc(names[i], &count, &poll);
	} else {
		(void)OpenPadSrc(P->PadPlugin, &count, &poll);
	}
	if (PadSrcN == 0) {
		SigRelease(&PadSigBit);
		return 0;
	}
	PadPollMs = poll;
	PadSigMask = 1UL << PadSigBit;
	PadAtLaunch = count;
	ML_PadMapInit(&PadMap, P->PadStick);
	ML_PadMapSetDeadZone(&PadMap, P->PadDead);
	PadTrace("OpenPad: tabla de fuentes $%08lx, PadSrcN $%08lx, copia de al abrir $%08lx", (unsigned long)PadSrcs, (unsigned long)&PadSrcN, (unsigned long)PadSlotSaved);
	PadGuard("fin de OpenPad");
	PadTrace("OpenPad terminado: %lu fuentes, %lu presentes, mascara de /launch $%04x", (unsigned long)PadSrcN, (unsigned long)count, (unsigned)ML_PadMaskForCount(count));
	Say("%s: mandos: %lu fuentes, %lu presentes", P->Name, (unsigned long)PadSrcN, (unsigned long)count);
	if (poll)
		Say("%s: mandos: se consulta cada %lu ms", P->Name, (unsigned long)poll);
	return ML_PadMaskForCount(count);
}

static int PadSrcHasTriggers(ULONG si);   /* 0.3.10: se define mas abajo, junto a la entrega de vibracion */

/* Manda al nucleo lo que dice un ML_PadCmd. Cuenta los rechazos. */
static void SendPadCmd(const struct ML_PadCmd *c)
{
	int rc = 0;

	PadTrace("SendPadCmd: antes, tipo %d, mando %u, mascara $%04x", (int)c->Kind, (unsigned)c->Number, (unsigned)c->Mask);
	switch (c->Kind) {
	case ML_PC_ARRIVAL:
		{
			unsigned short caps = c->Caps;

			/* 0.3.10: el servidor solo manda vibracion de gatillos a un cliente que lo declara; se declara si el plugin de ese mando la tiene */
			if (c->Number < ML_PM_MAX && PadMap.Used[c->Number] && PadSrcHasTriggers((ULONG)(PadMap.PluginIndex[c->Number] >> 8)))
				caps |= LI_CCAP_TRIGGER_RUMBLE;
			rc = LiSendControllerArrivalEvent(c->Number, c->Mask, c->Type, (uint32_t)c->Supported, caps);
		}
		if (c->AlsoState && rc == 0)
			rc = LiSendMultiControllerEvent(c->Number, c->Mask, c->Buttons, c->Lt, c->Rt, c->Lx, c->Ly, c->Rx, c->Ry);
		break;
	case ML_PC_STATE:
		rc = LiSendMultiControllerEvent(c->Number, c->Mask, c->Buttons, c->Lt, c->Rt, c->Lx, c->Ly, c->Rx, c->Ry);
		break;
	case ML_PC_REMOVE:
		rc = LiSendMultiControllerEvent(c->Number, c->Mask, 0, 0, 0, 0, 0, 0, 0);
		break;
	case ML_PC_FULL:
		Say("%s: mandos: ya hay %d mandos, uno mas se descarta", P->Name, ML_PM_MAX);   /* solo la tarea principal llega aqui */
		break;
	default:
		break;
	}
	PadTrace("SendPadCmd: despues, rc %d", rc);
	if (rc != 0)
		PadRejected++;
}

/*
 * Recoge los sucesos de mando de UNA fuente y manda cada uno en el acto (sin cola ni colchon), como DrainInput.
 * El Index que ve padmap.c es (fuente << 8) | Index del plugin, para que dos fuentes con su "mando 0" no choquen (docs/MANDOS.md 3.8).
 * 0.1.156: funcion aparte (ver PadGuardSrc); la base y el flujo se copian a variables locales UNA vez y
 * la llamada a Poll usa esas copias, no la ficha. En los 3 primeros Poll se compara lo que ve la llamada con la tabla.
 */
static void DrainPadSrc(ULONG si)
{
	struct MLInputEvent ev;
	struct ML_PadCmd c;
	struct PadSrc *s = &PadSrcs[si];
	struct Library *base = s->Plug.Base;
	struct MLInput *in = s->Stream;

	if (in == NULL || base == NULL)
		return;
	for (;;) {
		LONG pr;
		int tr = (PadPollN < PADTRACE_POLLS);

		PadPollN++;
		PadGuard("DrainPad, justo antes de Poll");
		if (PadPollN <= 3) {
			PadSlotSnap(si, 0);
			PadCallTrace("DrainPad: antes de Poll", si, s, &ev);
			PadTrace("DrainPad: la llamada usa base $%08lx flujo $%08lx; la tabla dice base $%08lx flujo $%08lx; s $%08lx tabla $%08lx",
			         (unsigned long)base, (unsigned long)in, (unsigned long)PadSrcs[si].Plug.Base, (unsigned long)PadSrcs[si].Stream,
			         (unsigned long)s, (unsigned long)&PadSrcs[si]);
		}
		if (tr || (PadPollN % PADTRACE_EVERY) == 0)
			PadTrace("DrainPad: Poll #%lu de la fuente %lu, antes", (unsigned long)PadPollN, (unsigned long)si);
		pr = MLInput_Poll(base, in, &ev);
		if (tr)
			PadTrace("DrainPad: Poll #%lu devuelve %ld", (unsigned long)PadPollN, (long)pr);
		if (pr != 1)
			break;
		PadTrace("DrainPad: suceso tipo %lu", (unsigned long)ev.Type);
		PadSeen++;
		if (ev.Type == MLIT_Pad)
			ev.u.Pad.Index = (UWORD)((si << 8) | (ev.u.Pad.Index & 0xFF));
		else if (ev.Type == MLIT_PadArrival)
			ev.u.Arrival.Index = (UWORD)((si << 8) | (ev.u.Arrival.Index & 0xFF));
		PadTrace("DrainPad: antes de ML_PadMapEvent");
		if (ML_PadMapEvent(&PadMap, &ev, &c) != ML_PC_NONE) {
			PadTrace("DrainPad: ML_PadMapEvent da tipo %d", (int)c.Kind);
			SendPadCmd(&c);
			if (c.Kind != ML_PC_FULL)
				NoteInputLatency();        /* WakeUs vale: se llega aqui desde el bucle principal */
		}
	}
}

/* Recoge los sucesos de mando que hay en TODAS las fuentes y manda cada uno en el acto (sin cola ni colchon), como DrainInput. */
static void DrainPad(void)
{
	ULONG si;

	for (si = 0; si < PadSrcN; si++)
		DrainPadSrc(si);
}

/* Entrega al plugin de cada mando la vibracion que el servidor pidio. Tarea principal. El Index del padmap es (fuente << 8) | Index del plugin. */
/* 0.1.156: acceso a una fuente fuera del bucle de DeliverRumble (ver PadGuardSrc). 1 si la fuente existe y esta abierta. */
static int PadSrcIsOpen(ULONG si)
{
	return si < PadSrcN && PadSrcs[si].Stream != NULL;
}

/* 0.3.10: 1 si el plugin de esa fuente tiene RumbleTriggers (API >= 1.31 Y la tabla llega a la posicion 19: es una funcion OPCIONAL, y un plugin con ApiMinor 31 puede tener la tabla de 18). */
static int PadSrcHasTriggers(ULONG si)
{
	struct PadSrc *s;

	if (si >= PadSrcN)
		return 0;
	s = &PadSrcs[si];
	return s->Plug.Base != NULL && s->Stream != NULL && s->Plug.Info.ApiMinor >= 31 && (ULONG)s->Plug.Base->lib_NegSize >= (4 + 19) * 6;
}

static LONG PadSrcRumbleTriggers(ULONG si, ULONG pad, ULONG left, ULONG right)
{
	struct PadSrc *s = &PadSrcs[si];

	return MLInput_RumbleTriggers(s->Plug.Base, s->Stream, pad, left, right);
}

static LONG PadSrcRumble(ULONG si, ULONG pad, ULONG low, ULONG high)
{
	struct PadSrc *s = &PadSrcs[si];
	struct Library *base = s->Plug.Base;
	struct MLInput *in = s->Stream;

	return MLInput_Rumble(base, in, pad, low, high);
}

static void DeliverRumble(void)
{
	ULONG n;

	for (n = 0; n < ML_PM_MAX; n++) {
		unsigned short low, high, idx;
		ULONG si;
		LONG rc;

		if (!RumbleDirty[n])
			continue;
		RumbleDirty[n] = 0;
		low = RumbleLow[n];
		high = RumbleHigh[n];
		if (!PadMap.Used[n])
			continue;                               /* mando que no esta (el servidor puede pedirlo): nada que hacer */
		idx = PadMap.PluginIndex[n];
		si = (ULONG)(idx >> 8);
		if (!PadSrcIsOpen(si))
			continue;
		PadTrace("DeliverRumble: antes, mando %lu, fuente %lu, bajo %u, alto %u", (unsigned long)n, (unsigned long)si, (unsigned)low, (unsigned)high);
		rc = PadSrcRumble(si, (ULONG)(idx & 0xFF), low, high);
		PadTrace("DeliverRumble: devuelve %ld", (long)rc);
		if (rc == ML_OK)
			RumbleSent++;
		else if (rc != MLERR_UNSUPPORTED && rc != MLERR_NODEVICE)
			RumbleFail++;
	}
	/* 0.3.10: gatillos, aparte porque llegan en otra llamada del servidor */
	for (n = 0; n < ML_PM_MAX; n++) {
		unsigned short left, right, idx;
		ULONG si;
		LONG rc;

		if (!RumbleTrigDirty[n])
			continue;
		RumbleTrigDirty[n] = 0;
		left = RumbleTrigL[n];
		right = RumbleTrigR[n];
		if (!PadMap.Used[n])
			continue;
		idx = PadMap.PluginIndex[n];
		si = (ULONG)(idx >> 8);
		if (!PadSrcIsOpen(si))
			continue;
		if (!PadSrcHasTriggers(si)) {
			RumbleTrigSkipped++;                   /* el plugin no tiene gatillos: se ignora, no es un error */
			continue;
		}
		PadTrace("DeliverRumble: gatillos antes, mando %lu, fuente %lu, izq. %u, der. %u", (unsigned long)n, (unsigned long)si, (unsigned)left, (unsigned)right);
		rc = PadSrcRumbleTriggers(si, (ULONG)(idx & 0xFF), left, right);
		PadTrace("DeliverRumble: gatillos devuelve %ld", (long)rc);
		if (rc == ML_OK)
			RumbleTrigSent++;
		else if (rc != MLERR_UNSUPPORTED && rc != MLERR_NODEVICE)
			RumbleFail++;
	}
}

/* Da de baja los mandos que sigan presentes. Se llama con el nucleo todavia en marcha (despues de LiStopConnection no se puede mandar). */
static void RemoveAllPads(void)
{
	struct ML_PadCmd c;

	if (PadSrcN == 0)
		return;
	PadTrace("RemoveAllPads: empieza");
	while (ML_PadMapNextRemoval(&PadMap, &c))
		SendPadCmd(&c);
	PadTrace("RemoveAllPads: termina");
}

/* Cierra UNA fuente (funcion aparte por lo mismo que PadGuardSrc). */
static void ClosePadSrc(ULONG si)
{
	struct PadSrc *s = &PadSrcs[si];
	struct Library *base = s->Plug.Base;
	struct MLInput *in = s->Stream;

	if (in != NULL) {
		PadTrace("ClosePad: fuente %lu, antes de MLPlug_Close", (unsigned long)si);
		MLPlug_Close(base, in);
		PadTrace("ClosePad: fuente %lu, MLPlug_Close hecho", (unsigned long)si);
		s->Stream = NULL;
	}
	if (s->Open) {
		PLG_Close(&s->Plug);
		PadTrace("ClosePad: fuente %lu, PLG_Close hecho", (unsigned long)si);
		s->Open = 0;
	}
}

static void ClosePad(void)
{
	ULONG si;

	for (si = 0; si < PadSrcN; si++)
		ClosePadSrc(si);
	PadSrcN = 0;
	PadSigMask = 0;
	SigRelease(&PadSigBit);                        /* 0.2.0: no libera el bit de la cola */
}

static void ResetState(void)
{
	int ti;

	memset(PadSrcs, 0, sizeof(PadSrcs));
	memset(PadSlotSaved, 0, sizeof(PadSlotSaved));
	PadTracePath = NULL;
	PadSrcN = 0;
	PadSigBit = -1;
	PadSigMask = 0;
	PadPollMs = 0;
	PadRejected = PadSeen = PadAtLaunch = 0;
	RumbleCalls = RumbleSent = RumbleFail = 0;
	memset((void *)RumbleDirty, 0, sizeof(RumbleDirty));
	RumbleTrigCalls = RumbleTrigSent = RumbleTrigSkipped = 0;
	memset((void *)RumbleTrigDirty, 0, sizeof(RumbleTrigDirty));
	memset(&PadMap, 0, sizeof(PadMap));
	InStream = NULL;
	IPlugOpen = 0;
	InSigBit = -1;
	InSigMask = 0;
	InKeyDown = InKeyUp = InMoves = InButtons = InWheel = InPads = InRejected = 0;
	InSumDx = InSumDy = 0;
	WakeUs = 0;
	InLatN = InLatSumUs = InLatMaxUs = 0;
	AudioCfgOk = 0;
	AudioQueueOn = 0;
	Audio = NULL;
	APlugOpen = 0;
	AudioPlays = AudioPlayErrs = AudioQDrops = 0;
	RingHead = RingTail = 0;
	Frames = IdrFrames = VideoBytes = AudioSamples = AudioBytes = 0;
	FirstFrameMs = 0;
	Terminated = TermCode = 0;
	ActiveCodec = NegotiatedCodec = 0;               /* 0.3.41 */
	CodecNote[0] = 0;                                /* 0.4 */
	CodecNoteAt = 0;
	CodecNoteOn = 0;
	CodecMismatch = 0;
	ConnPoor = StageFailNo = StageFailErr = 0;       /* 0.3.1 */
	Stopping = 0;
	StopSkipped = 0;
	ML_EnetGoodbye(0);                               /* 0.3.1: un ENOBUFS durante el stream vuelve a cortar, como en el nucleo original */
	WarnShown = 0;
	WarnSentMs = 0;
	EndText[0] = 0;
	{
		char sb[8];

		StopBudgetOn = 1;                                /* SetEnv ML_STOPBUDGET 0 devuelve la parada y DrainQueue a como eran en la 0.2.4 */
		if (GetVar((CONST_STRPTR)"ML_STOPBUDGET", (STRPTR)sb, (LONG)sizeof(sb), 0) >= 0 && sb[0] == '0')
			StopBudgetOn = 0;
	}
	Video = NULL;
	PlugOpen = 0;
	SeenDropped = WaitKey = Submitted = NeedKeys = SkippedDelta = 0;
	VideoErr = 0;
	QueueDrops = 0;
	SlowN = SubCalls = SubSumUs = SubMaxUs = SubSlow = FirstSubUs = HaveFirstSub = LoopT0Ms = 0;   /* L1g */
	TlOpenMs = TlLaunchStartMs = TlLaunchEndMs = TlConnMs = TlFirstIdrMs = TlFirstSubMs = TlShownMs = 0;   /* L1j */
	for (ti = 0; ti < STAGE_MAX; ti++)
		TlStageStartMs[ti] = TlStageDoneMs[ti] = 0;
	LastArrivalMs = 0;
	ML_StatInit(&HostLat);
	ML_StatInit(&RecvUs);
	ML_StatInit(&RttStat);
	NetDropped = LastFrameNo = RttVar = 0;
	HaveFrameNo = 0;
	memset(&Tls, 0, sizeof(Tls));
}

/*
 * Tasa de bits automatica: la regla de Moonlight Embedded 2.7.1 (src/config.c, al final de config_parse):
 * se mira el numero de pixeles y se multiplica por fps/30. Los 16:10 se cuentan con el tramo de su 16:9 (por eso
 * 1280x800 entra en el de 1366x768). Con bitrate dado por el usuario no se usa.
 */
int ML_StreamAutoBitrate(int width, int height, int fps)
{
	long pixels = (long)width * (long)height;
	long base;

	if (pixels <= 640L * 360L)
		base = 1000;
	else if (pixels <= 854L * 480L)
		base = 1500;
	else if (pixels <= 1366L * 768L)
		base = 5000;
	else if (pixels <= 1920L * 1200L)
		base = 10000;
	else if (pixels <= 2560L * 1600L)
		base = 20000;
	else
		base = 40000;
	return (int)((base * (long)fps) / 30L);
}

/* Igualdad de texto sin distinguir mayusculas (solo ASCII; los nombres con acentos se comparan byte a byte). */
static int SameName(const char *a, const char *b)
{
	for (; *a != 0 && *b != 0; a++, b++) {
		char x = *a, y = *b;

		if (x >= 'A' && x <= 'Z')
			x = (char)(x + ('a' - 'A'));
		if (y >= 'A' && y <= 'Z')
			y = (char)(y + ('a' - 'A'));
		if (x != y)
			return 0;
	}
	return *a == 0 && *b == 0;
}

/*
 * El id de la aplicacion que se pide. Con AppName vacio o NULL vale AppId. Si AppName son solo
 * cifras es el id y no se pregunta nada al servidor; si no, se busca por nombre en /applist.
 * Devuelve 0 con *appId puesto; ML_STREAM_BAD si el nombre no existe (escribe los que hay); ML_STREAM_WARN si falla la red.
 */
static long ResolveApp(const char *host, int httpsPort, const ML_TlsConfig *tc, long *appId)
{
	const char *name = P->AppName;
	const char *c;
	int total = 0, n, i, digits = 1;

	if (name == NULL || name[0] == 0) {
		*appId = P->AppId;
		return 0;
	}
	for (c = name; *c != 0; c++)
		if (*c < '0' || *c > '9')
			digits = 0;
	if (digits && (c - name) <= 9) {          /* hasta 9 cifras: cabe sin desbordar un LONG */
		long v = 0;

		for (c = name; *c != 0; c++)
			v = v * 10 + (*c - '0');
		*appId = v;
		return 0;
	}
	n = ML_AppListGetTls(host, (unsigned short)httpsPort, 10000, Apps, MAX_APPS, &total, InfoBuf, INFO_SIZE, &Tls, tc);
	if (n < 0) {
		PrintNetError("applist (HTTPS)", n, NULL);
		return ML_STREAM_WARN;
	}
	for (i = 0; i < n; i++) {
		if (Apps[i].idOk && SameName(Apps[i].title, name)) {
			*appId = Apps[i].id;
			Say("%s: aplicacion \"%s\" = id %ld", P->Name, Apps[i].title, Apps[i].id);
			return 0;
		}
	}
	Say(MLLoc_Str(MSG_SES_APP_UNKNOWN), P->Name, name);
	for (i = 0; i < n; i++)
		Say("  %s%s", Apps[i].title, Apps[i].idOk ? "" : " (id que no es un entero de 32 bits)");
	if (total > n)
		Say("  (solo se muestran %ld de %ld)", (long)n, (long)total);
	if (n == 0)
		Say(MLLoc_Str(MSG_SES_APP_NONE));
	return ML_STREAM_BAD;
}

static long StreamRun(const struct ML_StreamParams *params);

static int Verdict;   /* 0.1.253: ML_VERDICT_* de la ultima sesion */

int ML_StreamVerdict(void)
{
	return Verdict;
}

/*
 * 0.3.1: el aviso de FIN. Se monta con el catalogo abierto (por eso aqui y no en el accesor) y se guarda en EndText.
 * Solo hay aviso si algo fallo: una etapa del arranque o el nucleo cerro la conexion con un codigo distinto de 0 (0 = el servidor cerro la aplicacion, fin
 * normal). Que el usuario pare (Desconectar, Ctrl-C, SECONDS) no lo produce.
 */
/*
 * 0.3.1 (patch 3, como Qt): el codigo de error en hexadecimal cuando su valor absoluto pasa de 1000 (codigos de sistema o de SSL), decimal si no.
 * El texto sale del catalogo con "%ld": aqui se cambia por "%s" en una copia para no tocar los catalogos.
 */
static void CodeStr(char *out, unsigned long size, long code)
{
	if (code > 1000 || code < -1000)
		snprintf(out, size, "0x%08lX", (unsigned long)code);
	else
		snprintf(out, size, "%ld", code);
}

static void FmtLdToS(char *dst, unsigned long size, const char *fmt)
{
	unsigned long i = 0;

	while (*fmt != 0 && i + 2 < size) {
		if (fmt[0] == '%' && fmt[1] == 'l' && fmt[2] == 'd') {
			dst[i++] = '%';
			dst[i++] = 's';
			fmt += 3;
		} else {
			dst[i++] = *fmt++;
		}
	}
	dst[i] = 0;
}

/* 0.3.1 (patch 3, como Qt): anade al aviso los puertos que hay que revisar (LiGetPortFlags*, sin red). Es texto neutro ("UDP 47998, UDP 48000"). */
static void EndPortsAppend(unsigned int flags)
{
	char ports[96];
	unsigned long n;

	if (flags == 0)
		return;
	ports[0] = 0;
	LiStringifyPortFlags(flags, ", ", ports, (int)sizeof(ports));
	if (ports[0] == 0)
		return;
	n = 0;
	while (EndText[n] != 0)
		n++;
	if (n + 2 < sizeof(EndText))
		snprintf(EndText + n, sizeof(EndText) - n, "\n%s", ports);
}

static void EndNoticeBuild(void)
{
	const char *t = NULL;
	char fmt[160], cs[24];

	EndText[0] = 0;
	if (StageFailNo != 0) {
		FmtLdToS(fmt, sizeof(fmt), MLLoc_Str(MSG_END_STAGE));
		CodeStr(cs, sizeof(cs), (long)StageFailErr);
		snprintf(EndText, sizeof(EndText), fmt, StatusStageName((int)StageFailNo), cs);
		EndPortsAppend(LiGetPortFlagsFromStage((int)StageFailNo));
		return;
	}
	if (!Terminated || TermCode == 0)
		return;
	switch (TermCode) {
	case ML_ERROR_NO_VIDEO_TRAFFIC:           t = MLLoc_Str(MSG_END_NOVIDEO); break;
	case ML_ERROR_NO_VIDEO_FRAME:             t = MLLoc_Str(MSG_END_NOFRAME); break;
	case ML_ERROR_UNEXPECTED_EARLY_TERMINATION:
	case ML_ERROR_PROTECTED_CONTENT:          t = MLLoc_Str(MSG_END_HOSTCUT); break;
	case ML_ERROR_FRAME_CONVERSION:           t = MLLoc_Str(MSG_END_CONVERT); break;
	default:                                  break;
	}
	if (t != NULL) {
		snprintf(EndText, sizeof(EndText), "%s", t);
		EndPortsAppend(LiGetPortFlagsFromTerminationErrorCode((int)TermCode));
	} else {
		FmtLdToS(fmt, sizeof(fmt), MLLoc_Str(MSG_END_CODE));
		CodeStr(cs, sizeof(cs), (long)TermCode);
		snprintf(EndText, sizeof(EndText), fmt, cs);
	}
}

/* Lo que debe ensenar el programa al volver (texto con '\n' entre frases); 0 = nada que ensenar. Vale tras ML_StreamRun. */
int ML_StreamEndNotice(char *out, unsigned long size)
{
	unsigned long i;

	if (out == NULL || size == 0)
		return 0;
	for (i = 0; i + 1 < size && EndText[i] != 0; i++)
		out[i] = EndText[i];
	out[i] = 0;
	return i > 0 ? 1 : 0;
}

/* 0.1.252: el catalogo de idioma esta abierto durante toda la sesion (los avisos de antes de iniciar la capa tambien salen de el). */
long ML_StreamRun(const struct ML_StreamParams *params)
{
	long r;

	Verdict = ML_VERDICT_NONE;
	MLLoc_Open();
	r = StreamRun(params);
	EndNoticeBuild();                               /* 0.3.1 */
	if (EndText[0] != 0 && params->Say != NULL) {
		char flat[sizeof(EndText)];
		unsigned long i;

		for (i = 0; EndText[i] != 0 && i + 1 < sizeof(flat); i++)
			flat[i] = EndText[i] == '\n' ? ' ' : EndText[i];
		flat[i] = 0;
		(params->Say)(flat, params->SayUser);   /* entre parentesis: Say es una macro (SayLog) */        /* tambien en la consola o el registro, con GUI o sin ella */
	}
	MLLoc_Close();
	return r;
}

static long StreamRun(const struct ML_StreamParams *params)
{
	const char *host;
	ML_ServerInfo si;
	long hevcMask;                          /* 0.4: codecModeSupport del servidor, sin HEVC si MaxLumaPixelsHEVC es 0 */
	ML_TlsConfig tc;
	ML_LaunchParams lp;
	ML_LaunchResult lr;
	STREAM_CONFIGURATION sc;
	SERVER_INFORMATION srv;
	CONNECTION_LISTENER_CALLBACKS cl;
	DECODER_RENDERER_CALLBACKS dr;
	AUDIO_RENDERER_CALLBACKS ar;
	int rc, haveInit = 0, launched = 0, started = 0;
	long ret = ML_STREAM_OK;
	int httpsPort = DEFAULT_HTTPS_PORT, serverLen, ticks = 0, shownSecs = 0, haveService = 0;
	ULONG t0, got, timerSig, serviceSig = 0, pulseSig = 0, elapsed = 0, runSecs;
	LONG PulseBit = -1;
	ULONG extMask = 0;
	int stopReq = 0;
	struct MLVideoStats vst;
	int haveStats = 0, CadDone = 0, paceDone = 0;
	ULONG pulsesTotal = 0, pulsesJoined = 0;
	struct MLAudioStats ast;
	int haveAst = 0;
	long appId = 0, bitrate;
	/* 0.1.81 (L1a): CPU libre */
	int loadOn = 0, logSecs = 0, ovSecs = 0;
	ULONG loadBaseCount = 0, loadBaseMs = 0, loadLastCount = 0, loadLastMs = 0;
	long cpuMin = 101, cpuLast = -1, cpuN = 0, rttLast = -1;
	ULONG cpuSum = 0;

	P = params;
	host = P->Host;
	LogPath = NULL;                                /* 0.3.41: el de una sesion anterior (el GUI hace varias) no vale */
	if (P->LogLevel > 0)                           /* 0.3.41: misc.log; apagado por omision */
		LogStart();
	ML_ThreadSetTrace(LogThread);   /* 0.1.141: cada hilo del nucleo al registro, con la direccion de su tarea */
	ResetState();
	InitSemaphore(&RingLock);
	InitSemaphore(&QLock);
	InitSemaphore(&AQLock);
	ML_FqInit(&Queue);
	ML_HistInit(&ArrHist);
	ML_HistInit(&WaitHist);
	ML_HistInit(&LoopHist);
	ML_HistInit(&TimerHist);
	TimerArmed = 0;
	TimerSumUs = TimerMaxUs = 0;
	MainTask = FindTask(NULL);
	SigProbeInit();                                /* 0.1.332 (TEMPORAL) */
	SigProbe("al entrar en la sesion");
	QSigBit = AllocSignal(-1);
	if (QSigBit < 0 || ML_TickOpen() != 0) {
		Say(MLLoc_Str(MSG_SES_NOSIGTIMER), P->Name);
		if (QSigBit >= 0)
			FreeSignal(QSigBit);
		ML_TickClose();
		LogStop();
		return ML_STREAM_FAIL;
	}
	timerSig = ML_TickMask();
	SigProbe("tras la cola y el temporizador");    /* 0.1.332 (TEMPORAL) */

	/* 1. la capa (hilos, AmiSSL, sockets, ENet). LiStartConnection la vuelve a llamar: esta contada (S1). */
	rc = initializePlatform();
	if (rc != 0) {
		Say(MLLoc_Str(MSG_ACT_NETINIT_FAIL), P->Name, (long)rc);
		ML_TickClose();
		FreeSignal(QSigBit);
		LogStop();
		return ML_STREAM_FAIL;
	}
	haveInit = 1;
	SigProbe("tras la capa de plataforma y red");  /* 0.1.332 (TEMPORAL) */

	/* 2. identidad, server.pem y serverinfo */
	rc = ML_IdentityLoad(&Id, P->KeyDir);
	if (rc != 0 || Id.certLen <= 0) {
		Say(MLLoc_Str(MSG_SES_NOID), P->Name, P->KeyDir, P->KeyDir);
		ret = ML_STREAM_BAD;
		goto out;
	}
	serverLen = ML_IdentityLoadServerCertFor(ServerPem, (int)sizeof(ServerPem), P->KeyDir, P->Host, P->Port, NULL);
	if (serverLen <= 0) {
		Say(MLLoc_Str(MSG_SES_NOCERT), P->Name, P->Host, P->KeyDir, P->Host,
		    P->KeyDir);
		ret = ML_STREAM_BAD;
		goto out;
	}
	Say("%s: servidor %s:%ld", P->Name, host, (long)P->Port);
	ML_SockMark("sesion: antes de ServerInfoGet");   /* 0.2.3 (TEMPORAL) */
	rc = ML_ServerInfoGet(host, P->Port, 5000, &si, InfoBuf, INFO_SIZE);
	if (rc != 0) {
		PrintNetError("serverinfo", rc, NULL);
		ret = ML_STREAM_WARN;
		goto out;
	}
	httpsPort = si.httpsPort > 0 ? (int)si.httpsPort : DEFAULT_HTTPS_PORT;
	Say("  appversion %s, HttpsPort %ld, currentgame %ld, codecs 0x%lx", si.appVersion, (long)httpsPort,
	    (long)si.currentGame, (unsigned long)si.codecModeSupport);

	tc.clientCertPem = Id.certPem;
	tc.clientCertLen = Id.certLen;
	tc.clientKeyPem = Id.keyPem;
	tc.clientKeyLen = Id.keyLen;
	tc.serverCertPem = ServerPem;
	tc.serverCertLen = serverLen;

	/* 2b. la aplicacion: por nombre se busca en /applist, antes de abrir la pantalla ni lanzar nada */
	ML_SockMark("sesion: antes de ResolveApp");      /* 0.2.3 (TEMPORAL) */
	rc = (int)ResolveApp(host, httpsPort, &tc, &appId);
	ML_SockMark("sesion: despues de ResolveApp");    /* 0.2.3 (TEMPORAL) */
	if (rc != 0) {
		ret = rc;
		goto out;
	}

	/* 3. configuracion del flujo */
	LiInitializeStreamConfiguration(&sc);
	sc.width = P->Width;
	sc.height = P->Height;
	sc.fps = P->Fps;
	bitrate = P->Bitrate > 0 ? P->Bitrate : ML_StreamAutoBitrate(P->Width, P->Height, P->Fps);
	sc.bitrate = (int)bitrate;
	SessKbps = (ULONG)bitrate;                       /* 0.3.1 */
	sc.packetSize = P->PacketSize;
	sc.streamingRemotely = P->Remote == ML_REMOTE_REMOTE ? STREAM_CFG_REMOTE :
	                       P->Remote == ML_REMOTE_AUTO ? STREAM_CFG_AUTO : STREAM_CFG_LOCAL;
	sc.audioConfiguration = AUDIO_CONFIGURATION_STEREO;
	sc.supportedVideoFormats = VIDEO_FORMAT_H264;
	sc.clientRefreshRateX100 = sc.fps * 100;
	sc.colorSpace = COLORSPACE_REC_709;
	sc.colorRange = COLOR_RANGE_LIMITED;
	sc.encryptionFlags = P->Encrypt ? ENCFLG_ALL : ENCFLG_NONE;

	/* clave e IV de la entrada remota: los mismos en /launch y en el nucleo */
	memset(&lp, 0, sizeof(lp));
	if (ML_Random(lp.riKey, 16) != 0 || ML_Random(lp.riKeyIv, 4) != 0) {
		Say(MLLoc_Str(MSG_SES_NORANDOM), P->Name);
		ret = ML_STREAM_FAIL;
		goto out;
	}
	memcpy(sc.remoteInputAesKey, lp.riKey, 16);
	memcpy(sc.remoteInputAesIv, lp.riKeyIv, 16);

	/* L1b: calibrar la CPU libre con la maquina en reposo (aun no hay conexion), 1 s. 0.1.89 (MEDIDAS.md 14.3): ANTES de abrir la pantalla, para que ese segundo no cuente como gris. */
	if (ML_LoadStart() == 0) {
		ULONG c0, m0;

		loadOn = 1;
		Delay(5);                                  /* deja que el proceso arranque */
		c0 = (ULONG)ML_LoadCount();
		m0 = (ULONG)PltGetMillis();
		Delay(50);                                 /* 1 s */
		loadBaseCount = (ULONG)ML_LoadCount() - c0;
		loadBaseMs = (ULONG)PltGetMillis() - m0;
		if (ML_LoadPercent(loadBaseCount, loadBaseMs, loadBaseCount, loadBaseMs) < 0) {
			Say(MLLoc_Str(MSG_SES_CPUCAL), P->Name,
			    (unsigned long)loadBaseCount, (unsigned long)loadBaseMs);
			ML_LoadStop();
			loadOn = 0;
		}
	} else {
		Say(MLLoc_Str(MSG_SES_CPUPROC), P->Name);
	}
	/* 0.4: como Qt, sin MaxLumaPixelsHEVC (0) el servidor no codifica HEVC aunque lo diga la mascara */
	hevcMask = si.codecModeSupport;
	if (si.maxLumaPixelsHevc == 0 && si.codecModeSupport != 0)
		hevcMask &= ~(long)SCM_HEVC;
	/* 3b. el plugin de video, ANTES de lanzar nada: sin decodificador no se arranca la aplicacion (V3) */
	if (!P->NoVideo && OpenVideo((CONST_STRPTR)P->Plugin, sc.width, sc.height, sc.fps, P->Windowed ? 1 : 0, P->Depth == 32 ? 32 : 16, P->LowLatency ? 1 : 0, P->Pacing ? 1 : 0,
	                             P->Codec, hevcMask) != 0) {
		ret = ML_STREAM_WARN;
		goto out;
	}
	if (P->NoVideo)                                /* 0.3.41: sin plugin solo se cuentan fotogramas; el codec lo dice el servidor */
		ActiveCodec = (P->Codec != MLPV_CodecH264 && (hevcMask & SCM_HEVC) != 0) ? MLCODEC_H265 : MLCODEC_H264;   /* 0.4: auto tambien */
	sc.supportedVideoFormats = ActiveCodec == MLCODEC_H265 ? VIDEO_FORMAT_H265 : VIDEO_FORMAT_H264;   /* 0.3.41: solo el que se abrio; el nucleo no elige otro */
	TlOpenMs = TL_STAMP(PltGetMillis());           /* L1j: desde aqui se cuenta el gris */
	SigProbe("tras abrir el plugin de video");     /* 0.1.332 (TEMPORAL) */
	NoteDeclared("video", Plug.Base, Video, Plug.Info.ApiMinor);
	StatusTask = FindTask(NULL);                   /* 0.1.226: el cuadro de estado del video (MLVA_StatusText) */
	OverlayOn = P->Overlay ? 1 : 0;                /* 0.1.227: el overlay de estadisticas (MLVA_OverlayText) */
	OvHavePrev = 0;
	OverlayFps = (ULONG)sc.fps;
	SnHave = 0;                                    /* 0.1.278: STATS de ARexx empieza de cero en cada sesion */
	SnapRtt = SnapCpu = -1;
	StatusT0Ms = (ULONG)PltGetMillis();
	StatusSentMs = 0;
	StatusStepMs = (ULONG)PltGetMillis();
	StatusLast[0] = 0;
	StatusRefSent = 0;                             /* 0.1.243 */
	StatusOn = 1;
	StatusStep[0] = 0;

	/* 4. /launch (o /resume si ya hay una aplicacion en marcha) */
	lp.appId = appId;
	lp.width = sc.width;
	lp.height = sc.height;
	lp.fps = sc.fps;
	lp.sops = 1;
	lp.localAudio = P->PlayOnHost ? 1 : 0;
	lp.audioConfig = sc.audioConfiguration;
	lp.gamepadMask = OpenPad();                   /* K3a: antes de /launch, para contar los mandos (docs/MANDOS.md 3.2) */
	SigProbe("tras abrir los mandos");             /* 0.1.332 (TEMPORAL) */
	lp.hdr = 0;
	lp.resume = (si.currentGame != 0) ? 1 : 0;
	lp.extraQuery = LiGetLaunchUrlQueryParameters();      /* del nucleo, ya enlazado */
	Say("%s: %s appid %ld, %ldx%ldx%ld, %ld kbps, paquete %ld%s", P->Name, lp.resume ? "RESUME" : "LAUNCH",
	    (long)lp.appId, (long)sc.width, (long)sc.height, (long)sc.fps, (long)sc.bitrate, (long)sc.packetSize,
	    P->Encrypt ? ", cifrado ALL" : "");
	TlLaunchStartMs = TL_STAMP(PltGetMillis());    /* L1j */
	StatusStepSet("%s", MLLoc_Str(lp.resume ? MSG_STATUS_RESUMING : MSG_STATUS_LAUNCHING));   /* 0.1.226 */
	rc = ML_LaunchGetTls(host, (unsigned short)httpsPort, ML_LAUNCH_TIMEOUT_MS, &lp, &lr,
	                     InfoBuf, INFO_SIZE, &Tls, &tc);
	TlLaunchEndMs = TL_STAMP(PltGetMillis());      /* L1j */
	if (rc < 0) {
		PrintNetError(lp.resume ? "resume (HTTPS)" : "launch (HTTPS)", rc, &lr);
		ret = ML_STREAM_WARN;
		goto out;
	}
	launched = 1;
	PadGuard("tras /launch");
	Say("  sessionUrl0: %s", lr.sessionUrl[0] ? lr.sessionUrl : "(no vino)");

	/* 5. LiStartConnection con los callbacks que cuentan y entregan a la cola */
	LiInitializeServerInformation(&srv);
	srv.address = host;
	srv.serverInfoAppVersion = si.appVersion;
	srv.serverInfoGfeVersion = si.gfeVersion;
	srv.rtspSessionUrl = lr.sessionUrl[0] ? lr.sessionUrl : NULL;
	srv.serverCodecModeSupport = (int)si.codecModeSupport;

	LiInitializeConnectionCallbacks(&cl);
	cl.stageStarting = CbStageStarting;
	cl.stageComplete = CbStageComplete;
	cl.stageFailed = CbStageFailed;
	cl.connectionStarted = CbStarted;
	cl.rumble = CbRumble;
	cl.rumbleTriggers = CbRumbleTriggers;         /* 0.3.10 */
	cl.connectionTerminated = CbTerminated;
	cl.connectionStatusUpdate = CbConnStatus;      /* 0.3.1 */
	cl.logMessage = CbLog;
	LiInitializeVideoCallbacks(&dr);
	dr.setup = CbVideoSetup;
	dr.submitDecodeUnit = CbVideoSubmit;
	dr.capabilities = 0;
	LiInitializeAudioCallbacks(&ar);
	ar.init = CbAudioInit;
	ar.decodeAndPlaySample = CbAudioSample;
	ar.capabilities = 0;

	Say("%s: LiStartConnection...", P->Name);
	t0 = (ULONG)PltGetMillis();
	rc = LiStartConnection(&srv, &sc, &cl, &dr, &ar, NULL, 0, NULL, 0);
	ML_SockEvent(41, (long)rc);                    /* 0.1.324: LiStartConnection ha vuelto (solo SplitMode) */
	TlConnMs = TL_STAMP(PltGetMillis());           /* L1j */
	PadGuard("tras LiStartConnection");
	SigProbe("tras LiStartConnection");            /* 0.1.332 (TEMPORAL) */
	if (rc != 0)
		RingFlushN(0);                             /* fallo: todo ya */
	else
		FlushHold = 1;                             /* 0.1.228: el volcado espera a la primera imagen (RingFlushN) */
	if (rc != 0) {
		if (CodecMismatch)                         /* 0.3.41: la causa, antes del codigo del nucleo */
			Say(MLLoc_Str(MSG_SES_CODECMISMATCH), P->Name, CodecName(NegotiatedCodec), CodecName(ActiveCodec));
		Say(MLLoc_Str(MSG_SES_LISTART_FAIL), P->Name, (long)rc);
		ret = ML_STREAM_WARN;
		goto out;
	}
	started = 1;
	StatusStepSet("%s", MLLoc_Str(MSG_STATUS_WAIT_FRAME));   /* 0.1.226: las etapas del nucleo acabaron */
	PadGuard("antes de OpenAudio");
	DrainQueue();                                  /* 0.1.225: hasta que arranca el bucle nadie vaciaba la cola; con el video llegando pronto se llenaba (8) y se tiraban las claves */
	{
		ULONG openT = (ULONG)PltGetMillis();

		OpenAudio();                               /* con el nucleo ya en marcha: lleva la config de audio (CbAudioInit) */
		ML_SockEvent(42, 0);                       /* 0.1.324: tras OpenAudio */
		SigProbe("tras abrir el audio");           /* 0.1.332 (TEMPORAL) */
		NoteDeclared("audio", APlug.Base, Audio, APlug.Info.ApiMinor);
		DrainQueue();
		Say("%s: audio abierto en %lu ms", P->Name, (unsigned long)((ULONG)PltGetMillis() - openT));
		PadGuard("tras OpenAudio");
		openT = (ULONG)PltGetMillis();
		ML_SockEvent(43, 0);                       /* 0.1.324: antes de OpenInput */
		OpenInput();                               /* con el nucleo ya en marcha y la ventana del video abierta (K2c) */
		ML_SockEvent(44, 0);                       /* 0.1.324: tras OpenInput */
		SigProbe("tras abrir la entrada");         /* 0.1.332 (TEMPORAL) */
		NoteDeclared("entrada", IPlug.Base, InStream, IPlug.Info.ApiMinor);
		DrainQueue();
		Say("%s: entrada abierta en %lu ms", P->Name, (unsigned long)((ULONG)PltGetMillis() - openT));
	}
	PadGuard("tras OpenInput");
	ML_SockEvent(45, 0);                           /* 0.1.324: tras PadGuard */
	if (P->Seconds != 0)
		Say("%s: conexion abierta en %lu ms; contando %lu s", P->Name, (unsigned long)((ULONG)PltGetMillis() - t0),
		    P->Seconds);
	else
		Say("%s: conexion abierta en %lu ms; hasta Ctrl-C", P->Name, (unsigned long)((ULONG)PltGetMillis() - t0));

	/*
	 * 6. La tarea principal espera la senal de la cola, la del plugin de video (MLVA_SigMask, API 1.4), el
	 * temporizador o Ctrl-C. Con la cola entrega los fotogramas; con la senal del plugin o el plazo que este pidio
	 * (MLV_Service) le deja recoger y mostrar al momento lo que el decodificador acabe; cada 100 ms vuelca los mensajes y cada segundo los
	 * contadores. El temporizador se re-arma cada vuelta con el plazo mas corto de esos.
	 * Con un plugin anterior a la 1.4 no hay servicio y el temporizador es el de 100 ms de siempre.
	 */
	if (Video != NULL && Plug.Info.ApiMinor >= 4) {
		haveService = 1;
		MLPlug_GetAttr(Plug.Base, Video, MLVA_SigMask, &serviceSig);
	}
	PaceActive = 0;
	if (P->Pacing && Video != NULL && Plug.Info.ApiMinor >= 10) {
		ULONG on = 0;

		if (MLPlug_GetAttr(Plug.Base, Video, MLVA_Pacing, &on) == ML_OK && on)
			PaceActive = 1;
		else
			Say(MLLoc_Str(MSG_SES_NOPRESENTQ_ACT), P->Name);
	}
	ML_SockEvent(46, 0);                           /* 0.1.324: tras "conexion abierta" y los atributos del plugin */
	t0 = (ULONG)PltGetMillis();
	LoopT0Ms = t0;                                 /* L1g: la hora de los sucesos del arranque se da desde aqui */
	if (loadOn) {
		loadLastCount = (ULONG)ML_LoadCount();
		loadLastMs = t0;
	}
	/*
	 * La tarea de pulsos (src/stream/vsync.c) solo existe si se pide CADENCE (F4, apunta horas) o PACING (0.1.94, avisa con una senal en cada
	 * refresco). Si PACING esta activo y la tarea no arranca, se APAGA la cola en el plugin: sin pulsos solo se veria una imagen de cada intervalo
	 * eterno.
	 */
	if ((P->Cadence || PaceActive) && Video != NULL && VideoErr == 0) {
		PresCount = 0;
		PresSeen = 0;
		if (PaceActive) {
			LONG bit = AllocSignal(-1);

			if (bit >= 0) {
				PulseBit = bit;
				pulseSig = 1UL << bit;
			}
		}
		if ((!PaceActive || pulseSig != 0) &&
		    ML_VsyncStart(P->Cadence ? CadClock : NULL, PaceActive ? (void *)FindTask(NULL) : NULL, pulseSig) == 0) {
			VsyncOn = 1;
			CadOn = P->Cadence ? 1 : 0;
		} else {
			Say(MLLoc_Str(MSG_SES_PULSE_FAIL), P->Name, PaceActive ? "PACING" : "CADENCE");
			if (PaceActive) {
				struct TagItem off[2];

				off[0].ti_Tag = MLVA_Pacing;  off[0].ti_Data = 0;
				off[1].ti_Tag = TAG_DONE;     off[1].ti_Data = 0;
				MLPlug_SetAttrsTagList(Plug.Base, Video, off);
				PaceActive = 0;
				if (PulseBit >= 0) {
					FreeSignal(PulseBit);
					PulseBit = -1;
				}
				pulseSig = 0;
			}
		}
	}
	TimerDeadlineUs = (ULONG)PltGetMicroseconds() + PollWait(HOUSEKEEP_MS) * 1000UL;
	TimerArmed = 1;
	ML_TickStart(PollWait(HOUSEKEEP_MS));
	ML_SockEvent(47, 0);                           /* 0.1.324: tras ML_TickStart */
	SigProbe("antes del bucle principal");         /* 0.1.332 (TEMPORAL) */
	SigWarnLow();                                  /* 0.3.5: avisa si quedan menos de 2 (siempre, no solo con MLPLUGDEBUG) */
	if (P->Poll && P->Poll(0UL, &extMask, P->PollUser)) {
		Say(MLLoc_Str(MSG_SES_DISC_WINDOW), P->Name);
		stopReq = 1;
	}
	ML_SockEvent(48, (long)((Terminated ? 1 : 0) | (VideoErr != 0 ? 2 : 0) | (stopReq ? 4 : 0)));   /* 0.1.325: por que entra o no en el bucle (1 Terminated, 2 VideoErr, 4 stopReq) */
	while (!Terminated && VideoErr == 0 && !stopReq) {
		ULONG waitMs = PollWait(HOUSEKEEP_MS), nextMs = 0;

		ML_SockEvent(22, (long)((1UL << QSigBit) | serviceSig | timerSig | pulseSig | InSigMask | PadSigMask | extMask | SIGBREAKF_CTRL_C)); /* 0.1.322: solo SplitMode */
		got = Wait((1UL << QSigBit) | serviceSig | timerSig | pulseSig | InSigMask | PadSigMask | extMask | SIGBREAKF_CTRL_C);
		ML_SockEvent(23, (long)got);
		WakeUs = (ULONG)PltGetMicroseconds();     /* L2a/L2b: desde aqui se mide la vuelta y la entrada */
		PadGuard("bucle: tras Wait");
		if (got & SIGBREAKF_CTRL_C) {
			Say(MLLoc_Str(MSG_SES_CTRLC), P->Name);
			break;
		}
		if (P->Poll && (got & (extMask | timerSig)) && P->Poll(got, &extMask, P->PollUser)) { /* 0.1.162: Desconectar en la ventana; 0.1.168: tambien en cada aviso periodico, por si la mascara quedara anticuada */
			Say(MLLoc_Str(MSG_SES_DISC_WINDOW), P->Name);
			break;
		}
		if (got & pulseSig) {                     /* PACING (0.1.94): un refresco; antes de recoger imagenes (PACING.md 6) */
			MLVideo_Pulse(Plug.Base, Video);
			NoteShown();
		}
		if (got & timerSig) {
			ML_SockEvent(24, (long)timerSig);
			/* F1: el plazo vencio; el retraso es lo que se paso de la hora pedida (0 si salto antes por redondeo) */
			if (TimerArmed) {
				LONG lateUs = (LONG)(WakeUs - TimerDeadlineUs);

				if (lateUs < 0)
					lateUs = 0;
				ML_HistAdd(&TimerHist, (ULONG)lateUs / 1000UL);
				TimerSumUs += (ULONG)lateUs;
				if ((ULONG)lateUs > TimerMaxUs)
					TimerMaxUs = (ULONG)lateUs;
				TimerArmed = 0;
			}
			ML_TickAck();
		}
		ML_SockEvent(31, 0);                      /* 0.1.323: tras el temporizador */
		if (DrainInput()) {                       /* primero la entrada: es lo que el usuario nota (K2a) */
			Say(MLLoc_Str(MSG_SES_USERQUIT), P->Name);
			break;
		}
		PadGuard("bucle: tras DrainInput");
		ML_SockEvent(32, 0);                      /* 0.1.323: tras la entrada */
		DrainPad();                               /* K3a: los mandos, justo despues del teclado y el raton */
		PadGuard("bucle: tras DrainPad");
		DeliverRumble();                          /* K3c-2: vibracion pedida por el servidor */
		PadGuard("bucle: tras DeliverRumble");
		ML_SockEvent(33, 0);                      /* 0.1.323: tras los mandos */
		DrainQueue();
		PadGuard("bucle: tras DrainQueue");
		ML_SockEvent(34, 0);                      /* 0.1.323: tras la cola de video */
		NoteShown();                              /* F4: no hace nada sin CADENCE */
		DrainAudio();
		PadGuard("bucle: tras DrainAudio");
		ML_SockEvent(35, 0);                      /* 0.1.323: tras el audio */
		if (haveService && Video != NULL && VideoErr == 0) {
			LONG serr = MLVideo_Service(Plug.Base, Video, &nextMs);

			if (serr != ML_OK) {
				VideoErr = serr;
				SigNoteFail(serr);                 /* 0.3.5 */
			} else if (nextMs != 0 && nextMs < waitMs)
				waitMs = nextMs;
			NoteShown();                           /* F4 */
		}
		ML_SockEvent(36, 0);                      /* 0.1.323: tras el servicio del plugin */
		if (TlShownMs == 0 && Video != NULL && VideoErr == 0)
			NoteFirstShown();                      /* L1j: hasta ver la primera imagen; luego ya no */
		if (StatusOn) {                            /* 0.1.226: el cuadro de estado, hasta la primera imagen */
			if (TlShownMs != 0)
				StatusOn = 0;
			else
				StatusPush(0);
		}
		WarnPoll();                                /* 0.3.1: el aviso de mala conexion (solo mira dos variables si nada cambio) */
		CodecNotePoll();                           /* 0.4: el aviso de H.265 no disponible, unos segundos */
		elapsed = (ULONG)PltGetMillis() - t0;
		if (FlushHold && (TlShownMs != 0 || Video == NULL || VideoErr != 0 || elapsed > 3000UL))
			FlushHold = 0;                         /* 0.1.228: ya se vio la primera imagen (o no va a haberla) */
		if (!FlushHold)
			RingFlushN(1);                         /* 0.1.228: una linea por vuelta; el resto de la cola no se estanca */
		if (elapsed >= (ULONG)(ticks + 1) * HOUSEKEEP_MS) {
			ticks = (int)(elapsed / HOUSEKEEP_MS);
			if (!FlushHold)
				RingFlushN(2);
			ML_SockEvent(37, 0);                      /* 0.1.323: entra el bloque de cada segundo */
			/* CPU libre cada segundo (L1c), con o sin QUIET */
			if (ticks / 10 > shownSecs) {
				uint32_t rA = 0, rV = 0;

				cpuLast = -1;
				rttLast = -1;
				if (LiGetEstimatedRttInfo(&rA, &rV)) {          /* L1b: mientras dura la conexion (tras LiStopConnection ya no vale) */
					rttLast = (long)rA;
					RttVar = (ULONG)rV;
					ML_StatAdd(&RttStat, (unsigned long)rA);
				}
				ML_SockEvent(38, 0);                  /* 0.1.323: tras LiGetEstimatedRttInfo */
				if (loadOn) {
					ULONG cnt = (ULONG)ML_LoadCount(), nowMs = (ULONG)PltGetMillis();

					cpuLast = ML_LoadPercent(cnt - loadLastCount, nowMs - loadLastMs, loadBaseCount, loadBaseMs);
					loadLastCount = cnt;
					loadLastMs = nowMs;
					if (cpuLast >= 0) {
						if (cpuLast < cpuMin)
							cpuMin = cpuLast;
						cpuSum += (ULONG)cpuLast;
						cpuN++;
					}
				}
				SnapRtt = rttLast;
				SnapCpu = cpuLast;
			}
			if (OverlayOn && ticks / 10 > ovSecs) {    /* 0.1.227: una vez por segundo, solo con el overlay encendido */
				ovSecs = ticks / 10;
				OverlayUpdate(cpuLast, rttLast);
			}
			/* 0.1.138: latido al registro cada segundo, con QUIET o sin el (solo a disco: no frena la consola) */
			if (ticks / 10 > logSecs) {
				char beat[200];

				logSecs = ticks / 10;
				snprintf(beat, sizeof(beat), "t=%lds fotogramas=%lu idr=%lu video=%lu audio=%lu tirados=%lu libre=%lu free_repetidos=%lu",
				         (long)logSecs, (unsigned long)Frames, (unsigned long)IdrFrames, (unsigned long)VideoBytes,
				         (unsigned long)AudioSamples, (unsigned long)QueueDrops, (unsigned long)AvailMem(MEMF_ANY), (unsigned long)ML_MemBadFree);
				ML_SockEvent(39, 0);                  /* 0.1.323: antes del latido a disco */
				if (P->LogLevel >= 2)                 /* 0.3.41: el latido solo con misc.log=all */
					LogLine(beat);
				ML_SockEvent(40, 0);                  /* 0.1.323: tras el latido */
			}
			/* QUIET (0.1.56): sin la linea por segundo; escribir en la consola frena a esta tarea, la que entrega los fotogramas */
			if (ticks / 10 > shownSecs && !P->Quiet) {
				char state[240];
				int n;

				shownSecs = ticks / 10;
				n = snprintf(state, sizeof(state), "  %2ld s: fotogramas %lu (IDR %lu), video %lu bytes, audio %lu paquetes",
				             (long)shownSecs, (unsigned long)Frames, (unsigned long)IdrFrames, (unsigned long)VideoBytes,
				             (unsigned long)AudioSamples);
				if (Video != NULL && n > 0 && n < (int)sizeof(state)) {
					vst.Size = sizeof(vst);
					MLVideo_GetStats(Plug.Base, Video, &vst);
					n += snprintf(state + n, sizeof(state) - (size_t)n, "; mostrados %lu, tirados %lu",
					              (unsigned long)vst.FramesShown, (unsigned long)QueueDrops);
				}
				if (cpuLast >= 0 && n > 0 && n < (int)sizeof(state))
					n += snprintf(state + n, sizeof(state) - (size_t)n, "; cpu libre %ld%%", cpuLast);
				if (rttLast >= 0 && n > 0 && n < (int)sizeof(state))
					snprintf(state + n, sizeof(state) - (size_t)n, "; rtt %ld ms", rttLast);
				Say("%s", state);
			} else if (ticks / 10 > shownSecs) {
				shownSecs = ticks / 10;
			}
		}
		ML_HistAdd(&LoopHist, ((ULONG)PltGetMicroseconds() - WakeUs) / 1000UL);   /* L2a: la vuelta entera */
		if (P->Seconds != 0 && elapsed >= (ULONG)P->Seconds * 1000)
			break;
		TimerDeadlineUs = (ULONG)PltGetMicroseconds() + waitMs * 1000UL;
		TimerArmed = 1;
		ML_TickRestart(waitMs);
	}

out:
	Stopping = 1;                                    /* 0.3.1: desde aqui CbLog no escribe las lineas repetidas de IDR (ML_STOPBUDGET) */
	ML_EnetGoodbye(StopBudgetOn ? 1 : 0);              /* 0.3.1: la despedida de ENet reintenta si la pila no tiene buffers (ML_STOPBUDGET) */
	WarnShown = 0;
	ML_SockEvent(49, (long)((Terminated ? 1 : 0) | (VideoErr != 0 ? 2 : 0) | (stopReq ? 4 : 0)));   /* 0.1.325: llega a out: */
	if (loadOn)
		ML_LoadStop();                           /* L1e: ya no se mide mas; fuera antes de seguir */
	ML_SockEvent(50, 0);                             /* 0.1.325: tras ML_LoadStop */
	if (started)
		RemoveAllPads();                             /* K3a: la baja de cada mando, con el nucleo todavia en marcha */
	ML_SockEvent(51, 0);                             /* 0.1.325: tras RemoveAllPads */
	if (started) {
		ML_SockDumpRing();                         /* 0.1.320: solo SplitMode (Miami): el ultimo paso de cada hilo, antes de parar el nucleo */
		ML_SockMark("parada: LiStopConnection entra");   /* 0.1.322: solo SplitMode */
		Say("%s: LiStopConnection...", P->Name);
		LiStopConnection();
		ML_SockMark("parada: LiStopConnection hecha");
		if (ML_EnetGoodbyeRetries() != 0)
			Say("%s: durante la parada ENet reintento %lu envios por falta de buffer en la pila (ML_STOPBUDGET)", P->Name, ML_EnetGoodbyeRetries());
		ML_EnetGoodbye(0);
		if (StopSkipped != 0)
			Say("%s: durante la parada el nucleo repitio %lu lineas de IDR/perdidos que no se escribieron en el registro (ML_STOPBUDGET)", P->Name, (unsigned long)StopSkipped);
		ML_ThreadSetTrace(NULL);       /* LiStopConnection() ya espero a los hilos del nucleo */
		RingFlush();
	}
	if (VsyncOn) {
		ML_VsyncStop();                              /* la tarea de pulsos para antes de cerrar el video */
		VsyncOn = 0;
		CadDone = CadOn;                             /* F4: solo hay tabla de horas con CADENCE */
		CadOn = 0;
		paceDone = PaceActive;
		pulsesTotal = (ULONG)ML_VsyncTotal();
		pulsesJoined = (ULONG)ML_VsyncCoalesced();
	}
	if (PulseBit >= 0) {
		FreeSignal(PulseBit);
		PulseBit = -1;
	}
	/* La entrada se cierra ANTES que el video: la ventana es del plugin de video y el de entrada le devuelve su IDCMP. */
	CloseInput();
	ClosePad();
	/* El nucleo ya no llama mas: se cierra el video (esto cierra tambien su pantalla) antes de seguir escribiendo. */
	if (Video != NULL) {
		struct MLVideoUnit fin;

		fin.Size = sizeof(fin);
		fin.FrameNumber = 0;
		fin.FrameType = MLVFT_Flush;
		fin.FullLength = 0;
		fin.Buffers = NULL;
		MLVideo_Submit(Plug.Base, Video, &fin);
		memset(&vst, 0, sizeof(vst));       /* L1b: un plugin anterior a la 1.7 no rellena los tiempos */
		vst.Size = sizeof(vst);
		if (MLVideo_GetStats(Plug.Base, Video, &vst) == ML_OK)
			haveStats = 1;
		MLPlug_Close(Plug.Base, Video);
		Video = NULL;
	}
	/* Audio: el nucleo ya no llama, asi que la cola es solo nuestra. Se cierra antes de seguir escribiendo. */
	CloseAudio(&ast, &haveAst);
	if (PlugOpen) {
		PLG_Close(&Plug);
		PlugOpen = 0;
	}
	/*
	 * 0.3.1 (patch 3, como Qt: session.cpp "!m_UnexpectedTermination && quitAppAfter"): la aplicacion solo se cierra en el servidor si el fin fue normal.
	 * Tras un corte (codigo del nucleo distinto de 0 o fallo de una etapa) no se hace el HTTPS por una red que acaba de fallar, y la aplicacion se queda
	 * viva en el servidor para poder reanudarla.
	 */
	if (launched && P->CancelAtEnd && haveInit && !(Terminated && TermCode != 0) && StageFailNo == 0) {
		rc = ML_CancelGetTls(host, (unsigned short)httpsPort, ML_CANCEL_TIMEOUT_MS, &lr,
		                     InfoBuf, INFO_SIZE, &Tls, &tc);
		if (rc < 0)
			PrintNetError("cancel (HTTPS)", rc, &lr);
		else
			Say(MLLoc_Str(MSG_SES_APP_CANCELLED), P->Name);
	} else if (launched) {
		Say(MLLoc_Str(MSG_SES_APP_STAYS), P->Name);
	}

	if (started) {
		LONG fpsx10 = 0;
		ULONG rateMs;

		/* Segundos para los promedios: los pedidos, o los que duro de verdad si no hubo limite. */
		runSecs = P->Seconds != 0 ? (ULONG)P->Seconds : (elapsed / 1000UL > 0 ? elapsed / 1000UL : 1UL);
		/* 0.1.89 (MEDIDAS.md 13.7): los fotogramas por segundo se cuentan desde el primero, no desde que empieza el bucle (~1 s sin video). */
		rateMs = 0;
		if (FirstFrameMs != 0) {
			long firstOff = (long)((FirstFrameMs & ~1UL) - t0);

			if (firstOff < 0)
				firstOff = 0;
			if ((long)elapsed > firstOff)
				rateMs = elapsed - (ULONG)firstOff;
		}
		Say("%s", "");
		if (FirstFrameMs != 0)
			Say("Primer fotograma a los %ld ms de abrir la conexion (negativo: llego antes de arrancar el bucle)", (long)((ULONG)(FirstFrameMs & ~1UL) - t0));
		else
			Say(MLLoc_Str(MSG_SES_NOFRAMES));
		fpsx10 = RateX10(Frames, rateMs, runSecs);      /* fotogramas*10 / segundos = decimas por segundo */
		Say("Total: %lu fotogramas (%ld.%ld por segundo), %lu IDR, %lu bytes de video", (unsigned long)Frames,
		    (long)(fpsx10 / 10), (long)(fpsx10 % 10), (unsigned long)IdrFrames, (unsigned long)VideoBytes);
		Say("       %lu paquetes de audio, %lu bytes", (unsigned long)AudioSamples, (unsigned long)AudioBytes);
		if (haveAst) {
			Say("       audio: %lu entregados al plugin, %lu tocados, %lu tirados por el plugin, %lu por la cola, %lu errores de decodificar",
			    (unsigned long)AudioPlays, (unsigned long)ast.PacketsPlayed, (unsigned long)ast.PacketsDropped,
			    (unsigned long)AudioQDrops, (unsigned long)ast.DecodeErrors);
			Say("       audio: decodificar %lu us por paquete; bloques %lu enviados, %lu devueltos, %lu con error (ultimo %ld); pico %lu",
			    (unsigned long)ast.DecodeMicros, (unsigned long)ast.BlocksSent, (unsigned long)ast.BlocksDone,
			    (unsigned long)ast.BlocksFailed, (long)ast.LastIoError, (unsigned long)ast.PeakLevel);
			if (AudioPlayErrs != 0)
				Say("       audio: %lu paquetes que el plugin rechazo", (unsigned long)AudioPlayErrs);
		}
		if (P->InputPlugin != NULL) {
			Say("       entrada: teclas %lu bajadas y %lu subidas; raton %lu movimientos (dx=%ld dy=%ld), %lu botones, %lu muescas de rueda;"
			    " mandos descartados %lu; rechazados por el nucleo %lu",
			    (unsigned long)InKeyDown, (unsigned long)InKeyUp, (unsigned long)InMoves, (long)InSumDx, (long)InSumDy,
			    (unsigned long)InButtons, (unsigned long)InWheel, (unsigned long)InPads, (unsigned long)InRejected);
		}
		if (P->PadPlugin != NULL && P->PadPlugin[0] != 0) {
			Say("       Mandos: %lu presentes al lanzar; %lu sucesos del plugin; llegadas %lu, estados %lu (%lu repetidos sin enviar), bajas %lu, descartados %lu; rechazados por el nucleo %lu",
			    (unsigned long)PadAtLaunch, (unsigned long)PadSeen, PadMap.Arrivals, PadMap.States, PadMap.Repeated, PadMap.Removals,
			    PadMap.Discarded, (unsigned long)PadRejected);
			Say("       Vibracion: %lu ordenes del servidor, %lu entregadas al plugin, %lu con error; gatillos: %lu ordenes, %lu entregadas, %lu ignoradas (plugin sin gatillos)",
			    (unsigned long)RumbleCalls, (unsigned long)RumbleSent, (unsigned long)RumbleFail,
			    (unsigned long)RumbleTrigCalls, (unsigned long)RumbleTrigSent, (unsigned long)RumbleTrigSkipped);
		}
		if (Terminated)
			Say("       el nucleo cerro la conexion antes de tiempo (codigo %ld)", (long)TermCode);
		Say("Codec activo: %s (video.codec=%s)", CodecName(ActiveCodec),
		    P->Codec == MLPV_CodecH265 ? "h265" : P->Codec == MLPV_CodecH264 ? "h264" : "auto");   /* 0.3.41 */
		if (haveStats) {
			LONG shownx10 = RateX10(vst.FramesShown, rateMs, runSecs);

			Say("Plugin: enviados %lu, mostrados %lu (%ld.%ld por segundo), tirados por el plugin %lu, claves pedidas %lu, flujo %lux%lu",
			    (unsigned long)vst.UnitsSubmitted, (unsigned long)vst.FramesShown, (long)(shownx10 / 10),
			    (long)(shownx10 % 10), (unsigned long)vst.FramesDropped, (unsigned long)vst.KeyFramesNeeded,
			    (unsigned long)vst.Width, (unsigned long)vst.Height);
			Say("Cola:   entregados %lu, tirados por cola llena %lu, delta descartados esperando clave %lu, avisos NEEDKEYFRAME %lu",
			    (unsigned long)Submitted, (unsigned long)QueueDrops, (unsigned long)SkippedDelta, (unsigned long)NeedKeys);
		}
		if (TlOpenMs != 0)
			PrintTimeline();                       /* L1j */
		if (SubCalls > 0)
			PrintStartup();                        /* L1g */
		PrintHist("Llegada entre fotogramas", &ArrHist);
		if (haveStats)
			PrintHist("Espera en la cola", &WaitHist);
		PrintHist("Vuelta de la tarea principal", &LoopHist);
		if (CadDone)
			PrintCadence();                        /* F4 (0.1.92) */
		if (paceDone && haveStats) {              /* PACING (0.1.94): lo que cuesta la cola, para que se vea */
			ULONG nd = (ULONG)vst.PacedDeferred;

			Say("Pacing: activo; pulsos %lu (aviso juntado con el anterior sin atender: %lu); imagenes que esperaron un refresco %lu"
			    " (espera media %lu us, maxima %lu us); tiradas por la cola %lu",
			    (unsigned long)pulsesTotal, (unsigned long)pulsesJoined, (unsigned long)nd,
			    (unsigned long)(nd != 0 ? (ULONG)vst.PacedWaitSumUs / nd : 0), (unsigned long)vst.PacedWaitMaxUs,
			    (unsigned long)vst.PacedDropped);
		} else if (P->Pacing && !paceDone) {
			Say("Pacing: pedido, pero no esta activo (plugin sin API 1.10, menos de 4 partes de pantalla o sin tarea de pulsos)");
		}
		if (TimerHist.count > 0) {                  /* F1 (0.1.91) */
			Say("Temporizador: %lu avisos; retraso medio %lu us, maximo %lu us", (unsigned long)TimerHist.count,
			    (unsigned long)(TimerSumUs / TimerHist.count), (unsigned long)TimerMaxUs);
			PrintHist("Retraso del temporizador", &TimerHist);
		}
		if (loadOn && cpuN > 0)
			Say("CPU libre (relativa a la calibracion en reposo): minimo %ld%%, media %lu%%, %ld muestras", (long)cpuMin,
			    (unsigned long)(cpuSum / (ULONG)cpuN), (long)cpuN);
		if (InLatN > 0)
			Say("Entrada: %lu sucesos mandados; de volver Wait() a volver LiSend*: media %lu us, maximo %lu us", (unsigned long)InLatN,
			    (unsigned long)(InLatSumUs / InLatN), (unsigned long)InLatMaxUs);
		/* L1b */
		if (RttStat.count > 0)
			Say("Red:    RTT minimo/medio/maximo %lu/%lu/%lu ms (variacion ultima %lu), fotogramas perdidos por la red %lu",
			    RttStat.min, ML_StatAvg(&RttStat), RttStat.max, (unsigned long)RttVar, (unsigned long)NetDropped);
		else
			Say("Red:    sin dato de RTT; fotogramas perdidos por la red %lu", (unsigned long)NetDropped);
		if (HostLat.count > 0)
			Say("Servidor: captura y codificacion minimo/media/maximo %lu.%lu/%lu.%lu/%lu.%lu ms (%lu fotogramas con dato)",
			    HostLat.min / 10, HostLat.min % 10, ML_StatAvg(&HostLat) / 10, ML_StatAvg(&HostLat) % 10, HostLat.max / 10,
			    HostLat.max % 10, HostLat.count);
		else
			Say("Servidor: no da la latencia de proceso");
		if (RecvUs.count > 0)
			Say("Recepcion: del primer paquete al fotograma completo: media %lu us, maximo %lu us", ML_StatAvg(&RecvUs), RecvUs.max);
		if (haveStats && Plug.Info.ApiMinor >= 7 && vst.DecodeCount > 0)
			Say("Decodificacion: de entrar en el plugin a salir del decodificador: media %lu us, maximo %lu us (%lu imagenes)",
			    (unsigned long)(vst.DecodeSumUs / vst.DecodeCount), (unsigned long)vst.DecodeMaxUs, (unsigned long)vst.DecodeCount);
		else if (haveStats && Plug.Info.ApiMinor >= 7) /* 0.1.281: antes ponia que faltaba la API 1.7 aunque el plugin fuera de la 1.25 */
			Say("Decodificacion: sin dato (el plugin no decodifico ninguna imagen)");
		else if (haveStats)
			Say("Decodificacion: sin dato (el plugin es de la API 1.%lu; hace falta 1.7)", (unsigned long)Plug.Info.ApiMinor);
		if (haveStats && Plug.Info.ApiMinor >= 8 && vst.DecodeCount > 0) { /* API 1.8, MEDIDAS.md 10.4 */
			unsigned long fly10 = (unsigned long)((vst.InflightSum * 10UL) / vst.DecodeCount);

			Say("En vuelo: fotogramas dentro del decodificador al salir cada imagen: media %lu.%lu, maximo %lu",
			    fly10 / 10, fly10 % 10, (unsigned long)vst.InflightMax);
		}
		if (haveStats && Plug.Info.ApiMinor >= 7 && vst.FramesShown > 0)
			Say("Presentacion: mostrar la parte (RyOffset + ScrollVPort): media %lu us, maximo %lu us",
			    (unsigned long)(vst.PresentSumUs / vst.FramesShown), (unsigned long)vst.PresentMaxUs);
		if (haveStats && Plug.Info.ApiMinor >= OVERLAY_API_MINOR && vst.OverlayCount > 0)
			Say("Overlay: pintado %lu veces, media %lu us por imagen, maximo %lu us (0.1.278)", (unsigned long)vst.OverlayCount,
			    (unsigned long)(vst.OverlaySumUs / vst.OverlayCount), (unsigned long)vst.OverlayMaxUs);
		if (FlushLines != 0)
			Say("Volcado de la consola: %lu lineas del nucleo en %lu ms en total, repartidas tras la primera imagen (0.1.278)", (unsigned long)FlushLines, (unsigned long)FlushMs);
		if (VideoErr != 0)
			Say("       el plugin de video fallo con el error %ld y se dejo de entregar", (long)VideoErr);
		/* M4: una linea de clave=valor para pegar y comparar tandas; '-' = sin dato */
		{
			char cpuMinS[8] = "-", cpuAvgS[8] = "-", shownS[16] = "-", inAvgS[16] = "-", inMaxS[16] = "-";
			ULONG shown10 = 0;

			if (loadOn && cpuN > 0) {
				snprintf(cpuMinS, sizeof(cpuMinS), "%ld", (long)cpuMin);
				snprintf(cpuAvgS, sizeof(cpuAvgS), "%lu", (unsigned long)(cpuSum / (ULONG)cpuN));
			}
			if (haveStats) {
				shown10 = (ULONG)RateX10(vst.FramesShown, rateMs, runSecs);
				snprintf(shownS, sizeof(shownS), "%lu.%lu", (unsigned long)(shown10 / 10), (unsigned long)(shown10 % 10));
			}
			if (InLatN > 0) {
				snprintf(inAvgS, sizeof(inAvgS), "%lu", (unsigned long)(InLatSumUs / InLatN));
				snprintf(inMaxS, sizeof(inMaxS), "%lu", (unsigned long)InLatMaxUs);
			}
			char ext[300], flyS[40] = "-", t1[16] = "-", t2[16] = "-", t3[16] = "-", rttS[80] = "-", decS[40] = "-", prsS[40] = "-";
			char recvS[40] = "-";

			if (HostLat.count > 0) {
				snprintf(t1, sizeof(t1), "%lu.%lu", HostLat.min / 10, HostLat.min % 10);
				snprintf(t2, sizeof(t2), "%lu.%lu", ML_StatAvg(&HostLat) / 10, ML_StatAvg(&HostLat) % 10);
				snprintf(t3, sizeof(t3), "%lu.%lu", HostLat.max / 10, HostLat.max % 10);
			}
			if (RttStat.count > 0)
				snprintf(rttS, sizeof(rttS), "rttmin=%lu rttavg=%lu rttmax=%lu rttvar=%lu", RttStat.min, ML_StatAvg(&RttStat),
				         RttStat.max, (unsigned long)RttVar);
			else
				snprintf(rttS, sizeof(rttS), "rttmin=- rttavg=- rttmax=- rttvar=-");
			if (RecvUs.count > 0)
				snprintf(recvS, sizeof(recvS), "%lu/%lu", ML_StatAvg(&RecvUs), RecvUs.max);
			if (haveStats && Plug.Info.ApiMinor >= 7 && vst.DecodeCount > 0)
				snprintf(decS, sizeof(decS), "%lu/%lu", (unsigned long)(vst.DecodeSumUs / vst.DecodeCount), (unsigned long)vst.DecodeMaxUs);
			if (haveStats && Plug.Info.ApiMinor >= 8 && vst.DecodeCount > 0) {
				unsigned long fly10 = (unsigned long)((vst.InflightSum * 10UL) / vst.DecodeCount);

				snprintf(flyS, sizeof(flyS), "%lu.%lu/%lu", fly10 / 10, fly10 % 10, (unsigned long)vst.InflightMax);
			}
			if (haveStats && Plug.Info.ApiMinor >= 7 && vst.FramesShown > 0)
				snprintf(prsS, sizeof(prsS), "%lu/%lu", (unsigned long)(vst.PresentSumUs / vst.FramesShown), (unsigned long)vst.PresentMaxUs);
			snprintf(ext, sizeof(ext), "%s hostmin=%s hostavg=%s hostmax=%s netdrop=%lu recv=%s dec=%s prs=%s fly=%s", rttS, t1, t2, t3,
			         (unsigned long)NetDropped, recvS, decS, prsS, flyS);
			Say("L: res=%ldx%ld fps=%ld kbps=%ld depth=%ld shown=%s qdrop=%lu pdrop=%lu cpumin=%s cpuavg=%s arr95=%lu wait95=%lu"
			    " loop95=%lu loopmax=%lu inavg=%s inmax=%s inn=%lu %s",
			    (long)P->Width, (long)P->Height, (long)P->Fps, (long)bitrate, (long)(P->Depth == 32 ? 32 : 16), shownS,
			    (unsigned long)QueueDrops, (unsigned long)(haveStats ? vst.FramesDropped : 0UL), cpuMinS, cpuAvgS,
			    (unsigned long)ML_HistPercentile(&ArrHist, 95), (unsigned long)ML_HistPercentile(&WaitHist, 95),
			    (unsigned long)ML_HistPercentile(&LoopHist, 95), (unsigned long)LoopHist.max, inAvgS, inMaxS, (unsigned long)InLatN, ext);
		}
		/* 0.1.253: el veredicto ya no se reconoce por el texto: queda en Verdict (ML_StreamVerdict) y la ventana pone la palabra traducida */
		if (Frames == 0) {
			Say(MLLoc_Str(MSG_SES_VERDICT_NOFRAMES));
			Verdict = ML_VERDICT_FAIL;
			ret = ML_STREAM_WARN;
		} else if (P->NoVideo) {
			Say(MLLoc_Str(MSG_SES_VERDICT_NOVIDEO));
			Verdict = ML_VERDICT_PASS;
		} else if (haveStats && vst.FramesShown > 0 && VideoErr == 0) {
			Say(MLLoc_Str(MSG_SES_VERDICT_SHOWN));
			Verdict = ML_VERDICT_PASS;
		} else {
			Say(MLLoc_Str(MSG_SES_VERDICT_NOTSHOWN));
			Verdict = ML_VERDICT_FAIL;
			ret = ML_STREAM_WARN;
		}
	}

	if (haveInit) {
		cleanupPlatform();
	}
	ML_FqFree(&Queue);
	ML_TickClose();
	FreeSignal(QSigBit);
	LogStop();
	return ret;
}
