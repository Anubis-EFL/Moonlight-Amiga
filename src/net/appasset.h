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
 * appasset.h - la caratula de una aplicacion (/appasset por HTTPS con certificado de cliente).
 * SIN COMPILAR NI PROBAR en el Amiga; los nombres de los parametros estan por comprobar.
 */
#ifndef ML_APPASSET_H
#define ML_APPASSET_H

#include "mltls.h"

#define ML_ASSET_E_STATUS (-22)  /* el servidor contesto con un codigo HTTP distinto de 200 */
#define ML_ASSET_E_NOTPNG (-23)  /* el cuerpo no empieza por la firma PNG */
#define ML_ASSET_E_PATH   (-24)  /* no cabe la ruta de la peticion */

/* La firma PNG (8 bytes) al principio de @data (@len bytes). 1 si la lleva. Puro. */
int ML_IsPng(const unsigned char *data, unsigned long len);

/* Lo que ML_PngInfo saca de un PNG. */
struct ML_PngInfo {
	unsigned long Width, Height;
	int BitDepth, ColorType, Interlace;
	int Complete;  /* 1 si tras la firma hay IHDR, trozos bien formados y un IEND que acaba justo al final */
};

/*
 * Recorre los trozos del PNG (longitud, tipo, datos, CRC; no comprueba el CRC ni descomprime) y rellena @info.
 * Devuelve 0 si hay un IHDR valido (@info->Complete dice si el fichero esta entero), o -1 si no es un PNG o falta IHDR. Puro.
 */
int ML_PngInfoGet(const unsigned char *data, unsigned long len, struct ML_PngInfo *info);

/*
 * "/appasset?uniqueid=...&uuid=<32 hex>&appid=<id>&AssetType=2&AssetIdx=0" en @out (@outMax bytes, hacen falta 160).
 * Devuelve la longitud o ML_ASSET_E_PATH. Puro.
 */
int ML_AppAssetPath(unsigned long seed, long appId, char *out, int outMax);

/*
 * Pide la caratula de @appId a host:port (puerto HTTPS) con la identidad de @cfg. @buf (@bufSize bytes) recibe el PNG
 * tal cual (con un NUL detras que no cuenta); *@pngLen es su longitud. Devuelve 0 o un codigo negativo:
 * ML_HTTP_ERR_* / ML_TLS_E_* de la peticion (ML_TlsErrorText), ML_HTTP_ERR_SIZE si la imagen no cabe,
 * ML_ASSET_E_STATUS o ML_ASSET_E_NOTPNG.
 * 0.1.250: *@httpStatus (si no es NULL) recibe el codigo HTTP que dio el servidor (0 si no hubo respuesta).
 */
int ML_AppAssetGetTls(const char *host, unsigned short port, int timeoutMs, long appId, char *buf, int bufSize,
                      int *pngLen, int *httpStatus, ML_TlsSession *sess, const ML_TlsConfig *cfg);

#endif
