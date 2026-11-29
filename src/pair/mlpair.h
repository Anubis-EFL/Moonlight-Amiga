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
 * mlpair.h - emparejamiento con el servidor: pasos 1 a 4 por HTTP claro (paso I2) y paso 5 por
 * HTTPS (paso I3a).
 *
 * El protocolo es el de client.c de Moonlight
 * Embedded 2.7.1, con dos diferencias deliberadas:
 *   - Todo lo que manda el servidor se valida (hexadecimal, longitudes, etiquetas).
 *   - Se comprueba que el servidor conoce el PIN (hash del desafio) ademas de la
 *     firma del secreto; asi un PIN equivocado se distingue de un ataque.
 *
 * Este modulo NO toca la red: recibe una funcion de transporte (ML_PairGetFn). La
 * real esta en src/net/pairhttp.c (sockets de Roadshow); el PC prueba la logica con
 * un servidor falso (tests/host/pair/test_pairflow.c). Requiere AmiSSL abierta.
 *
 * El paso 5 ("pairchallenge", HTTPS con certificado de cliente) lo hace ML_PairRun si el
 * llamador da 'getSecure'; sin el, solo se hacen los pasos 1 a 4 (como en la 0.1.45). Moonlight
 * Embedded y Qt no dan el emparejamiento por terminado hasta el paso 5. En la 0.1.45, tras el
 * paso 4, Sunshine siguio dando PairStatus 0 por HTTP; el porque no esta verificado.
 *
 * Pasos 1 a 4 probados en el Amiga contra Sunshine 7.1.431 (0.1.45); el paso 5, no.
 */
#ifndef ML_PAIR_H
#define ML_PAIR_H

#include "mlpki.h"

/* Codigos de error (negativos). */
#define ML_PAIR_OK        0
#define ML_PAIR_E_ARGS   (-1)   /* PIN que no son 4 cifras, funcion de transporte ausente... */
#define ML_PAIR_E_NET    (-2)   /* el transporte fallo: ver ML_PairResult.netError */
#define ML_PAIR_E_HTTP   (-3)   /* HTTP distinto de 200: ver ML_PairResult.httpStatus */
#define ML_PAIR_E_STATUS (-4)   /* el XML no es el esperado o status_code != 200 */
#define ML_PAIR_E_REFUSED (-5)  /* el servidor contesta paired=0 (PIN mal, rechazado...) */
#define ML_PAIR_E_FORMAT (-6)   /* falta una etiqueta, hexadecimal mal o longitud imposible */
#define ML_PAIR_E_SIZE   (-7)   /* algo no cabe en los buffers */
#define ML_PAIR_E_CRYPTO (-8)   /* AmiSSL fallo */
#define ML_PAIR_E_MITM   (-9)   /* la firma del secreto del servidor no es de su certificado */
#define ML_PAIR_E_PIN    (-10)  /* el servidor no demuestra conocer el PIN */
#define ML_PAIR_E_BUSY   (-11)  /* paired=1 pero sin certificado: ya hay otro emparejamiento en curso */
#define ML_PAIR_E_TLS    (-12)  /* paso 5: fallo el transporte HTTPS (TLS, certificado fijado...):
                                   ver ML_PairResult.netError y ML_TlsErrorText */

const char *ML_PairErrorText(int code);

/*
 * Transporte: pide 'pathAndQuery' al servidor (puerto HTTP) y deja el CUERPO de la
 * respuesta en 'body' terminado en NUL. Devuelve 0 si hubo respuesta (y *httpStatus
 * con su codigo) o un codigo negativo del transporte. 'timeoutMs' es el plazo de toda
 * la peticion.
 */
typedef int (*ML_PairGetFn)(void *ctx, const char *pathAndQuery, int timeoutMs,
                            char *body, int bodySize, int *httpStatus);

/*
 * Transporte del paso 5, por HTTPS. Como ML_PairGetFn, pero recibe ademas el certificado del
 * servidor (PEM) que tiene que presentar: el que acaba de llegar en el paso 1, que aun no esta
 * guardado en ningun sitio. Devuelve 0 o un codigo negativo del transporte (ML_HTTP_ERR_*,
 * ML_TLS_E_*). La real esta en src/net/pairhttps.c.
 */
