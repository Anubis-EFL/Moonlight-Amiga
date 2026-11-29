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
 * plat_amissl.c - apertura de AmiSSL para la capa de plataforma (paso H1).
 *
 * Resumen:
 *   - Una sola base de AmiSSL, compartida por todos los hilos del programa.
 *   - La tarea que llama a ML_AmiSSLOpen() queda inicializada (InitAmiSSL lo
 *     hace OpenAmiSSLTagList por su cuenta).
 *   - Cada hilo creado con PltCreateThread() se inicializa solo: este fichero
 *     registra en plat_thread.c dos ganchos (Attach/Detach).
 *   - NO se pasa AmiSSL_SocketBase: el cifrado no usa red.
 *
 * SIN COMPILAR NI PROBAR en el Amiga.
 */
#include <exec/types.h>
#include <dos/dos.h>
#include <utility/tagitem.h>
#include <proto/exec.h>

#include "amissl_min.h"      /* declaraciones minimas; proto/amissl.h no compila con vbcc */
#include "plat_internal.h"

/* Bases que exigen las cabeceras de AmiSSL (proto/amissl.h, proto/amisslmaster.h). */
struct Library *AmiSSLMasterBase = NULL;
struct Library *AmiSSLBase = NULL;
struct Library *AmiSSLExtBase = NULL;

/*
 * errno que AmiSSL rellena si una funcion suya falla. El cifrado no lo mira
 * (usa el valor de retorno); es compartido y una carrera sobre el no importa.
 */
static int AmiSSLErrno;

static BOOL Opened;

int ML_AmiSSLOpen(void)
{
    struct TagItem tags[5];

    if (Opened)
        return 0;

    AmiSSLMasterBase = OpenLibrary("amisslmaster.library", AMISSLMASTER_MIN_VERSION);
    if (AmiSSLMasterBase == NULL)
        return 1;                       /* AmiSSL no esta instalado (o es muy viejo) */

    tags[0].ti_Tag = AmiSSL_UsesOpenSSLStructs; tags[0].ti_Data = FALSE;
    tags[1].ti_Tag = AmiSSL_GetAmiSSLBase;      tags[1].ti_Data = (ULONG)&AmiSSLBase;
    tags[2].ti_Tag = AmiSSL_GetAmiSSLExtBase;   tags[2].ti_Data = (ULONG)&AmiSSLExtBase;
    tags[3].ti_Tag = AmiSSL_ErrNoPtr;           tags[3].ti_Data = (ULONG)&AmiSSLErrno;
    tags[4].ti_Tag = TAG_DONE;                  tags[4].ti_Data = 0;

    if (OpenAmiSSLTagList(AMISSL_CURRENT_VERSION, tags) != 0) {
        CloseLibrary(AmiSSLMasterBase);
        AmiSSLMasterBase = NULL;
        AmiSSLBase = NULL;
        AmiSSLExtBase = NULL;
        return 2;                       /* no se pudo abrir amissl.library */
    }

    Opened = TRUE;
    ML_ThreadSetHooks(ML_AmiSSLAttach, ML_AmiSSLDetach);
    return 0;
}

void ML_AmiSSLClose(void)
{
    if (!Opened)
        return;
    ML_ThreadSetHooks(NULL, NULL);
    CloseAmiSSL();                      /* tambien hace CleanupAmiSSL de esta tarea */
    CloseLibrary(AmiSSLMasterBase);
    AmiSSLMasterBase = NULL;
    AmiSSLBase = NULL;
    AmiSSLExtBase = NULL;
    Opened = FALSE;
}

/* Cada hilo que use AmiSSL (distinto del que abrio) tiene que pasar por aqui. */
void ML_AmiSSLAttach(void)
{
    struct TagItem tags[2];

    if (!Opened)
        return;
    tags[0].ti_Tag = AmiSSL_ErrNoPtr; tags[0].ti_Data = (ULONG)&AmiSSLErrno;
    tags[1].ti_Tag = TAG_DONE;        tags[1].ti_Data = 0;
    InitAmiSSLA(tags);
}

void ML_AmiSSLDetach(void)
{
    if (!Opened)
        return;
    CleanupAmiSSLA(NULL);
}
