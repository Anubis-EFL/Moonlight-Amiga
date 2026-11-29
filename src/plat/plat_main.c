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
 * plat_main.c - arranque y cierre de la capa de plataforma, y PltSafeStrcpy.
 * Sustituye lo que en el Platform.c original no es tiempo ni hilos.
 *
 * Con el nucleo (sin ML_PLAT_NO_LIMELIGHT) initializePlatform tambien abre
 * los sockets y ENet, como el original; los programas de prueba que no
 * lo llevan (MLPlat, MLSock...) se quedan con tiempo e hilos.
 */
#include <exec/types.h>
#include <string.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <proto/dos.h>

#include "../../core/amiga/Platform.h"
#include "../../core/amiga/PlatformThreads.h"
#include "plat_internal.h"

#ifndef ML_PLAT_NO_LIMELIGHT
/* De plat_sock.c y plat_enet.c; declaradas aqui para no necesitar las cabeceras de ENet. */
int initializePlatformSockets(void);
void cleanupPlatformSockets(void);
void enterLowLatencyMode(void);
void exitLowLatencyMode(void);
int enet_initialize(void);
void enet_deinitialize(void);
#endif

/*
 * Contador de initializePlatform() (decision S1): LiStartConnection la vuelve a llamar
 * dentro del nucleo, y un programa que ya la llamo para usar la red antes (serverinfo, /launch) no debe
 * abrirlo todo dos veces. La primera llamada inicializa; las siguientes solo suman. cleanupPlatform()
 * resta y solo cierra al llegar a cero. Con una sola llamada, todo igual que antes.
 */
static int InitCount;

/* 0.2.3 (TEMPORAL, diagnostico): el contador se anota en MLSplit.log (plat_sock.c, solo SplitMode). Las utilidades que enlazan plat_main.c
 * sin plat_sock.c (ML_PLAT_NO_LIMELIGHT: MLPlat, MLCrypto, MLCert) no lo tienen: ahi no hace nada. */
#ifndef ML_PLAT_NO_LIMELIGHT
#define SOCKCOUNT(what, before, after) ML_SockCount((what), (before), (after))
#else
#define SOCKCOUNT(what, before, after) ((void)0)
#endif

int initializePlatform(void)
{
    if (InitCount > 0) {
        InitCount++;
        SOCKCOUNT("initializePlatform (suma)", (long)InitCount - 1, (long)InitCount);   /* 0.2.3 (TEMPORAL) */
        return 0;
    }
    PltTicksInit();
    if (ML_ThreadsInit() != 0)
        return -1;
#ifndef ML_PLAT_NO_LIMELIGHT
    {
        int err;

        /* Cifrado del nucleo (AmiSSL). La tarea que llama aqui
         * es la que abre AmiSSL y la que lo cierra en cleanupPlatform(). */
        err = ML_AmiSSLOpen();
        if (err != 0) {
            ML_ThreadsExit();
            return -10 - err;          /* -11 falta AmiSSL, -12 no abre */
        }
        err = initializePlatformSockets();
        if (err != 0) {
            ML_AmiSSLClose();
            ML_ThreadsExit();
            return err;
        }
        err = enet_initialize();
        if (err != 0) {
            cleanupPlatformSockets();
            ML_AmiSSLClose();
            ML_ThreadsExit();
            return err;
        }
        enterLowLatencyMode();
    }
#endif
    InitCount = 1;
    SOCKCOUNT("initializePlatform (abre)", 0, 1);                                      /* 0.2.3 (TEMPORAL) */
    return 0;
}

void cleanupPlatform(void)
{
    if (InitCount <= 0) {
        SOCKCOUNT("cleanupPlatform (sin init previo)", (long)InitCount, (long)InitCount);   /* 0.2.3 (TEMPORAL) */
        return;                        /* sin initializePlatform previo: nada que cerrar */
    }
    if (--InitCount > 0) {
        SOCKCOUNT("cleanupPlatform (resta)", (long)InitCount + 1, (long)InitCount);        /* 0.2.3 (TEMPORAL) */
        return;                        /* aun hay otro usuario de la capa */
    }
    SOCKCOUNT("cleanupPlatform (CIERRA TODO)", 1, 0);                                      /* 0.2.3 (TEMPORAL) */
#ifndef ML_PLAT_NO_LIMELIGHT
    exitLowLatencyMode();
    cleanupPlatformSockets();
    enet_deinitialize();
    ML_AmiSSLClose();
#endif
    ML_ThreadsExit();
    ML_TimeClose();
}

bool PltSafeStrcpy(char *dest, size_t dest_size, const char *src)
{
    if (dest_size == 0)
        return false;
    if (strlen(src) >= dest_size) {
        dest[0] = 0;
        return false;
    }
    strcpy(dest, src);
    return true;
}

/* strdup: copia una cadena en memoria nueva (se libera con free). */
char *ML_Strdup(const char *s)
{
    size_t n = strlen(s) + 1;
    char *d = (char *)malloc(n);

    if (d != NULL)
        memcpy(d, s, n);
    return d;
}

/* strtok_r como en POSIX: parte "str" por los caracteres de "delim"; *saveptr guarda donde seguir. */
char *ML_Strtok_r(char *str, const char *delim, char **saveptr)
{
    char *start, *end;

    start = (str != NULL) ? str : *saveptr;
    if (start == NULL)
        return NULL;
    start += strspn(start, delim);       /* salta delimitadores iniciales */
    if (*start == 0) {
        *saveptr = NULL;
        return NULL;
    }
    end = start + strcspn(start, delim); /* fin de la palabra */
    if (*end != 0) {
        *end = 0;
        *saveptr = end + 1;
    } else {
        *saveptr = NULL;
    }
    return start;
}

#ifdef ML_PLAT_NO_LIMELIGHT
/* Registro de mensajes cuando no hay nucleo (programas de prueba): a la consola. */
void ML_PlatLog(const char *format, ...)
{
    char buf[256];
    va_list ap;

    va_start(ap, format);
    vsnprintf(buf, sizeof(buf), format, ap);
    va_end(ap);
    PutStr(buf);
}
#endif
