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
 * applist_tls.h - /applist por HTTPS con certificado de cliente (paso I3b).
 */
#ifndef ML_APPLIST_TLS_H
#define ML_APPLIST_TLS_H

#include "applist.h"
#include "mltls.h"

/*
 * Pide /applist a host:port (puerto HTTPS) con la identidad de 'cfg' y lo analiza en apps[0..max).
 * 'work' (workSize bytes) guarda la respuesta. Devuelve el numero de aplicaciones (>= 0) o un codigo
 * NEGATIVO: ML_HTTP_ERR_* / ML_TLS_E_* de la peticion (ML_TlsErrorText da el texto), -20 si el XML
 * no es la respuesta esperada, -21 si status_code != 200. *total: ver ML_AppListParse.
 */
int ML_AppListGetTls(const char *host, unsigned short port, int timeoutMs, ML_App *apps, int max,
                     int *total, char *work, int workSize, ML_TlsSession *sess, const ML_TlsConfig *cfg);

#endif
