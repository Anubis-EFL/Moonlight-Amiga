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
 * launch.h - /launch, /resume y /cancel de Sunshine/GFE: la ruta de la peticion y el analisis de la
 * respuesta (paso J1). Codigo puro (se prueba en el PC con "hostnet").
 */
#ifndef ML_LAUNCH_H
#define ML_LAUNCH_H

typedef struct {
	long          appId;           /* id de la aplicacion (de /applist) */
	int           width, height, fps;
	int           sops;            /* 1 = que el servidor ajuste los juegos a la pantalla */
	int           localAudio;      /* 1 = el audio tambien suena en el PC */
	long          audioConfig;     /* AUDIO_CONFIGURATION_* de Limelight.h (p.ej. 0x000302CA estereo) */
	long          gamepadMask;     /* mandos presentes (mascara de bits), para remoteControllersBitmap/gcmap */
	int           hdr;             /* 1 = formato de video de 10 bits: se anaden los parametros HDR */
	int           resume;          /* 1 = "/resume" en vez de "/launch" */
	unsigned char riKey[16];       /* clave AES de la entrada remota */
	unsigned char riKeyIv[16];     /* su IV: los 4 primeros bytes (big-endian) son el rikeyid */
	const char   *extraQuery;      /* LiGetLaunchUrlQueryParameters() del nucleo, p.ej. "&corever=1"; puede ser NULL */
} ML_LaunchParams;

typedef struct {
	int  statusCode;               /* status_code de <root> */
	char statusMessage[96];        /* status_message si el servidor lo mando */
	char sessionUrl[160];          /* sessionUrl0 (rtsp://...), vacio si no vino */
} ML_LaunchResult;

/* Tamano recomendado del bufer de la ruta (la mas larga, con HDR, ronda 420 bytes). */
#define ML_LAUNCH_PATH_MAX 1024

/*
 * Escribe la ruta y consulta en 'out'. Devuelve su longitud, o -1 si no cabe o hay algo invalido
 * (width/height/fps <= 0). 'seed' genera el uuid de la peticion.
 */
int ML_LaunchBuildPath(const ML_LaunchParams *p, unsigned long seed, char *out, int outSize);

/* El rikeyid: los 4 primeros bytes del IV como entero big-endian de 32 bits CON SIGNO. */
long ML_LaunchKeyId(const unsigned char iv[16]);

/* surroundAudioInfo = (mascara de canales << 16) | numero de canales, de un AUDIO_CONFIGURATION_*. */
unsigned long ML_LaunchSurroundInfo(long audioConfig);

/*
 * Analiza la respuesta de /launch (resume = 0) o /resume (resume = 1).
 * 0 bien; -1 no es la respuesta esperada; -2 status_code != 200 (r->statusCode y statusMessage);
 * -3 el servidor dijo "0" o falto gamesession/resume.
 */
int ML_LaunchParse(const char *xml, int resume, ML_LaunchResult *r);

/* Ruta de /cancel ('out' >= 96 bytes) y analisis de su respuesta (mismos codigos; -3 = "0" o ausente). */
void ML_CancelPath(unsigned long seed, char *out);
int  ML_CancelParse(const char *xml, ML_LaunchResult *r);

#endif
