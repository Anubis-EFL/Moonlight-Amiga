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
 * plat_crypto.c - PlatformCrypto del nucleo (moonlight-common-c) sobre AmiSSL
 * (paso H1).
 *
 * Sustituye a PlatformCrypto.c del nucleo, que usa OpenSSL o mbedTLS. Ofrece
 * las mismas funciones que declara PlatformCrypto.h y reproduce la logica de
 * su rama OpenSSL: las mismas reglas de CIPHER_FLAG_*, el relleno PKCS7 a
 * mano y la ventana anti-repeticion de 512 mensajes. Lo unico propio es que
 * las llamadas EVP van a amissl.library (proto/amissl.h) y que los hilos
 * deben estar inicializados (plat_amissl.c).
 *
 * Reglas del contexto (heredadas del original, el nucleo las cumple):
 *   - Un contexto cifra O descifra, no las dos cosas, y con una sola clave.
 *   - Solo AES de 128 bits (keyLength == 16).
 *   - CBC con CIPHER_FLAG_PAD_TO_BLOCK_SIZE: el buffer de entrada debe tener
 *     sitio para ROUND_TO_PKCS7_PADDED_LEN(longitud) y SE MODIFICA.
 *   - GCM: el IV puede cambiar de un mensaje a otro; CIPHER_FLAG_RESET_IV solo
 *     hace falta si cambia su longitud.
 *
 * SIN COMPILAR NI PROBAR en el Amiga.
 */
#include <exec/types.h>
#include <proto/exec.h>
#include <stdlib.h>
#include <string.h>

/* PlatformCrypto.h es el del nucleo (build/core, tools/gencore.sh). */
#include "PlatformCrypto.h"
#include "amissl_min.h"      /* declaraciones minimas; proto/amissl.h no compila con vbcc */
#include "plat_internal.h"
#include "ml_alloc.h"       /* calloc/free sobre AllocVec/FreeVec (0.1.142) */

/* Distinto de cero si RAND_bytes fallo alguna vez. */
int ML_CryptoRandFailed;

static int addPkcs7PaddingInPlace(unsigned char *plaintext, int plaintextLen)
{
    int paddedLength = ROUND_TO_PKCS7_PADDED_LEN(plaintextLen);
    unsigned char paddingByte = (unsigned char)(16 - (plaintextLen % 16));

    memset(&plaintext[plaintextLen], paddingByte, paddedLength - plaintextLen);
    return paddedLength;
}

bool PltEncryptMessage(PPLT_CRYPTO_CONTEXT ctx, int algorithm, int flags,
                       unsigned char *key, int keyLength,
                       unsigned char *iv, int ivLength,
                       unsigned char *tag, int tagLength,
                       unsigned char *inputData, int inputDataLength,
                       unsigned char *outputData, int *outputDataLength)
{
    if (ctx == NULL || keyLength != 16)
        return false;

    if (algorithm == ALGORITHM_AES_GCM) {
        if (tag == NULL || tagLength <= 0)
            return false;

        if (!ctx->initialized || (flags & CIPHER_FLAG_RESET_IV)) {
            /* Inicializacion completa; aqui tambien se puede cambiar la longitud del IV. */
            if (EVP_EncryptInit_ex(ctx->ctx, EVP_aes_128_gcm(), NULL, NULL, NULL) != 1)
                return false;
            if (EVP_CIPHER_CTX_ctrl(ctx->ctx, EVP_CTRL_GCM_SET_IVLEN, ivLength, NULL) != 1)
                return false;
            if (EVP_EncryptInit_ex(ctx->ctx, NULL, NULL, key, iv) != 1)
                return false;
            ctx->initialized = true;
        } else {
            /* Con cifrado NULL solo cambia el IV, sin reservar nada. */
            if (EVP_EncryptInit_ex(ctx->ctx, NULL, NULL, NULL, iv) != 1)
                return false;
        }
    } else if (algorithm == ALGORITHM_AES_CBC) {
        if (tag != NULL || tagLength != 0)
            return false;

        if (!ctx->initialized) {
            if (EVP_EncryptInit_ex(ctx->ctx, EVP_aes_128_cbc(), NULL, key, iv) != 1)
                return false;
            ctx->initialized = true;
        } else if (flags & CIPHER_FLAG_RESET_IV) {
            if (EVP_EncryptInit_ex(ctx->ctx, NULL, NULL, NULL, iv) != 1)
                return false;
        }

        if (flags & CIPHER_FLAG_PAD_TO_BLOCK_SIZE)
            inputDataLength = addPkcs7PaddingInPlace(inputData, inputDataLength);
    } else {
        return false;
    }

    if (EVP_EncryptUpdate(ctx->ctx, outputData, outputDataLength, inputData, inputDataLength) != 1)
        return false;

    if (algorithm == ALGORITHM_AES_GCM) {
        int len;

        /* GCM no deja texto cifrado aqui, pero hay que llamarlo para sacar la etiqueta. */
        if (EVP_EncryptFinal_ex(ctx->ctx, outputData, &len) != 1)
            return false;
        if (len != 0)
            return false;
        if (EVP_CIPHER_CTX_ctrl(ctx->ctx, EVP_CTRL_GCM_GET_TAG, tagLength, tag) != 1)
            return false;
    } else if (flags & CIPHER_FLAG_FINISH) {
        int len;

        if (EVP_EncryptFinal_ex(ctx->ctx, &outputData[*outputDataLength], &len) != 1)
            return false;
        *outputDataLength += len;
    }

    return true;
}

