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
 * mdns.h - lectura de respuestas mDNS/DNS-SD de servidores Sunshine/GameStream (_nvstream._tcp).
 *
 * Modulo PURO: no usa red, ni reserva memoria dinamica, ni tipos de Amiga. Recibe un datagrama ya
 * leido y rellena una tabla fija. Lo prueban en el PC tests/host/net/test_mdns.c y lo usa la
 * herramienta MLMcast (tools/mlmcast).
 *
 * Todo lo que llega de la red se lee con comprobacion de limites; la compresion de nombres
 * (punteros) tiene tope de saltos, asi que un paquete mal formado no cuelga ni se sale del bufer.
 */
#ifndef ML_MDNS_H
#define ML_MDNS_H

#define ML_MDNS_MAX_SERVERS 16     /* mismo tope que la lista de servidores (MLG_MAX_SERVERS) */
#define ML_MDNS_MAX_HOSTS   16     /* registros A recordados (nombre de equipo -> direccion); llena, se reutilizan en turno */
#define ML_MDNS_NAME_MAX    128    /* longitud maxima guardada de un nombre DNS (con el 0) */
#define ML_MDNS_LABEL_MAX   64     /* nombre que se entrega para mostrar (con el 0) */
#define ML_MDNS_DEFAULT_PORT 47989 /* puerto HTTP de Sunshine si la respuesta no trae SRV */
#define ML_MDNS_QUERY_MAX   64     /* bufer suficiente para ML_MdnsBuildQuery */

/* Resultados de ML_MdnsAdd */
#define ML_MDNS_ERR_FORMAT (-1)    /* paquete mal formado o truncado (lo ya leido se conserva) */

/* Un servidor encontrado, tal como se entrega a quien llama. */
typedef struct ML_MdnsServer {
	char           name[ML_MDNS_LABEL_MAX]; /* nombre de la instancia, sin "._nvstream._tcp.local" */
	unsigned long  addr;                    /* IPv4 en orden de maquina (0xC0A80105 = 192.168.1.5) */
	unsigned short port;                    /* puerto HTTP (SRV; 47989 si no vino) */
	int            addrFromA;               /* 1 = direccion de un registro A; 0 = del datagrama */
	int            havePort;                /* 1 = el puerto vino en un registro SRV */
} ML_MdnsServer;

/* Estado interno (visible solo para poder reservarlo estatico; no tocar los campos). */
typedef struct ML_MdnsEntry {
	char           inst[ML_MDNS_NAME_MAX];   /* nombre completo de la instancia */
	char           target[ML_MDNS_NAME_MAX]; /* equipo del SRV ("" = sin SRV) */
	unsigned long  srcAddr;                  /* origen del primer datagrama que la nombro */
	unsigned long  aAddr;                    /* direccion del registro A, 0 = sin ella */
	unsigned short port;
	int            havePort;
} ML_MdnsEntry;

typedef struct ML_MdnsHost {
	char          name[ML_MDNS_NAME_MAX];
	unsigned long addr;
} ML_MdnsHost;

typedef struct ML_Mdns {
	ML_MdnsEntry e[ML_MDNS_MAX_SERVERS];
	ML_MdnsHost  h[ML_MDNS_MAX_HOSTS];
	int          count;     /* servidores en 'e' */
	int          hostCount;
	int          hostNext;  /* con la tabla de equipos llena: casilla que se sobrescribe (en turno) */
	int          dropped;   /* servidores descartados por no caber (16) */
} ML_Mdns;

/* Deja el contexto vacio. */
void ML_MdnsInit(ML_Mdns *m);

/*
 * ML_MdnsBuildQuery - escribe en 'buf' la consulta PTR de "_nvstream._tcp.local" (clase IN) con el
 * identificador 'id' (distinto de 0: una respuesta unicast "legacy" lo repite). Devuelve la
 * longitud (38) o -1 si 'max' no basta.
 */
int ML_MdnsBuildQuery(unsigned char *buf, int max, unsigned short id);

/*
 * ML_MdnsAdd - lee un datagrama 'pkt' de 'len' bytes recibido de 'srcAddr' (IPv4, orden de maquina)
 * y anade/actualiza servidores. Se aceptan los registros de las secciones de respuesta, autoridad y
 * adicional. Un datagrama que no es respuesta (una consulta) o no habla de _nvstream._tcp se ignora
 * (devuelve 0). Devuelve el numero de registros aprovechados, o ML_MDNS_ERR_FORMAT si el paquete
 * esta mal formado; en ese caso lo leido antes del error se conserva. Se puede llamar con muchos
 * datagramas (la misma instancia repetida no se duplica; un A que llega despues mejora la direccion).
 */
int ML_MdnsAdd(ML_Mdns *m, const unsigned char *pkt, int len, unsigned long srcAddr);

/* Numero de servidores encontrados. */
int ML_MdnsCount(const ML_Mdns *m);

/* Entrega el servidor 'i' (0..count-1). Devuelve 0, o -1 si 'i' no existe. */
int ML_MdnsGet(const ML_Mdns *m, int i, ML_MdnsServer *out);

#endif /* ML_MDNS_H */
