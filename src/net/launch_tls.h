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
 * launch_tls.h - /launch, /resume y /cancel por HTTPS con certificado de cliente (paso J1).
 */
#ifndef ML_LAUNCH_TLS_H
#define ML_LAUNCH_TLS_H

#include "launch.h"
#include "mltls.h"

/* Plazos: arrancar una aplicacion puede tardar; cancelar no (sin comprobar contra Sunshine). */
#define ML_LAUNCH_TIMEOUT_MS 30000
#define ML_CANCEL_TIMEOUT_MS 10000

/*
 * Pide /launch (o /resume si p->resume) a host:port (puerto HTTPS) y analiza la respuesta en *r.
 * 'work' (workSize bytes) guarda la respuesta. Devuelve 0 o un codigo NEGATIVO: ML_HTTP_ERR_* /
 * ML_TLS_E_* de la peticion, -20 si el XML no vale, -21 si status_code != 200, -22 si el servidor
 * rechazo ("0" o sin gamesession/resume). Con -21, r->statusCode/statusMessage dicen por que.
 */
int ML_LaunchGetTls(const char *host, unsigned short port, int timeoutMs, const ML_LaunchParams *p,
                    ML_LaunchResult *r, char *work, int workSize, ML_TlsSession *sess,
                    const ML_TlsConfig *cfg);

/* Igual para /cancel. */
int ML_CancelGetTls(const char *host, unsigned short port, int timeoutMs, ML_LaunchResult *r,
                    char *work, int workSize, ML_TlsSession *sess, const ML_TlsConfig *cfg);

#endif
