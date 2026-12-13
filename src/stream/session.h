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
 * session.h - una sesion de streaming completa: de /serverinfo a LiStopConnection (src/stream/session.c).
 *
 * Es el flujo de J2 y J3 sacado de MLStream para que lo usen los dos
 * programas: MLStream (la herramienta de pruebas) y Moonlight (el programa, paso J4, apartado 8).
 * Dentro hace, en este orden:
 *
 *   1. initializePlatform (contado, decision S1), identidad, server.pem y /serverinfo;
 *   2. abre el plugin de video ANTES de lanzar nada (decision V3);
 *   3. /launch o /resume, y LiStartConnection con los callbacks que entregan el video a una cola;
 *   4. bucle de la tarea que llama: cola -> MLV_Submit, MLV_Service, temporizador, Ctrl-C;
 *   5. LiStopConnection, cierra el plugin, /cancel si se pide, cleanupPlatform, y el resumen.
 *
 * Los callbacks los llama el nucleo desde sus propios procesos: NO escriben en la consola y NO llaman al
 * plugin (decisiones S3 y V1). Todo lo que se dice sale por Say(), siempre desde la tarea que llama a
 * ML_StreamRun, nunca desde un proceso del nucleo.
 *
 * Solo hay una sesion a la vez (el estado es del modulo): el nucleo tampoco admite dos conexiones.
 * Necesita Roadshow, AmiSSL, haber emparejado y Sunshine encendido.
 *
 * 0.1.64 anade el audio (K1): copia el paquete Opus a una cola y la tarea principal se lo da al plugin de audio.
 * 0.1.66 anade el teclado y el raton (K2): el plugin de entrada lee la ventana del video y la tarea
 * principal manda cada suceso al nucleo en el acto.
 *
 * El traslado a este modulo (0.1.61) esta probado en el Amiga con MLStream. La 0.1.62 anade AppName, Remote, la tasa
 * de bits automatica y el codigo ML_STREAM_BAD: SIN compilar con vbcc ni probar.
 */
#ifndef MOONLIGHT_SESSION_H
#define MOONLIGHT_SESSION_H

/* Lo que devuelve ML_StreamRun: son los codigos de retorno de dos.library (RETURN_*). */
#define ML_STREAM_OK   0  /* la sesion se hizo y llego video (o NOVIDEO y llegaron fotogramas) */
#define ML_STREAM_BAD  10 /* lo pedido no vale: sin emparejar, aplicacion que no existe en el servidor */
#define ML_STREAM_WARN 5  /* no se pudo hacer algo (sin emparejar, sin servidor, el nucleo fallo, no llego video...) */
#define ML_STREAM_FAIL 20 /* no se pudo ni preparar (sin capa de red, sin senal ni temporizador) */

/* Valores de ML_StreamParams.Remote (los de streamingRemotely del nucleo, sin tener que incluir Limelight.h). */
#define ML_REMOTE_LOCAL  0 /* red local */
#define ML_REMOTE_REMOTE 1 /* Internet */
#define ML_REMOTE_AUTO   2 /* el nucleo decide por la direccion (privada = local) */

struct ML_StreamParams
{
	const char *Name;      /* como se llama el programa en los mensajes ("MLStream") */
	const char *Host;      /* IP o nombre del PC con Sunshine */
	unsigned short Port;   /* puerto HTTP [47989] */
	long AppId;            /* id de la aplicacion (lo da MLApps); solo se usa si AppName es NULL o vacio */
	const char *AppName;   /* NUEVO 0.1.62: nombre de la aplicacion; solo cifras = el id; si no, se busca en /applist sin distinguir mayusculas */
	const char *KeyDir;    /* cajon de la identidad y de server.pem */

	int Width, Height, Fps;
	int Bitrate;           /* kbps; 0 o menos = automatico, con la regla de Moonlight Embedded (ML_StreamAutoBitrate) */
	int PacketSize;        /* tamano maximo de paquete de video */
	int Remote;            /* NUEVO 0.1.62: ML_REMOTE_*; 0 = LOCAL, que es lo que usaba MLStream */
	int Encrypt;           /* 1 = pide cifrar tambien video y audio (ENCFLG_ALL) */

