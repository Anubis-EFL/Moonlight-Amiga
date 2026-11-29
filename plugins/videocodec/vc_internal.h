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
 * vc_internal.h - lo que comparten los ficheros de videocodec.mlplug.
 *
 *   vc_plugin.c   la ficha, abrir/cerrar, atributos y la tabla de funciones
 *   vc_screen.c   la pantalla RTG de v->NumParts partes y su ventana
 *   vc_stream.c   la sesion de videocodec.library y el envio de fotogramas
 *
 * El diseno (pantalla de varias partes, el decodificador escribe en ellas por
 * DMA y el 68k solo desplaza la vista) es el ejemplo 2 de
 * libraries/videocodec.h. Ver docs/INTERFACES.md, plugin de video.
 *
 * SIN PROBAR en el Amiga.
 */
#ifndef VC_INTERNAL_H
#define VC_INTERNAL_H

#include <exec/types.h>
#include <utility/tagitem.h>
#include <moonlight/types.h>
#include <moonlight/video_plugin.h>
#include <moonlight/hist.h>

#include "vc_calls.h"
#include "vc_sps.h"
#include "vc_pacer.h"
#include "vc_status.h"

/*
 * Partes de la pantalla (cuatro desde la 0.1.55, tres antes; la 0.1.58 y la 0.1.59 probaron 5 y 6 para un colchon de imagenes que se retiro en la 0.1.60: FLUJO.md 7.11). Una esta a la vista, hasta dos mas estan retenidas
 * un refresco antes de soltarlas (a 60 fps pasan 25 ms = hasta dos fotogramas) y al menos una queda libre para que el
 * decodificador la rellene. Con tres partes a 60 fps no quedaba ninguna libre y el flujo se paraba.
 */
#define MAX_PARTS 4 /* partes que se piden primero (0.1.77: antes NUM_PARTS fijo) */
#define MIN_PARTS 3 /* si el modo no da para 4 (MaxRasterHeight, p. ej. 4096 a 1080p), se usan 3: con 30 fps basta (FLUJO.md 7.12) */
#define MAX_STALL_MS 3000 /* si no vuelve ningun paquete en tanto tiempo, el plugin da error en vez de esperar para siempre */
#define IDLE_WAIT_MS 250  /* tope de cada espera cuando no hay ninguna parte retenida (para poder vigilar MAX_STALL_MS) */
#define LOG_FILE "PROGDIR:MLPlug.log" /* donde van los mensajes de depuracion (MLPLUGDEBUG; 0.1.79: en disco, junto al programa); se vacia al abrir el flujo */
#define LOG_FALLBACK "T:MLPlug.log" /* si PROGDIR: no se puede escribir */
#define MAX_PACKETS 16  /* paquetes de entrada que se guardan libres */
#define SUB_RING 32     /* horas de entrada pendientes de salir del decodificador (0.1.84) */

/*
 * Medicion de tiempos (diagnostico de la etapa D). Los acumuladores son ticks
 * del reloj E de timer.device; al cerrar se escriben en milisegundos.
 */
