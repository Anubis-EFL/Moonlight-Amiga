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
 * serverinfo.h - informacion del servidor (Sunshine/GFE) por HTTP, paso H2.
 */
#ifndef ML_SERVERINFO_H
#define ML_SERVERINFO_H

typedef struct {
	int  statusCode;            /* atributo status_code de <root> (200 = bien) */
	char hostname[64];
	char appVersion[32];        /* appversion */
	char gfeVersion[48];        /* GfeVersion */
	char uniqueId[40];          /* uniqueid del servidor */
	char mac[24];
	char localIp[48];           /* LocalIP */
	char state[64];             /* p.ej. SUNSHINE_SERVER_FREE */
	long httpsPort;             /* HttpsPort (47984 normalmente) */
	long externalPort;          /* ExternalPort (47989) */
	long pairStatus;            /* 1 = este cliente ya esta emparejado */
	long currentGame;           /* id de la aplicacion en curso, 0 = ninguna */
	long codecModeSupport;      /* ServerCodecModeSupport (mascara) */
	long maxLumaPixelsHevc;     /* MaxLumaPixelsHEVC (0 = sin HEVC) */
	unsigned long missing;      /* bit i = falta el campo i (ML_SI_*) */
} ML_ServerInfo;

/* bits de ML_ServerInfo.missing */
#define ML_SI_HOSTNAME   0x0001UL
#define ML_SI_APPVERSION 0x0002UL
#define ML_SI_UNIQUEID   0x0004UL
#define ML_SI_HTTPSPORT  0x0008UL
#define ML_SI_PAIRSTATUS 0x0010UL
#define ML_SI_STATE      0x0020UL
#define ML_SI_CODEC      0x0040UL

/* Nombres de las etiquetas que faltan, separados por espacios (para mostrar). */
const char *ML_ServerInfoMissingText(unsigned long missing, char *out, int outSize);

/* Identificador fijo del cliente (el mismo que usara el emparejamiento). */
#define ML_CLIENT_UNIQUEID "0123456789ABCDEF"

/* XML -> estructura. 0 bien; -1 no es la respuesta esperada; -2 status_code != 200. */
int ML_ServerInfoParse(const char *xml, ML_ServerInfo *info);

/* Ruta de la peticion: "/serverinfo?uniqueid=...&uuid=<32 hex>". 'out' >= 96 bytes. */
void ML_ServerInfoPath(unsigned long seed, char *out);

/* Genera 32 caracteres hex + NUL en out (>= 33 bytes) a partir de seed. */
void ML_MakeUuid(unsigned long seed, char *out);

/* Pide /serverinfo a host:port y lo analiza. Devuelve el codigo de ML_HttpGet,
 * -20 si el XML no vale, -21 si status_code != 200. Necesita sockets (plat_sock). */
int ML_ServerInfoGet(const char *host, unsigned short port, int timeoutMs, ML_ServerInfo *info,
                     char *work, int workSize);

#endif
