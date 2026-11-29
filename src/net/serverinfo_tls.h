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
 * serverinfo_tls.h - /serverinfo por HTTPS con certificado de cliente (paso I3a).
 */
#ifndef ML_SERVERINFO_TLS_H
#define ML_SERVERINFO_TLS_H

#include "serverinfo.h"
#include "mltls.h"

/*
 * Como ML_ServerInfoGet, pero por HTTPS (puerto HttpsPort, 47984 en Sunshine) con la identidad
 * de 'cfg'. Por HTTPS el servidor SI dice si este cliente esta emparejado (PairStatus 1);
 * por HTTP puede decir siempre 0 (sin verificar). Devuelve un ML_HTTP_ERR_*,
 * un ML_TLS_E_*, -20 (XML no valido) o -21 (status_code != 200); ML_TlsErrorText da el texto.
 */
int ML_ServerInfoGetTls(const char *host, unsigned short port, int timeoutMs, ML_ServerInfo *info,
                        char *work, int workSize, ML_TlsSession *sess, const ML_TlsConfig *cfg);

#endif