struct MLProfile
{
	struct timerequest *Req; /* abre timer.device: ReadEClock() y, desde la 0.1.55, el reloj de la espera acotada */
	struct Device *Timer;    /* NULL si no se pudo abrir: no se mide */
	ULONG Freq;              /* ticks por segundo */
	ULONG Submit;            /* tiempo total dentro de vc_stream_submit() */
	ULONG Copy;              /* CopyMem() de los trozos a los paquetes */
	ULONG Send;              /* VC_SendPacket() */
	ULONG Poll;              /* VC_Poll() (sin contar presentar) */
	ULONG Scroll;            /* mostrar una parte (RyOffset + ScrollVPort) */
	ULONG Wait;              /* Wait() esperando un paquete libre */
	ULONG Packets;           /* paquetes enviados */
	ULONG NoPacket;          /* veces que no habia paquete libre al querer enviar */
	ULONG Waits;             /* veces que se llamo a Wait() */
	ULONG Held;              /* partes retenidas un refresco antes de liberarlas (0.1.54) */
	ULONG TimedOut;          /* esperas que acabaron por el temporizador y no por una senal (0.1.55) */
	ULONG Stalls;            /* veces que se dio error por MAX_STALL_MS sin paquetes (0.1.55) */
	ULONG Services;          /* llamadas a MLV_Service (0.1.60) */
	ULONG PickSubmit;        /* imagenes recogidas del decodificador dentro de MLV_Submit (0.1.60) */
	ULONG PickService;       /* imagenes recogidas dentro de MLV_Service, es decir, nada mas avisar el decodificador (0.1.60) */
	ML_Hist ShowHist;        /* intervalo entre presentaciones, en ms (0.1.57); solo con MLPLUGDEBUG */
	ULONG LastShow;          /* ticks de la ultima presentacion */
	BOOL HaveShow;           /* ya hay una presentacion anterior con la que restar */
	/*
	 * 0.1.84 (API 1.7): hora de entrada de cada fotograma con datos, en ticks del reloj E, para medir
	 * lo que tarda en salir del decodificador (se supone FIFO y una imagen por fotograma). SubHead/SubTail crecen sin parar.
	 */
	ULONG SubTick[SUB_RING];
	ULONG SubHead;           /* fotogramas anotados */
	ULONG SubTail;           /* fotogramas ya sacados */
	/*
	 * 0.1.87, solo con MLPLUGDEBUG: llamadas que tardan 10 ms o mas, para saber donde
	 * bloquea el primer MLV_Submit. Tabla fija; SlowTotal cuenta todas aunque no quepan.
	 */
	ULONG T0;                /* ticks al abrir el reloj: origen de las horas de abajo */
	ULONG SlowN;             /* entradas escritas en Slow[] */
	ULONG SlowTotal;         /* llamadas lentas en total */
	struct
	{
		ULONG At;        /* ticks desde T0 al acabar la llamada */
		ULONG Dur;       /* ticks que duro */
		ULONG Id;        /* SC_* */
		ULONG Arg;       /* paquete o parte, 0 si no aplica */
	} Slow[16];
};

/*
 * Opciones de prueba de la cola del decodificador (0.1.85): salen de la variable de
 * entorno MLPLUGOPT, leida al abrir el flujo. Todo a cero = el comportamiento de siempre. No son API.
 * Desde la 0.1.89 (API 1.9) la etiqueta MLVA_LowLatency tambien pone Framed y SpsFix.
 */
struct VCOptions
{
	BOOL Framed;      /* FRAMED: VCA_Framed y marcas VCPF_FrameStart/End */
	BOOL SpsFix;      /* SPSFIX: reescribir el SPS con max_num_reorder_frames 0 */
	ULONG InCount;    /* INCOUNT=n: VCA_InputCount; 0 = el de la biblioteca */
	ULONG InSizeKiB;  /* INSIZE=n: VCA_InputSize en KiB; 0 = el de la biblioteca */
	ULONG Parts;      /* PARTS=n: partes de pantalla (2 a MAX_PARTS); 0 = lo de siempre */
	BOOL Grid;        /* GRID (0.1.150): fuerza las 4 partes en cuadricula 2x2 (pantalla de 2 anchos x 2 altos); desde la 0.1.151 el plugin la elige solo si 4 apiladas no caben */
};

/* Un flujo abierto. */
struct MLVideo
{
	/* lo pedido */
	ULONG Codec;
	ULONG StreamWidth, StreamHeight, Fps;
	ULONG Depth; /* bits por pixel de la pantalla: 16 o 32 (MLVA_Depth, desde 1.6) */

	/* la pantalla: cada parte mide PartWidth x PartHeight */
	struct Screen *Screen;
	struct Window *Window;
	ULONG PartWidth, PartHeight;
	ULONG OutFormat; /* VCF_* que coincide con el formato de la pantalla */
	APTR BitMapMemory; /* donde empieza el bitmap en la memoria de video */
	ULONG BytesPerRow;
	ULONG MoveCheck; /* 0.1.144: contador de partes mostradas para vc_screen_check_moved() */

