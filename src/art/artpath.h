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
 * artpath.h - rutas de la cache de caratulas. Parte pura: sin AmigaDOS; se prueba en el PC
 * (tests/host/test_artpath.c). 0.1.131: la cache guarda el PNG tal cual llega del servidor (antes un .mlt reducido).
 */
#ifndef ML_ARTPATH_H
#define ML_ARTPATH_H

#define ML_ARTPATH_E_ARGS (-1)
#define ML_ARTPATH_E_SIZE (-2) /* no cabe en el buffer */

/*
 * Ruta de la caratula: "<artdir>/<clave>/<appid>.png" ('/' solo si artdir no acaba en ':' o '/'). Devuelve la longitud o un
 * ML_ARTPATH_E_*. @appId con signo (los ids de Sunshine caben en 32 bits con signo).
 */
int ML_ArtPath(const char *artDir, const char *serverKey, long appId, char *out, int outMax);

/* Igual, solo hasta el cajon del servidor: "<artdir>/<clave>". */
int ML_ArtServerDir(const char *artDir, const char *serverKey, char *out, int outMax);

/* Imagen por defecto de las aplicaciones sin caratula: "<artdir>/default.png" (la pone el usuario; el programa no la crea). */
int ML_ArtDefaultPath(const char *artDir, char *out, int outMax);

#endif
