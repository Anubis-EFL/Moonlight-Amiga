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
 * mltls.h - sesion TLS con certificado de cliente sobre un ML_NetIo (paso I3a).
 *
 * AmiSSL NO toca el socket (T1): la sesion usa dos BIO de memoria. Lo que llega por la red se
 * mete en 'rbio'; lo que AmiSSL quiere mandar se saca de 'wbio'; el movimiento entre esos BIO
 * y el ML_NetIo (que es quien sabe de sockets) lo hace este modulo. Asi no hay que pasar
 * AmiSSL_SocketBase ni dejar que AmiSSL pise el errno de Roadshow, y los plazos son los de
 * ML_NetIo.
 *
 * El servidor no se valida por cadena de CA (T2): su certificado se compara con el que
 * guardo el emparejamiento (el servidor lo dio en el paso 1 y se verifico con el PIN). Sin
 * certificado guardado no se conecta (T3).
 *
 * Requiere AmiSSL abierta en la tarea que llama (ML_AmiSSLOpen / ML_AmiSSLAttach).
 * Una sesion la usa una sola tarea (T8). SIN PROBAR en el Amiga.
 */
#ifndef ML_TLS_H
#define ML_TLS_H

#include "mlio.h"

/* Errores de TLS. Los de red (plazo, envio, recepcion) son los ML_HTTP_ERR_* de mlhttp.h. */
#define ML_TLS_E_ARGS         (-40)  /* argumentos no validos */
#define ML_TLS_E_HANDSHAKE    (-41)  /* el apreton fallo o el servidor cerro durante el: ver sslError */
#define ML_TLS_E_PIN          (-42)  /* el certificado del servidor NO es el guardado */
#define ML_TLS_E_NOSERVERCERT (-43)  /* no hay certificado del servidor guardado, o no se lee */
#define ML_TLS_E_IDENTITY     (-44)  /* el certificado o la clave de cliente no se pueden cargar */
#define ML_TLS_E_CRYPTO       (-45)  /* AmiSSL no pudo crear el contexto o la sesion (memoria?) */
#define ML_TLS_E_PROTOCOL     (-46)  /* error de TLS tras el apreton (p. ej. el servidor rechaza
                                        nuestro certificado de cliente): ver sslError */

#define ML_TLS_PUMP 4096             /* trozo con que se mueven los bytes entre BIO y red */

typedef struct ML_TlsConfig {
	const char *clientCertPem;   /* certificado de cliente (PEM); NULL = sin identidad */
	int         clientCertLen;
	const char *clientKeyPem;    /* su clave privada (PEM, sin cifrar) */
	int         clientKeyLen;
	const char *serverCertPem;   /* certificado del servidor que hay que reconocer (PEM) */
	int         serverCertLen;
} ML_TlsConfig;

/* La memoria la pone el llamador (static o AllocVec). Se rellena en ML_TlsOpen. */
typedef struct ML_TlsSession {
	ML_NetIo              io;        /* lo que se pasa a ML_HttpExchange (ML_TlsIo) */
	const ML_NetIo       *raw;       /* la conexion de debajo */
	struct ssl_ctx_st    *ctx;
	struct ssl_st        *ssl;
	struct bio_st        *rbio;      /* red -> AmiSSL */
	struct bio_st        *wbio;      /* AmiSSL -> red */
	int                   open;      /* 1 tras un apreton correcto */
	unsigned long         sslError;  /* ultimo error de la pila de AmiSSL (para diagnostico), 0 si ninguno */
	unsigned char         pump[ML_TLS_PUMP];
} ML_TlsSession;

/*
 * ML_TlsOpen - hace el apreton TLS por 'raw' y comprueba el certificado del servidor.
 * 0 si va bien; si no, un ML_TLS_E_* o un ML_HTTP_ERR_TIMEOUT / ERR_SEND / ERR_RECV de la red.
 * Si falla deja la sesion limpia (no hace falta ML_TlsClose).
 */
int ML_TlsOpen(ML_TlsSession *s, const ML_NetIo *raw, const ML_TlsConfig *cfg);

/* La sesion como ML_NetIo (send / recv cifrados). Valido mientras la sesion este abierta. */
const ML_NetIo *ML_TlsIo(ML_TlsSession *s);

/* Manda close_notify (si se puede) y libera todo. Se puede llamar dos veces. */
void ML_TlsClose(ML_TlsSession *s);

/* Texto en espanol para un ML_TLS_E_*; cualquier otro codigo, el de ML_HttpErrorText. */
const char *ML_TlsErrorText(int code);

#endif
