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
 * mlhttps.h - GET por HTTPS con certificado de cliente (paso I3a).
 */
#ifndef ML_HTTPS_H
#define ML_HTTPS_H

#include "mlhttp.h"
#include "mltls.h"

/*
 * ML_HttpsGetReq - como ML_HttpGetReq, pero por TLS: conecta a host:port, hace el apreton con
 * la identidad de 'cfg', comprueba que el servidor presenta el certificado guardado, pide
 * pathAndQuery y cierra. 'sess' es la memoria de la sesion (la pone el llamador). 'timeoutMs'
 * es el plazo de TODO (conexion, apreton, peticion, respuesta).
 *
 * Devuelve 0 o un ML_HTTP_ERR_* o un ML_TLS_E_* (ML_TlsErrorText da el texto de los dos).
 * Si fallo el TLS, sess->sslError tiene el ultimo error de AmiSSL para diagnostico.
 */
int ML_HttpsGetReq(const char *host, unsigned short port, const char *pathAndQuery,
                   int timeoutMs, char *buf, int bufSize, ML_HttpResult *res,
                   char *req, int reqSize, ML_TlsSession *sess, const ML_TlsConfig *cfg);

#endif