/* ---- Ventana anti-repeticion (copia fiel de la logica del nucleo) ---------------------- */

static bool isReplayedMessage(PPLT_CRYPTO_CONTEXT ctx, int algorithm, int flags,
                              unsigned char replayWindowIndex, unsigned int sequenceNumber)
{
    PREPLAY_WINDOW window;
    uint32_t diff, offset;
    int wordIndex, bitIndex;

    if (algorithm == ALGORITHM_AES_CBC || (flags & CIPHER_FLAG_NO_REPLAY_CHECK))
        return false;

    if (replayWindowIndex >= ctx->replayWindowCount)
        return true;                       /* indice fuera de rango: se rechaza */

    window = &ctx->replayWindows[replayWindowIndex];
    if (!window->decryptedAuthedMessage)
        return false;

    diff = sequenceNumber - window->lastDecryptedAuthedSeqNum;
    if (diff > 0 && diff < 0x80000000UL)
        return false;                      /* mas nuevo que todo lo visto */
    if (diff == 0)
        return true;                       /* repetido: el mas alto ya recibido */

    /* Mas viejo que el ultimo: mirar su bit en la ventana. */
    offset = window->lastDecryptedAuthedSeqNum - sequenceNumber;
    if (offset >= REPLAY_WINDOW_SIZE)
        return true;                       /* demasiado viejo */

    wordIndex = (int)(offset / 64);
    bitIndex = (int)(offset % 64);
    return (window->replayWindow[wordIndex] & ((uint64_t)1 << bitIndex)) != 0;
}

static void shiftReplayWindow(PREPLAY_WINDOW window, uint32_t shift)
{
    int wordShift, bitShift, i;

    if (shift >= REPLAY_WINDOW_SIZE) {
        memset(window->replayWindow, 0, sizeof(window->replayWindow));
        window->replayWindow[0] = 1;
        return;
    }

    wordShift = (int)(shift / 64);
    bitShift = (int)(shift % 64);

    for (i = REPLAY_WINDOW_WORDS - 1; i >= 0; i--) {
        uint64_t val = 0;
        if (i >= wordShift) {
            val = window->replayWindow[i - wordShift] << bitShift;
            if (bitShift > 0 && i > wordShift)
                val |= window->replayWindow[i - wordShift - 1] >> (64 - bitShift);
        }
        window->replayWindow[i] = val;
    }

    window->replayWindow[0] |= 1;
}

static void recordSuccessfulAuthenticatedDecryption(PPLT_CRYPTO_CONTEXT ctx, int flags,
                                                    unsigned char replayWindowIndex,
                                                    unsigned int sequenceNumber)
{
    PREPLAY_WINDOW window;
    uint32_t diff;

    if (flags & CIPHER_FLAG_NO_REPLAY_CHECK)
        return;
    if (replayWindowIndex >= ctx->replayWindowCount)
        return;

    window = &ctx->replayWindows[replayWindowIndex];
    if (!window->decryptedAuthedMessage) {
        window->decryptedAuthedMessage = true;
        window->lastDecryptedAuthedSeqNum = sequenceNumber;
        memset(window->replayWindow, 0, sizeof(window->replayWindow));
        window->replayWindow[0] = 1;
        return;
    }

    diff = sequenceNumber - window->lastDecryptedAuthedSeqNum;
    if (diff > 0 && diff < 0x80000000UL) {
        shiftReplayWindow(window, diff);
        window->lastDecryptedAuthedSeqNum = sequenceNumber;
    } else if (diff >= 0x80000000UL) {
        uint32_t offset = window->lastDecryptedAuthedSeqNum - sequenceNumber;
        if (offset < REPLAY_WINDOW_SIZE) {
            int wordIndex = (int)(offset / 64);
            int bitIndex = (int)(offset % 64);
            window->replayWindow[wordIndex] |= ((uint64_t)1 << bitIndex);
        }
    }
}