	const char *Plugin;    /* nombre corto del plugin de video; NULL o "" = el de mayor prioridad */
	int NoVideo;           /* 1 = solo cuenta los fotogramas y los tira, sin plugin ni pantalla */
	int Windowed;          /* 1 = ventana en la pantalla publica en vez de pantalla propia */
	const char *PubScreen; /* NUEVO 0.4.7: con Windowed, el nombre de la pantalla publica donde abrir la ventana (MLVA_PubScreen); NULL o "" = la de omision. Tiene que seguir valido hasta que ML_StreamRun vuelva */
	int Depth;             /* NUEVO 0.1.73: bits por pixel de la pantalla, 16 o 32; 0 = 16 */
	int LowLatency;        /* NUEVO 0.1.89: 1 = pide al plugin la baja latencia del decodificador (MLVA_LowLatency, API 1.9); 0 = como antes */
	int Pacing;            /* NUEVO 0.1.94: 1 = pide al plugin la cola de presentacion de una imagen por refresco (MLVA_Pacing, API 1.10) y le da un pulso por refresco; 0 = como antes (por omision) */
	int Cadence;           /* NUEVO 0.1.92 (F4): 1 = apunta los pulsos de refresco y las presentaciones y escribe `Cadencia:` al final; solo mide, tiene su coste; 0 = nada */
	int Overlay;           /* 1 = el overlay de estadisticas empieza encendido (0.1.227); Ctrl+Alt+Mayus+S lo cambia en la sesion */
	int Quiet;             /* 1 = sin la linea de cada segundo (escribir frena a la tarea que entrega los fotogramas) */
	int Codec;             /* NUEVO 0.3.41 (video.codec; los MLPV_Codec* de prefs.h): 0 y 1 = H.264, 2 = H.265. Con 2 se pide H.265 solo si el servidor (serverinfo) y el plugin de video lo ofrecen; si no, H.264 con un aviso. 0 (el valor de quien no lo rellena) sigue siendo H.264 */
	int LogLevel;          /* NUEVO 0.3.41 (misc.log; los MLPV_Log* de prefs.h): 0 = sin MLStream.log, 1 = eventos y errores, 2 = todo con la linea de cada segundo. 0 es el valor de quien no lo rellena: las utilidades de prueba que quieran el registro lo piden */

	/* NUEVO 0.1.64 (paso K1): audio. AudioPlugin NULL = sin audio (solo se cuentan los paquetes);
	 * "" = el de mayor prioridad; si no, el nombre corto ("ahi", "paula"). Si no abre, el video sigue (aviso, no fallo). */
	const char *AudioPlugin;
	int Volume;            /* 0 a 100 */
	int AhiUnit;           /* unidad de AHI (solo plugin ahi) */
	int AhiSwap;           /* 1 = intercambiar izquierda y derecha (solo plugin ahi; audio.ahiswap, 0.4.2) */
	int OutputRate;        /* Hz de salida; 0 = la mejor que de el plugin */
	int HighQuality;       /* 1 = 14 bits (solo Paula) */
	int PlayOnHost;        /* 1 = el PC tambien reproduce el sonido (lp.localAudio) */

	/* NUEVO 0.1.66 (paso K2): entrada. InputPlugin NULL = sin entrada; "" = el de mayor prioridad; si no, el nombre
	 * corto ("intuition"). Necesita video con ventana (no NOVIDEO). Si no abre, el video sigue (aviso, no fallo). */
	const char *InputPlugin;
	int GrabMouse;         /* 1 = puntero invisible (MLIA_GrabMouse) */

	/* NUEVO 0.1.97 (paso K3a, docs/MANDOS.md): mandos. PadPlugin NULL o "" = SIN mandos (nada cambia); si no, el nombre corto del plugin de
	 * mandos ("lowlevel"). Se abre ANTES de /launch para contar los mandos (lp.gamepadMask). No necesita video ni ventana. Si no abre, la
	 * sesion sigue sin mandos (aviso, no fallo). */
	const char *PadPlugin;
	int PadDead;           /* zona muerta de las palancas en % (0 a 50, 0 = ninguna; 0.1.107, docs/MANDOS.md 3.3.1) */
	int PadStick;          /* a donde va la direccion de un mando: 0 cruceta, 1 palanca izquierda, 2 las dos (MLPV_PadStick*) */

