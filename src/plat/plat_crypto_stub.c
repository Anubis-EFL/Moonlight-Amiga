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
 * plat_crypto_stub.c - cripto PROVISIONAL del nucleo (paso G).
 *
 * El nucleo (moonlight-common-c) cifra y descifra con PlatformCrypto.c, que
 * en el original usa OpenSSL o mbedTLS. Aqui eso lo hara AmiSSL (paso H,
 *). Mientras tanto este fichero da las mismas
 * funciones para que el nucleo ENLACE, pero NO CIFRA NADA:
 *
 *   - PltCreateCryptoContext devuelve NULL (sin contexto).
 *   - PltEncryptMessage / PltDecryptMessage devuelven false.
 *   - PltGenerateRandomData rellena con ceros y anota el uso en
 *     ML_CryptoStubUsed: NO es aleatorio. Nada que dependa de este fichero
 *     puede usarse en una conexion real.
 *
 * Se borra cuando exista plat_crypto.c (paso H); nada mas lo referencia.
 */
#include "PlatformCrypto.h"
#include <string.h>

/* Distinto de cero si alguien pidio datos "aleatorios" a este sustituto. */
int ML_CryptoStubUsed;

PPLT_CRYPTO_CONTEXT PltCreateCryptoContext(unsigned char replayWindowCount)
{
    return NULL;
}

void PltDestroyCryptoContext(PPLT_CRYPTO_CONTEXT ctx)
{
}

bool PltEncryptMessage(PPLT_CRYPTO_CONTEXT ctx, int algorithm, int flags,
                       unsigned char* key, int keyLength,
                       unsigned char* iv, int ivLength,
                       unsigned char* tag, int tagLength,
                       unsigned char* inputData, int inputDataLength,
                       unsigned char* outputData, int* outputDataLength)
{
    return false;
}

bool PltDecryptMessage(PPLT_CRYPTO_CONTEXT ctx, int algorithm, int flags,
                       unsigned char replayWindowIndex,
                       unsigned int sequenceNumber,
                       unsigned char* key, int keyLength,
                       unsigned char* iv, int ivLength,
                       unsigned char* tag, int tagLength,
                       unsigned char* inputData, int inputDataLength,
                       unsigned char* outputData, int* outputDataLength)
{
    return false;
}

void PltGenerateRandomData(unsigned char* data, int length)
{
    ML_CryptoStubUsed = 1;
    if (length > 0)
        memset(data, 0, (size_t)length);
}