/*
 * CBC: el buffer de salida debe tener al menos ROUND_TO_PKCS7_PADDED_LEN(entrada)
 * por el relleno PKCS7.
 */
bool PltDecryptMessage(PPLT_CRYPTO_CONTEXT ctx, int algorithm, int flags,
                       unsigned char replayWindowIndex,
                       unsigned int sequenceNumber,
                       unsigned char *key, int keyLength,
                       unsigned char *iv, int ivLength,
                       unsigned char *tag, int tagLength,
                       unsigned char *inputData, int inputDataLength,
                       unsigned char *outputData, int *outputDataLength)
{
    if (ctx == NULL || keyLength != 16)
        return false;

    if (isReplayedMessage(ctx, algorithm, flags, replayWindowIndex, sequenceNumber))
        return false;

    if (algorithm == ALGORITHM_AES_GCM) {
        if (tag == NULL || tagLength <= 0)
            return false;

        if (!ctx->initialized || (flags & CIPHER_FLAG_RESET_IV)) {
            if (EVP_DecryptInit_ex(ctx->ctx, EVP_aes_128_gcm(), NULL, NULL, NULL) != 1)
                return false;
            if (EVP_CIPHER_CTX_ctrl(ctx->ctx, EVP_CTRL_GCM_SET_IVLEN, ivLength, NULL) != 1)
                return false;
            if (EVP_DecryptInit_ex(ctx->ctx, NULL, NULL, key, iv) != 1)
                return false;
            ctx->initialized = true;
        } else {
            if (EVP_DecryptInit_ex(ctx->ctx, NULL, NULL, NULL, iv) != 1)
                return false;
        }
    } else if (algorithm == ALGORITHM_AES_CBC) {
        if (tag != NULL || tagLength != 0)
            return false;

        if (!ctx->initialized) {
            if (EVP_DecryptInit_ex(ctx->ctx, EVP_aes_128_cbc(), NULL, key, iv) != 1)
                return false;
            ctx->initialized = true;
        } else if (flags & CIPHER_FLAG_RESET_IV) {
            if (EVP_DecryptInit_ex(ctx->ctx, NULL, NULL, NULL, iv) != 1)
                return false;
        }
    } else {
        return false;
    }

    if (EVP_DecryptUpdate(ctx->ctx, outputData, outputDataLength, inputData, inputDataLength) != 1)
        return false;

    if (algorithm == ALGORITHM_AES_GCM) {
        int len;

        /* La etiqueta se fija ANTES de Final: ahi se comprueba la autenticidad. */
        if (EVP_CIPHER_CTX_ctrl(ctx->ctx, EVP_CTRL_GCM_SET_TAG, tagLength, tag) != 1)
            return false;
        if (EVP_DecryptFinal_ex(ctx->ctx, outputData, &len) != 1)
            return false;               /* etiqueta incorrecta: mensaje alterado */
        if (len != 0)
            return false;

        recordSuccessfulAuthenticatedDecryption(ctx, flags, replayWindowIndex, sequenceNumber);
    } else if (flags & CIPHER_FLAG_FINISH) {
        int len;

        if (EVP_DecryptFinal_ex(ctx->ctx, &outputData[*outputDataLength], &len) != 1)
            return false;
        *outputDataLength += len;
    }

    return true;
}

PPLT_CRYPTO_CONTEXT PltCreateCryptoContext(unsigned char replayWindowCount)
{
    PPLT_CRYPTO_CONTEXT ctx = calloc(1, sizeof(*ctx) + (replayWindowCount * sizeof(REPLAY_WINDOW)));

    if (ctx == NULL)
        return NULL;

    ctx->replayWindowCount = replayWindowCount;
    ctx->ctx = EVP_CIPHER_CTX_new();
    if (ctx->ctx == NULL) {
        free(ctx);
        return NULL;
    }
    return ctx;
}

void PltDestroyCryptoContext(PPLT_CRYPTO_CONTEXT ctx)
{
    if (ctx == NULL)
        return;
    EVP_CIPHER_CTX_free(ctx->ctx);
    free(ctx);
}

void PltGenerateRandomData(unsigned char *data, int length)
{
    if (length <= 0)
        return;
    if (RAND_bytes(data, length) != 1) {
        /* Que nadie tome esto por aleatorio: queda anotado. */
        ML_CryptoRandFailed = 1;
        memset(data, 0, (size_t)length);
    }
}
