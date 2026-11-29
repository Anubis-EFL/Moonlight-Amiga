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
 * actions.h - las acciones de Moonlight que no son un flujo: PAIR, UNPAIR, LIST y QUIT (paso M1).
 *
 * Es lo que ya hacian MLPair, MLApps y MLLaunch CANCEL (probados en el Amiga), reunido en un modulo para que lo usen el programa
 * Moonlight desde la linea de ordenes y, mas adelante, la ventana principal (M2). Cada accion hace TODO: inicia la capa
 * de red, trabaja y la cierra. Una a la vez (el estado es del modulo, como en session.c).
 *
 * Toda la salida de texto sale por Say(), desde la tarea que llama. Los codigos que devuelven son los de dos.library
 * (los mismos ML_STREAM_* de session.h): 0 bien, 5 no se pudo (red, servidor), 10 lo pedido no vale (sin emparejar,
 * PIN mal escrito, sin identidad), 20 ni se pudo preparar.
 *
 * SIN COMPILAR con vbcc ni probar en el Amiga (0.1.67).
 */
#ifndef MOONLIGHT_ACTIONS_H
#define MOONLIGHT_ACTIONS_H

#include "../net/applist.h"

struct ML_ActionParams
{
	const char *Name;      /* como se llama el programa en los mensajes ("Moonlight") */
	const char *Host;      /* IP o nombre del PC con Sunshine */
	unsigned short Port;   /* puerto HTTP [47989] */
	const char *KeyDir;    /* cajon de la identidad (client.pem, client.key) y de server.pem */

	/* PAIR */
	const char *Pin;       /* cuatro cifras; NULL o "" = se inventa uno y se dice por Say */
	int WaitSec;           /* segundos que se espera a que se escriba el PIN en Sunshine [120] */

	/* LIST: si Apps no es NULL se rellena con hasta MaxApps aplicaciones y AppCount dice cuantas; ademas se escribe la lista por Say si Show es 1 */
	ML_App *Apps;
	int MaxApps;
	int AppCount;          /* salida */
	int Show;              /* 1 = escribir la lista por Say */

	/* Una linea de texto (sin salto final) para el usuario. Obligatorio. */
	void (*Say)(const char *line, void *user);
	void *SayUser;

	/* PAIR (0.1.297): si no es NULL, se llama con el texto del PIN antes de esperar a Sunshine y con "" al acabar (con exito o no). Opcional. */
	void (*Notice)(const char *text, void *user);
	void *NoticeUser;
	/* PAIR (0.1.298): si no es NULL, se llama unas 5 veces por segundo mientras se espera al PIN, con una linea de contador ("Esperando: 37 s de 120 s")
	 * y devuelve distinto de 0 para cancelar la espera. Opcional. */
	int (*Poll)(const char *line, void *user);
	void *PollUser;
};

/* Empareja este cliente con el servidor (pasos 1 a 5 y comprobacion por HTTPS). Genera la identidad la primera vez. */
long ML_ActionPair(struct ML_ActionParams *params);

/* Pide al servidor que olvide este cliente. OJO: Sunshine 7.1.431 atiende la peticion y NO desempareja (se borra en su web). */
long ML_ActionUnpair(struct ML_ActionParams *params);

/* Lista las aplicaciones del servidor (/applist por HTTPS). Hay que haber emparejado antes. */
long ML_ActionList(struct ML_ActionParams *params);

/* Cierra la aplicacion que haya en marcha en el PC (/cancel por HTTPS). Hay que haber emparejado antes. */
long ML_ActionQuit(struct ML_ActionParams *params);

/*
 * Miniaturas (M4a, 0.1.122): para cada aplicacion del servidor, descarga la caratula (/appasset por
 * HTTPS), la reduce a como mucho 96x128 y la guarda en <ArtDir>/<clave del servidor>/<id>.mlt. Hay que haber emparejado.
 * Solo se piden las que faltan (o todas si Force). No se usa durante una sesion.
 */
struct ML_ArtOptions
{
	const char *ArtDir;    /* cajon de las miniaturas (misc.artdir) */
	int Force;             /* 1 = descarga aunque ya exista */
	long OnlyAppId;        /* si HasOnly, solo esta aplicacion */
	int HasOnly;
	int Made;              /* salida: miniaturas nuevas */
	int Skipped;           /* salida: ya estaban */
	int Failed;            /* salida: no se pudieron hacer */
};

long ML_ActionArt(struct ML_ActionParams *params, struct ML_ArtOptions *opt);

/* Estado de varios servidores (PROBE, 0.1.121). Los valores de Paired coinciden con MLGP_* de gui_plugin.h. */
#define ML_PROBE_UNKNOWN 0
#define ML_PROBE_YES 1
#define ML_PROBE_NO 2

struct ML_ServerProbe
{
	const char *Host;      /* entrada: IP o nombre */
	unsigned short Port;   /* entrada: puerto HTTP, 0 = 47989 */
	int Online;            /* salida: 1 = contesta a /serverinfo */
	int Paired;            /* salida: ML_PROBE_*: YES solo si el servidor nos da por emparejados por HTTPS con server.pem */
	long Game;             /* salida: id de la aplicacion en marcha, 0 = ninguna */
};

/*
 * Comprueba @count servidores, uno a uno, con la capa de red iniciada una sola vez. Usa Say (avance), KeyDir y no usa
 * Host/Port de @params. Plazos cortos (1,5 s HTTP, 3 s HTTPS): un servidor apagado cuesta 1,5 s. Devuelve 0, o el
 * codigo si no se pudo iniciar la capa de red.
 */
long ML_ActionProbe(struct ML_ActionParams *params, struct ML_ServerProbe *probes, int count);

#endif /* MOONLIGHT_ACTIONS_H */
