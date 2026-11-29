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
 * mlserverkey.h - nombre del fichero del certificado de cada servidor (0.1.122).
 * Parte pura: texto a texto, sin AmiSSL ni AmigaDOS; se prueba en el PC (tests/host/test_serverkey.c).
 */
#ifndef ML_SERVERKEY_H
#define ML_SERVERKEY_H

/* Longitud maxima de la clave dentro de "server-<clave>.pem" para que el nombre quepa en 30 caracteres (FFS). */
#define ML_SERVERKEY_MAX 19

/* Puerto HTTP por omision de Sunshine: no lleva sufijo en la clave. */
#define ML_SERVERKEY_DEFAULT_PORT 47989

/*
 * La clave sola ("192.168.0.5", "pc-sala_47990"): host en minusculas con todo lo que no sea letra, cifra, '.' o '-'
 * cambiado por '_', mas "_<puerto>" si el puerto no es 0 ni 47989; si pasa de ML_SERVERKEY_MAX se acorta a 12
 * caracteres y se le pone "~" y 6 cifras hexadecimales (FNV-1a de la clave entera). Sirve de nombre de cajon (caratulas).
 * Devuelve su longitud (1..ML_SERVERKEY_MAX), o -1 argumentos o host vacio, -2 @outMax < ML_SERVERKEY_MAX + 1.
 */
int ML_ServerKey(const char *host, unsigned long port, char *out, int outMax);

/*
 * "server-<clave>.pem" para @host y @port. <clave> es el host en minusculas con todo lo que no sea letra, cifra, '.' o
 * '-' cambiado por '_', mas "_<puerto>" si el puerto no es 0 ni 47989; si pasa de ML_SERVERKEY_MAX se acorta a 12
 * caracteres y se le pone "~" y 6 cifras hexadecimales de un FNV-1a de la clave entera.
 * Devuelve la longitud del nombre (<= 30), o un negativo: -1 argumentos o host vacio, -2 @outMax pequeno (hacen falta 31).
 */
int ML_ServerKeyFile(const char *host, unsigned long port, char *out, int outMax);

#endif
