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
 * mlpki.c - SHA-1/SHA-256 y AES-128-ECB con AmiSSL (paso I1).
 *
 * Ver mlpki.h. Es lo que Moonlight Embedded
 * saca de OpenSSL en client.c (SHA256(), SHA1(), encrypt(), decrypt()).
 * La identidad del cliente (certificado y firmas) esta en mlident.c.
 *
 * Requiere la AmiSSL abierta (ML_AmiSSLOpen). SIN COMPILAR NI PROBAR en el Amiga.
 */
#include <string.h>

#include "amissl_min.h"
#include "mlpki.h"

const char *ML_PkiErrorText(int code)
{
    switch (code) {
    case 0:               return "sin error";
    case ML_PKI_E_CRYPTO: return "una funcion de AmiSSL ha fallado";
    case ML_PKI_E_SIZE:   return "el buffer es pequeno";
    case ML_PKI_E_IO:     return "no se puede leer o escribir el fichero";
    case ML_PKI_E_PEM:    return "texto PEM no valido";
    case ML_PKI_E_ARGS:   return "argumentos no validos";
    case ML_PKI_E_VERIFY: return "la firma no es valida";
    default:              return "error desconocido";
    }
}

int ML_Random(unsigned char *out, int len)
{
    if (out == NULL || len < 0)
        return ML_PKI_E_ARGS;
    if (len == 0)
        return 0;
    return RAND_bytes(out, len) == 1 ? 0 : ML_PKI_E_CRYPTO;
}

int ML_Sha256(const void *data, int len, unsigned char out[32])
{
    if (data == NULL || len < 0 || out == NULL)
        return ML_PKI_E_ARGS;
    return SHA256((const unsigned char *)data, (size_t)len, out) != NULL ? 0 : ML_PKI_E_CRYPTO;
}

int ML_Sha1(const void *data, int len, unsigned char out[20])
{
    if (data == NULL || len < 0 || out == NULL)
        return ML_PKI_E_ARGS;
    return SHA1((const unsigned char *)data, (size_t)len, out) != NULL ? 0 : ML_PKI_E_CRYPTO;
}

int ML_AesEcb(int encrypt, const unsigned char key[16], const void *in, int len, void *out)
{
    EVP_CIPHER_CTX *c;
    unsigned char tail[16];     /* Final no escribe nada sin relleno, pero necesita un destino */
    int n = 0, f = 0, ok;

    if (key == NULL || in == NULL || out == NULL || len <= 0 || (len & 15) != 0)
        return ML_PKI_E_ARGS;

    c = EVP_CIPHER_CTX_new();
    if (c == NULL)
        return ML_PKI_E_CRYPTO;

    if (encrypt)
        ok = EVP_EncryptInit_ex(c, EVP_aes_128_ecb(), NULL, key, NULL) == 1;
    else
        ok = EVP_DecryptInit_ex(c, EVP_aes_128_ecb(), NULL, key, NULL) == 1;

    /* Sin relleno: el protocolo cifra bloques enteros (16 o 32 bytes). */
    ok = ok && EVP_CIPHER_CTX_set_padding(c, 0) == 1;

    if (ok && encrypt)
        ok = EVP_EncryptUpdate(c, (unsigned char *)out, &n, (const unsigned char *)in, len) == 1
          && EVP_EncryptFinal_ex(c, tail, &f) == 1;
    else if (ok)
        ok = EVP_DecryptUpdate(c, (unsigned char *)out, &n, (const unsigned char *)in, len) == 1
          && EVP_DecryptFinal_ex(c, tail, &f) == 1;

    EVP_CIPHER_CTX_free(c);
    return (ok && n == len && f == 0) ? 0 : ML_PKI_E_CRYPTO;
}