	/* la sesion de videocodec.library */
	struct VCSession *Session;
	BYTE SigBit; /* senal que da videocodec.library cuando hay algo; -1 si no hay */
	struct VCPacket *FreePackets[MAX_PACKETS];
	ULONG NumFree;
	ULONG NumParts; /* partes en uso, MIN_PARTS a MAX_PARTS (0.1.77) */
	BOOL Grid;      /* 0.1.151: la pantalla es una cuadricula 2x2 (siempre 4 partes); lo pide Opt.Grid o lo elige vc_screen_open() */
	ULONG MinParts; /* las menos que se aceptan: MIN_PARTS, o las de PARTS=n (0.1.85) */
	struct VCOptions Opt;
	/*
	 * 0.1.88 (MEDIDAS.md 13): lo que se supo del SPS, para escribirlo UNA vez al cerrar (antes se escribia con el primer
	 * fotograma y bloqueaba 230-570 ms). SpsLogged: 0 no se ha visto SPS, 1 leido (bien o mal), 2 ademas se probo SPSFIX.
	 */
	ULONG SpsLogged;
	struct VCSpsInfo SpsSeen;  /* lo que trae el del servidor (si SpsRead == 1) */
	ULONG SpsRead;             /* 0 sin SPS, 1 leido, 2 no se pudo leer */
	ULONG SpsLen;              /* largo del que llego */
	ULONG SpsFix;              /* 0 no se probo SPSFIX, 1 reescrito, 2 no reconocido (se envia sin tocar) */
	ULONG SpsFixLen;           /* largo del reescrito (SpsFix == 1) */
	struct VCFrame *Parts[MAX_PARTS];
	BOOL PartsImported;
	ULONG Shown; /* la parte que se ve */
	/*
	 * 0.1.145: con la pantalla de video detras (IntuitionBase->FirstScreen != Screen) Picasso96 da la VRAM de su bitmap al Workbench; si el
	 * decodificador sigue escribiendo por DMA en ella pinta el Workbench (MLSBuf 0.5 a 0.7). Con la pantalla detras no se libera
	 * ninguna parte (el decodificador solo escribe en las libres), no se muestra nada y no se envian unidades.
	 */
	LONG PendPart;               /* ultima imagen decodificada que espera a que la pantalla vuelva al frente; -1 ninguna */
	BOOL HeldRel[MAX_PARTS];     /* partes cuya liberacion se aplaza hasta que la pantalla vuelva */
	BOOL NeedKey;                /* se descartaron unidades con la pantalla detras: al volver hace falta un fotograma clave */
	ULONG HiddenUnits, HiddenFrames, HideCount; /* descartadas, imagenes retenidas, veces que se fue al fondo */
	BOOL WasHidden;
	/*
	 * Partes que acaban de dejar la pantalla (0.1.54): pueden seguir siendo leidas por el barrido, asi que no se
	 * liberan (el decodificador las rellenaria) hasta pasado un refresco. FreeAt es un instante del reloj E.
	 */
	BOOL Cooling[MAX_PARTS];
	ULONG FreeAt[MAX_PARTS];
	/* 0.1.94 (API 1.10): con MLVA_Pacing las partes que dejan la pantalla se liberan en el PULSO siguiente (FreeAt guarda un numero de pulso, no ticks) */
	BOOL Pacing;
	struct VCPacer Pacer;
	ULONG ReadyAt; /* ticks del reloj E en que la imagen de Pacer.Ready entro en la cola */
	ULONG CoolTicks; /* un refresco con margen (25 ms) en ticks del reloj E; 0 = sin reloj, se libera al instante */
	/* espera acotada (0.1.55): una peticion de timer.device con su puerto; NULL si no se pudo preparar */
	struct MsgPort *TPort;
	struct timerequest *TReq;
	BOOL InService; /* TRUE mientras corre MLV_Service: para contar donde se recoge cada imagen (0.1.60) */
	LONG Error;  /* el primer MLERR_* grave de la sesion, o 0 */
	/* 0.1.226 (API 1.22, MLVA_StatusText): cuadro de estado en la parte 0 mientras no se haya mostrado ninguna imagen */
	struct MLStatusBox Status;
	struct MLOverlay Ov; /* 0.1.227 (API 1.23, MLVA_OverlayText): el overlay de estadisticas, pintado en cada imagen */
	struct MLOverlay Wn; /* 0.3.1 (API 1.29, MLVA_WarnText): el aviso de mala conexion, una linea roja abajo a la izquierda de cada imagen (Wn.Warn = TRUE) */
	BOOL Presented; /* ya se mostro una imagen: la parte 0 puede escribirla el decodificador, el cuadro ya no se dibuja */