	/* NUEVO 0.1.162: la ventana principal abierta durante la sesion. Poll NULL = nada. El bucle la llama una vez antes de empezar (got = 0) y
	 * cada vez que Wait() vuelve con alguna senal de *wantMask; Poll deja en *wantMask las senales que quiere que se esperen y devuelve
	 * distinto de 0 para terminar la sesion (como Ctrl-C). Antes del bucle (conexion, /launch) no se llama. */
	int (*Poll)(unsigned long got, unsigned long *wantMask, void *user);
	void *PollUser;

	/* NUEVO 0.3.1: el aviso de "mala conexion". ConnWarn = 0 lo apaga (stream.connwarn; solo el aviso reversible, el de fin no se
	 * apaga). Notice (opcional, NULL = nada) lo llama la sesion DESDE LA TAREA PRINCIPAL, con el video en ventana, cuando el aviso aparece (texto con '\n'
	 * entre frases) y con "" cuando se quita o la sesion acaba; tiene que ser una ventana que no bloquee. Los callbacks del nucleo nunca lo llaman. */
	int ConnWarn;
	void (*Notice)(const char *text, void *user);
	void *NoticeUser;

	unsigned long Seconds; /* cuanto tiempo dejar la conexion abierta; 0 = hasta Ctrl-C o hasta que el nucleo la cierre */
	int CancelAtEnd;       /* 1 = /cancel al acabar; 0 = la aplicacion queda abierta en el PC */

	/* Una linea de texto (sin salto final) para el usuario. Obligatorio. */
	void (*Say)(const char *line, void *user);
	void *SayUser;
};

/* La tasa de bits (kbps) que elige Moonlight Embedded para un modo (config.c, port_config): por numero de pixeles, por fps/30. */
int ML_StreamAutoBitrate(int width, int height, int fps);

/* 0.1.278: cifras de la sesion en marcha para el puerto ARexx (orden STATS), medias desde la llamada anterior. Los "10" son decimas
 * (591 = 59,1). Devuelve 0 si no hay sesion con video. Hay que llamarla desde la tarea de la sesion (el Poll de la ventana lo es). */
struct ML_StreamSnap
{
	ULONG Width, Height, Fps;        /* lo que se muestra y los fps pedidos */
	ULONG Recv10, Decoded10, Shown10; /* fotogramas por segundo que llegan, que se decodifican y que se ven */
	ULONG Kbps;                      /* kbit/s de video */
	ULONG Loss10;                    /* perdidos en la red, por ciento */
	ULONG Host10;                    /* lo que tarda el servidor en capturar y codificar, decimas de ms */
	long RttMs, CpuFree;             /* -1 = sin dato */
};
int ML_StreamSnapshot(struct ML_StreamSnap *out);

/* 0.4.8 (API 1.34): la ventana principal esta ahora en la pantalla publica @name: si el video en ventana esta en otra, lo pasa a esa sin parar la sesion (el
 * plugin abre la ventana nueva y cierra la vieja; la entrada se cierra y se vuelve a abrir). No hace nada sin video en ventana, con un plugin anterior a la
 * 1.34, con un nombre vacio o si ya esta ahi. Hay que llamarla desde la tarea de la sesion (el Poll de la ventana lo es). */
void ML_StreamFollowScreen(const char *name);

/* Hace la sesion entera y escribe el resumen por Say. Devuelve ML_STREAM_*. */
long ML_StreamRun(const struct ML_StreamParams *params);

/* 0.1.253: el veredicto de la ultima sesion (lo que antes solo decia el texto PASA / FALLA): la ventana pone la palabra en el idioma del usuario. */
#define ML_VERDICT_NONE 0
#define ML_VERDICT_PASS 1
#define ML_VERDICT_FAIL 2
int ML_StreamVerdict(void);

/* 0.3.1: el aviso de FIN de la ultima sesion. Copia en @out (de @size bytes) el texto, en el idioma del usuario y con '\n' entre frases,
 * y devuelve 1 si el fin NO fue normal (fallo una etapa del arranque, o el nucleo cerro la conexion con un codigo distinto de 0); 0 y @out vacio si no hay nada
 * que decir (el servidor cerro la aplicacion, o paro el usuario). Hay que llamarla despues de ML_StreamRun. */
int ML_StreamEndNotice(char *out, unsigned long size);

#endif /* MOONLIGHT_SESSION_H */
