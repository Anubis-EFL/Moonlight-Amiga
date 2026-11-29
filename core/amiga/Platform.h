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
 * Platform.h (Amiga) - sustituye al Platform.h de moonlight-common-c.
 *
 * El del proyecto original elige por sistema (Windows, POSIX, consolas) y
 * trae pthread, sockets y las macros del orden de bytes. Aqui se deja lo que
 * el nucleo usa, con los mismos nombres, para AmigaOS 3.x y vbcc. Va delante
 * en -I (core/amiga), asi el nucleo no sabe que no es el original.
 *
 * No incluye cabeceras de exec/dos: el nucleo no debe ver tipos del Amiga.
 */
#ifndef ML_CORE_PLATFORM_H
#define ML_CORE_PLATFORM_H
/* Guarda de inclusion y no "#pragma once": vbcc ignora #pragma once (0.1.25: funciones redefinidas). */

#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include "ml_alloc.h"      /* malloc/free del nucleo sobre AllocVec/FreeVec (0.1.142) */

#define LC_AMIGA
#define LC_POSIX_LIKE_SOCKETS 1   /* ver PlatformSockets.h (parte 2) */

/* Las pruebas de la capa (MLPlat) no necesitan el nucleo: -DML_PLAT_NO_LIMELIGHT. */
#ifndef ML_PLAT_NO_LIMELIGHT
#include "Limelight.h"
#endif

#ifdef ML_PLAT_NO_LIMELIGHT
/* Sin el nucleo no hay ListenerCallbacks: el mensaje va a la consola (plat_main.c). */
void ML_PlatLog(const char* format, ...);
#define Limelog(...) ML_PlatLog(__VA_ARGS__)
#else
/* ListenerCallbacks vive en el nucleo (Limelight-internal.h); se declara aqui
 * para que los ficheros de src/plat que usan Limelog() compilen sin incluir
 * toda la cabecera interna. */
extern CONNECTION_LISTENER_CALLBACKS ListenerCallbacks;
#define Limelog(...) \
    do { \
        if (ListenerCallbacks.logMessage) \
            ListenerCallbacks.logMessage(__VA_ARGS__); \
    } while (0)
#endif

#ifdef LC_DEBUG
#include <assert.h>
#define LC_ASSERT(x) assert(x)
#else
#define LC_ASSERT(x)
#endif

/* Los datos que vienen de la maquina remota se comprueban igual en depuracion. */
#define LC_ASSERT_VT(x) LC_ASSERT(x)

/*
 * Orden de bytes. El Amiga es de orden GRANDE (68k): BE* no hace nada y LE*
 * intercambia. vbcc no tiene __builtin_bswap: se hace con desplazamientos
 * (MLPlat, prueba "bswap", comprueba los resultados con valores conocidos).
 */
static inline uint16_t ML_Bswap16(uint16_t x)
{
    return (uint16_t)((x << 8) | (x >> 8));
}
static inline uint32_t ML_Bswap32(uint32_t x)
{
    return ((x & 0x000000FFUL) << 24) | ((x & 0x0000FF00UL) << 8) |
           ((x & 0x00FF0000UL) >> 8) | ((x & 0xFF000000UL) >> 24);
}
static inline uint64_t ML_Bswap64(uint64_t x)
{
    return ((uint64_t)ML_Bswap32((uint32_t)x) << 32) | ML_Bswap32((uint32_t)(x >> 32));
}

#define BSWAP16(x) ML_Bswap16(x)
#define BSWAP32(x) ML_Bswap32(x)
#define BSWAP64(x) ML_Bswap64(x)

#define LE16(x) BSWAP16(x)
#define LE32(x) BSWAP32(x)
#define LE64(x) BSWAP64(x)
#define BE16(x) (x)
#define BE32(x) (x)
#define BE64(x) (x)
#define IS_LITTLE_ENDIAN() (false)

/*
 * Funciones de C que la biblioteca de vbcc no trae y el nucleo usa (strdup en
 * Connection.c y otros, strtok_r en RtspParser.c). Se implementan en
 * src/plat/plat_main.c y aqui se redirigen con macros, asi el nucleo sigue
 * sin tocarse.
 */
char* ML_Strdup(const char* s);
char* ML_Strtok_r(char* str, const char* delim, char** saveptr);
#define strdup(s) ML_Strdup(s)
#define strtok_r(s, d, p) ML_Strtok_r((s), (d), (p))

int initializePlatform(void);
void cleanupPlatform(void);
bool PltSafeStrcpy(char* dest, size_t dest_size, const char* src);

void PltTicksInit(void);
uint64_t PltGetMicroseconds(void);
uint64_t PltGetMillis(void);

#endif /* ML_CORE_PLATFORM_H */