	struct MLVideoStats Stats;
	struct MLProfile Prof;
};

/* vc_plugin.c */
extern struct Library *GfxLib, *VideoCodecBase, *P96Base;
LONG vc_error_to_ml(LONG vcerr);

/* 0.1.85: lee MLPLUGOPT en v->Opt y avisa de cada opcion activa (vc_plugin.c). */
void vc_options_read(struct MLVideo *v);

/* Escribe "videocodec.mlplug: <msg> (<num>)" en la salida del programa; sirve para saber por que falla una apertura. */
void vc_say(const char *msg, LONG num);

/*
 * Informacion de depuracion: solo se escribe si existe la variable de entorno
 * MLPLUGDEBUG (en el Shell: "SetEnv MLPLUGDEBUG 1"). Con ella tambien se
 * miden los tiempos por fase del envio de fotogramas. vc_debug_on vale TRUE
 * mientras haya un flujo abierto con la variable puesta.
 *
 * Desde la 0.1.55 vc_debug() NO escribe en la pantalla: añade la linea al fichero PROGDIR:MLPlug.log (LOG_FILE; T:MLPlug.log si no se puede), que se
 * vacia al abrir el flujo y se cierra tras cada linea, de modo que sobrevive a un cuelgue. vc_say() (fallos) sigue
 * escribiendo en la salida del programa y, con MLPLUGDEBUG, tambien en el fichero.
 */
extern BOOL vc_debug_on;
void vc_debug(const char *msg, LONG num);
void vc_debug_text(const char *msg, const char *text); /* 0.1.78 */
void vc_log_start(void); /* vacia el registro y apunta la cabecera; solo con vc_debug_on */
void vc_diag_fail(void); /* 0.1.331 (TEMPORAL): estado de la biblioteca y de la tarea al fallar el primer envio; solo con vc_debug_on */

/* vc_screen.c */
LONG vc_screen_open(struct MLVideo *v, ULONG display_id);
void vc_screen_close(struct MLVideo *v);
void vc_screen_show_part(struct MLVideo *v, ULONG part);
ULONG vc_screen_part_offset(const struct MLVideo *v, ULONG part); /* 0.1.150: bytes desde el principio del bitmap hasta la parte */
void vc_screen_check_moved(struct MLVideo *v, const char *when);
void vc_screen_overlay_set(struct MLVideo *v, const char *text); /* 0.1.227 */
void vc_screen_overlay(struct MLVideo *v, ULONG part);          /* 0.1.227: lo pinta en la parte @part, antes de mostrarla */
void vc_screen_warn_set(struct MLVideo *v, const char *text);   /* 0.3.1: MLVA_WarnText; NULL o "" lo quita */
void vc_screen_warn(struct MLVideo *v, ULONG part);             /* 0.3.1: lo pinta en la parte @part, antes de mostrarla */
void vc_screen_status(struct MLVideo *v, const char *text); /* 0.1.226: dibuja el cuadro de estado (MLVA_StatusText) */
BOOL vc_screen_is_front(struct MLVideo *v); /* 0.1.145: es la pantalla de video la primera (la que se ve)? */

/* vc_stream.c */
LONG vc_stream_open(struct MLVideo *v);
void vc_stream_close(struct MLVideo *v);
LONG vc_stream_submit(struct MLVideo *v, const struct MLVideoUnit *unit);
LONG vc_stream_service(struct MLVideo *v, ULONG *next_ms);
void vc_stream_pulse(struct MLVideo *v);   /* 0.1.94 (API 1.10): un refresco; solo con v->Pacing */
void vc_stream_pacing_on(struct MLVideo *v); /* 0.1.94: activa la cola de presentacion (el llamador comprueba las partes) */
void vc_stream_pacing_off(struct MLVideo *v); /* 0.1.94: la apaga en marcha (si el pulso no llega): vuelve a mostrar al momento */
ULONG vc_stream_sigmask(const struct MLVideo *v);
ULONG vc_stream_sigcount(const struct MLVideo *v); /* 0.3.5 */

#endif /* VC_INTERNAL_H */
