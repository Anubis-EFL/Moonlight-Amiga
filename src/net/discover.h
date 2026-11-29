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
 * discover.h - busqueda de servidores Sunshine/GameStream en la red local por mDNS (paso M3c).
 *
 * Es el "participante completo" que resulto necesario en la prueba con MLMcast (0.1.120): un socket UDP enlazado al puerto
 * 5353 con SO_REUSEADDR y unido al grupo 224.0.0.251, como hacen Avahi y Moonlight Qt. Los servidores contestan por
 * multicast a 224.0.0.251:5353, no por unicast al puerto de origen, asi que un socket en otro puerto no los oye.
 *
 * Una sola funcion, bloqueante: inicia la capa de red, manda 3 consultas PTR de "_nvstream._tcp.local" (una por segundo),
 * escucha 3 segundos mas y la cierra. Lo que llega se interpreta con src/net/mdns.c (puro, probado en el PC).
 * No anuncia nada ni usa mas de un socket.
 *
 * SIN COMPILAR con vbcc ni probar en el Amiga (0.1.121); el mismo camino de red lo probo MLMcast PORT5353 en la 0.1.120.
 */
#ifndef ML_DISCOVER_H
#define ML_DISCOVER_H

#include "mdns.h"

#define ML_DISCOVER_QUERIES 3    /* consultas que se mandan */
#define ML_DISCOVER_GAP_MS  1000 /* entre una consulta y la siguiente */
#define ML_DISCOVER_TAIL_MS 3000 /* tiempo que se escucha tras la ultima */

/* Como fue la busqueda (para el texto de estado). */
typedef struct ML_DiscoverInfo {
	int sent;         /* consultas que se pudieron mandar */
	int datagrams;    /* datagramas que llegaron (de cualquier equipo) */
	int port5353;     /* 1 = enlazado al 5353 (lo normal); 0 = puerto cualquiera (otro programa tiene el 5353): solo oye respuestas unicast */
	int joined;       /* 1 = IP_ADD_MEMBERSHIP aceptado */
	long error;       /* errno de Roadshow del primer fallo, 0 si no hubo */
} ML_DiscoverInfo;

/* Codigos de ML_Discover */
#define ML_DISCOVER_E_NET  (-1) /* no se pudo iniciar la capa de red (sin Roadshow) */
#define ML_DISCOVER_E_SOCK (-2) /* no se pudo crear ni enlazar ningun socket */
#define ML_DISCOVER_E_SEND (-3) /* no se pudo mandar ninguna consulta */

/*
 * Busca servidores y los deja en @m (que el que llama ha puesto a cero con ML_MdnsInit; es grande, que sea estatica).
 * @tick, si no es NULL, se llama una vez por segundo con los segundos que quedan, para que la ventana pueda decir algo
 * (la busqueda dura unos 6 s). Devuelve el numero de servidores (0 o mas) o un ML_DISCOVER_E_*. @info puede ser NULL.
 */
int ML_Discover(ML_Mdns *m, ML_DiscoverInfo *info, void (*tick)(int secondsLeft, void *user), void *user);

#endif /* ML_DISCOVER_H */