typedef int (*ML_PairGetSecureFn)(void *ctx, const char *serverCertPem, int serverCertLen,
                                  const char *pathAndQuery, int timeoutMs,
                                  char *body, int bodySize, int *httpStatus);

/* Aviso de progreso opcional (step 1..5, o 0 para /unpair). */
typedef void (*ML_PairProgressFn)(void *ctx, int step, const char *text);

typedef struct ML_PairConfig {
    ML_PairGetFn      get;
    void             *getCtx;
    ML_PairGetSecureFn getSecure;    /* NULL = no hacer el paso 5 */
    void             *getSecureCtx;
    char              pin[5];        /* cuatro cifras ASCII y NUL */
    int               serverMajor;   /* version mayor de appversion; 0 = desconocida (= 7) */
    int               pinTimeoutMs;  /* paso 1: espera a que una persona escriba el PIN */
    int               timeoutMs;     /* pasos 2 a 4 y /unpair */
    ML_PairProgressFn progress;      /* puede ser NULL */
    void             *progressCtx;
    /* Solo para ML_PairUnpair: certificado (PEM) del servidor que hay que reconocer para mandar
     * tambien el /unpair por HTTPS con nuestro certificado (necesita getSecure). NULL = solo por
     * HTTP claro. ML_PairRun lo rellena solo al limpiar tras un fallo. */
    const char       *unpairCert;
    int               unpairCertLen;
} ML_PairConfig;

typedef struct ML_PairResult {
    int  step;          /* paso en que se detuvo (1..5); 0 si todo fue bien */
    int  netError;      /* codigo del transporte, si el error fue ML_PAIR_E_NET o ML_PAIR_E_TLS */
    int  httpStatus;    /* ultimo codigo HTTP recibido */
    int  pkiError;      /* ultimo error de ML_Pki* si hubo uno */
    int  unpairSent;    /* 1 si tras fallar se mando /unpair */
    int  unpairSecure;  /* 1 si el /unpair por HTTPS (con certificado de cliente) contesto 200 */
    char serverCert[ML_PEM_MAX];   /* certificado PEM del servidor (paso 1) */
    int  serverCertLen;
} ML_PairResult;

/*
 * Memoria de trabajo que pone el llamador (static o AllocVec: son unos 37 KB, no va
 * a la pila). 'req' es el buffer de la peticion HTTP para el transporte real.
 */
typedef struct ML_PairWork {
    char body[10240];   /* respuesta del servidor */
    char path[8800];    /* URL de la peticion (el paso 1 lleva el certificado en hexadecimal) */
    char tag[8200];     /* valor de una etiqueta (hexadecimal) */
    char req[9000];     /* peticion HTTP completa, para el transporte */
} ML_PairWork;

/*
 * ML_PairRun - hace los pasos 1 a 4 y, si hay 'getSecure', el 5. Si falla despues de empezar manda /unpair
 * (ML_PairUnpair, tambien por HTTPS si se puede) para no dejar el servidor a medias (como Moonlight Embedded). 0 si va bien; si no, un
 * ML_PAIR_E_* y res->step dice en que paso.
 * 'id' es la identidad del cliente (ML_IdentityLoad/Generate). 'res' se rellena siempre.
 */
int ML_PairRun(const ML_Identity *id, const ML_PairConfig *cfg, ML_PairWork *work,
               ML_PairResult *res);

/*
 * ML_PairUnpair - manda /unpair. Si hay 'unpairCert' y 'getSecure', primero por HTTPS con el
 * certificado de cliente (res->unpairSecure = 1 si contesto 200) y despues, siempre, por HTTP claro.
 * Con Sunshine 7.1.431 el de HTTP claro contesta 200 pero NO desempareja (0.1.47, en el Amiga); el
 * de HTTPS esta sin verificar. 0 si algun /unpair obtuvo respuesta (no mira el contenido).
 * Quien lo llame debe comprobar el resultado con serverinfo por HTTPS (PairStatus).
 */
int ML_PairUnpair(const ML_PairConfig *cfg, ML_PairWork *work, ML_PairResult *res);

#endif /* ML_PAIR_H */
